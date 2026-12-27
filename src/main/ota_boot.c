#include "ota_boot.h"

#include <stdatomic.h>
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "power_mgr.h"

#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error "MSP dual-slot OTA requires bootloader rollback"
#endif

static const char *TAG = "ota_boot";
typedef enum {
    BOOT_STARTING, BOOT_CHECKING, BOOT_NORMAL, BOOT_CONFIRMED,
    BOOT_VERIFY_FAILED, BOOT_STATE_ERROR, BOOT_DIAGNOSTIC
} boot_state_t;

static atomic_int s_state = BOOT_STARTING;
static esp_timer_handle_t s_deadline;
static uint32_t s_lease;
static bool s_can_rollback;

bool ota_boot_pending(void)
{
    return atomic_load(&s_state) == BOOT_CHECKING;
}

bool ota_boot_ready(void)
{
    int state = atomic_load(&s_state);
    return state == BOOT_NORMAL || state == BOOT_CONFIRMED;
}

const char *ota_boot_result(void)
{
    static const char *const names[] = {
        "starting", "checking", "normal", "confirmed",
        "verify_failed", "state_error", "diagnostic"
    };
    return names[atomic_load(&s_state)];
}

bool ota_boot_allow_quick_wake(void)
{
    /* Called once between ota_boot_begin and the full/quick boot decision. */
    return atomic_load(&s_state) == BOOT_STARTING;
}

static void trial_timeout(void *arg)
{
    (void)arg;
    /* Leave PENDING_VERIFY intact. A reset lets the bootloader reject a hung
     * candidate without doing flash I/O on the ESP timer task. */
    if (ota_boot_pending() && s_can_rollback) esp_restart();
}

static bool running_slot_is_pending(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *selected = esp_ota_get_boot_partition();
    esp_ota_img_states_t state;
    return running && selected && running->address == selected->address &&
           esp_ota_get_state_partition(running, &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

static void reject_trial(void)
{
    atomic_store(&s_state, BOOT_VERIFY_FAILED);
    /* Never invalidate the previous good slot after a failed otadata write. */
    if (s_can_rollback && running_slot_is_pending()) {
        ESP_LOGE(TAG, "Trial failed, returning to previous application");
        esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();
        ESP_LOGE(TAG, "Rollback request returned %s", esp_err_to_name(err));
    }
    if (s_can_rollback) {
        /* The bootloader also rejects a still-pending image after a reset. */
        esp_restart();
    } else {
        ESP_LOGE(TAG, "No verified fallback image, keeping local diagnostics available");
    }
}

void ota_boot_begin(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        (state != ESP_OTA_IMG_VALID && state != ESP_OTA_IMG_PENDING_VERIFY)) {
        ESP_LOGE(TAG, "Cannot establish a valid OTA boot state");
        atomic_store(&s_state, BOOT_STATE_ERROR);
        return;
    }
    if (state == ESP_OTA_IMG_VALID) return;

    atomic_store(&s_state, BOOT_CHECKING);
    s_can_rollback = esp_ota_check_rollback_is_possible();
    /* An HTTP power-configuration change can arm the idle task before the
     * normal end of full_boot. Keep this lease longer than the trial deadline. */
    s_lease = power_mgr_operation_begin(600000);
    const esp_timer_create_args_t args = { .callback = trial_timeout, .name = "ota_trial" };
    if (!s_lease || !running_slot_is_pending() ||
        esp_timer_create(&args, &s_deadline) != ESP_OK ||
        esp_timer_start_once(s_deadline, 540000000ULL) != ESP_OK) {
        (void)ota_boot_finish(false);
        return;
    }
    ESP_LOGI(TAG, "Checking trial image on %s", running->label);
}

bool ota_boot_finish(bool local_health_ok)
{
    int state = atomic_load(&s_state);
    if (state == BOOT_STARTING) {
        atomic_store(&s_state, local_health_ok ? BOOT_NORMAL : BOOT_DIAGNOSTIC);
    } else if (state == BOOT_CHECKING) {
        if (local_health_ok && running_slot_is_pending()) {
            esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
            esp_ota_img_states_t readback;
            if (err == ESP_OK &&
                esp_ota_get_state_partition(esp_ota_get_running_partition(), &readback) == ESP_OK &&
                readback == ESP_OTA_IMG_VALID) {
                atomic_store(&s_state, BOOT_CONFIRMED);
                ESP_LOGI(TAG, "Trial confirmed after local startup and display recovery");
            } else {
                ESP_LOGE(TAG, "Could not verify OTA confirmation, write result=%s", esp_err_to_name(err));
                reject_trial();
            }
        } else {
            reject_trial();
        }
        if (s_deadline) {
            (void)esp_timer_stop(s_deadline);
            (void)esp_timer_delete(s_deadline);
            s_deadline = NULL;
        }
        power_mgr_operation_end(s_lease);
        s_lease = 0;
    }
    return ota_boot_ready();
}
