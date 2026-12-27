/* The support report is generated from typed status, never from console output,
 * credentials, SSIDs, file names, request bodies or core dump bytes. */
#include "device_diagnostics.h"
#include "battery_mon.h"
#include "cpu_freq_config.h"
#include "display_policy.h"
#include "http_internal.h"
#include "nvs_utils.h"
#include "ota_boot.h"
#include "spiffs_mount.h"
#include "time_sync.h"
#include "wifi_manager.h"
#include "esp_app_desc.h"
#include "esp_core_dump.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_sleep.h"
#include "esp_spiffs.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"

#define RESET_LIMIT 6
#define TRACE_LIMIT 8
#define REPORT_BYTES 4096

typedef struct {
    uint8_t count;
    uint8_t reasons[RESET_LIMIT];
} reset_history_t;

/* Only written before HTTP starts. Normal boots, deep sleep and reading the
 * report must not cause an NVS write. Never overwrite an unreadable record. */
static reset_history_t history;
static bool history_ok;
static portMUX_TYPE link_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t disconnects, last_reason, last_at_s;

static bool abnormal(unsigned code)
{
    switch (code) {
        case ESP_RST_PANIC: case ESP_RST_TASK_WDT: case ESP_RST_INT_WDT:
        case ESP_RST_WDT: case ESP_RST_BROWNOUT: case ESP_RST_CPU_LOCKUP:
        case ESP_RST_PWR_GLITCH: case ESP_RST_EFUSE:
            return true;
        default: return false;
    }
}

void device_diagnostics_init(void)
{
    reset_history_t old = {0};
    esp_err_t err = nvs_record_load("diagnostics","resets_v1",&old,sizeof(old));
    history_ok = err == ESP_ERR_NVS_NOT_FOUND || (err == ESP_OK && old.count <= RESET_LIMIT);
    if (history_ok) {
        for (unsigned i = 0; i < old.count; ++i)
            if (!abnormal(old.reasons[i])) history_ok = false;
    }
    history = history_ok ? old : (reset_history_t){0};
    unsigned code = esp_reset_reason();
    if (!abnormal(code)) return;
    memmove(history.reasons+1,history.reasons,RESET_LIMIT-1);
    history.reasons[0] = (uint8_t)code;
    if (history.count < RESET_LIMIT) ++history.count;
    if (history_ok)
        history_ok = nvs_record_save("diagnostics","resets_v1",&history,sizeof(history)) == ESP_OK;
}

void device_diagnostics_note_disconnect(unsigned reason)
{
    uint32_t at = (uint32_t)(esp_timer_get_time()/1000000);
    portENTER_CRITICAL(&link_lock);
    if (disconnects < UINT32_MAX) ++disconnects;
    last_at_s = at;
    last_reason = reason;
    portEXIT_CRITICAL(&link_lock);
}

static bool append(char **out, size_t *left, const char *fmt, ...)
    __attribute__((format(printf,3,4)));

static bool append(char **out, size_t *left, const char *fmt, ...)
{
    va_list args;
    va_start(args,fmt);
    int n = vsnprintf(*out,*left,fmt,args);
    va_end(args);
    if (n < 0 || (size_t)n >= *left) return false;
    *out += n;
    *left -= n;
    return true;
}

/* Use a fixed vocabulary even when a new driver introduces new labels. */
static const char *stage_id(const char *stage)
{
    if (!stage) return "none";
    if (!strcmp(stage,"refresh")) return "refresh";
    if (!strcmp(stage,"power-on") || !strcmp(stage,"poweron")) return "poweron";
    if (!strcmp(stage,"power-off") || !strcmp(stage,"poweroff")) return "poweroff";
    if (!strcmp(stage,"reset")) return "reset";
    if (!strcmp(stage,"init")) return "init";
    return "other";
}

static bool append_traces(char **out, size_t *left)
{
    unsigned latest = display_policy_display_epoch(), count = 0;
    for (unsigned n=0; n<DISPLAY_HISTORY_SIZE && n<latest && count<TRACE_LIMIT; ++n) {
        display_trace_t t;
        if (!display_policy_get_trace(latest-n,&t)) continue;
        const epd_busy_failure_t *f = &t.busy_failure;
        if (!append(out,left,"%s{\"epoch\":%u,\"state\":%d,\"error\":%d,\"start_ms\":%u,"
                    "\"elapsed_ms\":%u", count ? "," : "", t.epoch,(int)t.result.state,
                    (int)t.result.error,(unsigned)t.start_ms,(unsigned)t.elapsed_ms)) return false;
        if (t.result.state == DISPLAY_RESULT_ERROR && f->stage) {
            if (!append(out,left,",\"busy\":{\"stage\":\"%s\",\"pin\":%d,\"level\":%d,"
                        "\"idle\":%d,\"seen\":%u,\"wait_ms\":%u}",stage_id(f->stage),
                        f->gpio_pin,f->gpio_level,f->busy_idle,(unsigned)f->saw_busy,
                        (unsigned)f->duration_ms)) return false;
        }
        if (!append(out,left,"}")) return false;
        ++count;
    }
    return true;
}

static bool make_report(char *out, size_t left)
{
    battery_status_t bat = {0};
    cpu_freq_state_t cpu = {0};
    size_t total=0, used=0;
    bool fs = spiffs_mount_is_mounted() && esp_spiffs_info("spiffs",&total,&used) == ESP_OK;
    battery_mon_get_status(&bat);
    if (cpu_freq_get(&cpu) != ESP_OK) cpu.active_mhz=0;
    bool connected = wifi_manager_sta_connected();
    wifi_ap_record_t ap = {0};
    bool signal = connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    portENTER_CRITICAL(&link_lock);
    unsigned count=disconnects, reason=last_reason, at=last_at_s;
    portEXIT_CRITICAL(&link_lock);
    int dump = -1;
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    size_t addr=0, length=0;
    esp_err_t err=esp_core_dump_image_get(&addr,&length);
    if (err == ESP_OK && length) dump=1;
    else if (err == ESP_ERR_NOT_FOUND) dump=0;
#endif
    const esp_partition_t *running = esp_ota_get_running_partition();
    int slot = !running ? -1 : running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 ? 0 :
               running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1 ? 1 : -1;
    esp_sleep_wakeup_cause_t wake = esp_sleep_get_wakeup_cause();
    const char *wake_name = wake == ESP_SLEEP_WAKEUP_TIMER ? "timer" :
        wake == ESP_SLEEP_WAKEUP_EXT1 ? "button" : wake == ESP_SLEEP_WAKEUP_UNDEFINED ? "none" : "other";
    if (!append(&out,&left,"{\"ok\":true,\"schema\":1,\"build\":%d,\"slot\":%d,"
                "\"uptime_s\":%u,\"reset\":%u,\"wake\":\"%s\",\"cpu_mhz\":%d,"
                "\"boot\":\"%s\",\"dump\":%d,\"history_ok\":%u,\"abnormal_resets\":[",
                MSP_BUILD_NUMBER,slot,(unsigned)(esp_timer_get_time()/1000000),(unsigned)esp_reset_reason(),
                wake_name,cpu.active_mhz,ota_boot_result(),dump,(unsigned)history_ok)) return false;
    for (unsigned i=0;i<history.count;++i)
        if (!append(&out,&left,"%s%u",i?",":"",(unsigned)history.reasons[i])) return false;
    if (!append(&out,&left,"],\"wifi\":%u,\"rssi\":%d,\"disconnects\":%u,\"last_reason\":%u,"
                "\"disconnect_at_s\":%u,\"time_synced\":%u,"
                "\"fs\":%u,\"total\":%u,\"used\":%u,\"internal_free\":%u,\"internal_min\":%u,"
                "\"psram_free\":%u,\"battery_mv\":%d,\"battery_pct\":%d,\"charging\":%u,"
                "\"panel\":%d,\"panel_ready\":%u,\"busy_idle\":%d,\"unavailable\":[",
                (unsigned)connected,signal ? (int)ap.rssi : 0,count,reason,at,
                (unsigned)time_sync_time_trusted(),(unsigned)fs,
                (unsigned)total,(unsigned)used,(unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),bat.valid ? bat.voltage_mv : 0,
                bat.valid ? (int)bat.percent : -1,(unsigned)(bat.valid && bat.charging),
                (int)epd_get_panel(),(unsigned)epd_is_ready(),epd_busy_idle_level())) return false;
    bool first=true;
    for (int i=0;i<APP_SERVICE_COUNT;++i) {
        if (i == APP_SERVICE_RESERVED_10 || app_service_is_available((app_service_t)i)) continue;
        if (!append(&out,&left,"%s\"%s\"",first ? "" : ",",app_service_name((app_service_t)i))) return false;
        first=false;
    }
    return append(&out,&left,"],\"display\":[") && append_traces(&out,&left) && append(&out,&left,"]}");
}

esp_err_t device_diagnostics_get(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    char *body=malloc(REPORT_BYTES);
    if (!body || !make_report(body,REPORT_BYTES)) {
        free(body);
        return httpd_resp_send_500(req);
    }
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_type(req,"application/json; charset=utf-8");
    esp_err_t result=httpd_resp_sendstr(req,body);
    free(body);
    return result;
}
