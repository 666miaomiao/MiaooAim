#include "power_mgr.h"

#include <string.h>
#include <time.h>

#include "display_mode.h"
#include "epd.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "hal/usb_serial_jtag_ll.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_utils.h"
#include "time_sync.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "power";

#define NVS_NS          "power"
#define NVS_KEY_EN      "enabled"
#define NVS_KEY_INTV    "interval"
#define NVS_KEY_IDLE    "idle"
#define NVS_KEY_MODE    "last_mode"
#define NVS_KEY_MODE_V2 "last_mode_v2"
#define NVS_KEY_MODE_RECORD "mode_v2"
#define MODE_RECORD_TAG UINT32_C(0x4D320000)

#define DEFAULT_INTERVAL_MIN   60
#define DEFAULT_IDLE_TIMEOUT_S 120
#define DEFAULT_DISPLAY_MODE   DISPLAY_MODE_CALENDAR
#define CHECK_PERIOD_MS        10000
#define IDLE_TASK_STACK        4096
#define EPD_SLEEP_SETTLE_MS    25000
#define CALENDAR_MIDNIGHT_WAKE_GRACE_S 5

/*
 * 按键引脚见 button.c（SW3=9 / SW4=46 / SW5=3）。
 * EXT1 深睡唤醒：ESP32-S3 仅允许 RTC GPIO 0–21（见 ESP-IDF sleep_modes 文档），
 * GPIO46 不能参与 EXT1，掩码里若含 46 会导致 esp_sleep_enable_ext1_wakeup 失败、按键全不能唤醒。
 * SW4 仍可在运行时使用；深睡后请用 SW3 或 SW5 唤醒，或等定时唤醒。
 */
#define WAKE_GPIO_SW3  9
#define WAKE_GPIO_SW5  3

static power_config_t s_cfg = {
    .enabled        = false,
    .interval_min   = DEFAULT_INTERVAL_MIN,
    .idle_timeout_s = DEFAULT_IDLE_TIMEOUT_S,
};

static bool              s_timer_wake;
static bool              s_cycle_from_wake;
static int64_t           s_last_activity_us;
static int64_t           s_last_epd_refresh_us;
static portMUX_TYPE      s_activity_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t      s_idle_task;
static struct { uint32_t token; int64_t deadline_us; } s_operations[4];
static uint32_t s_operation_serial;
static bool s_sleep_committed;
/* Pending explicit preference only; a temporary fallback never enters this slot. */
static int s_mode_retry = -1;
static unsigned s_mode_retry_epoch;
static esp_err_t s_mode_save_error;
static esp_err_t retry_mode_save(void);

uint32_t power_mgr_operation_begin(uint32_t timeout_ms)
{
    if (!timeout_ms || timeout_ms > 600000) return 0;
    int64_t now = esp_timer_get_time();
    uint32_t token = 0;
    portENTER_CRITICAL(&s_activity_mux);
    if (!s_sleep_committed) {
        for (unsigned i = 0; i < 4; ++i) {
            if (s_operations[i].token && s_operations[i].deadline_us > now) continue;
            do { token = ++s_operation_serial; } while (!token);
            s_operations[i].token = token;
            s_operations[i].deadline_us = now + (int64_t)timeout_ms * 1000;
            s_last_activity_us = now;
            break;
        }
    }
    portEXIT_CRITICAL(&s_activity_mux);
    return token;
}

void power_mgr_operation_end(uint32_t token)
{
    if (!token) return;
    portENTER_CRITICAL(&s_activity_mux);
    for (unsigned i = 0; i < 4; ++i) {
        if (s_operations[i].token == token) {
            s_operations[i].token = 0;
            s_last_activity_us = esp_timer_get_time();
            break;
        }
    }
    portEXIT_CRITICAL(&s_activity_mux);
}

/* Called only with s_activity_mux held. */
static bool operations_active(int64_t now)
{
    for (unsigned i = 0; i < 4; ++i)
        if (s_operations[i].token && s_operations[i].deadline_us > now) return true;
    return false;
}

static void enter_sleep_internal(bool from_idle, int64_t idle_snapshot_us);

/* ── NVS helpers ──────────────────────────────────────────────────── */

static void load_config(void)
{
    esp_err_t err = nvs_config_load(NVS_NS, &s_cfg, sizeof(s_cfg));
    if (err != ESP_ERR_NVS_NOT_FOUND) {
        if (err != ESP_OK) ESP_LOGW(TAG, "Config read failed: %s", esp_err_to_name(err));
        return;
    }
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;

    uint8_t v8;
    if (nvs_get_u8(h, NVS_KEY_EN, &v8) == ESP_OK)
        s_cfg.enabled = (v8 != 0);

    int32_t v32;
    if (nvs_get_i32(h, NVS_KEY_INTV, &v32) == ESP_OK && v32 >= 1 && v32 <= 1440)
        s_cfg.interval_min = (int)v32;

    if (nvs_get_i32(h, NVS_KEY_IDLE, &v32) == ESP_OK && v32 >= 30 && v32 <= 600)
        s_cfg.idle_timeout_s = (int)v32;

    nvs_close(h);
}

static esp_err_t save_config(const power_config_t *cfg)
{
    return nvs_config_save(NVS_NS, cfg, sizeof(*cfg));
}

/* ── idle monitor task (dedicated stack, no Tmr Svc dependency) ──── */

static void idle_monitor_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(CHECK_PERIOD_MS));

        bool enabled;
        int timeout_s;
        portENTER_CRITICAL(&s_activity_mux);
        enabled   = s_cfg.enabled;
        timeout_s = s_cfg.idle_timeout_s;
        int64_t last = s_last_activity_us;
        portEXIT_CRITICAL(&s_activity_mux);

        if (!enabled) continue;

        int64_t idle_us = esp_timer_get_time() - last;
        int64_t threshold_us = (int64_t)timeout_s * 1000000LL;

        if (idle_us >= threshold_us) {
            ESP_LOGI(TAG, "Idle %d s >= %d s, entering deep sleep",
                     (int)(idle_us / 1000000LL), timeout_s);
            enter_sleep_internal(true, last);
        }
    }
}

/* ── public API ───────────────────────────────────────────────────── */

esp_err_t power_mgr_prepare_factory_policy(void)
{
    uint8_t marker=0;
    esp_err_t err=nvs_record_load(NVS_NS,"wake_cycle_v1",&marker,sizeof(marker));
    if(err==ESP_ERR_NVS_NOT_FOUND){
        nvs_stats_t stats;
        err=nvs_get_stats(NULL,&stats);
        if(err!=ESP_OK || stats.used_entries!=0)return err;
        /* On an upgrade even installations which never saved power settings
         * have other NVS records. Adopt the new defaults only on empty NVS. */
        marker=1;
        err=nvs_record_save(NVS_NS,"wake_cycle_v1",&marker,sizeof(marker));
    }
    if(err!=ESP_OK)return err;
    if(marker!=1)return ESP_ERR_INVALID_STATE;
    s_cycle_from_wake=true;
    s_cfg=(power_config_t){.enabled=true,.interval_min=240,.idle_timeout_s=600};
    return ESP_OK;
}

bool power_mgr_uses_wake_cycle(void){return s_cycle_from_wake;}

esp_err_t power_mgr_init(void)
{
    load_config();

    esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    s_timer_wake = (cause == ESP_SLEEP_WAKEUP_TIMER);

    portENTER_CRITICAL(&s_activity_mux);
    s_last_activity_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_activity_mux);

    if (cause == ESP_SLEEP_WAKEUP_TIMER) {
        ESP_LOGI(TAG, "Woke from deep sleep (timer)");
    } else if (cause == ESP_SLEEP_WAKEUP_EXT1) {
        ESP_LOGI(TAG, "Woke from deep sleep (button)");
    } else {
        ESP_LOGI(TAG, "Sleep wakeup cause=%d", (int)cause);
    }

    ESP_LOGI(TAG, "Config: enabled=%d, interval=%d min, idle=%d s",
             s_cfg.enabled, s_cfg.interval_min, s_cfg.idle_timeout_s);

    return ESP_OK;
}

bool power_mgr_is_timer_wake(void)
{
    return s_timer_wake && s_cfg.enabled;
}

esp_err_t power_mgr_get_config(power_config_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&s_activity_mux);
    *out = s_cfg;
    portEXIT_CRITICAL(&s_activity_mux);
    return ESP_OK;
}

esp_err_t power_mgr_set_config(const power_config_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    power_config_t validated = *cfg;
    if (validated.interval_min < 1)    validated.interval_min = 1;
    if (validated.interval_min > 1440) validated.interval_min = 1440;
    if (validated.idle_timeout_s < 30)  validated.idle_timeout_s = 30;
    if (validated.idle_timeout_s > 600) validated.idle_timeout_s = 600;
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    /* Create the monitor before committing, but it still observes old settings. */
    if (validated.enabled && !s_idle_task &&
        xTaskCreate(idle_monitor_task, "pwr_idle", IDLE_TASK_STACK,
                    NULL, 2, &s_idle_task) != pdPASS) {
        s_idle_task = NULL;
        nvs_config_unlock();
        return ESP_ERR_NO_MEM;
    }
    err = save_config(&validated);
    if (err != ESP_OK) { nvs_config_unlock(); return err; }
    portENTER_CRITICAL(&s_activity_mux);
    s_cfg = validated;
    s_last_activity_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_activity_mux);
    nvs_config_unlock();
    ESP_LOGI(TAG, "Config updated: enabled=%d, interval=%d min, idle=%d s",
             s_cfg.enabled, s_cfg.interval_min, s_cfg.idle_timeout_s);

    return ESP_OK;
}

void power_mgr_reset_activity(void)
{
    portENTER_CRITICAL(&s_activity_mux);
    s_last_activity_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_activity_mux);
}

void power_mgr_note_epd_refresh_complete(void)
{
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_activity_mux);
    s_last_epd_refresh_us = now;
    portEXIT_CRITICAL(&s_activity_mux);
}

static bool activity_after(int64_t timestamp_us)
{
    portENTER_CRITICAL(&s_activity_mux);
    bool changed = s_last_activity_us > timestamp_us;
    portEXIT_CRITICAL(&s_activity_mux);
    return changed;
}

static bool calendar_midnight_sleep_us(uint64_t *out_sleep_us)
{
    if (!out_sleep_us || !time_sync_time_trusted())
        return false;

    time_t now = time(NULL);
    struct tm target;
    if (!localtime_r(&now, &target)) return false;
    target.tm_sec = CALENDAR_MIDNIGHT_WAKE_GRACE_S;
    target.tm_min = 0;
    target.tm_hour = 0;
    target.tm_mday += 1;
    target.tm_isdst = -1;

    time_t wake = mktime(&target);
    if (wake <= now)
        return false;

    uint64_t sleep_s = (uint64_t)(wake - now);
    *out_sleep_us = sleep_s * 1000000ULL;
    return true;
}

static power_wake_plan_t make_wake_plan(const power_config_t *cfg)
{
    display_snapshot_t display = display_policy_snapshot();
    power_wake_plan_t plan = {
        .sleep_us = (uint64_t)cfg->interval_min * 60ULL * 1000000ULL,
        .display_epoch = display.epoch,
        .active_mode = display.active_mode,
        .content_owner = display.content_owner,
        .display_pending = display.pending,
        .time_trusted = time_sync_time_trusted(),
    };
    if(s_cycle_from_wake){
        uint64_t period=(uint64_t)cfg->interval_min*60ULL*1000000ULL;
        if(period)plan.sleep_us=period-(uint64_t)esp_timer_get_time()%period;
    }else if (!display.pending && !display.content_owner &&
        display.active_mode == DISPLAY_MODE_CALENDAR && plan.time_trusted)
        plan.calendar_midnight = calendar_midnight_sleep_us(&plan.sleep_us);
    return plan;
}

esp_err_t power_mgr_get_wake_plan(power_wake_plan_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    power_config_t cfg;
    power_mgr_get_config(&cfg);
    *out = make_wake_plan(&cfg);
    return ESP_OK;
}

static bool wake_plan_is_current(const power_wake_plan_t *plan)
{
    display_snapshot_t display = display_policy_snapshot();
    return !display.pending && display.epoch == plan->display_epoch &&
           display.active_mode == plan->active_mode &&
           display.content_owner == plan->content_owner;
}

esp_err_t power_mgr_arm(void)
{
    if (!s_cfg.enabled) {
        ESP_LOGI(TAG, "Sleep mode disabled, not arming");
        return ESP_OK;
    }

    if (!s_idle_task) {
        TaskHandle_t task = NULL;
        BaseType_t ok = xTaskCreate(idle_monitor_task, "pwr_idle", IDLE_TASK_STACK,
                                    NULL, 2, &task);
        if (ok != pdPASS) {
            s_idle_task = NULL;
            ESP_LOGE(TAG, "Failed to create idle monitor task");
            return ESP_ERR_NO_MEM;
        }
        s_idle_task = task;
    }

    portENTER_CRITICAL(&s_activity_mux);
    s_last_activity_us = esp_timer_get_time();
    portEXIT_CRITICAL(&s_activity_mux);
    ESP_LOGI(TAG, "Armed: will sleep after %d s of inactivity", s_cfg.idle_timeout_s);
    return ESP_OK;
}

static void enter_sleep_internal(bool from_idle, int64_t idle_snapshot_us)
{
    power_config_t cfg;
    power_mgr_get_config(&cfg);
    portENTER_CRITICAL(&s_activity_mux);
    bool held = operations_active(esp_timer_get_time());
    portEXIT_CRITICAL(&s_activity_mux);
    if (held) return;


    if (from_idle && activity_after(idle_snapshot_us)) {
        ESP_LOGI(TAG, "Sleep postponed: activity changed before sleep entry");
        return;
    }

    int64_t sleep_request_us = esp_timer_get_time();

    /* Do not sleep while an EPD transfer/refresh still owns the display mutex. */
    if (epd_is_ready() && !epd_wait_idle(70000)) {
        ESP_LOGW(TAG, "EPD still busy, postponing deep sleep");
        return;
    }

    if (from_idle && activity_after(sleep_request_us)) {
        ESP_LOGI(TAG, "Sleep postponed: display/user activity while waiting for EPD");
        return;
    }

    int64_t last_epd_us;
    portENTER_CRITICAL(&s_activity_mux);
    last_epd_us = s_last_epd_refresh_us;
    portEXIT_CRITICAL(&s_activity_mux);
    if (last_epd_us > 0) {
        int64_t elapsed_ms = (esp_timer_get_time() - last_epd_us) / 1000LL;
        if (elapsed_ms < EPD_SLEEP_SETTLE_MS) {
            int wait_ms = EPD_SLEEP_SETTLE_MS - (int)elapsed_ms;
            ESP_LOGI(TAG, "Waiting %d ms after EPD refresh before deep sleep", wait_ms);
            vTaskDelay(pdMS_TO_TICKS(wait_ms));
        }
    }

    if (from_idle && activity_after(sleep_request_us)) {
        ESP_LOGI(TAG, "Sleep postponed: activity while waiting for EPD settle");
        return;
    }

    /* Retry at most once here, without replacing a saved preference by a fallback. */
    (void)retry_mode_save();
    power_wake_plan_t plan = make_wake_plan(&cfg);
    if (plan.display_pending || !wake_plan_is_current(&plan)) {
        ESP_LOGI(TAG, "Sleep postponed: display transaction changed or is pending");
        return;
    }
    uint64_t sleep_us = plan.sleep_us;
    esp_err_t terr = esp_sleep_enable_timer_wakeup(sleep_us);
    if (terr != ESP_OK) {
        ESP_LOGE(TAG, "timer wakeup config failed: %s", esp_err_to_name(terr));
        power_mgr_reset_activity();
        return;
    }

    uint64_t gpio_mask =
        (1ULL << WAKE_GPIO_SW3) | (1ULL << WAKE_GPIO_SW5);
    esp_err_t werr =
        esp_sleep_enable_ext1_wakeup(gpio_mask, ESP_EXT1_WAKEUP_ANY_HIGH);
    if (werr != ESP_OK)
        ESP_LOGE(TAG, "ext1 wakeup config failed: %s (check RTC GPIO mask)",
                 esp_err_to_name(werr));

    nvs_flush_all();
    if (!wake_plan_is_current(&plan)) {
        ESP_LOGI(TAG, "Sleep postponed: display changed during sleep preparation");
        return;
    }
    if (!display_policy_prepare_sleep(plan.display_epoch)) return;
    /* Close the race with a request arriving during EPD wait / NVS flush. */
    portENTER_CRITICAL(&s_activity_mux);
    bool postpone = operations_active(esp_timer_get_time()) ||
                    (from_idle && (!s_cfg.enabled ||
                                   s_last_activity_us != idle_snapshot_us));
    if (!postpone) s_sleep_committed = true;
    portEXIT_CRITICAL(&s_activity_mux);
    if (postpone) {
        display_policy_cancel_sleep();
        return;
    }
    esp_err_t epd_sleep_error = epd_prepare_sleep();
    if (epd_sleep_error != ESP_OK) {
        portENTER_CRITICAL(&s_activity_mux);
        s_sleep_committed = false;
        portEXIT_CRITICAL(&s_activity_mux);
        display_policy_cancel_sleep();
        power_mgr_reset_activity();
        ESP_LOGW(TAG, "Screen sleep preparation failed, postponing MCU sleep: %s",
                 esp_err_to_name(epd_sleep_error));
        return;
    }
    ESP_LOGI(TAG, "Wake plan: active=%d content=%d epoch=%u policy=%s time=%s mode_save=%s",
             plan.active_mode, plan.content_owner, plan.display_epoch,
             plan.calendar_midnight ? "calendar-midnight" : "interval",
             time_sync_time_source(), esp_err_to_name(power_mgr_mode_save_error()));
    ESP_LOGI(TAG,
             "Entering deep sleep for %llu s (configured interval=%d min, EXT1: GPIO %d/%d only; SW4 not on RTC)",
             (unsigned long long)(sleep_us / 1000000ULL), cfg.interval_min,
             WAKE_GPIO_SW5, WAKE_GPIO_SW3);
    usb_serial_jtag_ll_phy_enable_pad(false);  // 关闭 USB PHY，避免深睡眠漏电
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_deep_sleep_start();
}

void power_mgr_enter_sleep(void)
{
    enter_sleep_internal(false, 0);
}

static esp_err_t save_mode_record(int mode_index)
{
    if (mode_index < 0 || mode_index > UINT16_MAX) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    uint32_t saved, record = MODE_RECORD_TAG | (uint32_t)mode_index;
    if (nvs_get_u32(h, NVS_KEY_MODE_RECORD, &saved) == ESP_OK && saved == record) {
        nvs_close(h);
        return ESP_OK;
    }
    err = nvs_set_u32(h, NVS_KEY_MODE_RECORD, record);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void note_mode_save_result(esp_err_t err)
{
    portENTER_CRITICAL(&s_activity_mux);
    s_mode_save_error = err;
    portEXIT_CRITICAL(&s_activity_mux);
}

esp_err_t power_mgr_mode_save_error(void)
{
    portENTER_CRITICAL(&s_activity_mux);
    esp_err_t err = s_mode_save_error;
    portEXIT_CRITICAL(&s_activity_mux);
    return err;
}

esp_err_t power_mgr_try_save_mode(int mode_index, unsigned expected_epoch)
{
    display_snapshot_t display = display_policy_snapshot();
    if (display.pending || display.active_mode != mode_index || mode_index < 0 ||
        display.epoch != expected_epoch) return ESP_ERR_INVALID_STATE;
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) {
        note_mode_save_result(err);
        ESP_LOGE(TAG, "Mode save lock failed: %s", esp_err_to_name(err));
        return err;
    }
    if (!display_policy_epoch_is_current(display.epoch)) {
        nvs_config_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    err = save_mode_record(mode_index);
    s_mode_retry = err == ESP_OK ? -1 : mode_index;
    s_mode_retry_epoch = display.epoch;
    note_mode_save_result(err);
    nvs_config_unlock();
    if (err != ESP_OK)
        ESP_LOGE(TAG, "Mode %d save failed: %s; retry once before sleep",
                 mode_index, esp_err_to_name(err));
    return err;
}

void power_mgr_save_mode(int mode_index)
{
    (void)power_mgr_try_save_mode(mode_index, display_policy_snapshot().epoch);
}

static esp_err_t retry_mode_save(void)
{
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    if (s_mode_retry >= 0) {
        display_snapshot_t display = display_policy_snapshot();
        if (!display.pending && display.epoch == s_mode_retry_epoch &&
            display.active_mode == s_mode_retry) {
            err = save_mode_record(s_mode_retry);
            note_mode_save_result(err);
            if (err != ESP_OK)
                ESP_LOGE(TAG, "Mode save retry failed: %s; saved preference may be older",
                         esp_err_to_name(err));
        }
        s_mode_retry = -1;
    }
    nvs_config_unlock();
    return err;
}

int power_mgr_load_mode(void)
{
    nvs_handle_t h;
    int32_t mode = DEFAULT_DISPLAY_MODE;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK)
        return DEFAULT_DISPLAY_MODE;
    uint32_t record;
    esp_err_t err = nvs_get_u32(h, NVS_KEY_MODE_RECORD, &record);
    if (err == ESP_OK) {
        if ((record & UINT32_C(0xFFFF0000)) == MODE_RECORD_TAG) mode = (int32_t)(record & UINT16_MAX);
    } else if (err == ESP_ERR_NVS_NOT_FOUND && nvs_get_i32(h, NVS_KEY_MODE, &mode) != ESP_OK) mode = DEFAULT_DISPLAY_MODE;
    nvs_close(h);
    return (int)mode;
}

bool power_mgr_saved_mode_has_marker(void)
{
    nvs_handle_t h;
    uint8_t marker = 0;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK)
        return false;
    uint32_t record;
    esp_err_t err = nvs_get_u32(h, NVS_KEY_MODE_RECORD, &record);
    if (err == ESP_OK) {
        nvs_close(h);
        return (record & UINT32_C(0xFFFF0000)) == MODE_RECORD_TAG;
    }
    if (err == ESP_ERR_NVS_NOT_FOUND) err = nvs_get_u8(h, NVS_KEY_MODE_V2, &marker);
    nvs_close(h);
    return err == ESP_OK && marker == 1;
}
