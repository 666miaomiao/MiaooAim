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
#include "esp_log.h"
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
static atomic_uint last_day, next_attempt_s, save_retry_s;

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

static bool save_day(unsigned day)
{
    if (nvs_config_lock() != ESP_OK) return false;
    bool ok = nvs_record_save(USAGE_NS, "day_v1", &day, sizeof(day)) == ESP_OK;
    nvs_config_unlock();
    return ok;
}

static unsigned uptime_seconds(void)
{
    return (unsigned)(esp_timer_get_time() / 1000000);
}

static bool save_due(unsigned now)
{
    unsigned retry = atomic_load(&save_retry_s);
    return retry && now >= retry;
}

static bool report_due(unsigned day, unsigned now)
{
    return day && day != atomic_load(&last_day) && now >= atomic_load(&next_attempt_s)
           && wifi_manager_sta_connected();
}

static void worker(void *arg)
{
    unsigned now = uptime_seconds();
    unsigned day = today();
    bool send = report_due(day, now);
    bool save = save_due(now);
    if (send) atomic_store(&next_attempt_s, now + RETRY_SECONDS);
    if (save) atomic_store(&save_retry_s, now + RETRY_SECONDS);
    uint32_t hold = 0;
    if (send || save)
        hold = power_mgr_operation_begin(15000);
    if (hold) {
        bool acknowledged = send && report_once();
        if (acknowledged) {
            /* Acknowledged in RAM even if NVS is unavailable. A new day
             * supersedes any older pending save, without a network backoff. */
            atomic_store(&last_day, day);
            atomic_store(&next_attempt_s, 0);
        }
        if (acknowledged || save) {
            unsigned marker = atomic_load(&last_day);
            bool saved = save_day(marker);
            /* Retry a transient failure once before the device can sleep.
             * Longer outages only trigger a local write every 30 minutes. */
            if (!saved && acknowledged) {
                saved = save_day(marker);
                if (!saved) ESP_LOGW(USAGE_NS, "Day marker not saved, will retry locally");
            }
            atomic_store(&save_retry_s, saved ? 0 : uptime_seconds() + RETRY_SECONDS);
        }
        power_mgr_operation_end(hold);
    }
    atomic_store(&in_flight, false);
    vTaskDelete(NULL);
}

static void schedule_usage(void *arg)
{
    unsigned now = uptime_seconds();
    if (!save_due(now) && !report_due(today(), now)) return;
    if (atomic_exchange(&in_flight, true)) return;
    if (xTaskCreate(worker, "device_usage", 12288, NULL, 1, NULL) != pdPASS) {
        if (save_due(now)) atomic_store(&save_retry_s, now + RETRY_SECONDS);
        if (report_due(today(), now)) atomic_store(&next_attempt_s, now + RETRY_SECONDS);
        atomic_store(&in_flight, false);
    }
}

/* Full boot only. Quick refresh skips this module. A pending NVS retry
 * can run offline and never starts Wi-Fi. */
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
