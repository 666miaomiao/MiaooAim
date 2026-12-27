/* Aggregate device counts. No raw MAC address or other device metadata
 * on the wire. The stable digest is pseudonymous, not a login credential. */
#include "device_usage.h"
#include "device_identity.h"
#include "nvs_utils.h"
#include "power_mgr.h"
#include "time_sync.h"
#include "wifi_manager.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define USAGE_NS "usage_stat"
#define USAGE_URL "https://miaooaim.me/api/epaper/v1/device-count"
#define RETRY_SECONDS 1800u
#define CHECK_US (60ULL * 1000000ULL)

static atomic_bool in_flight;
static atomic_uint last_day, next_attempt_s;

static unsigned today(void)
{
    if (!time_sync_time_trusted()) return 0;
    int64_t now = time(NULL);
    return now > 0 ? (unsigned)((now + 8 * 3600) / 86400) : 0;
}

static bool build_message(char body[74], const char *mac)
{
    if (!mac || strlen(mac) != 17 || !strcmp(mac, "00:00:00:00:00:00")) return false;
    for (int i = 0; i < 17; ++i) {
        if (i % 3 == 2 ? mac[i] != ':' : !strchr("0123456789ABCDEF", mac[i])) return false;
    }
    char input[64];
    int n = snprintf(input, sizeof(input), "MiaooAim/device-count/v1/%s", mac);
    unsigned char hash[32];
    if (n < 0 || (size_t)n >= sizeof(input) || mbedtls_sha256((const unsigned char *)input, n, hash, 0))
        return false;
    static const char hex[] = "0123456789abcdef";
    memcpy(body, "{\"id\":\"", 7);
    for (unsigned i = 0; i < 32; ++i) {
        body[7 + i * 2] = hex[hash[i] >> 4];
        body[8 + i * 2] = hex[hash[i] & 15];
    }
    memcpy(body + 71, "\"}", 3);
    return true;
}

static bool report_once(void)
{
    char body[74];
    if (!build_message(body, device_identity_get_sta_mac())) return false;
    esp_http_client_config_t config = {
        .url = USAGE_URL, .method = HTTP_METHOD_POST, .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 6000, .disable_auto_redirect = true, .user_agent = "MiaooAim",
        .buffer_size = 1024, .buffer_size_tx = 512,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return false;
    bool ok = esp_http_client_set_header(client, "Content-Type", "application/json") == ESP_OK &&
              esp_http_client_open(client, sizeof(body) - 1) == ESP_OK &&
              esp_http_client_write(client, body, sizeof(body) - 1) == sizeof(body) - 1 &&
              esp_http_client_fetch_headers(client) >= 0 &&
              esp_http_client_get_status_code(client) == 204;
    esp_http_client_cleanup(client);
    return ok;
}

static void worker(void *arg)
{
    unsigned day = today();
    uint32_t hold = 0;
    if (day && day != atomic_load(&last_day) &&
        wifi_manager_sta_connected())
        hold = power_mgr_operation_begin(15000);
    if (hold) {
        if (report_once()) {
            atomic_store(&last_day, day);
            /* The day marker suppresses duplicates after success. Don't let
             * the retry delay suppress a short session after midnight. */
            atomic_store(&next_attempt_s, 0);
            if (nvs_config_lock() == ESP_OK) {
                (void)nvs_record_save(USAGE_NS, "day_v1", &day, sizeof(day));
                nvs_config_unlock();
            }
        }
        power_mgr_operation_end(hold);
    }
    atomic_store(&in_flight, false);
    vTaskDelete(NULL);
}

static void schedule_usage(void *arg)
{
    if (!wifi_manager_sta_connected()) return;
    unsigned day = today();
    unsigned seconds = (unsigned)(esp_timer_get_time() / 1000000);
    if (!day || day == atomic_load(&last_day) || seconds < atomic_load(&next_attempt_s) ||
        atomic_exchange(&in_flight, true)) return;
    atomic_store(&next_attempt_s, seconds + RETRY_SECONDS);
    if (xTaskCreate(worker, "device_usage", 12288, NULL, 1, NULL) != pdPASS)
        atomic_store(&in_flight, false);
}

/* Called once after successful full boot. Never starts Wi-Fi, never runs
 * on the timer-wake path and does not affect display or boot confirmation. */
void device_usage_start(void)
{
    unsigned saved = 0;
    if (nvs_record_load(USAGE_NS, "day_v1", &saved, sizeof(saved)) == ESP_OK)
        atomic_store(&last_day, saved);
    const esp_timer_create_args_t spec = {
        .callback = schedule_usage, .name = "usage", .skip_unhandled_events = true,
    };
    esp_timer_handle_t timer;
    if (esp_timer_create(&spec, &timer) == ESP_OK &&
        esp_timer_start_periodic(timer, CHECK_US) != ESP_OK)
        esp_timer_delete(timer);
    schedule_usage(NULL);
}
