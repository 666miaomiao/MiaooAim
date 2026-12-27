#include "weather.h"

#include <string.h>
#include "weather_cache.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stddef.h>
#include <math.h>
#include <limits.h>
#include <errno.h>
#include <ctype.h>
#include <stdatomic.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"
#include "nvs_utils.h"
#include "nvs.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "cJSON.h"

#include "miniz.h"

#include "fb_render.h"
#include "epd.h"
#include "scheduler.h"
#include "time_sync.h"
#include "display_policy.h"
#include "display_mode.h"
#include "clock_display.h"
#include "power_mgr.h"
#include "ui_theme.h"
#include "ui_miaoyue.h"
#include "weather_icons_qw.h"
#include "weather_layout.h"
#include "wifi_manager.h"

static const char *TAG    = "weather";
static const char *NVS_NS = "weather";

#define BIT_CFG_CHANGED     BIT0
#define BIT_EMBED_REQUEST   BIT1
#define BIT_FULLPAGE_REQUEST BIT2
#define BIT_FULLPAGE_DONE    BIT3
#define BIT_CACHE_REQUEST    BIT5
#define BIT_CACHE_DONE       BIT6
#define WEATHER_REQUEST_BITS (BIT_CFG_CHANGED | BIT_EMBED_REQUEST | BIT_FULLPAGE_REQUEST | BIT_CACHE_REQUEST)
#define MAX_RESP_LEN     65536
#define WEATHER_ACTIVE_REFRESH_MIN 30
#define WEATHER_EMBED_CACHE_TTL_US (300LL * 1000000LL)
#define WEATHER_TEMP_HISTORY_VERSION 2
#define WEATHER_TEMP_HISTORY_POINTS 24
#define WEATHER_TEMP_HISTORY_MIN_POINTS 2
#define NVS_KEY_TEMP_HISTORY "hist24"

static weather_config_t s_cfg = {
    .enabled     = false,
    .provider    = WEATHER_PROVIDER_OPEN_METEO,
    .api_key     = "",
    .api_host    = "",
    .location    = "",
    .city_name   = "",
    .refresh_min = WEATHER_ACTIVE_REFRESH_MIN,
    .style       = WEATHER_STYLE_BALANCED,
};

static EventGroupHandle_t s_event;
static SemaphoreHandle_t s_fetch_mutex;
static portMUX_TYPE s_cfg_mux = portMUX_INITIALIZER_UNLOCKED;
static atomic_bool s_skip_initial_task_fetch;
static atomic_bool s_quick_refresh_network_allowed = true;

typedef struct {
    int64_t hour_epoch;
    int16_t temp;
    uint8_t valid;
    uint8_t reserved;
} weather_temp_history_point_t;

typedef struct {
    uint32_t version;
    uint32_t provider;
    char api_host[sizeof(((weather_config_t *)0)->api_host)];
    char location[sizeof(((weather_config_t *)0)->location)];
    weather_temp_history_point_t points[WEATHER_TEMP_HISTORY_POINTS];
} weather_temp_history_store_t;

static weather_temp_history_store_t s_temp_history;

static void weather_config_snapshot(weather_config_t *out)
{
    portENTER_CRITICAL(&s_cfg_mux);
    *out = s_cfg;
    portEXIT_CRITICAL(&s_cfg_mux);
}

static void weather_display_snapshot(weather_config_t *cfg, weather_data_t *data,
                                     weather_temp_history_store_t *history)
{
    portENTER_CRITICAL(&s_cfg_mux);
    *cfg = s_cfg;
    weather_cache_read(cfg, data);
    *history = s_temp_history;
    portEXIT_CRITICAL(&s_cfg_mux);
}

static weather_provider_t weather_provider_normalize(weather_provider_t provider)
{
    return provider == WEATHER_PROVIDER_QWEATHER ? WEATHER_PROVIDER_QWEATHER
                                                 : WEATHER_PROVIDER_OPEN_METEO;
}

static const char *weather_provider_name(weather_provider_t provider)
{
    return weather_provider_normalize(provider) == WEATHER_PROVIDER_QWEATHER
               ? "qweather"
               : "open_meteo";
}

static void weather_source_key(const weather_config_t *cfg,
                               char *host, size_t host_len,
                               char *location, size_t location_len)
{
    if (!cfg)
        return;
    if (weather_provider_normalize(cfg->provider) == WEATHER_PROVIDER_QWEATHER) {
        snprintf(host, host_len, "%s", cfg->api_host);
    } else {
        snprintf(host, host_len, "%s", cfg->city_name);
    }
    snprintf(location, location_len, "%s", cfg->location);
}

static bool weather_config_has_api(const weather_config_t *cfg)
{
    if (!cfg)
        return false;
    if (weather_provider_normalize(cfg->provider) == WEATHER_PROVIDER_QWEATHER) {
        return cfg->api_key[0] != '\0' &&
               cfg->api_host[0] != '\0' &&
               cfg->location[0] != '\0';
    }
    return cfg->city_name[0] != '\0';
}

bool weather_embedded_config_ready(void)
{
    weather_config_t cfg;
    weather_config_snapshot(&cfg);
    return s_event && weather_config_has_api(&cfg);
}

static bool weather_config_equal(const weather_config_t *a, const weather_config_t *b)
{
    return a->enabled == b->enabled &&
           a->provider == b->provider &&
           a->refresh_min == b->refresh_min &&
           a->style == b->style &&
           strcmp(a->api_key, b->api_key) == 0 &&
           strcmp(a->api_host, b->api_host) == 0 &&
           strcmp(a->location, b->location) == 0 &&
           strcmp(a->city_name, b->city_name) == 0;
}

static uint32_t weather_normalize_refresh_min(uint32_t refresh_min)
{
    return refresh_min == 0 ? 0 : WEATHER_ACTIVE_REFRESH_MIN;
}

static uint32_t weather_effective_refresh_min(const weather_config_t *cfg,
                                              bool *low_power_enabled)
{
    power_config_t pcfg = {0};
    if (power_mgr_get_config(&pcfg) == ESP_OK && pcfg.enabled) {
        if (low_power_enabled)
            *low_power_enabled = true;
        return pcfg.interval_min > 0 ? (uint32_t)pcfg.interval_min : 1;
    }

    if (low_power_enabled)
        *low_power_enabled = false;
    return weather_normalize_refresh_min(cfg->refresh_min);
}

static bool weather_try_notify_from_fresh_cache(const weather_config_t *cfg)
{
    int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&s_cfg_mux);
    bool fresh = weather_source_matches(cfg, &s_cfg) &&
                 weather_cache_is_fresh(&s_cfg, now_us, WEATHER_EMBED_CACHE_TTL_US);
    portEXIT_CRITICAL(&s_cfg_mux);
    if (fresh) {
        ESP_LOGI(TAG, "Embedded weather uses fresh cache, skip HTTPS");
        clock_display_notify_weather_data();
    }
    return fresh;
}

static bool weather_history_source_matches(const weather_temp_history_store_t *history,
                                           const weather_config_t *cfg)
{
    char host[sizeof(history->api_host)] = {0};
    char location[sizeof(history->location)] = {0};
    weather_source_key(cfg, host, sizeof(host), location, sizeof(location));
    return history->version == WEATHER_TEMP_HISTORY_VERSION &&
           history->provider == (uint32_t)weather_provider_normalize(cfg->provider) &&
           strcmp(history->api_host, host) == 0 &&
           strcmp(history->location, location) == 0;
}

static void weather_history_reset(weather_temp_history_store_t *history, const weather_config_t *cfg)
{
    memset(history, 0, sizeof(*history));
    history->version = WEATHER_TEMP_HISTORY_VERSION;
    history->provider = (uint32_t)weather_provider_normalize(cfg->provider);
    weather_source_key(cfg,
                       history->api_host, sizeof(history->api_host),
                       history->location, sizeof(history->location));
}

static int weather_history_find_slot(const weather_temp_history_store_t *history, int64_t hour_epoch)
{
    for (int i = 0; i < WEATHER_TEMP_HISTORY_POINTS; i++) {
        const weather_temp_history_point_t *p = &history->points[i];
        if (p->valid && p->hour_epoch == hour_epoch)
            return i;
    }
    return -1;
}

static int weather_history_replacement_slot(const weather_temp_history_store_t *history)
{
    int oldest = 0;
    bool have_oldest = false;
    for (int i = 0; i < WEATHER_TEMP_HISTORY_POINTS; i++) {
        const weather_temp_history_point_t *p = &history->points[i];
        if (!p->valid)
            return i;
        if (!have_oldest || p->hour_epoch < history->points[oldest].hour_epoch) {
            oldest = i;
            have_oldest = true;
        }
    }
    return oldest;
}

static int weather_history_count_recent(const weather_temp_history_store_t *history, int64_t now_hour)
{
    int count = 0;
    int64_t first_hour = now_hour - (WEATHER_TEMP_HISTORY_POINTS - 1);
    for (int i = 0; i < WEATHER_TEMP_HISTORY_POINTS; i++) {
        const weather_temp_history_point_t *p = &history->points[i];
        if (p->valid && p->hour_epoch >= first_hour && p->hour_epoch <= now_hour)
            count++;
    }
    return count;
}

static bool weather_history_has_enough(const weather_temp_history_store_t *history)
{
    if (!time_sync_is_synced())
        return false;
    time_t now = time(NULL);
    if (now <= 0)
        return false;
    return weather_history_count_recent(history, (int64_t)(now / 3600)) >=
           WEATHER_TEMP_HISTORY_MIN_POINTS;
}

static esp_err_t weather_history_save(const weather_temp_history_store_t *history)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK)
        return err;
    err = nvs_set_blob(h, NVS_KEY_TEMP_HISTORY, history,
                       sizeof(*history));
    if (err == ESP_OK)
        err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static bool weather_history_note_current(weather_temp_history_store_t *history,
                                         const weather_config_t *cfg, int temp)
{
    if (!time_sync_is_synced()) {
        ESP_LOGI(TAG, "Temp history skipped: time not synchronized");
        return false;
    }

    time_t now = time(NULL);
    if (now <= 0)
        return false;
    int64_t hour_epoch = (int64_t)(now / 3600);

    if (!weather_history_source_matches(history, cfg))
        weather_history_reset(history, cfg);

    int slot = weather_history_find_slot(history, hour_epoch);
    if (slot < 0)
        slot = weather_history_replacement_slot(history);

    weather_temp_history_point_t *point = &history->points[slot];
    if (point->valid && point->hour_epoch == hour_epoch && point->temp == (int16_t)temp)
        return false;

    *point = (weather_temp_history_point_t){.hour_epoch = hour_epoch,
                                            .temp = (int16_t)temp, .valid = 1};
    return true;
}

static int weather_history_collect_recent(const weather_temp_history_store_t *history,
                                          int *values, char labels[][6], int max_points)
{
    if (!history || !values || !labels || max_points <= 0 || !time_sync_is_synced())
        return 0;

    time_t now = time(NULL);
    if (now <= 0)
        return 0;
    int64_t now_hour = (int64_t)(now / 3600);
    int64_t first_hour = now_hour - (WEATHER_TEMP_HISTORY_POINTS - 1);
    int count = 0;

    for (int64_t hour = first_hour; hour <= now_hour && count < max_points; hour++) {
        int slot = weather_history_find_slot(history, hour);
        if (slot < 0)
            continue;

        values[count] = history->points[slot].temp;
        time_t label_time = (time_t)(hour * 3600);
        struct tm t;
        localtime_r(&label_time, &t);
        snprintf(labels[count], 6, "%02d:00", t.tm_hour);
        count++;
    }
    return count;
}

static void log_tls_heap_state(const char *label)
{
    ESP_LOGI(TAG, "%s heap: free=%lu largest=%lu internal=%lu/%lu psram=%lu/%lu",
             label,
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

static bool weather_embedded_target_active(void)
{
    clock_config_t clock;
    return display_mode_active() == DISPLAY_MODE_CLOCK &&
           display_policy_clock_may_auto_refresh() &&
           clock_display_get_config(&clock) == ESP_OK && clock.show_weather;
}

/* weather icons (24x24 bitmaps, 72 bytes each) */

static const uint8_t icon_sunny[72] = {
    0x00,0x18,0x00, 0x00,0x18,0x00, 0x02,0x18,0x40, 0x01,0x00,0x80,
    0x00,0x81,0x00, 0x00,0xFF,0x00, 0x01,0xFF,0x80, 0x03,0xFF,0xC0,
    0x03,0xFF,0xC0, 0x07,0xFF,0xE0, 0x67,0xFF,0xE6, 0xF7,0xFF,0xEF,
    0x67,0xFF,0xE6, 0x07,0xFF,0xE0, 0x03,0xFF,0xC0, 0x03,0xFF,0xC0,
    0x01,0xFF,0x80, 0x00,0xFF,0x00, 0x00,0x81,0x00, 0x01,0x00,0x80,
    0x02,0x18,0x40, 0x00,0x18,0x00, 0x00,0x18,0x00, 0x00,0x00,0x00,
};

static const uint8_t icon_cloudy[72] = {
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x7E,0x00,
    0x01,0xFF,0x80, 0x03,0xFF,0xC0, 0x07,0xFF,0xE0, 0x07,0xFF,0xE0,
    0x0F,0xFF,0xF0, 0x0F,0xFF,0xF0, 0x1F,0xFF,0xF8, 0x3F,0xFF,0xFC,
    0x7F,0xFF,0xFE, 0xFF,0xFF,0xFF, 0xFF,0xFF,0xFF, 0xFF,0xFF,0xFF,
    0xFF,0xFF,0xFF, 0x7F,0xFF,0xFE, 0x3F,0xFF,0xFC, 0x00,0x00,0x00,
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t icon_rain[72] = {
    0x00,0x00,0x00, 0x00,0x7E,0x00, 0x01,0xFF,0x80, 0x03,0xFF,0xC0,
    0x07,0xFF,0xE0, 0x0F,0xFF,0xF0, 0x3F,0xFF,0xFC, 0x7F,0xFF,0xFE,
    0xFF,0xFF,0xFF, 0xFF,0xFF,0xFF, 0x7F,0xFF,0xFE, 0x3F,0xFF,0xFC,
    0x00,0x00,0x00, 0x08,0x82,0x08, 0x08,0x82,0x08, 0x04,0x41,0x04,
    0x04,0x41,0x04, 0x02,0x20,0x82, 0x02,0x20,0x82, 0x01,0x10,0x41,
    0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00, 0x00,0x00,0x00,
};

static const uint8_t icon_snow[72] = {
    0x00,0x00,0x00, 0x00,0x7E,0x00, 0x01,0xFF,0x80, 0x03,0xFF,0xC0,
    0x07,0xFF,0xE0, 0x0F,0xFF,0xF0, 0x3F,0xFF,0xFC, 0x7F,0xFF,0xFE,
    0xFF,0xFF,0xFF, 0xFF,0xFF,0xFF, 0x7F,0xFF,0xFE, 0x3F,0xFF,0xFC,
    0x00,0x00,0x00, 0x04,0x42,0x20, 0x02,0x24,0x40, 0x01,0x18,0x80,
    0x02,0x24,0x40, 0x04,0x42,0x20, 0x00,0x00,0x00, 0x02,0x10,0x80,
    0x01,0x09,0x00, 0x00,0x86,0x00, 0x01,0x09,0x00, 0x02,0x10,0x80,
};

static const uint8_t *get_fallback_icon(int code)
{
    if (code == 150) return icon_sunny;
    if (code >= 100 && code <= 103) return icon_sunny;
    if (code >= 104 && code <= 199) return icon_cloudy;
    if (code >= 300 && code <= 399) return icon_rain;
    if (code >= 400 && code <= 499) return icon_snow;
    return icon_cloudy;
}

static const uint8_t *get_fallback_icon_by_text(int code, const char *text)
{
    if (text && text[0]) {
        if (strstr(text, "\xe9\x9b\xa8")) return icon_rain;
        if (strstr(text, "\xe9\x9b\xaa")) return icon_snow;
        if (strstr(text, "\xe6\x99\xb4")) return icon_sunny;
        if (strstr(text, "\xe4\xba\x91") || strstr(text, "\xe9\x98\xb4"))
            return icon_cloudy;
    }
    return get_fallback_icon(code);
}

const uint8_t *weather_icon_bitmap(int code)
{
    const uint8_t *icon = qw_icon_bitmap(code, WEATHER_ICON_W, NULL);
    return icon ? icon : get_fallback_icon(code);
}

static bool weather_code_thunder(int code, const char *text)
{
    return (code >= 302 && code <= 304) ||
           (text && (strstr(text, "\xe9\x9b\xb7") ||
                     strstr(text, "\xe5\x86\xb0\xe9\x9b\xb9")));
}

static bool weather_code_sunny(int code, const char *text)
{
    return code == 100 || code == 150 ||
           (code >= 101 && code <= 103) ||
           (code >= 151 && code <= 153) ||
           (text && strstr(text, "\xe6\x99\xb4"));
}

static bool weather_code_dust(int code, const char *text)
{
    return (code >= 503 && code <= 508) ||
           (text && (strstr(text, "\xe6\xb2\x99") ||
                     strstr(text, "\xe5\xb0\x98")));
}

static ui_color_role_t weather_semantic_role(int code, const char *text)
{
    if (weather_code_thunder(code, text) || code == 900)
        return UI_COLOR_ROLE_WARNING;
    if (weather_code_sunny(code, text) || weather_code_dust(code, text))
        return UI_COLOR_ROLE_NOTICE;
    return UI_COLOR_ROLE_NEUTRAL;
}

static bool weather_semantic_rules_self_test(void)
{
    static const struct {
        int code;
        const char *text;
        ui_color_role_t expected;
    } cases[] = {
        { 100, NULL, UI_COLOR_ROLE_NOTICE },
        { 101, NULL, UI_COLOR_ROLE_NOTICE },
        { 150, NULL, UI_COLOR_ROLE_NOTICE },
        { 151, NULL, UI_COLOR_ROLE_NOTICE },
        { 302, NULL, UI_COLOR_ROLE_WARNING },
        { 304, NULL, UI_COLOR_ROLE_WARNING },
        { 305, NULL, UI_COLOR_ROLE_NEUTRAL },
        { 305, "\xe6\x9a\xb4\xe9\x9b\xa8", UI_COLOR_ROLE_NEUTRAL },
        { 305, "\xe9\x9b\xb7\xe9\x98\xb5\xe9\x9b\xa8", UI_COLOR_ROLE_WARNING },
        { 503, NULL, UI_COLOR_ROLE_NOTICE },
        { 900, NULL, UI_COLOR_ROLE_WARNING },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        ui_color_role_t actual = weather_semantic_role(cases[i].code,
                                                       cases[i].text);
        if (actual != cases[i].expected) {
            ESP_LOGE(TAG, "semantic weather rule failed: code=%d expected=%d actual=%d",
                     cases[i].code, cases[i].expected, actual);
            return false;
        }
    }
    return true;
}

static fb_color_t weather_accent_color(void)
{
    return ui_color_resolve(UI_COLOR_PAGE_WEATHER,
                            UI_COLOR_ROLE_ACCENT, COLOR_RED);
}

static fb_color_t weather_condition_color(const weather_now_t *now,
                                           fb_color_t fallback)
{
    if (!now)
        return COLOR_BLACK;
    return weather_icon_color_for(UI_COLOR_PAGE_WEATHER,
                                  now->icon, now->text, fallback);
}

fb_color_t weather_icon_color_for(ui_color_page_t page, int code,
                                  const char *text, fb_color_t fallback)
{
    if (!ui_color_theme_applicable())
        return fallback;
    return ui_color_resolve(page, weather_semantic_role(code, text), fallback);
}

bool weather_parse_coordinates(const char *s, bool longitude_first, double *lat, double *lon)
{
    if (!s || !s[0] || !lat || !lon) return false;
    for (const char *p=s; *p; ++p)
        if (!isdigit((unsigned char)*p) && *p!='-' && *p!='+' && *p!='.' && *p!=',') return false;
    char *end;
    errno=0; double first=strtod(s,&end);
    if (end==s || *end!=',' || errno || !isfinite(first)) return false;
    const char *second_text=end+1;
    errno=0; double second=strtod(second_text,&end);
    if (end==second_text || *end || errno || !isfinite(second)) return false;
    *lat=longitude_first?second:first; *lon=longitude_first?first:second;
    return *lat>=-90 && *lat<=90 && *lon>=-180 && *lon<=180;
}

static bool weather_location_is_latlon(const char *s)
{
    double lat,lon;
    return weather_parse_coordinates(s,false,&lat,&lon);
}

bool weather_normalize_qweather_host(char *host, size_t capacity)
{
    if (!host || !capacity || !memchr(host,0,capacity)) return false;
    if (!strncmp(host,"https://",8)) memmove(host,host+8,strlen(host+8)+1);
    size_t length=strlen(host);
    if (length && host[length-1]=='/') host[--length]=0;
    const char *suffix=".qweatherapi.com";
    size_t suffix_len=strlen(suffix);
    if (length<=suffix_len) return false;
    for (size_t i=0;i<length;i++) {
        unsigned char ch=(unsigned char)host[i];
        if (!isalnum(ch) && ch!='-' && ch!='.') return false;
        host[i]=(char)tolower(ch);
        if ((i==0 || host[i-1]=='.') && (ch=='.' || ch=='-')) return false;
        if (ch=='.' && i && host[i-1]=='-') return false;
    }
    return host[length-1]!='-' && !strcmp(host+length-suffix_len,suffix);
}

static bool weather_location_id_valid(const char *location)
{
    if (!location || !*location || strlen(location)>=sizeof(((weather_config_t *)0)->location)) return false;
    for (const char *p=location;*p;p++)
        if (!((*p>='0'&&*p<='9') || (*p>='A'&&*p<='Z') || (*p>='a'&&*p<='z'))) return false;
    return true;
}

static bool weather_config_strings_valid(const weather_config_t *cfg)
{
    if (!memchr(cfg->api_key,0,sizeof(cfg->api_key)) || !memchr(cfg->api_host,0,sizeof(cfg->api_host)) ||
        !memchr(cfg->location,0,sizeof(cfg->location)) || !memchr(cfg->city_name,0,sizeof(cfg->city_name))) return false;
    for (const char *p=cfg->api_key;*p;p++)
        if (!isalnum((unsigned char)*p) && *p!='-' && *p!='_') return false;
    return true;
}

/* NVS */

static esp_err_t weather_config_load_snapshot(weather_config_t *cfg)
{
    esp_err_t err = nvs_config_load(NVS_NS, cfg, sizeof(*cfg));
    if (err == ESP_ERR_INVALID_SIZE) {
        /* Older firmware stored the exact prefix ending at refresh_min. */
        cfg->style = WEATHER_STYLE_BALANCED;
        err = nvs_config_load(NVS_NS, cfg, offsetof(weather_config_t, style));
    }
    if (cfg->style >= WEATHER_STYLE_COUNT) cfg->style = WEATHER_STYLE_BALANCED;
    return err;
}

static void nvs_load(void)
{
    esp_err_t config_err = weather_config_load_snapshot(&s_cfg);
    if (config_err != ESP_OK && config_err != ESP_ERR_NVS_NOT_FOUND)
        ESP_LOGW(TAG, "Config read failed: %s", esp_err_to_name(config_err));
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;

    if (config_err == ESP_ERR_NVS_NOT_FOUND) {
    uint8_t v8;
    if (nvs_get_u8(h, "enabled", &v8) == ESP_OK) s_cfg.enabled = (v8 != 0);
    bool provider_loaded = false;
    if (nvs_get_u8(h, "provider", &v8) == ESP_OK) {
        s_cfg.provider = weather_provider_normalize((weather_provider_t)v8);
        provider_loaded = true;
    }

    size_t len;
    len = sizeof(s_cfg.api_key);
    nvs_get_str(h, "api_key", s_cfg.api_key, &len);
    len = sizeof(s_cfg.api_host);
    nvs_get_str(h, "api_host", s_cfg.api_host, &len);
    len = sizeof(s_cfg.location);
    nvs_get_str(h, "location", s_cfg.location, &len);
    len = sizeof(s_cfg.city_name);
    nvs_get_str(h, "city", s_cfg.city_name, &len);

    if (!provider_loaded &&
        s_cfg.api_key[0] != '\0' &&
        s_cfg.api_host[0] != '\0' &&
        s_cfg.location[0] != '\0') {
        s_cfg.provider = WEATHER_PROVIDER_QWEATHER;
    }
    s_cfg.provider = weather_provider_normalize(s_cfg.provider);

    if (s_cfg.provider == WEATHER_PROVIDER_OPEN_METEO &&
        !weather_location_is_latlon(s_cfg.location)) {
        s_cfg.location[0] = '\0';
        s_cfg.api_host[0] = '\0';
    }

    uint32_t v32;
    if (nvs_get_u32(h, "refresh", &v32) == ESP_OK)
        s_cfg.refresh_min = weather_normalize_refresh_min(v32);
    }

    weather_temp_history_store_t hist;
    size_t hist_len = sizeof(hist);
    if (nvs_get_blob(h, NVS_KEY_TEMP_HISTORY, &hist, &hist_len) == ESP_OK &&
        hist_len == sizeof(hist) &&
        hist.version == WEATHER_TEMP_HISTORY_VERSION) {
        s_temp_history = hist;
    }

    nvs_close(h);
}

static esp_err_t nvs_save_snapshot(const weather_config_t *cfg)
{
    return nvs_config_save(NVS_NS, cfg, sizeof(*cfg));
}

/* HTTP fetch helper */

typedef struct {
    char  *buf;
    int    len;
    int    cap;
    bool   overflow;
    bool   expired;
    bool   closed;
    int64_t deadline_us;
} resp_buf_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    resp_buf_t *rb = (resp_buf_t *)evt->user_data;
    if (rb && !rb->expired && rb->deadline_us && esp_timer_get_time() >= rb->deadline_us) {
        rb->expired=true;
    }
    if (rb && rb->expired) {
        /* A header event can expire first; the next body callback must still
         * close the stream because the SDK ignores callback return codes. */
        if (!rb->closed && evt->event_id==HTTP_EVENT_ON_DATA && evt->client) {
            rb->closed=true;esp_http_client_close(evt->client);
        }
        return ESP_ERR_TIMEOUT;
    }
    if (evt->event_id == HTTP_EVENT_ON_DATA && rb && evt->data && evt->data_len > 0) {
        int avail = rb->cap - 1 - rb->len;
        if (evt->data_len > avail) rb->overflow=true;
        if (avail > 0) {
            int n = evt->data_len;
            if (n > avail)
                n = avail;
            memcpy(rb->buf + rb->len, evt->data, (size_t)n);
            rb->len += n;
            rb->buf[rb->len] = '\0';
        }
    }
    return ESP_OK;
}

static char *gunzip(const char *src, int src_len)
{
    if (src_len < 18 || (uint8_t)src[0] != 0x1F || (uint8_t)src[1] != 0x8B)
        return NULL;

    int pos = 10;
    uint8_t flags = (uint8_t)src[3];
    if (flags & 0x04) {
        if (pos + 2 > src_len) return NULL;
        int xlen = (uint8_t)src[pos] | ((uint8_t)src[pos + 1] << 8);
        pos += 2 + xlen;
    }
    if (flags & 0x08) { while (pos < src_len && src[pos]) pos++; pos++; }
    if (flags & 0x10) { while (pos < src_len && src[pos]) pos++; pos++; }
    if (flags & 0x02) pos += 2;
    if (pos >= src_len - 8) return NULL;

    uint32_t orig_size =
        (uint8_t)src[src_len - 4]       | ((uint8_t)src[src_len - 3] << 8) |
        ((uint8_t)src[src_len - 2] << 16) | ((uint8_t)src[src_len - 1] << 24);
    if (orig_size == 0 || orig_size > MAX_RESP_LEN - 1) return NULL;

    char *out = malloc(orig_size + 1);
    if (!out) return NULL;

    size_t r = tinfl_decompress_mem_to_mem(
        out, orig_size, src + pos, src_len - pos - 8, 0);
    if (r == (size_t)(-1)) { free(out); return NULL; }

    out[r] = '\0';
    ESP_LOGI(TAG, "gunzip: %d -> %u bytes", src_len, (unsigned)r);
    return out;
}

#define WEATHER_HTTP_TIMEOUT_MS 25000
#define WEATHER_HTTP_RETRIES    3
#define WEATHER_FULLSCREEN_WAIT_MS 90000

static void redact_weather_url(const char *url, char *out, size_t out_len)
{
    if (!url || !out || out_len == 0) return;
    snprintf(out, out_len, "%s", url);
    char *key = strstr(out, "key=");
    if (!key) return;
    key += 4;
    char *end = strchr(key, '&');
    char suffix[96] = {0};
    if (end) snprintf(suffix, sizeof(suffix), "%s", end);
    snprintf(key, (size_t)(out + out_len - key), "<redacted>%s", suffix);
}

static char *weather_http_get_result(const char *url, const char *api_key, int timeout_ms,
                                     int retries, int *upstream_status, esp_err_t *result_error,
                                     bool read_location_problem)
{
    if (upstream_status) *upstream_status=0;
    if (result_error) *result_error=ESP_FAIL;
    resp_buf_t rb = {
        .buf = heap_caps_malloc(MAX_RESP_LEN,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT),
        .len = 0,
        .cap = MAX_RESP_LEN,
    };
    if (!rb.buf) rb.buf=malloc(MAX_RESP_LEN);
    if (!rb.buf) { if(result_error)*result_error=ESP_ERR_NO_MEM; return NULL; }

    esp_err_t err  = ESP_FAIL;
    int       status = 0;

    for (int attempt = 0; attempt < retries; attempt++) {
        rb.len = 0;
        rb.overflow=false;
        rb.expired=false;
        rb.closed=false;
        rb.buf[0] = '\0';

        if (attempt > 0) {
            ESP_LOGW(TAG, "HTTP GET retry %d/%d after connect failure", attempt + 1,
                     retries);
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        log_tls_heap_state("before weather HTTPS");

        esp_http_client_config_t config = {
            .url               = url,
            .event_handler     = http_event_handler,
            .user_data         = &rb,
            .timeout_ms        = timeout_ms,
            .disable_auto_redirect = true,
            .crt_bundle_attach = esp_crt_bundle_attach,
        };

        esp_http_client_handle_t client = esp_http_client_init(&config);
        if (!client) {
            char safe_url[256];
            redact_weather_url(url, safe_url, sizeof(safe_url));
            ESP_LOGE(TAG, "esp_http_client_init failed for %s", safe_url);
            if(result_error)*result_error=ESP_ERR_NO_MEM;
            free(rb.buf);
            return NULL;
        }
        esp_http_client_set_header(client, "Accept-Encoding", "identity");
        if (api_key && api_key[0]) esp_http_client_set_header(client,"X-QW-Api-Key",api_key);
        rb.deadline_us=esp_timer_get_time()+(int64_t)timeout_ms*1000;
        errno=0;
        err = esp_http_client_perform(client);
        int connection_errno=err==ESP_OK?0:errno,tls_error=0,tls_flags=0;
        if(err!=ESP_OK)(void)esp_http_client_get_and_clear_last_tls_error(client,&tls_error,&tls_flags);
        if (esp_timer_get_time()>=rb.deadline_us) rb.expired=true;
        status = esp_http_client_get_status_code(client);
        if (upstream_status) *upstream_status=status;
        esp_http_client_cleanup(client);

        if (rb.expired) {err=ESP_ERR_TIMEOUT;break;}
        if (err == ESP_OK && status == 200)
            break;
        unsigned tls_code=tls_error<0?(unsigned)(-(int64_t)tls_error):(unsigned)tls_error;
        ESP_LOGW(TAG, "HTTP GET attempt %d: err=%s status=%d errno=%d tls=0x%x flags=0x%x", attempt + 1,
                 esp_err_to_name(err), status, connection_errno, tls_code, (unsigned)tls_flags);
        if (err==ESP_OK && status<500) break;
    }

    /* Only location lookup may inspect a bounded HTTP 400/403 problem document.
     * Forecast callers must continue to receive NULL for every HTTP error. */
    bool inspect_problem=read_location_problem && (status==400 || status==403);
    if (err != ESP_OK || (status != 200 && !inspect_problem) || rb.overflow || rb.expired) {
        if(result_error)*result_error=rb.expired?ESP_ERR_TIMEOUT:rb.overflow?ESP_ERR_INVALID_SIZE:err!=ESP_OK?err:ESP_FAIL;
        char safe_url[256];
        redact_weather_url(url, safe_url, sizeof(safe_url));
        ESP_LOGW(TAG, "HTTP GET %s failed after %d tries: err=%s status=%d", safe_url,
                  retries, esp_err_to_name(err), status);
        free(rb.buf);
        return NULL;
    }

    ESP_LOGI(TAG, "HTTP GET response status=%d (%d bytes)", status, rb.len);

    if (rb.len >= 2 && (uint8_t)rb.buf[0] == 0x1F && (uint8_t)rb.buf[1] == 0x8B) {
        char *plain = gunzip(rb.buf, rb.len);
        free(rb.buf);
        if (!plain) {
            ESP_LOGE(TAG, "gzip decompression failed");
            return NULL;
        }
        if(result_error)*result_error=ESP_OK;
        return plain;
    }

    if(result_error)*result_error=ESP_OK;
    return rb.buf;
}

static char *weather_http_get(const char *url, const char *api_key, int timeout_ms,
                              int retries, int *upstream_status)
{
    return weather_http_get_result(url,api_key,timeout_ms,retries,upstream_status,NULL,false);
}

static char *http_get(const char *url)
{
    return weather_http_get(url,NULL,WEATHER_HTTP_TIMEOUT_MS,WEATHER_HTTP_RETRIES,NULL);
}

static void weather_wifi_net_boost_begin(wifi_ps_type_t *old_ps, bool *changed)
{
    if (old_ps)
        *old_ps = WIFI_PS_MIN_MODEM;
    if (changed)
        *changed = false;
    if (!old_ps || !changed)
        return;

    esp_err_t err = esp_wifi_get_ps(old_ps);
    if (err != ESP_OK) {
        ESP_LOGD(TAG, "weather WiFi PS query skipped: %s", esp_err_to_name(err));
        return;
    }
    if (*old_ps == WIFI_PS_NONE)
        return;
    err = esp_wifi_set_ps(WIFI_PS_NONE);
    if (err == ESP_OK) {
        *changed = true;
        ESP_LOGI(TAG, "Weather HTTPS: WiFi power-save mode temporarily set to NONE (WiFi/AP not stopped)");
    } else {
        ESP_LOGW(TAG, "Weather HTTPS: failed to disable WiFi power save: %s",
                 esp_err_to_name(err));
    }
}

static void weather_wifi_net_boost_end(wifi_ps_type_t old_ps, bool changed)
{
    if (!changed)
        return;
    esp_err_t err = esp_wifi_set_ps(old_ps);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Weather HTTPS: failed to restore WiFi power save: %s",
                 esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "Weather HTTPS: WiFi power-save mode restored");
    }
}

/* parse Open-Meteo JSON */

typedef struct {
    const char *text;
    int icon;
} weather_code_info_t;

const char *weather_text_localized(int code, const char *provider_text)
{
    (void)code;
    return provider_text && provider_text[0] ? provider_text : "天气";
}

const char *weather_wind_dir_localized(int degree, const char *provider_text)
{
    (void)degree;
    return provider_text && provider_text[0] ? provider_text : "风";
}

static int weather_round_num(double v)
{
    if (!isfinite(v)) return 0;
    if (v >= INT_MAX) return INT_MAX;
    if (v <= INT_MIN) return INT_MIN;
    return (int)(v >= 0 ? v + 0.5 : v - 0.5);
}

static bool weather_number(cJSON *item, double *out)
{
    if (cJSON_IsNumber(item)) *out = item->valuedouble;
    else {
        const char *text = cJSON_GetStringValue(item);
        if (!text || !text[0]) return false;
        char *end = NULL;
        errno = 0; *out = strtod(text, &end);
        if (errno || end == text || *end) return false;
    }
    return isfinite(*out) && *out >= INT_MIN && *out <= INT_MAX;
}

static int json_value_int(cJSON *item, int fallback)
{
    double value;
    return weather_number(item, &value) ? weather_round_num(value) : fallback;
}

static int json_item_int(cJSON *obj, const char *key, int fallback)
{
    cJSON *item = obj ? cJSON_GetObjectItem(obj, key) : NULL;
    return json_value_int(item, fallback);
}

static int json_array_int(cJSON *arr, int index, int fallback)
{
    cJSON *item = cJSON_GetArrayItem(arr, index);
    return json_value_int(item, fallback);
}

static const char *json_array_str(cJSON *arr, int index)
{
    return cJSON_GetStringValue(cJSON_GetArrayItem(arr, index));
}

static weather_code_info_t open_meteo_code_info(int code)
{
    if (code == 0) return (weather_code_info_t){ "晴", 100 };
    if (code == 1) return (weather_code_info_t){ "少云", 101 };
    if (code == 2) return (weather_code_info_t){ "多云", 102 };
    if (code == 3) return (weather_code_info_t){ "阴", 104 };
    if (code == 45 || code == 48) return (weather_code_info_t){ "雾", 501 };
    if (code >= 51 && code <= 57) return (weather_code_info_t){ "小雨", 305 };
    if (code == 61 || code == 66) return (weather_code_info_t){ "小雨", 305 };
    if (code == 63 || code == 67) return (weather_code_info_t){ "中雨", 306 };
    if (code == 65) return (weather_code_info_t){ "大雨", 307 };
    if (code >= 71 && code <= 77) return (weather_code_info_t){ "雪", 401 };
    if (code == 80) return (weather_code_info_t){ "阵雨", 300 };
    if (code == 81 || code == 82) return (weather_code_info_t){ "强阵雨", 301 };
    if (code == 85 || code == 86) return (weather_code_info_t){ "阵雪", 407 };
    if (code == 95) return (weather_code_info_t){ "雷阵雨", 302 };
    if (code == 96 || code == 99) return (weather_code_info_t){ "雷阵雨", 304 };
    return (weather_code_info_t){ "多云", 104 };
}

static const char *wind_dir_from_degree(int degree)
{
    degree %= 360;
    if (degree < 0) degree += 360;
    static const char *dirs[] = {
        "北风", "东北风", "东风", "东南风",
        "南风", "西南风", "西风", "西北风",
    };
    int idx = ((degree + 22) % 360) / 45;
    return dirs[idx & 7];
}

static int wind_scale_from_kmh(int speed)
{
    if (speed < 1) return 0;
    if (speed < 6) return 1;
    if (speed < 12) return 2;
    if (speed < 20) return 3;
    if (speed < 29) return 4;
    if (speed < 39) return 5;
    if (speed < 50) return 6;
    if (speed < 62) return 7;
    if (speed < 75) return 8;
    if (speed < 89) return 9;
    if (speed < 103) return 10;
    if (speed < 118) return 11;
    return 12;
}

static bool weather_url_encode(const char *src, char *dst, size_t dst_len)
{
    if (!src || !dst || dst_len == 0)
        return false;
    size_t pos = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
        unsigned char ch = *p;
        bool safe = (ch >= 'A' && ch <= 'Z') ||
                    (ch >= 'a' && ch <= 'z') ||
                    (ch >= '0' && ch <= '9') ||
                    ch == '-' || ch == '_' || ch == '.' || ch == '~';
        if (safe) {
            if (pos + 1 >= dst_len)
                return false;
            dst[pos++] = (char)ch;
        } else {
            if (pos + 3 >= dst_len)
                return false;
            snprintf(dst + pos, dst_len - pos, "%%%02X", ch);
            pos += 3;
        }
    }
    dst[pos] = '\0';
    return true;
}

static bool parse_open_meteo_geocode(const char *json, weather_config_t *cfg)
{
    if (!json || !cfg)
        return false;
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        ESP_LOGE(TAG, "geocode: cJSON_Parse failed");
        return false;
    }
    cJSON *results = cJSON_GetObjectItem(root, "results");
    cJSON *first = cJSON_GetArrayItem(results, 0);
    cJSON *lat_item = first ? cJSON_GetObjectItem(first, "latitude") : NULL;
    cJSON *lon_item = first ? cJSON_GetObjectItem(first, "longitude") : NULL;
    if (!cJSON_IsNumber(lat_item) || !cJSON_IsNumber(lon_item) ||
        !isfinite(lat_item->valuedouble) || !isfinite(lon_item->valuedouble) ||
        lat_item->valuedouble < -90 || lat_item->valuedouble > 90 ||
        lon_item->valuedouble < -180 || lon_item->valuedouble > 180) {
        ESP_LOGW(TAG, "geocode: no result for city=%s", cfg->city_name);
        cJSON_Delete(root);
        return false;
    }

    snprintf(cfg->location, sizeof(cfg->location), "%.5f,%.5f",
             lat_item->valuedouble, lon_item->valuedouble);
    const char *tz = cJSON_GetStringValue(cJSON_GetObjectItem(first, "timezone"));
    snprintf(cfg->api_host, sizeof(cfg->api_host), "%s", tz && tz[0] ? tz : "auto");

    const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(first, "name"));
    if (name && name[0] && !cfg->city_name[0])
        snprintf(cfg->city_name, sizeof(cfg->city_name), "%s", name);

    ESP_LOGI(TAG, "geocode: city=%s location=%s timezone=%s",
             cfg->city_name, cfg->location, cfg->api_host);
    cJSON_Delete(root);
    return true;
}

static void weather_cache_geocode_result(const weather_config_t *cfg,
                                         const char *requested_city)
{
    if (!cfg)
        return;
    if (nvs_config_lock() != ESP_OK) return;
    weather_config_t snap;
    weather_config_snapshot(&snap);
    /* A lookup that finished after a new city/config was saved is stale. */
    if (snap.provider != WEATHER_PROVIDER_OPEN_METEO ||
        strcmp(snap.city_name, requested_city) != 0 ||
        snap.location[0] != '\0') {
        nvs_config_unlock();
        return;
    }
    snprintf(snap.location, sizeof(snap.location), "%s", cfg->location);
    snprintf(snap.api_host, sizeof(snap.api_host), "%s", cfg->api_host);
    esp_err_t err = nvs_save_snapshot(&snap);
    if (err == ESP_OK) {
        portENTER_CRITICAL(&s_cfg_mux);
        s_cfg = snap;
        portEXIT_CRITICAL(&s_cfg_mux);
    } else ESP_LOGW(TAG, "Geocode config save failed: %s", esp_err_to_name(err));
    nvs_config_unlock();
}

static bool parse_open_meteo_forecast(const char *json, weather_data_t *data)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        ESP_LOGE(TAG, "forecast: cJSON_Parse failed");
        return false;
    }

    cJSON *current = cJSON_GetObjectItem(root, "current");
    double temperature, weather_code;
    if (!cJSON_IsObject(current) ||
        !weather_number(cJSON_GetObjectItem(current, "temperature_2m"), &temperature) ||
        !weather_number(cJSON_GetObjectItem(current, "weather_code"), &weather_code)) {
        ESP_LOGE(TAG, "forecast: current object missing");
        cJSON_Delete(root);
        return false;
    }

    memset(&data->now, 0, sizeof(data->now));
    data->now.wind_degree = -1;
    int code = json_item_int(current, "weather_code", 3);
    weather_code_info_t info = open_meteo_code_info(code);
    data->now.temp = json_item_int(current, "temperature_2m", 0);
    data->now.feels_like = json_item_int(current, "apparent_temperature", data->now.temp);
    data->now.humidity = json_item_int(current, "relative_humidity_2m", 0);
    data->now.pressure = json_item_int(current, "pressure_msl", 0);
    data->now.icon = info.icon;
    snprintf(data->now.text, sizeof(data->now.text), "%s", info.text);
    int wind_deg = json_item_int(current, "wind_direction_10m", 0);
    int wind_speed = json_item_int(current, "wind_speed_10m", 0);
    snprintf(data->now.wind_dir, sizeof(data->now.wind_dir), "%s",
             wind_dir_from_degree(wind_deg));
    data->now.wind_degree = wind_deg;
    data->now.wind_scale = wind_scale_from_kmh(wind_speed);

    cJSON *daily = cJSON_GetObjectItem(root, "daily");
    cJSON *daily_time = daily ? cJSON_GetObjectItem(daily, "time") : NULL;
    cJSON *daily_code = daily ? cJSON_GetObjectItem(daily, "weather_code") : NULL;
    cJSON *daily_max = daily ? cJSON_GetObjectItem(daily, "temperature_2m_max") : NULL;
    cJSON *daily_min = daily ? cJSON_GetObjectItem(daily, "temperature_2m_min") : NULL;
    int daily_count = cJSON_GetArraySize(daily_time);
    if (daily_count > 3) daily_count = 3;
    if (daily_count < 0) daily_count = 0;
    data->daily_count = 0;
    for (int i = 0; i < daily_count; i++) {
        const char *date = json_array_str(daily_time, i);
        int dcode = json_array_int(daily_code, i, code);
        weather_code_info_t dinfo = open_meteo_code_info(dcode);
        snprintf(data->daily[i].date, sizeof(data->daily[i].date), "%s",
                 date ? date : "");
        data->daily[i].temp_max = json_array_int(daily_max, i, data->now.temp);
        data->daily[i].temp_min = json_array_int(daily_min, i, data->now.temp);
        data->daily[i].icon_day = dinfo.icon;
        snprintf(data->daily[i].text_day, sizeof(data->daily[i].text_day), "%s",
                 dinfo.text);
        data->daily_count++;
    }

    cJSON *hourly = cJSON_GetObjectItem(root, "hourly");
    cJSON *hourly_time = hourly ? cJSON_GetObjectItem(hourly, "time") : NULL;
    cJSON *hourly_temp = hourly ? cJSON_GetObjectItem(hourly, "temperature_2m") : NULL;
    cJSON *hourly_code = hourly ? cJSON_GetObjectItem(hourly, "weather_code") : NULL;
    const char *current_time = cJSON_GetStringValue(cJSON_GetObjectItem(current, "time"));
    int total_hours = cJSON_GetArraySize(hourly_time);
    int start = 0;
    if (current_time && strlen(current_time) >= 13) {
        for (int i = 0; i < total_hours; i++) {
            const char *t = json_array_str(hourly_time, i);
            if (t && strncmp(t, current_time, 13) == 0) {
                start = i;
                break;
            }
        }
    }
    data->hourly_count = 0;
    for (int i = start; i < total_hours && data->hourly_count < 24; i++) {
        const char *t = json_array_str(hourly_time, i);
        weather_hourly_t *h = &data->hourly[data->hourly_count];
        if (t && strlen(t) >= 16)
            snprintf(h->time, sizeof(h->time), "%.5s", t + 11);
        else
            snprintf(h->time, sizeof(h->time), "--:--");
        h->temp = json_array_int(hourly_temp, i, data->now.temp);
        weather_code_info_t hinfo =
            open_meteo_code_info(json_array_int(hourly_code, i, code));
        h->icon = hinfo.icon;
        data->hourly_count++;
    }

    ESP_LOGI(TAG, "forecast: now=%dC %s icon=%d daily=%d hourly=%d",
             data->now.temp, data->now.text, data->now.icon,
             data->daily_count, data->hourly_count);
    cJSON_Delete(root);
    return true;
}

/* QWeather Weather v1: nested measurements, SI wind speed and fractional humidity. */
static bool qweather_measure(const cJSON *object, const char *key, const char *unit, double *value)
{
    cJSON *measure=cJSON_GetObjectItemCaseSensitive(object,key);
    const char *actual=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(measure,"unit"));
    return actual && !strcmp(actual,unit) && weather_number(cJSON_GetObjectItemCaseSensitive(measure,"value"),value);
}

static bool qweather_temperature(const cJSON *object, const char *key, double *value)
{
    return qweather_measure(object,key,"\xc2\xb0" "C",value) && *value>=-150 && *value<=100;
}

static bool qweather_time_valid(const char *value)
{
    if (!value || strlen(value)<16 || value[4]!='-' || value[7]!='-' || value[10]!='T' || value[13]!=':') return false;
    for(int i=0;i<16;i++) if(i!=4 && i!=7 && i!=10 && i!=13 && !isdigit((unsigned char)value[i])) return false;
    int year,month,day,hour,minute;
    return sscanf(value,"%d-%d-%dT%d:%d",&year,&month,&day,&hour,&minute)==5 &&
           year>=1970 && year<=9999 && month>=1 && month<=12 && day>=1 && day<=31 && hour<=23 && minute<=59;
}

static bool qweather_condition_valid(const cJSON *condition)
{
    double code;
    const char *text=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(condition,"text"));
    return cJSON_IsObject(condition) && text && *text &&
        weather_number(cJSON_GetObjectItemCaseSensitive(condition,"code"),&code) && code>=100 && code<=9999 && code==(int)code;
}

static bool parse_qweather_now(const char *json, weather_data_t *data)
{
    cJSON *root=cJSON_Parse(json);double temperature,value;
    if (!cJSON_IsObject(root) || !qweather_temperature(root,"temperature",&temperature)) {cJSON_Delete(root);return false;}
    weather_now_t now={.wind_degree=-1,.temp=weather_round_num(temperature),.feels_like=weather_round_num(temperature)};
    if (qweather_temperature(root,"feelsLike",&value)) now.feels_like=weather_round_num(value);
    cJSON *humidity=cJSON_GetObjectItemCaseSensitive(root,"humidity");
    if (!weather_number(humidity,&value) || value<0 || value>1) {cJSON_Delete(root);return false;}
    now.humidity=weather_round_num(value*100);
    if (qweather_measure(root,"pressure","hPa",&value) && value>=0 && value<=2000) now.pressure=weather_round_num(value);
    cJSON *condition=cJSON_GetObjectItemCaseSensitive(root,"condition");
    if(!qweather_condition_valid(condition)){cJSON_Delete(root);return false;}
    now.icon=json_item_int(condition,"code",100);
    const char *label=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(condition,"text"));
    if (label) snprintf(now.text,sizeof(now.text),"%s",label);
    cJSON *wind=cJSON_GetObjectItemCaseSensitive(root,"wind"),*direction=cJSON_GetObjectItemCaseSensitive(wind,"direction");
    int degree=json_item_int(direction,"degree",-1);
    if (degree>=0 && degree<360) {
        now.wind_degree=degree;
        snprintf(now.wind_dir,sizeof(now.wind_dir),"%s",wind_dir_from_degree(degree));
    }
    int scale=json_item_int(wind,"scale",-1);
    if (scale>=0 && scale<=17) now.wind_scale=scale;
    else if (qweather_measure(wind,"speed","m/s",&value) && value>=0 && value<200) now.wind_scale=wind_scale_from_kmh(value*3.6);
    data->now=now;cJSON_Delete(root);return true;
}

static bool parse_qweather_daily(const char *json, weather_data_t *data)
{
    cJSON *root=cJSON_Parse(json),*days=cJSON_GetObjectItemCaseSensitive(root,"days");
    int count=cJSON_GetArraySize(days);
    if (!cJSON_IsArray(days) || count<=0) {cJSON_Delete(root);return false;}
    if (count>3) count=3;
    weather_daily_t result[3]={0};
    for(int i=0;i<count;i++) {
        cJSON *day=cJSON_GetArrayItem(days,i);double high,low;
        const char *date=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(day,"forecastStartTime"));
        if (!qweather_time_valid(date) || !qweather_temperature(day,"temperatureMax",&high) ||
            !qweather_temperature(day,"temperatureMin",&low) || low>high) {cJSON_Delete(root);return false;}
        snprintf(result[i].date,sizeof(result[i].date),"%.10s",date);
        result[i].temp_max=weather_round_num(high);result[i].temp_min=weather_round_num(low);
        cJSON *condition=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(day,"daytime"),"condition");
        if(!qweather_condition_valid(condition)){cJSON_Delete(root);return false;}
        const char *label=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(condition,"text"));
        if (label) snprintf(result[i].text_day,sizeof(result[i].text_day),"%s",label);
        result[i].icon_day=json_item_int(condition,"code",100);
    }
    memcpy(data->daily,result,sizeof(result));data->daily_count=count;cJSON_Delete(root);return true;
}

static bool parse_qweather_hourly(const char *json, weather_data_t *data)
{
    cJSON *root=cJSON_Parse(json),*hours=cJSON_GetObjectItemCaseSensitive(root,"hours");
    int count=cJSON_GetArraySize(hours);
    if (!cJSON_IsArray(hours) || count<=0) {cJSON_Delete(root);return false;}
    if (count>24) count=24;
    weather_hourly_t result[24]={0};
    for(int i=0;i<count;i++) {
        cJSON *hour=cJSON_GetArrayItem(hours,i);double temperature;
        const char *date=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(hour,"forecastTime"));
        if (!qweather_time_valid(date) || !qweather_temperature(hour,"temperature",&temperature)) {cJSON_Delete(root);return false;}
        snprintf(result[i].time,sizeof(result[i].time),"%.5s",date+11);
        result[i].temp=weather_round_num(temperature);
        cJSON *condition=cJSON_GetObjectItemCaseSensitive(hour,"condition");
        if(!qweather_condition_valid(condition)){cJSON_Delete(root);return false;}
        result[i].icon=json_item_int(condition,"code",100);
    }
    memcpy(data->hourly,result,sizeof(result));data->hourly_count=count;cJSON_Delete(root);return true;
}

/* render weather to EPD */

static int clamp_i(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void draw_line_1px(fb_t *fb, int x0, int y0, int x1, int y1, fb_color_t c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (1) {
        fb_pixel(fb, x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void draw_line_thick(fb_t *fb, int x0, int y0, int x1, int y1, fb_color_t c, int sw)
{
    if (sw < 1) sw = 1;
    if (sw == 1) {
        draw_line_1px(fb, x0, y0, x1, y1, c);
        return;
    }
    int half = sw / 2;
    int dx = abs(x1 - x0);
    int dy = abs(y1 - y0);
    for (int o = -half; o <= half; o++) {
        if (dx >= dy)
            draw_line_1px(fb, x0, y0 + o, x1, y1 + o, c);
        else
            draw_line_1px(fb, x0 + o, y0, x1 + o, y1, c);
    }
}

static void draw_weather_icon_scaled(fb_t *fb, int x, int y, int scale,
                                     const uint8_t *data, fb_color_t c)
{
    if (!fb || !data)
        return;
    if (scale < 1)
        scale = 1;
    const int stride = (WEATHER_ICON_W + 7) / 8;
    for (int j = 0; j < WEATHER_ICON_H; j++) {
        for (int i = 0; i < WEATHER_ICON_W; i++) {
            if (data[j * stride + i / 8] & (0x80 >> (i % 8))) {
                if (scale == 1) {
                    fb_pixel(fb, x + i, y + j, c);
                } else {
                    fb_fill_rect(fb, x + i * scale, y + j * scale,
                                 scale, scale, c);
                }
            }
        }
    }
}

static void draw_weather_bitmap_region(fb_t *fb, int x, int y, int size,
                                       const uint8_t *bitmap,
                                       fb_color_t color,
                                       int x0, int y0, int x1, int y1)
{
    if (!fb || !bitmap || size <= 0)
        return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > size) x1 = size;
    if (y1 > size) y1 = size;
    int stride = (size + 7) / 8;
    for (int yy = y0; yy < y1; yy++) {
        for (int xx = x0; xx < x1; xx++) {
            if (bitmap[yy * stride + xx / 8] & (0x80u >> (xx & 7)))
                fb_pixel(fb, x + xx, y + yy, color);
        }
    }
}

void weather_draw_icon(fb_t *fb, int x, int y, int code, const char *text,
                       int target_size, ui_color_page_t page,
                       fb_color_t fallback)
{
    if (!fb)
        return;
    if (target_size <= 0)
        target_size = WEATHER_ICON_W;

    int actual_size = 0;
    const uint8_t *icon = qw_icon_bitmap(code, target_size, &actual_size);
    if (!icon || actual_size <= 0) {
        fb_color_t fallback_color = weather_icon_color_for(page, code, text,
                                                            fallback);
        int scale = target_size / WEATHER_ICON_W;
        if (scale < 1)
            scale = 1;
        draw_weather_icon_scaled(fb, x, y, scale,
                                 get_fallback_icon_by_text(code, text),
                                 fallback_color);
        return;
    }

    if (!ui_color_theme_applicable() ||
        ui_color_profile_get(page) == UI_COLOR_PROFILE_MONO) {
        fb_bitmap(fb, x, y, actual_size, actual_size, icon,
                  ui_color_theme_applicable() ? COLOR_BLACK : fallback);
        return;
    }

    fb_color_t notice = ui_color_resolve(page, UI_COLOR_ROLE_NOTICE,
                                         COLOR_BLACK);
    fb_color_t warning = ui_color_resolve(page, UI_COLOR_ROLE_WARNING,
                                          COLOR_BLACK);
    bool mixed_sky = (code >= 101 && code <= 103) ||
                     (code >= 151 && code <= 153);
    if (mixed_sky) {
        fb_bitmap(fb, x, y, actual_size, actual_size, icon, notice);
        int cloud_y = actual_size > 24 ? 21 : 10;
        draw_weather_bitmap_region(fb, x, y, actual_size, icon, COLOR_BLACK,
                                   0, cloud_y, actual_size, actual_size);
        return;
    }

    if (code >= 302 && code <= 304) {
        fb_bitmap(fb, x, y, actual_size, actual_size, icon, COLOR_BLACK);
        int x0 = actual_size > 24 ? 17 : 8;
        int x1 = actual_size > 24 ? 33 : 17;
        int y0 = actual_size > 24 ? 27 : 13;
        draw_weather_bitmap_region(fb, x, y, actual_size, icon, warning,
                                   x0, y0, x1, actual_size);
        return;
    }

    fb_bitmap(fb, x, y, actual_size, actual_size, icon,
              weather_icon_color_for(page, code, text, fallback));
}

static void draw_weather_icon_code(fb_t *fb, int x, int y, int code,
                                   const char *text, int target_size,
                                   fb_color_t fallback)
{
    weather_draw_icon(fb, x, y, code, text, target_size,
                      UI_COLOR_PAGE_WEATHER, fallback);
}

#define TEMP_SEG_A 0x01
#define TEMP_SEG_B 0x02
#define TEMP_SEG_C 0x04
#define TEMP_SEG_D 0x08
#define TEMP_SEG_E 0x10
#define TEMP_SEG_F 0x20
#define TEMP_SEG_G 0x40

static const uint8_t temp_digit_segs[10] = {
    TEMP_SEG_A | TEMP_SEG_B | TEMP_SEG_C | TEMP_SEG_D | TEMP_SEG_E | TEMP_SEG_F,
    TEMP_SEG_B | TEMP_SEG_C,
    TEMP_SEG_A | TEMP_SEG_B | TEMP_SEG_D | TEMP_SEG_E | TEMP_SEG_G,
    TEMP_SEG_A | TEMP_SEG_B | TEMP_SEG_C | TEMP_SEG_D | TEMP_SEG_G,
    TEMP_SEG_B | TEMP_SEG_C | TEMP_SEG_F | TEMP_SEG_G,
    TEMP_SEG_A | TEMP_SEG_C | TEMP_SEG_D | TEMP_SEG_F | TEMP_SEG_G,
    TEMP_SEG_A | TEMP_SEG_C | TEMP_SEG_D | TEMP_SEG_E | TEMP_SEG_F | TEMP_SEG_G,
    TEMP_SEG_A | TEMP_SEG_B | TEMP_SEG_C,
    TEMP_SEG_A | TEMP_SEG_B | TEMP_SEG_C | TEMP_SEG_D | TEMP_SEG_E | TEMP_SEG_F | TEMP_SEG_G,
    TEMP_SEG_A | TEMP_SEG_B | TEMP_SEG_C | TEMP_SEG_D | TEMP_SEG_F | TEMP_SEG_G,
};

static int weather_temp_digit_w(int scale)
{
    return 9 * scale;
}

static int weather_temp_digit_w_for(int digit, int scale)
{
    return digit == 1 ? 5 * scale : weather_temp_digit_w(scale);
}

static int weather_temp_digit_h(int scale)
{
    return 15 * scale;
}

static int weather_temp_stroke(int scale)
{
    int stroke = (scale * 3 + 1) / 2;
    return stroke < 2 ? 2 : stroke;
}

static void draw_weather_temp_hseg(fb_t *fb, int x, int y, int w, int h,
                                   fb_color_t color)
{
    if (!fb || w <= 0 || h <= 0)
        return;
    int mid = h / 2;
    int denom = mid > 0 ? mid : 1;
    int cap = h / 2;
    for (int yy = 0; yy < h; yy++) {
        int inset = abs(yy - mid) * cap / denom;
        if (inset * 2 >= w)
            inset = w / 2;
        fb_fill_rect(fb, x + inset, y + yy, w - inset * 2, 1, color);
    }
}

static void draw_weather_temp_vseg(fb_t *fb, int x, int y, int w, int h,
                                   fb_color_t color)
{
    if (!fb || w <= 0 || h <= 0)
        return;
    int mid = w / 2;
    int denom = mid > 0 ? mid : 1;
    int cap = w / 2;
    for (int xx = 0; xx < w; xx++) {
        int inset = abs(xx - mid) * cap / denom;
        if (inset * 2 >= h)
            inset = h / 2;
        fb_fill_rect(fb, x + xx, y + inset, 1, h - inset * 2, color);
    }
}

static void draw_weather_temp_digit(fb_t *fb, int x, int y, int digit,
                                    fb_color_t color, int scale)
{
    if (!fb || digit < 0 || digit > 9 || scale < 1)
        return;

    int dw = weather_temp_digit_w_for(digit, scale);
    int dh = weather_temp_digit_h(scale);
    int sw = weather_temp_stroke(scale);

    if (digit == 1) {
        int stem_x = x + (dw - sw) / 2;
        draw_weather_temp_vseg(fb, stem_x, y + sw / 2,
                               sw, dh - sw, color);
        draw_weather_temp_hseg(fb, stem_x - scale, y,
                               sw + scale, sw, color);
        draw_weather_temp_hseg(fb, x + scale / 2, y + dh - sw,
                               dw - scale, sw, color);
        return;
    }

    int half_h = dh / 2;
    int v_h = half_h - sw;
    if (v_h < sw)
        v_h = sw;

    uint8_t segs = temp_digit_segs[digit];
    if (segs & TEMP_SEG_A)
        draw_weather_temp_hseg(fb, x + sw / 2, y, dw - sw, sw, color);
    if (segs & TEMP_SEG_B)
        draw_weather_temp_vseg(fb, x + dw - sw, y + sw / 2, sw, v_h, color);
    if (segs & TEMP_SEG_C)
        draw_weather_temp_vseg(fb, x + dw - sw, y + half_h + sw / 2,
                               sw, v_h, color);
    if (segs & TEMP_SEG_D)
        draw_weather_temp_hseg(fb, x + sw / 2, y + dh - sw,
                               dw - sw, sw, color);
    if (segs & TEMP_SEG_E)
        draw_weather_temp_vseg(fb, x, y + half_h + sw / 2, sw, v_h, color);
    if (segs & TEMP_SEG_F)
        draw_weather_temp_vseg(fb, x, y + sw / 2, sw, v_h, color);
    if (segs & TEMP_SEG_G)
        draw_weather_temp_hseg(fb, x + sw / 2, y + half_h - sw / 2,
                               dw - sw, sw, color);
}

static int weather_temp_minus_w(int scale)
{
    return 7 * scale;
}

static void draw_weather_temp_minus(fb_t *fb, int x, int y, fb_color_t color,
                                    int scale)
{
    int sw = weather_temp_stroke(scale);
    int dh = weather_temp_digit_h(scale);
    draw_weather_temp_hseg(fb, x, y + dh / 2 - sw / 2,
                           weather_temp_minus_w(scale), sw, color);
}

static void draw_weather_temp_ring(fb_t *fb, int cx, int cy, int radius,
                                   int stroke, fb_color_t color)
{
    if (!fb || radius <= 0)
        return;
    if (stroke < 1)
        stroke = 1;
    int inner = radius - stroke;
    if (inner < 0)
        inner = 0;
    int outer2 = radius * radius;
    int inner2 = inner * inner;
    for (int yy = -radius; yy <= radius; yy++) {
        for (int xx = -radius; xx <= radius; xx++) {
            int d2 = xx * xx + yy * yy;
            if (d2 <= outer2 && d2 >= inner2)
                fb_pixel(fb, cx + xx, cy + yy, color);
        }
    }
}

static void draw_weather_temp_c(fb_t *fb, int x, int y, int scale,
                                fb_color_t color)
{
    int w = 5 * scale;
    int h = 8 * scale;
    int sw = scale < 2 ? 2 : scale;
    draw_weather_temp_hseg(fb, x + sw / 2, y, w - sw / 2, sw, color);
    draw_weather_temp_hseg(fb, x + sw / 2, y + h - sw,
                           w - sw / 2, sw, color);
    draw_weather_temp_vseg(fb, x, y + sw / 2, sw, h - sw, color);
}

static int weather_temp_unit_w(int scale)
{
    int degree_r = scale + 2;
    if (degree_r < 4)
        degree_r = 4;
    return degree_r * 2 + scale * 2 + 5 * scale;
}

static void draw_weather_temp_unit(fb_t *fb, int x, int y, fb_color_t color,
                                   int scale)
{
    int digit_h = weather_temp_digit_h(scale);
    int degree_r = scale + 2;
    if (degree_r < 4)
        degree_r = 4;
    int degree_stroke = scale / 2;
    if (degree_stroke < 2)
        degree_stroke = 2;

    draw_weather_temp_ring(fb, x + degree_r, y + scale * 4,
                           degree_r, degree_stroke, color);

    int c_h = 8 * scale;
    int c_x = x + degree_r * 2 + scale * 2;
    int c_y = y + (digit_h - c_h) / 2;
    draw_weather_temp_c(fb, c_x, c_y, scale, color);
}

static int weather_temp_value_width(int temp, int scale, bool with_unit)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", temp);
    int gap = scale < 2 ? 2 : scale;
    int w = 0;
    for (const char *p = buf; *p; p++) {
        int glyph_w = (*p == '-') ? weather_temp_minus_w(scale)
                                  : weather_temp_digit_w_for(*p - '0', scale);
        if (w > 0)
            w += gap;
        w += glyph_w;
    }
    if (with_unit) {
        if (w > 0)
            w += scale * 2;
        w += weather_temp_unit_w(scale);
    }
    return w;
}

static int draw_weather_temp_value_fit(fb_t *fb, int x, int y, int temp,
                                       fb_color_t color, int scale, int max_w)
{
    if (scale < 1)
        scale = 1;
    while (scale > 1 && max_w > 0 &&
           weather_temp_value_width(temp, scale, true) > max_w) {
        scale--;
    }

    char buf[16];
    snprintf(buf, sizeof(buf), "%d", temp);
    int gap = scale < 2 ? 2 : scale;
    int cx = x;
    for (const char *p = buf; *p; p++) {
        if (p != buf)
            cx += gap;
        if (*p == '-') {
            draw_weather_temp_minus(fb, cx, y, color, scale);
            cx += weather_temp_minus_w(scale);
        } else if (*p >= '0' && *p <= '9') {
            draw_weather_temp_digit(fb, cx, y, *p - '0', color, scale);
            cx += weather_temp_digit_w_for(*p - '0', scale);
        }
    }

    cx += scale * 2;
    draw_weather_temp_unit(fb, cx, y, color, scale);
    cx += weather_temp_unit_w(scale);
    return cx - x;
}

static void draw_current_weather_card(fb_t *fb, int x, int y, int w, int h,
                                      const weather_config_t *cfg,
                                      const weather_data_t *wd)
{
    const bool is_e6 = ui_layout_is_e6_37(fb);
    fb_color_t condition = is_e6 ? COLOR_GREEN
                                 : weather_condition_color(&wd->now,
                                                           COLOR_RED);
    ui_draw_card_for(fb, UI_COLOR_PAGE_WEATHER, x, y, w, h, true);
    ui_draw_section_label(fb, x + 8, y + 7, "天气状况", COLOR_BLACK, 1);

    int icon_x = x + 42;
    int icon_y = y + 54;
    draw_weather_icon_code(fb, icon_x, icon_y, wd->now.icon, wd->now.text,
                           QW_ICON_LARGE_SIZE,
                           is_e6 ? COLOR_BLUE : COLOR_BLACK);

    int temp_scale = 5;
    int temp_x = x + 176;
    draw_weather_temp_value_fit(fb, temp_x, y + 28, wd->now.temp,
                                is_e6 ? COLOR_BLUE : COLOR_BLACK, temp_scale,
                                w - (temp_x - x) - 12);

    fb_fill_rect(fb, temp_x, y + 108, 30, 3, condition);
    ui_draw_fixed_text_maxw(fb, temp_x, y + 118,
                            weather_text_localized(wd->now.icon, wd->now.text),
                            condition, 2, w - 146);

    int today_low = wd->now.temp;
    int today_high = wd->now.temp;
    if (wd->daily_count > 0) {
        today_low = wd->daily[0].temp_min;
        today_high = wd->daily[0].temp_max;
    }
    char range[48];
    snprintf(range, sizeof(range), "今日 %d/%d°", today_high, today_low);
    int range_w = temp_x - x - 42;
    if (range_w < 96 || range_w > w - 44)
        range_w = w - 44;
    ui_draw_fixed_text_maxw(fb, x + 28, y + h - 28, range,
                            is_e6 ? COLOR_YELLOW : COLOR_BLACK, 1, range_w);

    const char *city = (cfg && cfg->city_name[0]) ? cfg->city_name : "";
    (void)city; /* City/date already lives in the page header on the large layout. */

}

static void draw_stat_box(fb_t *fb, int x, int y, int w, int h,
                          const char *label, const char *value,
                          fb_color_t accent, int value_scale)
{
    const bool is_e6 = ui_layout_is_e6_37(fb);
    fb_rect(fb, x, y, w, h, COLOR_BLACK);
    fb_fill_rect(fb, x, y, 2, h, accent);
    if (accent != COLOR_BLACK || is_e6)
        fb_fill_rect(fb, x, y, w / 4, 2, accent);
    ui_draw_fixed_text_maxw(fb, x + 9, y + 4, label, accent, 1, w - 18);
    int value_y = (value_scale >= 2) ? (y + h - 16 * value_scale - 1)
                                     : (y + h - 22);
    ui_draw_fixed_text_maxw(fb, x + 8, value_y, value,
                            is_e6 ? accent : COLOR_BLACK, value_scale, w - 16);
}

static void draw_metric_deck(fb_t *fb, int x, int y, int w, int h,
                             const weather_now_t *now)
{
    ui_draw_card_for(fb, UI_COLOR_PAGE_WEATHER, x, y, w, h, false);
    ui_draw_section_label(fb, x + 8, y + 7, "气象指标", COLOR_BLACK, 1);

    char feels_value[24];
    char humidity_value[24];
    char pressure_value[24];
    char wind_value[40];
    snprintf(feels_value, sizeof(feels_value), "%d\xc2\xb0""C", now->feels_like);
    snprintf(humidity_value, sizeof(humidity_value), "%d%%", now->humidity);
    snprintf(pressure_value, sizeof(pressure_value), "%dhPa", now->pressure);
    snprintf(wind_value, sizeof(wind_value), "%s%d级",
             weather_wind_dir_localized(now->wind_degree, now->wind_dir),
             now->wind_scale);

    int gx = x + 12;
    int gy = y + 38;
    int tile_gap = 8;
    int tile_w = (w - 24 - tile_gap) / 2;
    int tile_h = (h - 50 - tile_gap) / 2;
    if (tile_h < 54)
        tile_h = 54;
    const bool is_e6 = ui_layout_is_e6_37(fb);

    draw_stat_box(fb, gx, gy, tile_w, tile_h, "体感", feels_value,
                  is_e6 ? COLOR_RED : weather_accent_color(), 2);
    draw_stat_box(fb, gx + tile_w + tile_gap, gy, tile_w, tile_h,
                  "湿度", humidity_value,
                  is_e6 ? COLOR_BLUE : COLOR_BLACK, 2);
    draw_stat_box(fb, gx, gy + tile_h + tile_gap, tile_w, tile_h,
                  "气压", pressure_value,
                  is_e6 ? COLOR_GREEN : COLOR_BLACK, 1);
    draw_stat_box(fb, gx + tile_w + tile_gap, gy + tile_h + tile_gap,
                  tile_w, tile_h, "风力",
                  wind_value, is_e6 ? COLOR_YELLOW : weather_accent_color(), 1);
}

static void draw_forecast_orbit(fb_t *fb, int x, int y, int w, int h,
                                const weather_data_t *wd)
{
    ui_draw_card_for(fb, UI_COLOR_PAGE_WEATHER, x, y, w, h, false);
    ui_draw_section_label(fb, x + 8, y + 7, "三日预报", COLOR_BLACK, 1);

    int n = wd->daily_count;
    if (n > 3) n = 3;
    if (n <= 0)
        return;

    const int pad = 12;
    const int gap = 8;
    int card_x = x + pad;
    int card_y = y + 32;
    int card_h = h - 42;
    if (card_h < 48)
        card_h = 48;
    int card_w = (w - pad * 2 - gap * 2) / 3;
    for (int i = 0; i < n; i++) {
        int bx = card_x + i * (card_w + gap);
        int bw = (i == 2) ? (x + w - pad - bx) : card_w;
        const weather_daily_t *day = &wd->daily[i];
        char md[16];
        if (strlen(day->date) >= 10)
            snprintf(md, sizeof(md), "%s", day->date + 5);
        else
            snprintf(md, sizeof(md), "%s", day->date);

        fb_color_t accent = ui_layout_is_e6_37(fb)
                           ? ui_e6_palette_color(fb, i + 1, COLOR_RED)
                           : ((i == 0) ? weather_accent_color() : COLOR_BLACK);
        fb_rect(fb, bx, card_y, bw, card_h, COLOR_BLACK);
        if (i == 0 || ui_layout_is_e6_37(fb))
            fb_fill_rect(fb, bx, card_y, bw / 4, 2, accent);
        ui_draw_fixed_text_maxw(fb, bx + 8, card_y + 7, md,
                                accent, 1, bw - 48);
        ui_draw_fixed_text_maxw(fb, bx + 66, card_y + 7,
                                weather_text_localized(day->icon_day,
                                                       day->text_day),
                                accent, 1, bw - 108);

        int icon_x = bx + bw - 36;
        draw_weather_icon_code(fb, icon_x, card_y + 20,
                               day->icon_day, day->text_day,
                               QW_ICON_SMALL_SIZE,
                               ui_layout_is_e6_37(fb) ? accent : COLOR_BLACK);

        char temp[32];
        snprintf(temp, sizeof(temp), "高%d / 低%d°",
                 day->temp_max, day->temp_min);
        ui_draw_fixed_text_maxw(fb, bx + 8, card_y + card_h - 18, temp,
                                ui_layout_is_e6_37(fb) ? accent : COLOR_BLACK,
                                1, bw - 52);
    }
}

static void draw_temp_marker(fb_t *fb, int px, int py, const char *tag,
                             int temp, fb_color_t color,
                             int plot_x, int plot_y, int plot_w, int plot_h)
{
    char label[24];
    snprintf(label, sizeof(label), "%s%d\xc2\xb0", tag, temp);
    bool wide_583 = (fb && (fb->width == 600 || fb->width == 648) &&
                     fb->height >= 430);
    int text_px = wide_583 ? 16 : 0;
    int lw = wide_583 ? ui_text_width_px(fb, label, text_px)
                      : ui_fixed_text_width(fb, label, 1);
    int tx = clamp_i(px - lw / 2, plot_x + 1, plot_x + plot_w - lw - 1);
    int ty = (py < plot_y + 18) ? (py + 8) : (py - 18);
    ty = clamp_i(ty, plot_y + 2, plot_y + plot_h - (wide_583 ? 16 : 14));
    if (wide_583) {
        if (color == COLOR_RED) {
            tx = clamp_i(px - lw - 8, plot_x + 2, plot_x + plot_w - lw - 2);
            ty = clamp_i(py + 8, plot_y + 18, plot_y + plot_h - 18);
        } else {
            ty = clamp_i(py - 22, plot_y + 4, plot_y + plot_h - 18);
        }
    }

    fb_fill_rect(fb, px - 3, py - 3, 7, 7, color);
    if (wide_583) {
        fb_fill_rect(fb, tx - 2, ty - 1, lw + 4, 18, COLOR_WHITE);
        ui_draw_text_px(fb, tx, ty, label, color, text_px);
    } else {
        ui_draw_fixed_text(fb, tx, ty, label, color, 1);
    }
}

static void draw_temp_corridor(fb_t *fb, int x, int y, int w, int h,
                               const weather_data_t *wd,
                               const weather_temp_history_store_t *history)
{
    const bool is_e6 = ui_layout_is_e6_37(fb);
    ui_draw_card_for(fb, UI_COLOR_PAGE_WEATHER, x, y, w, h, false);
    ui_draw_section_label(fb, x + 8, y + 7, "24小时温度变化", COLOR_BLACK, 1);

    int today_low = wd->now.temp;
    int today_high = wd->now.temp;
    const char *today_text = wd->now.text;
    if (wd->daily_count > 0) {
        const weather_daily_t *today = &wd->daily[0];
        today_low = today->temp_min;
        today_high = today->temp_max;
        if (today->text_day[0])
            today_text = today->text_day;
    }

    int values[25];
    const char *xlabels[25];
    char history_labels[WEATHER_TEMP_HISTORY_POINTS][6];
    int count = 0;
    int history_count = weather_history_collect_recent(
        history, values, history_labels, WEATHER_TEMP_HISTORY_POINTS);
    bool has_history = history_count >= WEATHER_TEMP_HISTORY_MIN_POINTS;
    bool partial_history = has_history && history_count < WEATHER_TEMP_HISTORY_POINTS;
    bool has_hourly = wd->hourly_count >= 3;
    bool using_forecast = false;

    if (has_history) {
        count = history_count;
        for (int i = 0; i < count; i++)
            xlabels[i] = history_labels[i];
    } else if (has_hourly) {
        using_forecast = true;
        values[count] = wd->now.temp;
        xlabels[count++] = "现在";
        int hn = wd->hourly_count;
        if (hn > 24) hn = 24;
        for (int i = 0; i < hn && count < 25; i++) {
            values[count] = wd->hourly[i].temp;
            xlabels[count] = wd->hourly[i].time;
            count++;
        }
    } else {
        values[count] = today_low;
        xlabels[count++] = "低";
        values[count] = today_high;
        xlabels[count++] = "高";
        values[count] = wd->now.temp;
        xlabels[count++] = "现在";
    }

    if (count < 2)
        return;

    int axis_min = values[0];
    int axis_max = values[0];
    int min_idx = 0;
    int max_idx = 0;
    for (int i = 0; i < count; i++) {
        if (values[i] < axis_min) {
            axis_min = values[i];
            min_idx = i;
        }
        if (values[i] > axis_max) {
            axis_max = values[i];
            max_idx = i;
        }
    }
    int data_min = axis_min;
    int data_max = axis_max;
    if (axis_max - axis_min < 4) {
        int mid = (axis_min + axis_max) / 2;
        axis_min = mid - 2;
        axis_max = mid + 2;
    } else {
        axis_min -= 1;
        axis_max += 1;
    }

    bool wide_583 = (fb && (fb->width == 600 || fb->width == 648) &&
                     fb->height >= 430);
    int plot_x = x + (wide_583 ? 50 : 54);
    int plot_y = y + (wide_583 ? 36 : 40);
    int plot_w = w - (wide_583 ? 76 : 82);
    int plot_h = h - (wide_583 ? 64 : 70);
    if (plot_w < 140 || plot_h < 24)
        return;

    char summary[72];
    if (has_history) {
        int delta = values[count - 1] - values[0];
        const char *trend = "平";
        if (delta > 0)
            trend = "升";
        else if (delta < 0)
            trend = "降";
        if (partial_history && wide_583) {
            snprintf(summary, sizeof(summary), "实测%d点  %s%d°",
                     count, trend, abs(delta));
        } else if (partial_history) {
            snprintf(summary, sizeof(summary), "实测%d/24  %s%d°",
                     count, trend, abs(delta));
        } else if (wide_583) {
            snprintf(summary, sizeof(summary), "24h实测  %s%d°",
                     trend, abs(delta));
        } else {
            snprintf(summary, sizeof(summary), "实测24h  %s%d°",
                     trend, abs(delta));
        }
    } else if (using_forecast) {
        int delta = values[count - 1] - values[0];
        const char *trend = "平";
        if (delta > 0)
            trend = "升";
        else if (delta < 0)
            trend = "降";
        if (wide_583)
            snprintf(summary, sizeof(summary), "24h预测  %s%d°",
                     trend, abs(delta));
        else
            snprintf(summary, sizeof(summary), "预报24h  %s%d°",
                     trend, abs(delta));
    } else {
        snprintf(summary, sizeof(summary), "%s  高%d/低%d°C",
                 weather_text_localized(wd->now.icon, today_text),
                 today_high, today_low);
    }
    int summary_w = wide_583 ? 224 : 262;
    int summary_x = x + w - summary_w - (wide_583 ? 16 : 16);
    if (wide_583)
        ui_draw_text_px_maxw(fb, summary_x, y + 10, summary,
                             weather_accent_color(), 16, summary_w);
    else
        ui_draw_fixed_text_maxw(fb, x + w - 278, y + 12, summary,
                                weather_accent_color(), 1, 262);

    char axis[16];
    snprintf(axis, sizeof(axis), "%d\xc2\xb0", data_max);
    if (wide_583)
        ui_draw_text_px(fb, x + 14, plot_y - 3, axis,
                        weather_accent_color(), 16);
    else
        ui_draw_fixed_text(fb, x + 14, plot_y - 2, axis,
                           weather_accent_color(), 1);
    snprintf(axis, sizeof(axis), "%d\xc2\xb0", data_min);
    if (wide_583)
        ui_draw_text_px(fb, x + 14, plot_y + plot_h - 13, axis,
                        COLOR_BLACK, 16);
    else
        ui_draw_fixed_text(fb, x + 14, plot_y + plot_h - 12, axis,
                           COLOR_BLACK, 1);

    fb_vline(fb, plot_x, plot_y, plot_h, is_e6 ? COLOR_BLUE : COLOR_BLACK);
    fb_hline(fb, plot_x, plot_y + plot_h, plot_w, is_e6 ? COLOR_BLUE : COLOR_BLACK);
    ui_draw_dotted_hline(fb, plot_x + 3, plot_y + plot_h / 2,
                         plot_w - 6, is_e6 ? COLOR_GREEN : COLOR_BLACK, 18);
    for (int t = 1; t < 3; t++) {
        int tx = plot_x + t * plot_w / 3;
        ui_draw_dotted_vline(fb, tx, plot_y + 6, plot_h - 10,
                             is_e6 ? COLOR_YELLOW : COLOR_BLACK, 22);
    }

    int px[25];
    int py[25];
    for (int i = 0; i < count; i++) {
        px[i] = plot_x + 4 + i * (plot_w - 8) / (count - 1);
        py[i] = plot_y + 5 + (axis_max - values[i]) * (plot_h - 10) /
                (axis_max - axis_min);
        py[i] = clamp_i(py[i], plot_y + 3, plot_y + plot_h - 4);
    }

    for (int i = 0; i < count - 1; i++)
        draw_line_thick(fb, px[i], py[i] + 3, px[i + 1], py[i + 1] + 3,
                        COLOR_BLACK, 1);
    for (int i = 0; i < count - 1; i++)
        draw_line_thick(fb, px[i], py[i], px[i + 1], py[i + 1],
                        is_e6 ? COLOR_RED : weather_accent_color(), 2);
    for (int i = 0; i < count; i++) {
        fb_fill_rect(fb, px[i] - 2, py[i] - 2, 5, 5,
                     is_e6 ? COLOR_RED : weather_accent_color());
        fb_fill_rect(fb, px[i] - 1, py[i] - 1, 3, 3,
                     is_e6 ? COLOR_BLUE : COLOR_BLACK);
    }

    int mark_idx[2] = {min_idx, max_idx};
    const char *mark_tag[2] = { "低", "高" };
    fb_color_t mark_color[2] = {
        is_e6 ? COLOR_BLUE : COLOR_BLACK,
        is_e6 ? COLOR_RED : weather_accent_color()
    };
    for (int m = 0; m < 2; m++) {
        int i = mark_idx[m];
        bool duplicate = false;
        for (int k = 0; k < m; k++) {
            if (mark_idx[k] == i) duplicate = true;
        }
        if (duplicate) continue;
        draw_temp_marker(fb, px[i], py[i], mark_tag[m], values[i],
                         mark_color[m], plot_x, plot_y, plot_w, plot_h);
    }

    if (wide_583) {
        int label_idx[3] = {0, count / 2, count - 1};
        char history_label0[16];
        char history_label1[16];
        int left_hours = count - 1;
        int mid_hours = count - 1 - label_idx[1];
        if (count >= WEATHER_TEMP_HISTORY_POINTS)
            left_hours = 24;
        if (mid_hours < 1)
            mid_hours = 1;
        snprintf(history_label0, sizeof(history_label0), "%dh前", left_hours);
        snprintf(history_label1, sizeof(history_label1), "%dh前", mid_hours);
        const char *labels_history[3] = {
            history_label0,
            history_label1,
            "现在",
        };
        const char *labels_forecast[3] = {
            "现在", "约12h", "约24h",
        };
        const char *labels_fallback[3] = {
            "低温", "高温", "现在",
        };
        const char **labels = has_history ? labels_history
                             : (using_forecast ? labels_forecast : labels_fallback);
        int last_label_x = -1000;
        for (int m = 0; m < 3; m++) {
            int i = label_idx[m];
            bool duplicate = false;
            for (int k = 0; k < m; k++) {
                if (label_idx[k] == i) duplicate = true;
            }
            if (duplicate) continue;
            int lw = ui_text_width_px(fb, labels[m], 16);
            int tx = clamp_i(px[i] - lw / 2, plot_x + 1, plot_x + plot_w - lw - 1);
            if (tx - last_label_x > 50) {
                ui_draw_text_px(fb, tx, plot_y + plot_h + 5,
                                labels[m], COLOR_BLACK, 16);
                last_label_x = tx;
            }
        }
    } else {
        int label_idx[4] = {0, count / 3, count * 2 / 3, count - 1};
        int last_label_x = -1000;
        for (int m = 0; m < 4; m++) {
            int i = label_idx[m];
            bool duplicate = false;
            for (int k = 0; k < m; k++) {
                if (label_idx[k] == i) duplicate = true;
            }
            if (duplicate) continue;
            int lw = ui_fixed_text_width(fb, xlabels[i], 1);
            int tx = clamp_i(px[i] - lw / 2, plot_x + 1, plot_x + plot_w - lw - 1);
            if (tx - last_label_x > 44) {
                ui_draw_fixed_text(fb, tx, plot_y + plot_h + 4,
                                   xlabels[i], COLOR_BLACK, 1);
                last_label_x = tx;
            }
        }
    }
}

static void draw_compact_metric(fb_t *fb, int x, int y, int w,
                                const char *label, const char *value,
                                fb_color_t accent)
{
    if (!fb || w <= 8)
        return;

    fb_fill_rect(fb, x, y + 3, 2, 10, accent);
    ui_draw_fixed_text_maxw(fb, x + 6, y, label, accent, 1, w - 6);
    ui_draw_fixed_text_maxw(fb, x + 6, y + 15, value, COLOR_BLACK, 1,
                            w - 6);
}

static const char *compact_forecast_name(int index)
{
    static const char *const zh[3] = { "今天", "明天", "后天" };
    return (index >= 0 && index < 3) ? zh[index] : "";
}

static const char *compact_forecast_date(const weather_daily_t *day)
{
    if (!day)
        return "";
    return (strlen(day->date) >= 10) ? day->date + 5 : day->date;
}

static void draw_compact_forecast_card(fb_t *fb, int x, int y, int w, int h,
                                       const weather_daily_t *day, int index,
                                       bool primary)
{
    if (!fb || !day || w <= 16 || h <= 36)
        return;

    fb_color_t accent = primary ? weather_accent_color() : COLOR_BLACK;
    fb_rect(fb, x, y, w, h, COLOR_BLACK);
    if (primary) {
        int accent_w = w / 3;
        if (accent_w < 24)
            accent_w = 24;
        fb_fill_rect(fb, x, y, accent_w, 2, accent);
        fb_fill_rect(fb, x, y, 2, 24, accent);
    }

    if (fb->photo_gray16 && h <= 56) {
        char caption[32], range[24];
        snprintf(caption, sizeof(caption), "%s %s", compact_forecast_name(index), compact_forecast_date(day));
        snprintf(range, sizeof(range), "%d/%d°", day->temp_max, day->temp_min);
        ui_draw_fixed_text_maxw(fb, x + 5, y + 2, caption, COLOR_BLACK, 1, w - 10);
        ui_draw_fixed_text_maxw(fb, x + 5, y + 18, weather_text_localized(day->icon_day, day->text_day),
                                COLOR_BLACK, 1, w - 35);
        ui_draw_fixed_text_maxw(fb, x + 5, y + 34, range, COLOR_BLACK, 1, w - 35);
        draw_weather_icon_code(fb, x + w - 28, y + 21, day->icon_day, day->text_day,
                               QW_ICON_SMALL_SIZE, COLOR_BLACK);
        return;
    }
    ui_draw_fixed_text_maxw(fb, x + 8, y + 7,
                            compact_forecast_name(index), accent, 1,
                            w - 42);
    ui_draw_fixed_text_maxw(fb, x + 8, y + 24,
                            compact_forecast_date(day), COLOR_BLACK, 1,
                            w - 42);
    draw_weather_icon_code(fb, x + w - 34, y + 8,
                           day->icon_day, day->text_day,
                           QW_ICON_SMALL_SIZE, COLOR_BLACK);

    ui_draw_fixed_text_maxw(fb, x + 8, y + 47,
                            weather_text_localized(day->icon_day,
                                                   day->text_day),
                            COLOR_BLACK, 1, w - 16);

    char temp[24];
    snprintf(temp, sizeof(temp), "%d/%d\xc2\xb0",
             day->temp_max, day->temp_min);
    ui_draw_fixed_text_maxw(fb, x + 8, y + h - 26, temp,
                            COLOR_BLACK, 1, w - 16);
}

static void draw_weather_583_metric(fb_t *fb, int x, int y, int w, int h,
                                    const char *label, const char *value,
                                    fb_color_t accent)
{
    if (!fb || w <= 12 || h <= 24)
        return;

    fb_rect(fb, x, y, w, h, COLOR_BLACK);
    fb_fill_rect(fb, x, y, 3, h, accent);
    if (accent == COLOR_RED) {
        int accent_w = w / 3;
        if (accent_w < 28)
            accent_w = 28;
        fb_fill_rect(fb, x, y, accent_w, 2, COLOR_RED);
    }
    ui_draw_text_px_maxw(fb, x + 10, y + 6, label, accent, 16, w - 20);
    ui_draw_text_px_maxw(fb, x + 10, y + h - 21, value,
                         COLOR_BLACK, 18, w - 20);
}

static void draw_weather_583_current(fb_t *fb, int x, int y, int w, int h,
                                     const weather_config_t *cfg,
                                     const weather_data_t *wd)
{
    if (!fb || !wd)
        return;

    ui_draw_card_for(fb, UI_COLOR_PAGE_WEATHER, x, y, w, h, true);
    ui_draw_section_label(fb, x + 10, y + 8, "当前天气", COLOR_BLACK, 1);

    int today_low = wd->now.temp;
    int today_high = wd->now.temp;
    if (wd->daily_count > 0) {
        today_low = wd->daily[0].temp_min;
        today_high = wd->daily[0].temp_max;
    }

    draw_weather_icon_code(fb, x + 25, y + 52, wd->now.icon, wd->now.text,
                           QW_ICON_LARGE_SIZE, COLOR_BLACK);

    int temp_x = x + 118;
    int temp_y = y + 27;
    draw_weather_temp_value_fit(fb, temp_x, temp_y, wd->now.temp,
                                COLOR_BLACK, 5, w - (temp_x - x) - 12);

    fb_color_t condition = weather_condition_color(&wd->now, COLOR_RED);
    fb_fill_rect(fb, temp_x, y + 105, 38, 3, condition);
    ui_draw_text_px_maxw(fb, temp_x, y + 116,
                         weather_text_localized(wd->now.icon, wd->now.text),
                         condition, 18, w - (temp_x - x) - 12);

    char range[48];
    snprintf(range, sizeof(range), "今日 %d/%d°", today_high, today_low);
    ui_draw_fixed_text_maxw(fb, x + 25, y + 116, range,
                            COLOR_BLACK, 1, temp_x - x - 34);

    (void)cfg; /* City/date is already shown in the page header. */
}

static void draw_weather_583_metrics(fb_t *fb, int x, int y, int w, int h,
                                     const weather_now_t *now)
{
    if (!fb || !now)
        return;

    ui_draw_card_for(fb, UI_COLOR_PAGE_WEATHER, x, y, w, h, false);
    ui_draw_section_label(fb, x + 10, y + 8, "气象指标", COLOR_BLACK, 1);

    char feels_value[20];
    char humidity_value[20];
    char pressure_value[24];
    char wind_value[24];
    snprintf(feels_value, sizeof(feels_value), "%d\xc2\xb0", now->feels_like);
    snprintf(humidity_value, sizeof(humidity_value), "%d%%", now->humidity);
    snprintf(pressure_value, sizeof(pressure_value), "%dhPa", now->pressure);
    snprintf(wind_value, sizeof(wind_value), "%d级", now->wind_scale);

    const int pad = 12;
    const int gap = 8;
    const int chip_y = y + 36;
    const int chip_w = (w - pad * 2 - gap) / 2;
    const int chip_h = (h - 48 - gap) / 2;
    int chip_x2 = x + pad + chip_w + gap;

    draw_weather_583_metric(fb, x + pad, chip_y, chip_w, chip_h,
                            "体感", feels_value,
                            weather_accent_color());
    draw_weather_583_metric(fb, chip_x2, chip_y, chip_w, chip_h,
                            "湿度", humidity_value, COLOR_BLACK);
    draw_weather_583_metric(fb, x + pad, chip_y + chip_h + gap, chip_w, chip_h,
                            "气压", pressure_value, COLOR_BLACK);
    draw_weather_583_metric(fb, chip_x2, chip_y + chip_h + gap, chip_w, chip_h,
                            weather_wind_dir_localized(now->wind_degree,
                                                       now->wind_dir),
                            wind_value, weather_accent_color());
}

static void draw_weather_583_forecast_card(fb_t *fb, int x, int y, int w, int h,
                                           const weather_daily_t *day, int index)
{
    if (!fb || !day || w <= 24 || h <= 58)
        return;

    fb_color_t accent = (index == 0) ? weather_accent_color() : COLOR_BLACK;
    fb_rect(fb, x, y, w, h, COLOR_BLACK);
    if (index == 0) {
        fb_fill_rect(fb, x, y, w / 3, 2, accent);
        fb_fill_rect(fb, x, y, 2, 28, accent);
    }

    char date[32];
    snprintf(date, sizeof(date), "%s %s",
             compact_forecast_name(index), compact_forecast_date(day));
    ui_draw_text_px_maxw(fb, x + 10, y + 9, date, accent, 17, w - 20);

    draw_weather_icon_code(fb, x + w - 42, y + 34,
                           day->icon_day, day->text_day,
                           QW_ICON_SMALL_SIZE, COLOR_BLACK);
    ui_draw_text_px_maxw(fb, x + 10, y + 39,
                         weather_text_localized(day->icon_day,
                                                day->text_day),
                         COLOR_BLACK, 18, w - 58);

    char temp[28];
    snprintf(temp, sizeof(temp), "%d/%d\xc2\xb0",
             day->temp_max, day->temp_min);
    ui_draw_text_px_maxw(fb, x + 10, y + h - 25, temp,
                         COLOR_BLACK, 17, w - 20);
}

static void draw_weather_583_forecast(fb_t *fb, int x, int y, int w, int h,
                                      const weather_data_t *wd)
{
    if (!fb || !wd)
        return;

    ui_draw_section_label(fb, x, y, "三日预报", COLOR_BLACK, 1);

    int n = wd->daily_count;
    if (n > 3)
        n = 3;
    if (n <= 0)
        return;

    const int gap = 10;
    const int card_y = y + 24;
    const int card_h = h - 24;
    int card_w = (w - gap * 2) / 3;
    for (int i = 0; i < n; i++) {
        int bx = x + i * (card_w + gap);
        int bw = (i == 2) ? (x + w - bx) : card_w;
        draw_weather_583_forecast_card(fb, bx, card_y, bw, card_h,
                                       &wd->daily[i], i);
    }
}

static void draw_weather_583_page(fb_t *fb, int W, int H, int MX,
                                  const weather_config_t *cfg, const weather_data_t *wd,
                                  const weather_temp_history_store_t *history)
{
    if (!fb || !wd)
        return;

    const int content_x = MX + 2;
    const int content_w = W - 2 * MX;
    const int gap = 10;
    const int body_top = 52;
    const int body_bottom = H - 54;

    const int top_h = 146;
    const int hero_w = content_w * 61 / 100;
    const int metric_w = content_w - hero_w - gap;
    const int metric_x = content_x + hero_w + gap;

    draw_weather_583_current(fb, content_x, body_top, hero_w, top_h,
                             cfg, wd);
    draw_weather_583_metrics(fb, metric_x, body_top, metric_w, top_h,
                             &wd->now);

    const int forecast_y = body_top + top_h + gap;
    const int forecast_h = 108;
    draw_weather_583_forecast(fb, content_x, forecast_y, content_w,
                              forecast_h, wd);

    const int trend_y = forecast_y + forecast_h + gap;
    const int trend_h = body_bottom - trend_y;
    if (trend_h >= 100)
        draw_temp_corridor(fb, content_x, trend_y, content_w, trend_h, wd, history);
}

static void draw_compact_weather_page(fb_t *fb, int W, int H, int MX,
                                      const weather_data_t *wd)
{
    if (!fb || !wd)
        return;

    const int content_x = MX;
    const int content_w = W - 2 * MX;
    const int footer_guard = 34;
    const bool gray = fb_enable_id26_gray16(fb);
    int top_y = 34;
    int top_h = 100;
    if (H < 290)
        top_h = 94;

    ui_draw_card_for(fb, UI_COLOR_PAGE_WEATHER,
                     content_x, top_y, content_w, top_h, true);

    int today_low = wd->now.temp;
    int today_high = wd->now.temp;
    if (wd->daily_count > 0) {
        today_low = wd->daily[0].temp_min;
        today_high = wd->daily[0].temp_max;
    }

    int metric_x = content_x + content_w * 58 / 100;
    int metric_w = content_x + content_w - metric_x - 12;
    if (metric_w < 108) {
        metric_x = content_x + content_w - 120;
        metric_w = 108;
    }

    int hero_x = content_x + 14;
    int icon_y = top_y + 24;
    if (!gray || !weather_layout_id26_icon(fb, hero_x, icon_y, wd->now.icon))
        draw_weather_icon_code(fb, hero_x, icon_y, wd->now.icon, wd->now.text,
                               QW_ICON_LARGE_SIZE, COLOR_BLACK);

    int temp_x = hero_x + 58;
    int temp_y = top_y + 16;
    draw_weather_temp_value_fit(fb, temp_x, temp_y, wd->now.temp,
                                COLOR_BLACK, 3, metric_x - temp_x - 8);

    char summary[48];
    snprintf(summary, sizeof(summary), "%s  %d/%d\xc2\xb0",
             weather_text_localized(wd->now.icon, wd->now.text),
             today_high, today_low);
    ui_draw_fixed_text_maxw(fb, temp_x, top_y + 75, summary,
                            weather_condition_color(&wd->now, COLOR_RED), 1,
                            metric_x - temp_x - 8);

    ui_draw_dotted_vline(fb, metric_x - 10, top_y + 16,
                         top_h - 30, COLOR_BLACK, 6);

    char feels_value[20];
    char humidity_value[20];
    char wind_value[20];
    char pressure_value[20];
    snprintf(feels_value, sizeof(feels_value), "%d\xc2\xb0", wd->now.feels_like);
    snprintf(humidity_value, sizeof(humidity_value), "%d%%", wd->now.humidity);
    snprintf(wind_value, sizeof(wind_value), "%d级", wd->now.wind_scale);
    snprintf(pressure_value, sizeof(pressure_value), "%dhPa", wd->now.pressure);

    const char *wind_label = weather_wind_dir_localized(wd->now.wind_degree,
                                                         wd->now.wind_dir);
    int chip_gap = 7;
    int chip_w = (metric_w - chip_gap) / 2;
    int chip_y = top_y + 15;
    int chip_x2 = metric_x + chip_w + chip_gap;
    draw_compact_metric(fb, metric_x, chip_y, chip_w, "体感", feels_value,
                        weather_accent_color());
    draw_compact_metric(fb, chip_x2, chip_y, chip_w,
                        "湿度", humidity_value, COLOR_BLACK);
    draw_compact_metric(fb, metric_x, chip_y + 38, chip_w,
                        wind_label, wind_value, COLOR_BLACK);
    draw_compact_metric(fb, chip_x2, chip_y + 38, chip_w,
                        "气压", pressure_value, COLOR_BLACK);

    int forecast_y = top_y + top_h + 8;
    bool chart = gray && weather_layout_id26_hourly(fb, wd, content_x, forecast_y, content_w);
    if (gray) ESP_LOGI(TAG, "ID26 weather gray16: forecast curve=%d hourly points=%d", chart, wd->hourly_count);
    if (!chart) ui_draw_section_label(fb, content_x, forecast_y, "三日预报", COLOR_BLACK, 1);

    int card_y = forecast_y + (chart ? 71 : 21);
    int card_bottom = H - footer_guard - (chart ? 2 : 0);
    int card_h = card_bottom - card_y;
    if (!chart && card_h < 72)
        card_h = 72;

    int gap = 8;
    int card_w = (content_w - gap * 2) / 3;
    int n = wd->daily_count;
    if (n > 3)
        n = 3;
    for (int i = 0; i < n; i++) {
        int bx = content_x + i * (card_w + gap);
        int bw = (i == 2) ? (content_x + content_w - bx) : card_w;
        draw_compact_forecast_card(fb, bx, card_y, bw, card_h,
                                   &wd->daily[i], i, i == 0);
    }
}

static const char *weather_footer_tip(const weather_data_t *wd)
{
    if (!wd)
        return "天气已更新";

    const char *now_text = wd->now.text;
    const char *today_text = (wd->daily_count > 0) ? wd->daily[0].text_day : "";

    if ((wd->now.icon >= 300 && wd->now.icon < 400) ||
        (now_text && strstr(now_text, "\xe9\x9b\xa8")) ||
        (today_text && strstr(today_text, "\xe9\x9b\xa8"))) {
        return "出门记得带伞";
    }
    if ((wd->now.icon >= 400 && wd->now.icon < 500) ||
        (now_text && strstr(now_text, "\xe9\x9b\xaa")) ||
        (today_text && strstr(today_text, "\xe9\x9b\xaa"))) {
        return "雨雪天气 注意防滑";
    }
    if (wd->now.temp >= 32 || wd->now.feels_like >= 32)
        return "今日偏热 注意补水";
    if (wd->now.temp <= 0 || wd->now.feels_like <= 0)
        return "低温注意保暖";
    if (wd->now.wind_scale >= 5)
        return "风力较大 注意防风";
    if (wd->now.humidity > 0 && wd->now.humidity <= 20)
        return "空气干燥 多饮水";

    return "天气已更新";
}

static esp_err_t render_weather_unavailable(unsigned epoch)
{
    fb_t *fb = fb_create();
    if (!fb)
        return ESP_ERR_NO_MEM;

    fb_clear(fb);
    if (ui426_is_target(fb)) {
        weather_config_t config;
        weather_config_snapshot(&config);
        config.refresh_min = weather_effective_refresh_min(&config, NULL);
        struct tm local;
        bool time_ok = time_sync_get_local_relaxed(&local);
        const char *address = wifi_manager_get_sta_ip();
        if (!address || !*address) {
            wifi_mgr_mode_t mode = wifi_manager_get_mode();
            address = mode == WIFI_MGR_MODE_AP || mode == WIFI_MGR_MODE_APSTA
                          ? "192.168.4.1" : "请先连接WiFi";
        }
        weather_layout_unavailable426(fb, &config, time_ok ? &local : NULL, address);
    } else {
    ui_draw_page_frame_for(fb, UI_COLOR_PAGE_WEATHER,
                           UI_FRAME_RED_ACCENT | UI_FRAME_THIN);
    ui_draw_header_for(fb, UI_COLOR_PAGE_WEATHER, "天气", "离线", true);
    ui_draw_empty_state_for(fb, UI_COLOR_PAGE_WEATHER,
                            "天气获取失败", "请检查 WiFi 或城市名",
                            UI_COLOR_ROLE_WARNING);
    }
    if (!display_policy_epoch_is_current(epoch)) {
        fb_destroy(fb);
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, epoch);
    if (err == ESP_OK && !display_policy_epoch_is_current(epoch))
        return ESP_ERR_INVALID_STATE;
    return err;
}

bool weather_style_supported(void)
{
    epd_panel_t panel = epd_get_panel();
    if (ui426_panel_supported(panel,epd_width(),epd_height()))
        return true;
    return (panel == EPD_PANEL_EL057TR1_BWR || panel == EPD_PANEL_ED057TC1_BWY ||
            panel == EPD_PANEL_AC057TC1_7C || panel == EPD_PANEL_583_BWR ||
            panel == EPD_PANEL_WS_583_BWR || panel == EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW ||
            panel == EPD_PANEL_HINK_E0583A51_BW || panel == EPD_PANEL_EL057TD1_BW) &&
           weather_layout_supported(epd_width(), epd_height());
}

static esp_err_t render_weather(unsigned epoch)
{
    weather_config_t cfg_local;
    weather_data_t data;
    weather_temp_history_store_t history;
    weather_display_snapshot(&cfg_local, &data, &history);
    if (!data.valid) return ESP_ERR_INVALID_STATE;

    const weather_temp_history_store_t *matching_history =
        weather_history_source_matches(&history, &cfg_local) ? &history : NULL;

    fb_t *fb = fb_create();
    if (!fb) {
        ESP_LOGE(TAG, "fb_create failed");
        return ESP_ERR_NO_MEM;
    }

    const int W = fb->width;
    const int H = fb->height;
    const bool weather_583 = ((W == 600 || W == 648) && H >= 430);
    const bool xl = ui_layout_is_xl(fb);
    const bool weather_e6 = ui_layout_is_e6_37(fb);
    const int MX = xl ? 42 : (weather_e6 ? 34 : W * 30 / 648);
    const bool big = ui_layout_is_wide(fb);
    const int sc = weather_583 ? 2 : ui_scale_for(fb);

    struct tm tm;
    bool time_ok = time_sync_get_local_relaxed(&tm);
    char date_str[32];
    if (time_ok) {
        snprintf(date_str, sizeof(date_str), "%04d/%02d/%02d",
                 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    } else {
        snprintf(date_str, sizeof(date_str), "--/--/--");
    }

    char weekday_str[32];
    if (time_ok) {
        static const char *const weekdays[] = {
            "星期日", "星期一", "星期二", "星期三",
            "星期四", "星期五", "星期六"
        };
        int wday = tm.tm_wday;
        if (wday < 0 || wday > 6)
            wday = 0;
        snprintf(weekday_str, sizeof(weekday_str), "%s", weekdays[wday]);
    } else {
        weekday_str[0] = '\0';
    }

    char right[128];
    if (cfg_local.city_name[0]) {
        snprintf(right, sizeof(right), "%s  %s", cfg_local.city_name, date_str);
    } else if (weekday_str[0]) {
        snprintf(right, sizeof(right), "%s  %s", weekday_str, date_str);
    } else {
        snprintf(right, sizeof(right), "%s", date_str);
    }

    if (weather_style_supported() && weather_layout_supported(W, H)) {
        weather_layout_trend_t trend = {0};
        if (cfg_local.style == WEATHER_STYLE_TREND) {
            trend.count = weather_history_collect_recent(matching_history, trend.temp, trend.time, 24);
            trend.history = trend.count >= WEATHER_TEMP_HISTORY_MIN_POINTS;
            if (!trend.history) {
                trend.count = data.hourly_count;
                if (trend.count < 0) trend.count = 0;
                if (trend.count > 24) trend.count = 24;
                for (int i = 0; i < trend.count; ++i) {
                    trend.temp[i] = data.hourly[i].temp;
                    snprintf(trend.time[i], sizeof(trend.time[i]), "%.5s", data.hourly[i].time);
                }
            }
        }
        weather_config_t display_cfg = cfg_local;
        display_cfg.refresh_min = weather_effective_refresh_min(&cfg_local, NULL);
        weather_layout_draw(fb, &display_cfg, &data, time_ok ? &tm : NULL, &trend);
    } else {
    ui_draw_page_frame_for(fb, UI_COLOR_PAGE_WEATHER,
                           UI_FRAME_RED_ACCENT | UI_FRAME_THIN);
    ui_draw_header_for(fb, UI_COLOR_PAGE_WEATHER, "天气", right, true);

    if (weather_583) {
        draw_weather_583_page(fb, W, H, MX, &cfg_local, &data, matching_history);
    } else if (big && W >= 760 && H >= 430) {
        const int content_x = MX;
        const int content_w = W - 2 * MX;
        const int gap = xl ? 12 : 8;
        const int body_top = 28 * sc;
        const int body_bottom = H - 27 * sc;
        const int top_h = xl ? 190 : (weather_e6 ? 168 : 158);

        const int current_w = content_w * (xl ? 58 : 60) / 100;
        const int metric_w = content_w - current_w - gap;
        const int current_x = content_x;
        const int metric_x = current_x + current_w + gap;

        draw_current_weather_card(fb, current_x, body_top, current_w, top_h,
                                  &cfg_local, &data);
        draw_metric_deck(fb, metric_x, body_top, metric_w, top_h,
                         &data.now);

        int forecast_y = body_top + top_h + gap;
        int forecast_h = xl ? 116 : (weather_e6 ? 98 : 92);
        draw_forecast_orbit(fb, content_x, forecast_y, content_w, forecast_h,
                            &data);

        int trend_y = forecast_y + forecast_h + gap;
        int trend_h = body_bottom - trend_y;
        if (trend_h > 0)
            draw_temp_corridor(fb, content_x, trend_y, content_w, trend_h,
                               &data, matching_history);
    } else {
        (void)sc;
        (void)big;
        draw_compact_weather_page(fb, W, H, MX, &data);
    }

    char footer_left[80];
    snprintf(footer_left, sizeof(footer_left), "气象  %s",
             weather_footer_tip(&data));
    ui_draw_footer(fb, footer_left, data.update_time);
    }

    weather_config_t latest;
    weather_config_snapshot(&latest);
    if (!weather_source_matches(&cfg_local, &latest) ||
        !display_policy_epoch_is_current(epoch)) {
        fb_destroy(fb);
        ESP_LOGI(TAG, "Weather display skipped: stale request");
        return ESP_ERR_INVALID_STATE;
    }

    if (!epd_is_ready()) {
        fb_destroy(fb);
        ESP_LOGW(TAG, "Weather frame ready but EPD not ready, skip refresh");
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t disp_err = epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, epoch);
    if (disp_err == ESP_OK && !display_policy_epoch_is_current(epoch)) {
        ESP_LOGI(TAG, "Weather refresh completed but was superseded");
        return ESP_ERR_INVALID_STATE;
    }
    if (disp_err == ESP_OK) {
        scheduler_notify_manual_show();
        ESP_LOGI(TAG, "Weather displayed on EPD");
    } else {
        ESP_LOGE(TAG, "Weather display failed: %s", esp_err_to_name(disp_err));
    }
    return disp_err;
}

/* fetch + display */

static esp_err_t weather_fetch_open_meteo_data(weather_config_t *cfg, bool full_page,
        weather_data_t *data, weather_temp_history_store_t *history, bool *history_changed)
{
    char url[512];

    if (!weather_location_is_latlon(cfg->location)) {
        char city_enc[192];
        if (!weather_url_encode(cfg->city_name, city_enc, sizeof(city_enc))) {
            ESP_LOGE(TAG, "city name too long for geocoding URL");
            return ESP_ERR_INVALID_ARG;
        }
        snprintf(url, sizeof(url),
                 "https://geocoding-api.open-meteo.com/v1/search?"
                 "name=%s&count=1&language=zh&format=json",
                 city_enc);
        char *resp = http_get(url);
        if (!resp)
            return ESP_FAIL;
        char requested_city[sizeof(cfg->city_name)];
        snprintf(requested_city, sizeof(requested_city), "%s", cfg->city_name);
        bool ok = parse_open_meteo_geocode(resp, cfg);
        free(resp);
        if (!ok) {
            ESP_LOGE(TAG, "geocode failed for city=%s", cfg->city_name);
            return ESP_FAIL;
        }
        weather_cache_geocode_result(cfg, requested_city);

        /* Let the first TLS connection fully tear down in tcpip before opening the second. */
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    double lat = 0;
    double lon = 0;
    if (sscanf(cfg->location, "%lf,%lf", &lat, &lon) != 2) {
        ESP_LOGE(TAG, "invalid Open-Meteo location cache: %s", cfg->location);
        return ESP_FAIL;
    }

    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?"
             "latitude=%.5f&longitude=%.5f"
             "&current=temperature_2m,relative_humidity_2m,apparent_temperature,"
             "pressure_msl,weather_code,wind_direction_10m,wind_speed_10m"
             "&hourly=temperature_2m,weather_code"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min"
             "&forecast_days=3&timezone=auto",
             lat, lon);
    char *resp = http_get(url);
    if (!resp)
        return ESP_FAIL;
    bool ok = parse_open_meteo_forecast(resp, data);
    free(resp);
    if (!ok) {
        ESP_LOGE(TAG, "parse_open_meteo_forecast failed, aborting");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Current: %d\xc2\xb0" "C, %s, icon=%d",
             data->now.temp, data->now.text, data->now.icon);

    *history_changed = weather_history_note_current(history, cfg, data->now.temp);
    bool need_hourly = full_page && !weather_history_has_enough(history);
    if (full_page && !need_hourly)
        ESP_LOGI(TAG, "Hourly forecast skipped; using saved temp history");
    if (need_hourly && data->hourly_count <= 0)
        ESP_LOGW(TAG, "Hourly forecast unavailable, trend falls back to daily range");

    return ESP_OK;
}

static bool parse_qweather_location(const char *json, const char *requested, double *lat, double *lon)
{
    cJSON *root=cJSON_Parse(json),*locations=cJSON_GetObjectItemCaseSensitive(root,"location");
    const char *code=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"code"));
    bool found=false;
    if (code && !strcmp(code,"200") && cJSON_IsArray(locations)) {
        for(int i=0;i<cJSON_GetArraySize(locations)&&i<20;i++) {
            cJSON *item=cJSON_GetArrayItem(locations,i);
            const char *id=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item,"id"));
            if (id && !strcmp(id,requested) && weather_number(cJSON_GetObjectItemCaseSensitive(item,"lat"),lat) &&
                weather_number(cJSON_GetObjectItemCaseSensitive(item,"lon"),lon) && *lat>=-90 && *lat<=90 && *lon>=-180 && *lon<=180) {found=true;break;}
        }
    }
    cJSON_Delete(root);return found;
}

static bool weather_cache_qweather_location(const weather_config_t *requested, const weather_config_t *resolved)
{
    if(nvs_config_lock()!=ESP_OK)return false;
    weather_config_t current;weather_config_snapshot(&current);
    bool same=weather_config_equal(&current,requested);
    if(same && nvs_save_snapshot(resolved)==ESP_OK) {
        portENTER_CRITICAL(&s_cfg_mux);s_cfg=*resolved;portEXIT_CRITICAL(&s_cfg_mux);
    } else same=false;
    nvs_config_unlock();return same;
}

static esp_err_t weather_fetch_qweather_data(weather_config_t *cfg, bool full_page,
        weather_data_t *data, weather_temp_history_store_t *history, bool *history_changed)
{
    char url[512],host[sizeof(cfg->api_host)];double lat,lon;
    if(!weather_config_strings_valid(cfg) || !cfg->api_key[0])return ESP_ERR_INVALID_ARG;
    memcpy(host,cfg->api_host,sizeof(host));
    if(!weather_normalize_qweather_host(host,sizeof(host)))return ESP_ERR_INVALID_ARG;
    if(!weather_parse_coordinates(cfg->location,true,&lat,&lon)) {
        if(!weather_location_id_valid(cfg->location))return ESP_ERR_INVALID_ARG;
        weather_config_t requested=*cfg;
        snprintf(url,sizeof(url),"https://%s/geo/v2/city/lookup?location=%s&number=20&lang=zh",host,cfg->location);
        char *lookup=weather_http_get(url,cfg->api_key,WEATHER_HTTP_TIMEOUT_MS,1,NULL);
        if(!lookup)return ESP_FAIL;
        bool ok=parse_qweather_location(lookup,cfg->location,&lat,&lon);free(lookup);
        if(!ok)return ESP_ERR_NOT_FOUND;
        snprintf(cfg->location,sizeof(cfg->location),"%.5f,%.5f",lon,lat);
        if(!weather_cache_qweather_location(&requested,cfg))return ESP_ERR_INVALID_STATE;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    snprintf(url,sizeof(url),"https://%s/weather/v1/current/%.2f/%.2f?localTime=true&lang=zh",host,lat,lon);
    char *resp=weather_http_get(url,cfg->api_key,WEATHER_HTTP_TIMEOUT_MS,WEATHER_HTTP_RETRIES,NULL);
    if(!resp)return ESP_FAIL;
    bool ok=parse_qweather_now(resp, data);free(resp);if(!ok)return ESP_FAIL;
    vTaskDelay(pdMS_TO_TICKS(100));
    snprintf(url,sizeof(url),"https://%s/weather/v1/daily/%.2f/%.2f?days=3&localTime=true&lang=zh",host,lat,lon);
    resp=weather_http_get(url,cfg->api_key,WEATHER_HTTP_TIMEOUT_MS,WEATHER_HTTP_RETRIES,NULL);
    if(resp){parse_qweather_daily(resp, data);free(resp);}
    *history_changed = weather_history_note_current(history, cfg, data->now.temp);
    if(full_page && (epd_get_panel()==EPD_PANEL_REF_UC8176_42_BW || !weather_history_has_enough(history))) {
        vTaskDelay(pdMS_TO_TICKS(100));
        snprintf(url,sizeof(url),"https://%s/weather/v1/hourly/%.2f/%.2f?hours=24&localTime=true&lang=zh",host,lat,lon);
        resp=weather_http_get(url,cfg->api_key,WEATHER_HTTP_TIMEOUT_MS,WEATHER_HTTP_RETRIES,NULL);
        if(resp){parse_qweather_hourly(resp, data);free(resp);}
    }
    return ESP_OK;
}

esp_err_t weather_lookup_locations_ex(const weather_config_t *cfg, const char *query,
                                      const char *adm, char **json, int *upstream_status,
                                      const char **problem_code)
{
    if(problem_code)*problem_code=NULL;
    if(!cfg || !query || !*query || strlen(query)>96 || (adm && strlen(adm)>96) || !json || !weather_config_strings_valid(cfg))return ESP_ERR_INVALID_ARG;
    *json=NULL;if(upstream_status)*upstream_status=0;
    char query_encoded[289],adm_encoded[289],url[768];weather_config_t local=*cfg;
    if(!weather_url_encode(query,query_encoded,sizeof(query_encoded)) || !weather_url_encode(adm?adm:"",adm_encoded,sizeof(adm_encoded)))return ESP_ERR_INVALID_ARG;
    bool qw=local.provider==WEATHER_PROVIDER_QWEATHER;
    if(qw) {
        if(!local.api_key[0] || !weather_normalize_qweather_host(local.api_host,sizeof(local.api_host)))return ESP_ERR_INVALID_ARG;
        snprintf(url,sizeof(url),"https://%s/geo/v2/city/lookup?location=%s&adm=%s%s&number=20&lang=zh",local.api_host,query_encoded,adm_encoded,adm&&*adm?"&range=cn":"");
    } else {
        /* Open-Meteo accepts admin1 only as a comma qualifier in name. Preserve
         * an explicit qualifier supplied by the user instead of adding a second. */
        bool append_admin=adm && *adm && !strchr(query,',');
        if(append_admin) {
            /* GeoNames indexes mainland provinces as e.g. 广东/四川, while the
             * local administrative directory uses 广东省/四川省. This changes
             * only the admin1 label, never the user's city/district search text. */
            char admin1[97];snprintf(admin1,sizeof(admin1),"%s",adm);
            static const char *const provinces[]={"安徽省","福建省","甘肃省","广东省","贵州省","海南省","河北省",
                "黑龙江省","河南省","湖北省","湖南省","江苏省","江西省","吉林省","辽宁省","青海省","山东省",
                "山西省","陕西省","四川省","云南省","浙江省"};
            for(size_t i=0;i<sizeof(provinces)/sizeof(provinces[0]);i++)
                if(!strcmp(admin1,provinces[i])){admin1[strlen(admin1)-strlen("省")]=0;break;}
            static const struct {const char *full;const char *short_name;} autonomous[]={
                {"内蒙古自治区","内蒙古"},{"广西壮族自治区","广西"},{"西藏自治区","西藏"},
                {"宁夏回族自治区","宁夏"},{"新疆维吾尔自治区","新疆"}};
            for(size_t i=0;i<sizeof(autonomous)/sizeof(autonomous[0]);i++)
                if(!strcmp(admin1,autonomous[i].full)){snprintf(admin1,sizeof(admin1),"%s",autonomous[i].short_name);break;}
            if(!weather_url_encode(admin1,adm_encoded,sizeof(adm_encoded)))return ESP_ERR_INVALID_ARG;
        }
        snprintf(url,sizeof(url),"https://geocoding-api.open-meteo.com/v1/search?name=%s%s%s&count=20&language=zh&format=json%s",
                 query_encoded,append_admin?"%2C%20":"",append_admin?adm_encoded:"",adm&&*adm?"&countryCode=CN":"");
    }
    /* Reuse the weather TLS mutex; a search must not overlap the scheduled fetch. */
    if(!s_fetch_mutex || xSemaphoreTake(s_fetch_mutex,pdMS_TO_TICKS(100))!=pdTRUE)return ESP_ERR_INVALID_STATE;
    const int64_t deadline=esp_timer_get_time()+8000000;
    char *response=NULL;esp_err_t transport_error=ESP_FAIL;int status=0;
    for(int attempt=0;attempt<2;attempt++){
        int64_t remaining=(deadline-esp_timer_get_time())/1000;
        if(remaining<=0){transport_error=ESP_ERR_TIMEOUT;break;}
        response=weather_http_get_result(url,qw?local.api_key:NULL,(int)remaining,1,&status,&transport_error,qw);
        if(upstream_status)*upstream_status=status;
        bool temporary=(status==0||(status>=500&&status<=599))&&transport_error!=ESP_ERR_NO_MEM&&transport_error!=ESP_ERR_INVALID_SIZE;
        if(response||!temporary||attempt==1||deadline-esp_timer_get_time()<=1200000)break;
        /* One retry shares the lookup budget; never retry credential/rate/parameter errors. */
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    xSemaphoreGive(s_fetch_mutex);
    if(!response){
        if(esp_timer_get_time()>=deadline)transport_error=ESP_ERR_TIMEOUT;
        if(qw && status==403)ESP_LOGW(TAG,"QWeather location rejected: http=403 reason=unknown");
        ESP_LOGW(TAG,"Location lookup failed: provider=%s upstream=%d err=%s",qw?"qweather":"open_meteo",status,esp_err_to_name(transport_error));
        return transport_error==ESP_OK?ESP_FAIL:transport_error;
    }
    /* cJSON cannot preserve U+0000 inside a string. Refuse a 403 diagnostic
     * containing that escape rather than matching a truncated type URI. */
    bool strict_problem=qw && status==403;
    cJSON *root=(strict_problem && strstr(response,"\\u0000"))?NULL:
        cJSON_ParseWithOpts(response,NULL,strict_problem);
    free(response);
    if(qw && status==403) {
        /* Emit only our own static vocabulary, never the provider's title,
         * detail or type. The diagnostic belongs to this call, not global state. */
        const char *reason=NULL;
        cJSON *problem=cJSON_GetObjectItemCaseSensitive(root,"error");
        cJSON *problem_status=cJSON_GetObjectItemCaseSensitive(problem,"status");
        const char *type=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(problem,"type"));
        const char *prefix="https://dev.qweather.com/docs/resource/error-code/#";
        if(cJSON_IsObject(root) && cJSON_IsObject(problem) && cJSON_IsNumber(problem_status) &&
           problem_status->valuedouble==403 && type && !strncmp(type,prefix,strlen(prefix))) {
            static const struct {const char *type;const char *code;} allowed[]={
                {"no-credit","qweather_no_credit"},{"overdue","qweather_overdue"},
                {"security-restriction","qweather_security_restriction"},{"invalid-host","qweather_invalid_host"},
                {"account-suspension","qweather_account_suspension"},{"deprecated","qweather_deprecated"},
                {"forbidden","qweather_forbidden"}};
            for(size_t i=0;i<sizeof(allowed)/sizeof(allowed[0]);i++)
                if(!strcmp(type+strlen(prefix),allowed[i].type)){reason=allowed[i].code;break;}
        }
        if(problem_code)*problem_code=reason;
        ESP_LOGW(TAG,"QWeather location rejected: http=403 reason=%s",reason?reason:"unknown");
        cJSON_Delete(root);return ESP_FAIL;
    }
    if(!cJSON_IsObject(root)){cJSON_Delete(root);return ESP_FAIL;}
    bool no_results=false;
    if(qw) {
        /* New QWeather errors use HTTP status + a problem document. A missing
         * location is a successful empty search; other HTTP 400 errors are not. */
        if(status==400) {
            cJSON *problem=cJSON_GetObjectItemCaseSensitive(root,"error");
            const char *type=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(problem,"type"));
            cJSON *problem_status=cJSON_GetObjectItemCaseSensitive(problem,"status");
            no_results=cJSON_IsObject(problem) && cJSON_IsNumber(problem_status) && problem_status->valuedouble==400 &&
                type && !strcmp(type,"https://dev.qweather.com/docs/resource/error-code/#no-such-location");
            if(!no_results){cJSON_Delete(root);return ESP_FAIL;}
        } else {
            const char *code=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"code"));
            if(!code || (strcmp(code,"200") && strcmp(code,"204") && strcmp(code,"404"))) {
                /* Preserve the legacy GeoAPI business code for safe HTTP diagnostics.
                 * Unknown/malformed codes remain an invalid response (HTTP 200). */
                if(upstream_status && code && (!strcmp(code,"400") || !strcmp(code,"401") || !strcmp(code,"402") ||
                    !strcmp(code,"403") || !strcmp(code,"429") || !strcmp(code,"500"))) *upstream_status=atoi(code);
                cJSON_Delete(root);return ESP_FAIL;
            }
            no_results=!strcmp(code,"204") || !strcmp(code,"404");
        }
    }
    cJSON *items=no_results?NULL:cJSON_GetObjectItemCaseSensitive(root,qw?"location":"results");
    if(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root,"error")) ||
       (items && !cJSON_IsArray(items)) || (qw && !no_results && !items)) {cJSON_Delete(root);return ESP_FAIL;}
    cJSON *result=cJSON_CreateObject(),*list=cJSON_CreateArray();
    if(!result || !list){cJSON_Delete(root);cJSON_Delete(result);cJSON_Delete(list);return ESP_ERR_NO_MEM;}
    cJSON_AddBoolToObject(result,"ok",true);cJSON_AddItemToObject(result,"items",list);
    for(int i=0;i<cJSON_GetArraySize(items)&&i<20;i++) {
        cJSON *item=cJSON_GetArrayItem(items,i);double lat,lon;
        const char *name=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item,"name"));
        if(!name || !*name || !weather_number(cJSON_GetObjectItemCaseSensitive(item,qw?"lat":"latitude"),&lat) ||
           !weather_number(cJSON_GetObjectItemCaseSensitive(item,qw?"lon":"longitude"),&lon) || lat< -90 || lat>90 || lon< -180 || lon>180)continue;
        cJSON *entry=cJSON_CreateObject();if(!entry)continue;
        cJSON_AddStringToObject(entry,"name",name);cJSON_AddNumberToObject(entry,"lat",lat);cJSON_AddNumberToObject(entry,"lon",lon);
        const char *keys[]={"id","adm1","adm2","country","timezone"};
        const char *qw_keys[]={"id","adm1","adm2","country","tz"};
        const char *om_keys[]={"id","admin1","admin2","country","timezone"};
        for(int k=0;k<5;k++) {
            cJSON *field=cJSON_GetObjectItemCaseSensitive(item,qw?qw_keys[k]:om_keys[k]);
            const char *value=cJSON_GetStringValue(field);char number[32];
            if(k==0 && cJSON_IsNumber(field)){snprintf(number,sizeof(number),"%.0f",field->valuedouble);value=number;}
            cJSON_AddStringToObject(entry,keys[k],value?value:"");
        }
        cJSON_AddItemToArray(list,entry);
    }
    *json=cJSON_PrintUnformatted(result);cJSON_Delete(root);cJSON_Delete(result);
    return *json?ESP_OK:ESP_ERR_NO_MEM;
}

esp_err_t weather_lookup_locations(const weather_config_t *cfg, const char *query,
                                   const char *adm, char **json, int *upstream_status)
{
    return weather_lookup_locations_ex(cfg,query,adm,json,upstream_status,NULL);
}

/* Caller owns s_fetch_mutex. Gather into a private candidate and publish the
 * weather data, its freshness and matching history together. */
static esp_err_t weather_fetch_publish_locked(bool force_fullscreen, unsigned epoch)
{
    esp_err_t ret = ESP_OK;
    bool published = false;
    weather_config_t cfg;
    wifi_ps_type_t old_wifi_ps = WIFI_PS_MIN_MODEM;
    bool wifi_ps_changed = false;

    weather_data_t data = {0};
    weather_temp_history_store_t history;
    bool history_changed = false;
    portENTER_CRITICAL(&s_cfg_mux);
    cfg = s_cfg;
    history = s_temp_history;
    portEXIT_CRITICAL(&s_cfg_mux);
    if (!weather_config_has_api(&cfg) ||
        (force_fullscreen && !display_policy_epoch_is_current(epoch)))
        return ESP_ERR_INVALID_STATE;

    ESP_LOGI(TAG, "Fetching weather provider=%s city=%s host=%s location=%s ...",
             weather_provider_name(cfg.provider), cfg.city_name, cfg.api_host,
             cfg.location[0] ? cfg.location : "<need geocode>");
    weather_wifi_net_boost_begin(&old_wifi_ps, &wifi_ps_changed);

    bool full_page = display_policy_weather_use_full_page(force_fullscreen);

    if (weather_provider_normalize(cfg.provider) == WEATHER_PROVIDER_QWEATHER)
        ret = weather_fetch_qweather_data(&cfg, full_page, &data, &history, &history_changed);
    else
        ret = weather_fetch_open_meteo_data(&cfg, full_page, &data, &history, &history_changed);
    weather_wifi_net_boost_end(old_wifi_ps, wifi_ps_changed);
    if (ret != ESP_OK)
        return ret;

    /* update time */
    time_sync_get_str(data.update_time, sizeof(data.update_time));
    if (strlen(data.update_time) > 5) {
        /* truncate to HH:MM */
        char *sp = strchr(data.update_time, ' ');
        if (sp) {
            memmove(data.update_time, sp + 1, strlen(sp + 1) + 1);
            if (strlen(data.update_time) > 5)
                data.update_time[5] = '\0';
        }
    }

    data.valid = true;
    int64_t fetched_us = esp_timer_get_time();
    portENTER_CRITICAL(&s_cfg_mux);
    if (weather_source_matches(&cfg, &s_cfg)) {
        weather_cache_publish(&cfg, &data, fetched_us);
        s_temp_history = history;
        published = true;
    }
    portEXIT_CRITICAL(&s_cfg_mux);
    if (!published)
        return ESP_ERR_INVALID_STATE;
    if (history_changed) {
        esp_err_t history_err = weather_history_save(&history);
        if (history_err != ESP_OK)
            ESP_LOGW(TAG, "Temp history save failed: %s", esp_err_to_name(history_err));
    }
    return ESP_OK;
}

static esp_err_t weather_fetch_and_display_impl(bool force_fullscreen,
                                                bool begin_new_manual_epoch,
                                                unsigned requested_epoch,
                                                bool allow_quick_refresh_fetch)
{
    unsigned epoch = requested_epoch ? requested_epoch : display_mode_render_epoch();
    weather_config_t cfg;
    weather_config_snapshot(&cfg);
    if (!weather_config_has_api(&cfg)) {
        ESP_LOGW(TAG, "Weather provider=%s not configured",
                 weather_provider_name(cfg.provider));
        return ESP_ERR_INVALID_STATE;
    }

    /* Avoid background weather HTTPS while another display owner is active. */
    if (!allow_quick_refresh_fetch &&
        !display_policy_weather_may_network_fetch(force_fullscreen)) {
        ESP_LOGI(TAG, "Weather auto fetch skipped by display policy");
        return ESP_OK;
    }

    display_request_token_t request_token = {0};
    bool owns_request = force_fullscreen && begin_new_manual_epoch;
    if (owns_request) {
        request_token = display_policy_begin_request(DISPLAY_MODE_WEATHER,
                                                     EPD_REFRESH_FULL);
        epoch = request_token.epoch;
    }

    /* Keep weather HTTPS serialized across the worker, startup and web callers. */
    if (!s_fetch_mutex) {
        if (owns_request)
            (void)display_policy_finish_request(&request_token,
                                                ESP_ERR_INVALID_STATE, true);
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_fetch_mutex, pdMS_TO_TICKS(120000)) != pdTRUE) {
        ESP_LOGW(TAG, "Weather fetch already in progress, skipped");
        if (owns_request)
            (void)display_policy_finish_request(&request_token,
                                                ESP_ERR_TIMEOUT, true);
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t ret = weather_fetch_publish_locked(force_fullscreen, epoch);
    xSemaphoreGive(s_fetch_mutex);
    bool notify_clock = false;
    if (ret != ESP_OK)
        goto finish;

    if (force_fullscreen) {
        if (display_policy_epoch_is_current(epoch))
            ret = render_weather(epoch);
        else
            ret = ESP_ERR_INVALID_STATE;
    } else if (!allow_quick_refresh_fetch &&
               display_policy_try_begin_background(DISPLAY_MODE_WEATHER, epoch,
                                                     EPD_REFRESH_FULL, &request_token)) {
        owns_request = true;
        ret = render_weather(request_token.epoch);
    } else {
        notify_clock = true;
    }

finish:
    if (ret == ESP_OK && notify_clock)
        clock_display_notify_weather_data();
    if (owns_request &&
        !display_policy_finish_request(&request_token, ret, true))
        return ESP_ERR_INVALID_STATE;
    return ret;
}

esp_err_t weather_fetch_and_display(bool force_fullscreen)
{
    return weather_fetch_and_display_impl(force_fullscreen, force_fullscreen, 0, false);
}

#include "weather_jobs.inc"

void weather_request_embedded_refresh(void)
{
    if (!weather_embedded_target_active())
        return;
    if (!display_policy_weather_may_network_fetch(false))
        return;
    weather_config_t cfg;
    weather_config_snapshot(&cfg);
    if (!weather_config_has_api(&cfg))
        return;
    if (weather_try_notify_from_fresh_cache(&cfg))
        return;
    if (s_event)
        xEventGroupSetBits(s_event, BIT_EMBED_REQUEST);
}

void weather_notify_slideshow_stopped(void)
{
    weather_request_embedded_refresh();
}

void weather_skip_initial_task_fetch_once(void)
{
    atomic_store(&s_skip_initial_task_fetch, true);
}

void weather_skip_initial_task_fetch_cancel(void)
{
    atomic_store(&s_skip_initial_task_fetch, false);
}

void weather_set_quick_refresh_network_allowed(bool allowed)
{
    atomic_store(&s_quick_refresh_network_allowed, allowed);
}

/* One event-group wake can carry several independent intents. Handle every
 * returned request bit before starting another wait with clear-on-exit. */
static void weather_process_requests(EventBits_t bits)
{
    if (bits & BIT_FULLPAGE_REQUEST)
        weather_job_run(&s_fullpage_job);
    if (bits & BIT_CACHE_REQUEST)
        weather_job_run(&s_cache_job);

    weather_config_t cfg;
    weather_config_snapshot(&cfg);
    if (!atomic_load(&s_quick_refresh_network_allowed) || !weather_config_has_api(&cfg))
        return;

    if ((bits & BIT_CFG_CHANGED) && cfg.enabled) {
        weather_fetch_and_display(false);
    } else if ((bits & BIT_EMBED_REQUEST) && weather_embedded_target_active() &&
               wifi_manager_sta_connected() &&
               !weather_try_notify_from_fresh_cache(&cfg)) {
        weather_fetch_and_display(false);
    } else if (!bits && cfg.enabled) {
        weather_fetch_and_display(false);
    }
}

static void weather_task(void *arg)
{
    ESP_LOGI(TAG, "Weather task running");

    /* Explicit boot cache jobs already check connectivity. Only the
     * independent initial poll needs the old networking grace period. */
    if (!atomic_exchange(&s_skip_initial_task_fetch, false)) {
        vTaskDelay(pdMS_TO_TICKS(2500));
        weather_process_requests(0);
    }

    for (;;) {
        weather_config_t cfg;
        weather_config_snapshot(&cfg);
        uint32_t refresh_min = weather_effective_refresh_min(&cfg, NULL);
        TickType_t wait_ticks = cfg.enabled && refresh_min
            ? pdMS_TO_TICKS(refresh_min * 60 * 1000)
            : portMAX_DELAY;
        EventBits_t bits = xEventGroupWaitBits(
            s_event, WEATHER_REQUEST_BITS, pdTRUE, pdFALSE, wait_ticks);
        weather_process_requests(bits & WEATHER_REQUEST_BITS);
    }
}

/* public API */

/* A station lease can arrive after the first clock render. Only enqueue
 * work here; the worker rechecks ownership, connectivity and freshness. */
static void weather_sta_ready(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (weather_embedded_target_active())
        xEventGroupSetBits(s_event, BIT_EMBED_REQUEST);
}

esp_err_t weather_init(void)
{
    if (!weather_semantic_rules_self_test())
        return ESP_ERR_INVALID_STATE;

    s_event = xEventGroupCreate();
    if (!s_event) return ESP_ERR_NO_MEM;

    s_fetch_mutex = xSemaphoreCreateMutex();
    if (!s_fetch_mutex) {
        vEventGroupDelete(s_event);
        s_event = NULL;
        return ESP_ERR_NO_MEM;
    }

    weather_cache_reset();
    memset(&s_temp_history, 0, sizeof(s_temp_history));
    s_temp_history.version = WEATHER_TEMP_HISTORY_VERSION;
    nvs_load();

    /* HTTPS+TLS is stack-heavy; pin to CPU0 to stay close to lwIP work. */
    BaseType_t ok = xTaskCreatePinnedToCore(weather_task, "weather", 16384, NULL, 3, NULL, 0);
    if (ok != pdPASS) {
        vSemaphoreDelete(s_fetch_mutex);
        s_fetch_mutex = NULL;
        vEventGroupDelete(s_event);
        s_event = NULL;
        return ESP_ERR_NO_MEM;
    }

    /* STA-only timer wake starts this service before the network event
     * loop exists and explicitly fetches the cache before rendering. */
    if (atomic_load(&s_quick_refresh_network_allowed)) {
        esp_err_t err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                   weather_sta_ready, NULL);
        if (err != ESP_OK)
            ESP_LOGW(TAG, "Weather reconnect notification unavailable: %s", esp_err_to_name(err));
    }
    weather_config_t init_cfg;
    weather_config_snapshot(&init_cfg);
    bool low_power = false;
    uint32_t effective_refresh_min = weather_effective_refresh_min(&init_cfg, &low_power);
    ESP_LOGI(TAG, "Weather init (enabled=%d, provider=%s, city=%s, host=%s, location=%s, refresh=%lum, effective=%lum%s)",
             init_cfg.enabled, weather_provider_name(init_cfg.provider),
             init_cfg.city_name, init_cfg.api_host, init_cfg.location,
             (unsigned long)init_cfg.refresh_min,
             (unsigned long)effective_refresh_min,
             low_power ? " low-power" : "");
    return ESP_OK;
}

esp_err_t weather_get_config(weather_config_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    weather_config_snapshot(out);
    return ESP_OK;
}

esp_err_t weather_set_config_selected(const weather_config_t *cfg, bool location_selected)
{
    if (!cfg || cfg->style >= WEATHER_STYLE_COUNT || !weather_config_strings_valid(cfg) ||
        (cfg->provider!=WEATHER_PROVIDER_OPEN_METEO && cfg->provider!=WEATHER_PROVIDER_QWEATHER)) return ESP_ERR_INVALID_ARG;
    weather_config_t snap = *cfg;
    double lat,lon;
    if (snap.provider==WEATHER_PROVIDER_QWEATHER) {
        if (snap.api_host[0] && !weather_normalize_qweather_host(snap.api_host,sizeof(snap.api_host))) return ESP_ERR_INVALID_ARG;
        if (snap.location[0] && !weather_parse_coordinates(snap.location,true,&lat,&lon) && !weather_location_id_valid(snap.location)) return ESP_ERR_INVALID_ARG;
        if (snap.enabled && (!snap.api_key[0] || !snap.api_host[0] || !snap.location[0])) return ESP_ERR_INVALID_ARG;
    } else if (snap.location[0] && !weather_location_is_latlon(snap.location)) return ESP_ERR_INVALID_ARG;
    if (location_selected && !weather_parse_coordinates(snap.location,snap.provider==WEATHER_PROVIDER_QWEATHER,&lat,&lon)) return ESP_ERR_INVALID_ARG;
    snap.provider = weather_provider_normalize(snap.provider);
    snap.refresh_min = weather_normalize_refresh_min(snap.refresh_min);
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    bool changed;
    portENTER_CRITICAL(&s_cfg_mux);
    bool provider_changed = s_cfg.provider != snap.provider;
    bool city_changed = strcmp(s_cfg.city_name, snap.city_name) != 0;
    if(provider_changed && snap.provider==WEATHER_PROVIDER_QWEATHER && !location_selected && !strcmp(snap.location,s_cfg.location)) {
        portEXIT_CRITICAL(&s_cfg_mux);nvs_config_unlock();return ESP_ERR_INVALID_ARG;
    }
    if (snap.provider == WEATHER_PROVIDER_OPEN_METEO &&
        !location_selected && (provider_changed || city_changed || !weather_location_is_latlon(snap.location))) {
        snap.location[0] = '\0';
        snap.api_host[0] = '\0';
    }
    changed = !weather_config_equal(&s_cfg, &snap);
    portEXIT_CRITICAL(&s_cfg_mux);
    err = nvs_save_snapshot(&snap);
    if (err != ESP_OK) { nvs_config_unlock(); return err; }
    portENTER_CRITICAL(&s_cfg_mux);
    s_cfg = snap;
    portEXIT_CRITICAL(&s_cfg_mux);
    nvs_config_unlock();
    if (changed) {
        ESP_LOGI(TAG, "Config saved: enabled=%d, provider=%s, city=%s, host=%s, loc=%s, refresh=%lum (changed=1)",
                 snap.enabled, weather_provider_name(snap.provider),
                 snap.city_name, snap.api_host, snap.location,
                 (unsigned long)snap.refresh_min);
    } else {
        ESP_LOGI(TAG, "Config unchanged: enabled=%d, provider=%s, city=%s, host=%s, loc=%s, refresh=%lum",
                 snap.enabled, weather_provider_name(snap.provider),
                 snap.city_name, snap.api_host, snap.location,
                 (unsigned long)snap.refresh_min);
    }
    if (changed && s_event)
        xEventGroupSetBits(s_event, BIT_CFG_CHANGED);
    return ESP_OK;
}

esp_err_t weather_set_config(const weather_config_t *cfg)
{
    return weather_set_config_selected(cfg,false);
}

esp_err_t weather_display_cached(void)
{
    if (!epd_is_ready())
        return ESP_ERR_INVALID_STATE;

    unsigned epoch = display_mode_render_epoch();
    weather_config_t cfg;
    weather_data_t data;
    weather_temp_history_store_t history;
    weather_display_snapshot(&cfg, &data, &history);

    bool enough_history = weather_history_source_matches(&history, &cfg) &&
                          weather_history_has_enough(&history);
    if (data.valid && (data.hourly_count >= 3 || (enough_history && epd_get_panel()!=EPD_PANEL_REF_UC8176_42_BW) ||
                       !cfg.enabled || !weather_config_has_api(&cfg)))
        return render_weather(epoch);

    esp_err_t err = weather_request_fullscreen_fetch_wait(WEATHER_FULLSCREEN_WAIT_MS);
    if (err == ESP_OK)
        return ESP_OK;
    ESP_LOGW(TAG, "Weather fetch unavailable for display: %s", esp_err_to_name(err));
    if (data.valid)
        return render_weather(epoch);
    return render_weather_unavailable(epoch);
}

void weather_get_data_copy(weather_data_t *out)
{
    if (!out) return;
    portENTER_CRITICAL(&s_cfg_mux);
    weather_cache_read(&s_cfg, out);
    portEXIT_CRITICAL(&s_cfg_mux);
}

void weather_get_summary_copy(weather_summary_t *out)
{
    if (!out) return;
    portENTER_CRITICAL(&s_cfg_mux);
    weather_cache_summary(&s_cfg, out);
    portEXIT_CRITICAL(&s_cfg_mux);
}

int weather_data_signature(void)
{
    weather_summary_t data;
    weather_get_summary_copy(&data);
    return weather_summary_signature(&data);
}
