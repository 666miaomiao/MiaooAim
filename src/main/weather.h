#pragma once

#include "esp_err.h"
#include "fb_render.h"
#include "ui_color_theme.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef enum {
    WEATHER_PROVIDER_OPEN_METEO = 0,
    WEATHER_PROVIDER_QWEATHER   = 1,
} weather_provider_t;

typedef enum {
    WEATHER_STYLE_SIMPLE = 0,
    WEATHER_STYLE_BALANCED = 1,
    WEATHER_STYLE_TREND = 2,
    WEATHER_STYLE_COUNT
} weather_style_t;

typedef struct {
    bool     enabled;
    weather_provider_t provider;
    char     api_key[48];        /* QWeather key; preserved when Open-Meteo is active. */
    char     api_host[64];       /* QWeather host, or Open-Meteo cached timezone. */
    char     location[32];       /* QWeather "lon,lat"/legacy ID; Open-Meteo "lat,lon". */
    char     city_name[64];      /* User-entered city/display name. */
    uint32_t refresh_min;        /* 0=manual; nonzero auto mode normalizes to 30 min */
    uint32_t style;              /* Appended: legacy config_v1 prefix remains intact. */
} weather_config_t;

typedef struct {
    int  temp;
    int  feels_like;
    int  humidity;
    int  pressure;
    char text[24];               /* e.g. "多云" */
    char wind_dir[16];
    int  wind_degree;            /* 0..359, or -1 when the provider omits it. */
    int  wind_scale;
    int  icon;
} weather_now_t;

typedef struct {
    char date[12];               /* "2026-03-16" */
    int  temp_max;
    int  temp_min;
    char text_day[24];
    int  icon_day;
} weather_daily_t;

typedef struct {
    char time[6];                 /* "HH:MM" */
    int  temp;
    int  icon;
} weather_hourly_t;

typedef struct {
    weather_now_t   now;
    weather_daily_t daily[3];
    int             daily_count;
    weather_hourly_t hourly[24];
    int             hourly_count;
    char            update_time[24]; /* full strftime buf, then truncated to "HH:MM" */
    bool            valid;
} weather_data_t;

typedef struct {
    weather_now_t   now;
    weather_daily_t daily[3];
    int             daily_count;
    char            update_time[24];
    bool            valid;
} weather_summary_t;

#define WEATHER_ICON_W 24
#define WEATHER_ICON_H 24

esp_err_t weather_init(void);
esp_err_t weather_get_config(weather_config_t *out);
esp_err_t weather_set_config(const weather_config_t *cfg);
/* Explicitly selected coordinates survive a city/provider change. Layout unchanged. */
esp_err_t weather_set_config_selected(const weather_config_t *cfg, bool location_selected);
bool weather_parse_coordinates(const char *text, bool longitude_first, double *lat, double *lon);
bool weather_normalize_qweather_host(char *host, size_t capacity);
/* Returned JSON is owned by the caller. Lookup never persists configuration. */
esp_err_t weather_lookup_locations(const weather_config_t *cfg, const char *query,
                                   const char *adm, char **json, int *upstream_status);
/* Optional per-request diagnostic: NULL or a static, allowlisted provider code.
 * No provider message, credential, or caller-owned storage is returned here. */
esp_err_t weather_lookup_locations_ex(const weather_config_t *cfg, const char *query,
                                      const char *adm, char **json, int *upstream_status,
                                      const char **problem_code);
bool weather_style_supported(void);
const uint8_t *weather_icon_bitmap(int code);
const char *weather_text_localized(int code, const char *provider_text);
const char *weather_wind_dir_localized(int degree, const char *provider_text);
fb_color_t weather_icon_color_for(ui_color_page_t page, int code,
                                  const char *text, fb_color_t fallback);
void weather_draw_icon(fb_t *fb, int x, int y, int code, const char *text,
                       int target_size, ui_color_page_t page,
                       fb_color_t fallback);
/* Direct fetch is synchronous; request_* schedules the large-stack weather task. */
esp_err_t weather_fetch_and_display(bool force_fullscreen);
esp_err_t weather_request_fullscreen_fetch(void);
esp_err_t weather_request_fullscreen_fetch_wait(uint32_t timeout_ms);
esp_err_t weather_request_cache_fetch_wait(uint32_t timeout_ms);

/** Display cached weather on the EPD. Ask the weather task for data when the cache is incomplete. */
esp_err_t weather_display_cached(void);

/** Read a published weather snapshot without waiting for HTTPS or EPD. */
void weather_get_data_copy(weather_data_t *out);
void weather_get_summary_copy(weather_summary_t *out);
/* Compare the summary used for drawing with later cache updates. */
static inline int weather_summary_signature(const weather_summary_t *data)
{
    if (!data || !data->valid) return 0;
    unsigned signature = ((unsigned)data->now.temp + 100u) & 0x1FF;
    signature |= ((unsigned)data->now.icon & 0xFFF) << 9;
    signature |= ((unsigned)data->now.humidity & 0x7F) << 21;
    signature |= ((unsigned)data->daily_count & 0x7) << 28;
    return (int)signature;
}
int weather_data_signature(void);

/** 供时钟「显示天气摘要」调用：在已配置 API 时触发一次拉取（不抢整页） */
void weather_request_embedded_refresh(void);
/** The clock can use a configured provider even when the full weather page is disabled. */
bool weather_embedded_config_ready(void);

/** 轮播从开启变为关闭后调用，便于恢复时钟天气摘要的拉取 */
void weather_notify_slideshow_stopped(void);

/** 在创建 boot_wx 任务之前调用；若随后 xTaskCreate 失败，请调用 weather_skip_initial_task_fetch_cancel */
void weather_skip_initial_task_fetch_once(void);
void weather_skip_initial_task_fetch_cancel(void);
void weather_set_quick_refresh_network_allowed(bool allowed);
