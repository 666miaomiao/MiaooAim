#include "network_resources.h"
#include "http_app.h"
#include "utf8_text.h"
#include "http_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <dirent.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_random.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_spiffs.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "nvs.h"
#include "mbedtls/base64.h"

#include "epd.h"
#include "fb_render.h"
#include "font_ext.h"
#include "image_convert.h"
#include "device_identity.h"
#include "wifi_manager.h"
#include "time_sync.h"
#include "scheduler.h"
#include "weather.h"
#include "clock_display.h"
#include "display_policy.h"
#include "display_service.h"
#include "message_board.h"
#include "canvas_board.h"
#include "calendar_display.h"
#include "timetable.h"
#include "todo.h"
#include "power_mgr.h"
#include "cpu_freq_config.h"
#include "button.h"
#include "display_mode.h"
#include "countdown.h"
#include "spiffs_mount.h"
#include "battery_mon.h"
#include "device_diagnostics.h"
#include "ui_theme.h"
#include "ui_color_theme.h"
#include "welcome_config.h"
#include "cJSON.h"

static const char *TAG = "http_app";

httpd_handle_t    http_server_handle;
http_app_config_t http_app_cfg;
const char       *http_images_dir   = "/spiffs/images";
const int         http_upload_max_bytes = 2 * 1024 * 1024;

/* backward compat aliases used within this file */
#define s_server  http_server_handle
#define s_cfg     http_app_cfg
#define IMAGES_DIR http_images_dir
#define UPLOAD_MAX_BYTES http_upload_max_bytes

/* Authentication storage and handlers live in http_auth.c. */
#define EPD_REPAIR_TASK_STACK 4096
static TaskHandle_t s_epd_repair_task;
static unsigned s_epd_repair_epoch;

void http_note_user_activity(httpd_req_t *req)
{
    (void)req;
    power_mgr_reset_activity();
}

/* embedded HTML externs are in http_internal.h */

/* ── helpers ───────────────────────────────────────────────────────── */

int http_stat_size_or_neg(const char *path)
{
    struct stat st;
    if (!path) return -1;
    if (stat(path, &st) == 0) return (int)st.st_size;
    return -1;
}

static bool drain_request_body(httpd_req_t *req)
{
    return http_receive_drain(req);
}

/** EPD 未就绪时返回 JSON 503，避免 httpd 与 epd_init 并行时刷硬件 */
bool http_require_epd_ready(httpd_req_t *req)
{
    if (epd_is_ready())
        return true;
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"墨水屏正在初始化，请几秒后重试\"}");
    return false;
}

bool http_require_mode_available(httpd_req_t *req, int mode)
{
    if (display_mode_is_available(mode))
        return true;
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"功能模块初始化失败或不可用\"}");
    return false;
}

bool http_require_service_available(httpd_req_t *req, app_service_t service)
{
    if (app_service_is_available(service))
        return true;
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"功能模块初始化失败或不可用\"}");
    return false;
}

bool http_get_query_param(httpd_req_t *req, const char *key,
                          char *out, size_t out_len)
{
    int qlen = httpd_req_get_url_query_len(req);
    if (qlen <= 0 || !out || out_len == 0) return false;
    char *q = (char *)malloc((size_t)qlen + 1);
    if (!q) return false;
    if (httpd_req_get_url_query_str(req, q, (size_t)qlen + 1) != ESP_OK) {
        free(q);
        return false;
    }
    bool ok = (httpd_query_key_value(q, key, out, out_len) == ESP_OK);
    free(q);
    return ok;
}

/* ── GET / ─────────────────────────────────────────────────────────── */

static esp_err_t index_get_handler(httpd_req_t *req)
{
    return http_send_embedded_html(req, index_html_start, index_html_end);
}

static const char *http_panel_name(epd_panel_t panel)
{
    return epd_panel_name(panel);
}

/* ── GET /status ───────────────────────────────────────────────────── */

int http_busy_result_json(char *out, size_t size, unsigned epoch)
{
    if (!out || !size) return -1;
    out[0] = '\0';
    epd_busy_failure_t f;
    if (!display_policy_get_busy_failure(epoch, &f)) return 0;
    int n = snprintf(out, size,
        ",\"busy\":{\"panel\":%d,\"stage\":\"%s\",\"pin\":%d,\"level\":%d,\"idle\":%d,"
        "\"saw_busy\":%s,\"duration_ms\":%lu}",
        (int)f.panel, f.stage, f.gpio_pin, f.gpio_level, f.busy_idle,
        f.saw_busy ? "true" : "false", (unsigned long)f.duration_ms);
    if (n < 0 || (size_t)n >= size) { out[0] = '\0'; return -1; }
    return n;
}

static bool http_status_display_result(httpd_req_t *req, char *out, size_t size)
{
    if (!out || size == 0) return false;
    out[0] = '\0';
    size_t length = httpd_req_get_url_query_len(req);
    if (length == 0) return true;
    char query[256], value[12];
    if (length >= sizeof(query) || httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid status query");
        return false;
    }
    esp_err_t found = httpd_query_key_value(query, "display_epoch", value, sizeof(value));
    if (found == ESP_ERR_NOT_FOUND) {
        for (const char *p = query; *p;) {
            const char *end = strchr(p, '&');
            size_t len = end ? (size_t)(end - p) : strlen(p);
            if (len == strlen("display_epoch") && strncmp(p, "display_epoch", len) == 0)
                goto invalid;
            if (!end) break;
            p = end + 1;
        }
        return true;
    }
    uint32_t epoch = 0;
    if (found != ESP_OK || !value[0]) goto invalid;
    for (const char *p = value; *p; ++p) {
        if (*p < '0' || *p > '9') goto invalid;
        unsigned digit = (unsigned)(*p - '0');
        if (epoch > (UINT32_MAX - digit) / 10) goto invalid;
        epoch = epoch * 10 + digit;
    }
    if (!epoch) goto invalid;
    display_result_t result = display_policy_get_result(epoch);
    const char *state = result.error == ESP_ERR_NOT_FOUND ? "unavailable" :
                        result.state == DISPLAY_RESULT_PENDING ? "pending" :
                        result.state == DISPLAY_RESULT_OK ? "ok" :
                        result.state == DISPLAY_RESULT_CANCELED ? "canceled" : "error";
    char busy[192] = "";
    if (result.state == DISPLAY_RESULT_ERROR && result.error != ESP_ERR_NOT_FOUND)
        http_busy_result_json(busy, sizeof(busy), epoch);
    int written = snprintf(out, size,
        ",\"display_result\":{\"epoch\":%lu,\"state\":\"%s\",\"error\":\"%s\"%s}",
        (unsigned long)epoch, state,
        result.state == DISPLAY_RESULT_ERROR ? esp_err_to_name(result.error) : "", busy);
    if (written < 0 || (size_t)written >= size) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "display result too large");
        return false;
    }
    return true;
invalid:
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid display_epoch");
    return false;
}

/* All values are fixed driver identifiers or bounded numeric snapshots. */
static bool http_ac073_driver_json(char *out, size_t size, epd_panel_t panel,
                                    const epd_ac073_diagnostic_t *diag)
{
    if (panel != EPD_PANEL_AC073TC1_7C) {
        int n = snprintf(out, size, "null");
        return n >= 0 && (size_t)n < size;
    }
    char frame[768] = "null";
    if (diag && diag->sequence) {
        int n = snprintf(frame, sizeof(frame),
            "{\"sequence\":%u,\"bytes\":%u,\"crc32\":\"%08x\",\"frame_complete\":%s,"
            "\"result\":\"%s\",\"inks\":{\"black\":%u,\"white\":%u,\"green\":%u,\"blue\":%u,"
            "\"red\":%u,\"yellow\":%u,\"orange\":%u},\"timings_us\":{\"init\":%llu,\"pack\":%llu,"
            "\"spi\":%llu,\"power_on\":%llu,\"refresh\":%llu,\"power_off\":%llu,\"total\":%llu}}",
            (unsigned)diag->sequence, (unsigned)diag->frame_bytes, (unsigned)diag->frame_crc32,
            diag->frame_complete ? "true" : "false", esp_err_to_name(diag->result),
            (unsigned)diag->ink_pixels[0], (unsigned)diag->ink_pixels[1],
            (unsigned)diag->ink_pixels[2], (unsigned)diag->ink_pixels[3],
            (unsigned)diag->ink_pixels[4], (unsigned)diag->ink_pixels[5], (unsigned)diag->ink_pixels[6],
            (unsigned long long)diag->init_us, (unsigned long long)diag->pack_us,
            (unsigned long long)diag->spi_us, (unsigned long long)diag->power_on_us,
            (unsigned long long)diag->refresh_us, (unsigned long long)diag->power_off_us,
            (unsigned long long)diag->total_us);
        if (n < 0 || (size_t)n >= sizeof(frame)) return false;
    }
    int n = snprintf(out, size,
        "{\"id\":\"%s\",\"experimental\":%s,\"transport\":\"%s\",\"spi_hz\":%u,\"last_frame\":%s}",
        epd_ac073_driver_id(), epd_ac073_driver_experimental() ? "true" : "false",
        epd_ac073_transport_id(), epd_ac073_spi_hz(), frame);
    return n >= 0 && (size_t)n < size;
}

static esp_err_t status_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    char display_json[384];
    if (!http_status_display_result(req, display_json, sizeof(display_json))) return ESP_OK;

    const esp_app_desc_t *desc = esp_app_get_description();
    const esp_partition_t *running = esp_ota_get_running_partition();
    const int upload_sz = http_stat_size_or_neg(s_cfg.upload_path);
    const int raw_sz    = http_stat_size_or_neg("/spiffs/image.bin");

    size_t total = 0, used = 0;
    bool spiffs_ok = spiffs_mount_is_mounted() &&
                     esp_spiffs_info("spiffs", &total, &used) == ESP_OK;

    char time_str[32] = "";
    time_sync_get_str(time_str, sizeof(time_str));

    battery_status_t bat;
    battery_mon_get_status(&bat);

    weather_config_t wx_cfg = {0};
    weather_summary_t wx_sum = {0};
    weather_get_config(&wx_cfg);
    weather_get_summary_copy(&wx_sum);

    int current_mode = button_get_current_mode();
    const char *mode_name = display_mode_name(current_mode);
    const char *mode_label = display_mode_label(current_mode);
    epd_panel_t panel = epd_get_panel();

    char esc_version[40];
    char esc_idf[64];
    char esc_running[24];
    char esc_mode_name[24];
    char esc_mode_label[32];
    char esc_panel[80];
    char esc_city[48];
    char esc_wx_text[32];
    char esc_wx_update[32];

    json_escape(esc_version, sizeof(esc_version), desc ? desc->version : "");
    json_escape(esc_idf, sizeof(esc_idf), desc ? desc->idf_ver : "");
    json_escape(esc_running, sizeof(esc_running), running ? running->label : "unknown");
    json_escape(esc_mode_name, sizeof(esc_mode_name), mode_name ? mode_name : "");
    json_escape(esc_mode_label, sizeof(esc_mode_label), mode_label ? mode_label : "");
    json_escape(esc_panel, sizeof(esc_panel), http_panel_name(panel));
    json_escape(esc_city, sizeof(esc_city),
                wx_cfg.city_name[0] ? wx_cfg.city_name : wx_cfg.location);
    json_escape(esc_wx_text, sizeof(esc_wx_text), wx_sum.valid ? wx_sum.now.text : "");
    json_escape(esc_wx_update, sizeof(esc_wx_update), wx_sum.valid ? wx_sum.update_time : "");

    bool wx_configured = wx_cfg.city_name[0] != '\0';
    epd_image_profile_t image_profile;
    char image_json[256] = "null";
    if (epd_panel_image_profile(panel, &image_profile)) {
        const char *inks = strcmp(image_profile.color_type, "e7") == 0
            ? "\"black\",\"white\",\"red\",\"yellow\",\"blue\",\"green\",\"orange\""
            : strcmp(image_profile.color_type, "e6") == 0
            ? "\"black\",\"white\",\"red\",\"yellow\",\"blue\",\"green\""
            : image_profile.has_yellow
                ? (image_profile.has_red ? "\"black\",\"white\",\"red\",\"yellow\""
                                         : "\"black\",\"white\",\"yellow\"")
                : image_profile.has_red ? "\"black\",\"white\",\"red\"" : "\"black\",\"white\"";
        snprintf(image_json, sizeof(image_json),
                 "{\"id\":\"%s\",\"color_type\":\"%s\",\"inks\":[%s]%s}",
                 image_profile.id, image_profile.color_type, inks,
                 epd_panel_supports_photo_gray16(panel) ? ",\"photo_gray_levels\":16" :
                 epd_supports_bwr42_trial(panel) ? ",\"bwr_photo_version\":2,\"bwr_photo_v1\":true" :
                 epd_supports_jd37_tone16(panel) ? ",\"jd37_tone16\":true" :
                 panel==EPD_PANEL_HINK_E0583A51_BW ? ",\"photo_gray_levels\":16,\"photo_gray_version\":2,\"photo_low_grain\":true" : "");
    }
    epd_ac073_diagnostic_t diag;
    bool have_diag = epd_ac073_diagnostic_get(&diag);
    char driver_json[1024];
    if (!http_ac073_driver_json(driver_json, sizeof(driver_json), panel, have_diag ? &diag : NULL))
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "driver status too large");
    network_resource_stats_t network = network_resources_stats();
    char json[4096];
    int json_len = snprintf(json, sizeof(json),
             "{\"version\":\"%s\",\"idf\":\"%s\",\"build_date\":\"%s\",\"build_time\":\"%s\","
             "\"running\":\"%s\","
             "\"upload_path\":\"%s\",\"upload_bytes\":%d,"
             "\"raw_path\":\"/spiffs/image.bin\",\"raw_bytes\":%d,"
             "\"spiffs_ok\":%s,\"spiffs_total\":%u,\"spiffs_used\":%u,\"upload_workspace_bytes\":%u,"
             "\"time\":\"%s\",\"time_synced\":%s,"
             "\"current_mode\":%d,\"current_mode_name\":\"%s\","
             "\"current_mode_label\":\"%s\",\"active_mode\":%d,"
             "\"panel\":%d,\"panel_name\":\"%s\",\"panel_width\":%d,"
             "\"panel_height\":%d,\"panel_has_red\":%s,\"panel_has_yellow\":%s,"
             "\"image_profile\":%s,"
             "\"epd_driver\":%s,"
             "\"busy_idle\":%d,\"epd_ready\":%s,"
             "\"free_heap\":%u,\"min_free_heap\":%u,"
             "\"internal_free\":%u,\"psram_free\":%u,"
             "\"socket_limit\":%u,\"http_client_limit\":%u,\"tls_psram_preferred\":%s,"
             "\"tls_psram_allocations\":%u,\"tls_internal_fallbacks\":%u,\"tls_allocation_failures\":%u,"
             "\"battery_pct\":%u,\"battery_valid\":%s,\"charging\":%s,"
             "\"battery_adc\":%d,\"battery_mv\":%d,"
             "\"weather_enabled\":%s,\"weather_configured\":%s,"
             "\"weather_city\":\"%s\",\"weather_refresh_min\":%lu,"
             "\"weather_valid\":%s,\"weather_temp\":%d,"
             "\"weather_text\":\"%s\",\"weather_icon\":%d,"
             "\"weather_update\":\"%s\"%s}",
             esc_version, esc_idf,
             desc ? desc->date : "", desc ? desc->time : "",
             esc_running,
             s_cfg.upload_path, upload_sz, raw_sz,
             spiffs_ok ? "true" : "false", (unsigned)total, (unsigned)used, (unsigned)gallery_upload_workspace_bytes(),
             time_str, time_sync_is_synced() ? "true" : "false",
             current_mode, esc_mode_name, esc_mode_label, display_mode_active(),
             (int)panel, esc_panel, epd_width(), epd_height(),
              epd_has_red() ? "true" : "false",
              epd_has_yellow() ? "true" : "false",
              image_json,
              driver_json,
              epd_busy_idle_level(),
               epd_is_ready() ? "true" : "false",
               (unsigned)esp_get_free_heap_size(),
             (unsigned)esp_get_minimum_free_heap_size(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             network.socket_limit, (unsigned)MSP_HTTP_MAX_OPEN_SOCKETS, network.initialized ? "true" : "false",
             (unsigned)network.psram_allocations, (unsigned)network.internal_fallbacks, (unsigned)network.allocation_failures,
             (unsigned)bat.percent,
             bat.valid ? "true" : "false",
             bat.charging ? "true" : "false",
             bat.adc_raw,
             bat.voltage_mv,
             wx_cfg.enabled ? "true" : "false",
             wx_configured ? "true" : "false",
             esc_city,
             (unsigned long)wx_cfg.refresh_min,
             wx_sum.valid ? "true" : "false",
             wx_sum.valid ? wx_sum.now.temp : 0,
             esc_wx_text,
             wx_sum.valid ? wx_sum.now.icon : 0,
             esc_wx_update, display_json);

    if (json_len < 0 || (size_t)json_len >= sizeof(json))
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Status response too large");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

/* gallery handlers moved to http_gallery.c */

/* ── GET /config ───────────────────────────────────────────────────── */

static esp_err_t config_get_handler(httpd_req_t *req)
{
    return http_send_embedded_html(req, config_html_start, config_html_end);
}

static esp_err_t miaooaim_mark_png_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "image/png");
    httpd_resp_set_hdr(req, "Cache-Control", "public, max-age=86400");
    httpd_resp_send(req, (const char *)miaooaim_mark_png_start,
                    (ssize_t)(miaooaim_mark_png_end - miaooaim_mark_png_start));
    return ESP_OK;
}

static esp_err_t gallery_page_get_handler(httpd_req_t *req)
{
    return http_send_embedded_html(req, gallery_html_start, gallery_html_end);
}

static esp_err_t weather_page_get_handler(httpd_req_t *req)
{
    return http_send_embedded_html(req, weather_html_start, weather_html_end);
}

static esp_err_t clock_page_get_handler(httpd_req_t *req)
{
    return http_send_embedded_html(req, clock_html_start, clock_html_end);
}

static esp_err_t calendar_page_get_handler(httpd_req_t *req)
{
    return http_send_embedded_html(req, calendar_html_start, calendar_html_end);
}

static esp_err_t message_page_get_handler(httpd_req_t *req)
{
    return http_send_embedded_html(req, message_html_start, message_html_end);
}

/* timetable/todo/countdown UI handlers moved to http_features.c */

/* ── GET /wifi_status ──────────────────────────────────────────────── */

static esp_err_t wifi_status_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;

    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }

    cJSON_AddNumberToObject(root, "mode", (int)wifi_manager_get_mode());
    cJSON_AddBoolToObject(root, "sta_connected", wifi_manager_sta_connected());
    cJSON_AddStringToObject(root, "sta_ssid", wifi_manager_get_sta_ssid());
    cJSON_AddStringToObject(root, "sta_ip", wifi_manager_get_sta_ip());
    cJSON_AddStringToObject(root, "ap_ssid", wifi_manager_get_ap_ssid());
    cJSON_AddStringToObject(root, "mdns_host", device_identity_get_mdns_hostname());
    cJSON_AddStringToObject(root, "id6", device_identity_get_id6_upper());
    cJSON_AddBoolToObject(root, "recovery_ap", device_identity_recovery_ap_mode());

    cJSON *saved_arr = cJSON_AddArrayToObject(root, "saved_wifi");
    if (saved_arr) {
        wifi_mgr_saved_cred_t saved[WIFI_MGR_MAX_CREDENTIALS];
        int saved_count = wifi_manager_get_saved_credentials(saved, WIFI_MGR_MAX_CREDENTIALS);
        for (int i = 0; i < saved_count; i++) {
            cJSON_AddItemToArray(saved_arr, cJSON_CreateString(saved[i].ssid));
        }
    }

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(json);
    return ESP_OK;
}

/* ── GET /scan ─────────────────────────────────────────────────────── */

static esp_err_t scan_get_run(httpd_req_t *req)
{

    wifi_mgr_ap_record_t aps[20];
    int count = wifi_manager_scan(aps, 20);

    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    cJSON *arr  = cJSON_AddArrayToObject(root, "aps");
    for (int i = 0; i < count; i++) {
        cJSON *item = cJSON_CreateObject();
        if (!item) continue;
        cJSON_AddStringToObject(item, "ssid", aps[i].ssid);
        cJSON_AddNumberToObject(item, "rssi", aps[i].rssi);
        cJSON_AddNumberToObject(item, "auth", aps[i].authmode);
        cJSON_AddItemToArray(arr, item);
    }
    char *str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!str) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, str, HTTPD_RESP_USE_STRLEN);
    free(str);
    return ESP_OK;
}

static esp_err_t scan_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, scan_get_run, HTTP_ASYNC_SLOW);
}

/* ── POST /wifi_connect ────────────────────────────────────────────── */

static esp_err_t wifi_connect_post_run(httpd_req_t *req)
{
    char buf[256] = {0};
    if (!http_read_request_body(req, buf, sizeof(buf), "invalid request body"))
        return ESP_OK;

    cJSON *root = cJSON_Parse(buf);
    if (!root) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "JSON 格式错误");
        return ESP_OK;
    }
    const char *ssid = cJSON_GetStringValue(cJSON_GetObjectItem(root, "ssid"));
    const char *pass = cJSON_GetStringValue(cJSON_GetObjectItem(root, "password"));
    if (!ssid || ssid[0] == '\0') {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "缺少 WiFi 名称");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "WiFi connect request: SSID=\"%s\"", ssid);
    esp_err_t err = wifi_manager_connect(ssid, pass ? pass : "");
    cJSON_Delete(root);

    cJSON *resp = cJSON_CreateObject();
    if (err == ESP_OK) {
        esp_err_t ts_err = time_sync_init();
        if (ts_err != ESP_OK)
            ESP_LOGW(TAG, "time sync start after WiFi connect failed: %s", esp_err_to_name(ts_err));
        cJSON_AddBoolToObject(resp, "ok", true);
        cJSON_AddStringToObject(resp, "sta_ip", wifi_manager_get_sta_ip());
        cJSON_AddStringToObject(resp, "mdns_host", device_identity_get_mdns_hostname());
        cJSON_AddStringToObject(resp, "ap_ssid", wifi_manager_get_ap_ssid());
    } else {
        cJSON_AddBoolToObject(resp, "ok", false);
        cJSON_AddStringToObject(resp, "msg", "Connection failed");
    }
    char *str = cJSON_PrintUnformatted(resp);
    cJSON_Delete(resp);
    if (!str) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, str, HTTPD_RESP_USE_STRLEN);
    free(str);
    return ESP_OK;
}

static esp_err_t wifi_connect_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, wifi_connect_post_run, HTTP_ASYNC_SLOW);
}

/* ── POST /wifi_forget ─────────────────────────────────────────────── */

static esp_err_t wifi_forget_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_receive_drain(req)) return ESP_FAIL;

    esp_err_t err = wifi_manager_forget();
    char json[64];
    snprintf(json, sizeof(json), "{\"ok\":%s}", err == ESP_OK ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

/* ── GET /slideshow ────────────────────────────────────────────────── */

static esp_err_t slideshow_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_SCHEDULER)) return ESP_OK;

    slideshow_config_t cfg;
    scheduler_get_config(&cfg);
    const char *current = scheduler_get_current_image();
    char esc_img[80];
    json_escape(esc_img, sizeof(esc_img), current ? current : "");

    char json[320];
    snprintf(json, sizeof(json),
             "{\"enabled\":%s,\"interval_sec\":%lu,\"mode\":%d,\"clock_overlay\":%s,\"current_image\":\"%s\",\"resume_saved\":%s}",
             cfg.enabled ? "true" : "false",
             (unsigned long)cfg.interval_sec,
             (int)cfg.mode,
             cfg.clock_overlay ? "true" : "false",
             esc_img, scheduler_resume_save_error() == ESP_OK ? "true" : "false");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

/* ── POST /slideshow ──────────────────────────────────────────────── */

static esp_err_t slideshow_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_SCHEDULER)) return ESP_OK;
    char buf[128] = {0};
    if (!http_read_request_body(req, buf, sizeof(buf), "请求体错误"))
        return ESP_OK;

    cJSON *root = cJSON_Parse(buf);
    if (!root) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "JSON 格式错误");
        return ESP_OK;
    }

    slideshow_config_t cfg;
    scheduler_get_config(&cfg);

    cJSON *j;
    if ((j = cJSON_GetObjectItem(root, "enabled")) && cJSON_IsBool(j))
        cfg.enabled = cJSON_IsTrue(j);
    if ((j = cJSON_GetObjectItem(root, "interval_sec")) && cJSON_IsNumber(j))
        cfg.interval_sec = (uint32_t)j->valuedouble;
    if ((j = cJSON_GetObjectItem(root, "mode")) && cJSON_IsNumber(j))
        cfg.mode = (slideshow_mode_t)j->valueint;
    if ((j = cJSON_GetObjectItem(root, "clock_overlay")) && cJSON_IsBool(j))
        cfg.clock_overlay = cJSON_IsTrue(j);

    cJSON_Delete(root);

    esp_err_t err = scheduler_set_config(&cfg);
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "配置无效");
        return ESP_OK;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

/* ── GET /version ──────────────────────────────────────────────────── */

static esp_err_t version_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;

    const esp_app_desc_t *desc = esp_app_get_description();
    const esp_partition_t *running = esp_ota_get_running_partition();

    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    char driver_json[1024];
    if (!http_ac073_driver_json(driver_json, sizeof(driver_json), epd_get_panel(), NULL))
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "driver version too large");
    char json[1536];
    int size = snprintf(json, sizeof(json),
             "{\"version\":\"%s\",\"date\":\"%s\",\"time\":\"%s\","
             "\"idf\":\"%s\",\"running\":\"%s\",\"next_ota\":\"%s\","
             "\"ota_supported\":false,\"ota_policy\":\"usb-community\","
             "\"partition_layout\":\"dual-ota-4m5-v1\",\"build\":%d,"
             "\"device\":\"%s\",\"epd_driver\":%s}",
             desc->version, desc->date, desc->time, desc->idf_ver,
             running ? running->label : "unknown", next ? next->label : "none",
             MSP_BUILD_NUMBER, device_identity_get_id6_upper(), driver_json);
    if (size < 0 || (size_t)size >= sizeof(json)) return httpd_resp_send_500(req);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static void reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();
}

/* ── GET /weather_config ───────────────────────────────────────────── */

static const char *weather_provider_to_json(weather_provider_t provider)
{
    return provider == WEATHER_PROVIDER_QWEATHER ? "qweather" : "open_meteo";
}

static weather_provider_t weather_provider_from_json(const char *s,
                                                     weather_provider_t fallback)
{
    if (!s || !s[0])
        return fallback;
    if (strcmp(s, "qweather") == 0 || strcmp(s, "heweather") == 0)
        return WEATHER_PROVIDER_QWEATHER;
    return WEATHER_PROVIDER_OPEN_METEO;
}

static esp_err_t weather_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_WEATHER)) return ESP_OK;

    weather_config_t cfg;
    weather_get_config(&cfg);
    weather_summary_t d;
    weather_get_summary_copy(&d);

    cJSON *root = cJSON_CreateObject();
    if (!root) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    cJSON_AddBoolToObject(root, "enabled", cfg.enabled);
    cJSON_AddStringToObject(root, "provider", weather_provider_to_json(cfg.provider));
    cJSON_AddNumberToObject(root, "provider_id", (int)cfg.provider);
    cJSON_AddStringToObject(root, "api_key", "");
    cJSON_AddBoolToObject(root, "api_key_set", cfg.api_key[0] != '\0');
    cJSON_AddStringToObject(root, "api_host", cfg.api_host);
    cJSON_AddStringToObject(root, "timezone", cfg.api_host);
    cJSON_AddStringToObject(root, "location", cfg.location);
    cJSON_AddStringToObject(root, "city_name", cfg.city_name);
    cJSON_AddNumberToObject(root, "refresh_min", cfg.refresh_min);
    cJSON_AddNumberToObject(root, "style", cfg.style);
    cJSON_AddBoolToObject(root, "style_supported", weather_style_supported());
    cJSON_AddBoolToObject(root, "has_data", d.valid);
    if (d.valid) {
        cJSON_AddNumberToObject(root, "temp", d.now.temp);
        cJSON_AddStringToObject(root, "text", d.now.text);
        cJSON_AddNumberToObject(root, "icon", d.now.icon);
        cJSON_AddStringToObject(root, "update_time", d.update_time);
    }
    char *str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!str) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, str, HTTPD_RESP_USE_STRLEN);
    free(str);
    return ESP_OK;
}

/* ── POST /weather_config ─────────────────────────────────────────── */

static bool weather_json_string(const cJSON *root, const char *key, char *out, size_t capacity)
{
    cJSON *item=cJSON_GetObjectItemCaseSensitive(root,key);
    if(!item)return true;
    if(!cJSON_IsString(item) || !item->valuestring || strlen(item->valuestring)>=capacity)return false;
    for(const unsigned char *p=(const unsigned char *)item->valuestring;*p;p++) if(*p<32 || *p==127)return false;
    memcpy(out,item->valuestring,strlen(item->valuestring)+1);return true;
}

static esp_err_t weather_config_post_handler(httpd_req_t *req)
{
    if(!http_check_basic_auth(req))return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_WEATHER)) return ESP_OK;
    char buf[768]={0};if(!http_read_request_body(req,buf,sizeof(buf),"请求体错误"))return ESP_OK;
    cJSON *root=cJSON_Parse(buf);
    if(!cJSON_IsObject(root)){cJSON_Delete(root);httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"配置必须是 JSON 对象");return ESP_OK;}
    weather_config_t cfg;weather_get_config(&cfg);weather_config_t saved_cfg=cfg;
    cJSON *enabled=cJSON_GetObjectItemCaseSensitive(root,"enabled"),*style=cJSON_GetObjectItemCaseSensitive(root,"style");
    cJSON *refresh=cJSON_GetObjectItemCaseSensitive(root,"refresh_min"),*selected=cJSON_GetObjectItemCaseSensitive(root,"location_selected");
    cJSON *clear=cJSON_GetObjectItemCaseSensitive(root,"api_key_clear"),*provider=cJSON_GetObjectItemCaseSensitive(root,"provider");
    cJSON *provider_id=cJSON_GetObjectItemCaseSensitive(root,"provider_id");
    bool valid=(!enabled||cJSON_IsBool(enabled)) && (!clear||cJSON_IsBool(clear)) && (!selected||cJSON_IsBool(selected));
    valid=valid && (!style || (cJSON_IsNumber(style) && style->valuedouble==style->valueint && style->valueint>=0 && style->valueint<WEATHER_STYLE_COUNT));
    valid=valid && (!refresh || (cJSON_IsNumber(refresh) && refresh->valuedouble>=0 && refresh->valuedouble<=1440 && refresh->valuedouble==refresh->valueint));
    if(provider) {
        const char *name=cJSON_GetStringValue(provider);
        if(!name || (strcmp(name,"qweather") && strcmp(name,"heweather") && strcmp(name,"open_meteo")))valid=false;
        else cfg.provider=weather_provider_from_json(name,cfg.provider);
    } else if(provider_id) {
        if(!cJSON_IsNumber(provider_id) || provider_id->valuedouble!=provider_id->valueint || provider_id->valueint<0 || provider_id->valueint>1)valid=false;
        else cfg.provider=(weather_provider_t)provider_id->valueint;
    }
    char key[sizeof(cfg.api_key)]={0};
    valid=valid && weather_json_string(root,"api_key",key,sizeof(key)) &&
        weather_json_string(root,"api_host",cfg.api_host,sizeof(cfg.api_host)) &&
        weather_json_string(root,"location",cfg.location,sizeof(cfg.location)) &&
        weather_json_string(root,"city_name",cfg.city_name,sizeof(cfg.city_name));
    bool location_selected=cJSON_IsTrue(selected);
    if(location_selected && !cJSON_GetObjectItemCaseSensitive(root,"location"))valid=false;
    if(cfg.provider!=saved_cfg.provider && !cJSON_GetObjectItemCaseSensitive(root,"location"))valid=false;
    if(valid && cfg.provider==WEATHER_PROVIDER_QWEATHER && cfg.api_key[0] && !key[0] && !cJSON_IsTrue(clear)) {
        char previous_host[sizeof(cfg.api_host)],next_host[sizeof(cfg.api_host)];
        memcpy(previous_host,saved_cfg.api_host,sizeof(previous_host));memcpy(next_host,cfg.api_host,sizeof(next_host));
        valid=saved_cfg.provider==WEATHER_PROVIDER_QWEATHER &&
            weather_normalize_qweather_host(previous_host,sizeof(previous_host)) &&
            weather_normalize_qweather_host(next_host,sizeof(next_host)) && !strcmp(previous_host,next_host);
    }
    if(!valid){cJSON_Delete(root);httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"天气字段类型、长度或范围无效");return ESP_OK;}
    if(enabled)cfg.enabled=cJSON_IsTrue(enabled);
    if(style)cfg.style=(uint32_t)style->valueint;
    if(refresh)cfg.refresh_min=(uint32_t)refresh->valueint;
    if(key[0])memcpy(cfg.api_key,key,sizeof(key));
    if(cJSON_IsTrue(clear))cfg.api_key[0]=0;
    cJSON_Delete(root);
    esp_err_t result=weather_set_config_selected(&cfg,location_selected);
    if(result!=ESP_OK){
        httpd_resp_send_err(req,result==ESP_ERR_INVALID_ARG?HTTPD_400_BAD_REQUEST:HTTPD_500_INTERNAL_SERVER_ERROR,
            result==ESP_ERR_INVALID_ARG?"请检查地区坐标、API Key 和专属 qweatherapi.com Host":"Config save failed");return ESP_OK;
    }
    httpd_resp_set_type(req,"application/json");httpd_resp_sendstr(req,"{\"ok\":true}");return ESP_OK;
}

static esp_err_t weather_locations_post_run(httpd_req_t *req)
{
    char body[768]={0};if(!http_read_request_body(req,body,sizeof(body),"查询请求过长"))return ESP_OK;
    cJSON *root=cJSON_Parse(body);weather_config_t cfg,saved;weather_get_config(&saved);cfg=saved;
    char query[97]={0},adm[97]={0},key[sizeof(cfg.api_key)]={0};
    const char *provider=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"provider"));
    bool valid=cJSON_IsObject(root) && provider && (!strcmp(provider,"qweather")||!strcmp(provider,"open_meteo"));
    valid=valid && weather_json_string(root,"query",query,sizeof(query)) && query[0] &&
        weather_json_string(root,"adm",adm,sizeof(adm)) && weather_json_string(root,"api_key",key,sizeof(key)) &&
        weather_json_string(root,"api_host",cfg.api_host,sizeof(cfg.api_host));
    if(valid)cfg.provider=weather_provider_from_json(provider,cfg.provider);
    if(valid && cfg.provider==WEATHER_PROVIDER_QWEATHER) {
        valid=weather_normalize_qweather_host(cfg.api_host,sizeof(cfg.api_host));
        if(key[0])memcpy(cfg.api_key,key,sizeof(key));
        else {
            valid=valid && saved.provider==WEATHER_PROVIDER_QWEATHER &&
                weather_normalize_qweather_host(saved.api_host,sizeof(saved.api_host)) && !strcmp(saved.api_host,cfg.api_host);
        }
        valid=valid && cfg.api_key[0];
    }
    cJSON_Delete(root);
    httpd_resp_set_type(req,"application/json");
    if(!valid){httpd_resp_set_status(req,"400 Bad Request");httpd_resp_sendstr(req,"{\"ok\":false,\"code\":\"location_invalid_request\",\"error\":\"请检查地点、凭据与专属 Host；更换 Host 后需重新输入 Key\"}");return ESP_OK;}
    char *result=NULL;int upstream_status=0;const char *problem_code=NULL;
    esp_err_t err=weather_lookup_locations_ex(&cfg,query,adm,&result,&upstream_status,&problem_code);
    if(err==ESP_OK && result){httpd_resp_sendstr(req,result);free(result);return ESP_OK;}
    if(err==ESP_ERR_INVALID_STATE){free(result);httpd_resp_set_status(req,"409 Conflict");httpd_resp_sendstr(req,"{\"ok\":false,\"code\":\"location_busy\",\"error\":\"天气正在更新，请稍后重试地点查询\"}");return ESP_OK;}
    free(result);
    const char *status=err==ESP_ERR_TIMEOUT?"504 Gateway Timeout":err==ESP_ERR_NO_MEM?"503 Service Unavailable":
        err==ESP_ERR_INVALID_ARG?"400 Bad Request":"502 Bad Gateway";
    const char *code=err==ESP_ERR_TIMEOUT?"location_timeout":err==ESP_ERR_NO_MEM?"location_memory_unavailable":
        err==ESP_ERR_INVALID_ARG?"location_invalid_request":upstream_status==200?"location_invalid_response":
        upstream_status?"location_upstream_error":"location_connection_failed";
    const char *message=err==ESP_ERR_TIMEOUT?"地点查询超时，请稍后重试":err==ESP_ERR_NO_MEM?"设备暂时没有足够内存完成地点查询，请稍后重试":
        err==ESP_ERR_INVALID_ARG?"地点查询参数无效，请检查名称和天气源设置":
        upstream_status==200?"天气服务返回了无法识别的数据，请稍后重试":
        upstream_status?"天气服务暂时无法完成地点查询，请稍后重试":"暂时无法建立天气服务连接，请稍后重试";
    /* Keep upstream authentication failures distinct from device HTTP auth.
     * Only expose fixed descriptions, never a provider body or credential. */
    if(err!=ESP_ERR_TIMEOUT && err!=ESP_ERR_NO_MEM && err!=ESP_ERR_INVALID_ARG) {
        switch(upstream_status) {
        case 400:
            code="location_upstream_invalid_request";
            message="天气服务不接受当前查询参数，请检查地点名称和搜索范围";
            break;
        case 401:
            code="location_auth_failed";
            message=cfg.provider==WEATHER_PROVIDER_QWEATHER?
                "和风天气认证失败，请核对 API Key 与专属 Host 是否属于同一账户":
                "天气服务认证失败，请检查天气源设置";
            break;
        case 402:
            code="location_quota_exceeded";
            message="天气服务额度不足或账户欠费，请在服务商控制台核对额度与账单";
            break;
        case 403:
            code="location_access_denied";
            message="天气服务拒绝访问，请核对专属 Host、接口权限、访问限制及账户额度和账单";
            if(cfg.provider==WEATHER_PROVIDER_QWEATHER && problem_code) {
                static const struct {const char *code;const char *message;} reasons[]={
                    {"qweather_no_credit","和风账户可用额度不足，请在控制台核对可用额度"},
                    {"qweather_overdue","和风账户存在逾期账单，请在控制台处理账单后重试"},
                    {"qweather_security_restriction","请求被和风的请求限制规则拦截，请检查控制台的请求限制设置"},
                    {"qweather_invalid_host","和风专属 Host 不正确，请从当前 Key 所属账户的控制台复制 API Host"},
                    {"qweather_account_suspension","和风账户已被冻结，请在控制台查看账户状态或联系和风支持"},
                    {"qweather_deprecated","和风提示当前接口已停用，请核对最新接口及服务配置"},
                    {"qweather_forbidden","当前账户无权访问和风地点查询接口，请核对接口权限"},
                };
                for(size_t i=0;i<sizeof(reasons)/sizeof(reasons[0]);i++) {
                    if(!strcmp(problem_code,reasons[i].code)) {
                        code=reasons[i].code;message=reasons[i].message;break;
                    }
                }
            }
            break;
        case 404:
            code="location_endpoint_unavailable";
            message="天气服务接口不可用，请核对专属 Host 和接口权限";
            break;
        case 429:
            code="location_rate_limited";
            message="天气服务请求过于频繁，请稍后再试";
            break;
        default:
            if(upstream_status>=500 && upstream_status<=599)code="location_service_unavailable";
            break;
        }
    }
    httpd_resp_set_status(req,status);
    cJSON *error=cJSON_CreateObject();
    if(error){cJSON_AddBoolToObject(error,"ok",false);cJSON_AddStringToObject(error,"error",message);cJSON_AddStringToObject(error,"code",code);
        cJSON_AddNumberToObject(error,"upstream_status",upstream_status);cJSON_AddStringToObject(error,"diagnostic",esp_err_to_name(err));}
    char *text=error?cJSON_PrintUnformatted(error):NULL;cJSON_Delete(error);
    httpd_resp_sendstr(req,text?text:"{\"ok\":false,\"error\":\"地点查询暂时不可用\"}");cJSON_free(text);return ESP_OK;
}

static esp_err_t weather_locations_post_handler(httpd_req_t *req)
{
    if(!http_check_basic_auth(req))return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_WEATHER)) return ESP_OK;
    return http_async_dispatch(req, weather_locations_post_run, HTTP_ASYNC_SLOW);
}

static esp_err_t weather_regions_get_handler(httpd_req_t *req)
{
    return http_static_send(req,weather_regions_json_start,weather_regions_json_end,
                            "application/json; charset=utf-8","public, no-cache");
}

/* ── POST /weather_show ───────────────────────────────────────────── */

static esp_err_t weather_show_post_run(httpd_req_t *req)
{
    if (!http_require_epd_ready(req))
        return ESP_OK;
    if (!http_require_mode_available(req, DISPLAY_MODE_WEATHER))
        return ESP_OK;

    if (!drain_request_body(req)) return ESP_FAIL;

    esp_err_t err = weather_fetch_and_display(true);
    if (err == ESP_OK && display_mode_active() == DISPLAY_MODE_WEATHER &&
        display_policy_manual_screen_active()) {
        button_set_current_mode(DISPLAY_MODE_WEATHER);
        power_mgr_save_mode(DISPLAY_MODE_WEATHER);
    }
    char json[96];
    snprintf(json, sizeof(json), "{\"ok\":%s}", err == ESP_OK ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t weather_show_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, weather_show_post_run, HTTP_ASYNC_SLOW);
}

/* Keep the established config response contract in one place. The domain
 * setter still validates and atomically persists before this function runs. */
static esp_err_t config_save_response(httpd_req_t *req, esp_err_t result)
{
    if (result != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Config save failed");
    } else {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":true}");
    }
    return ESP_OK;
}

/* ── GET /clock_config ─────────────────────────────────────────────── */

static esp_err_t clock_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_CLOCK)) return ESP_OK;

    clock_config_t cfg;
    clock_display_get_config(&cfg);

    char json[128];
    snprintf(json, sizeof(json),
             "{\"enabled\":%s,\"style\":%d,\"show_weather\":%s}",
             cfg.enabled ? "true" : "false",
             (int)cfg.style,
             cfg.show_weather ? "true" : "false");

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

/* ── POST /clock_config ───────────────────────────────────────────── */

static esp_err_t clock_config_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_CLOCK)) return ESP_OK;
    char buf[128] = {0};
    if (!http_read_request_body(req, buf, sizeof(buf), "请求体错误"))
        return ESP_OK;

    cJSON *root = cJSON_Parse(buf);
    if (!root) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "JSON 格式错误");
        return ESP_OK;
    }

    clock_config_t cfg;
    clock_display_get_config(&cfg);

    cJSON *j;
    if ((j = cJSON_GetObjectItem(root, "enabled")) && cJSON_IsBool(j))
        cfg.enabled = cJSON_IsTrue(j);
    if ((j = cJSON_GetObjectItem(root, "style")) && cJSON_IsNumber(j))
        cfg.style = (uint8_t)j->valueint;
    if ((j = cJSON_GetObjectItem(root, "show_weather")) && cJSON_IsBool(j))
        cfg.show_weather = cJSON_IsTrue(j);
    cJSON_Delete(root);

    return config_save_response(req, clock_display_set_config(&cfg));
}

/* ── POST /clock_show ─────────────────────────────────────────────── */

static esp_err_t clock_show_post_run(httpd_req_t *req)
{
    if (!http_require_epd_ready(req))
        return ESP_OK;
    if (!http_require_mode_available(req, DISPLAY_MODE_CLOCK))
        return ESP_OK;

    if (!drain_request_body(req)) return ESP_FAIL;

    display_action_result_t action = display_service_show_mode(DISPLAY_MODE_CLOCK);
    char json[96];
    snprintf(json, sizeof(json), "{\"ok\":%s,\"mode_saved\":%s}",
             action.error == ESP_OK ? "true" : "false", action.mode_saved ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t clock_show_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, clock_show_post_run, HTTP_ASYNC_SLOW);
}

/* ── GET /msg_config ───────────────────────────────────────────────── */

static esp_err_t msg_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_MESSAGE)) return ESP_OK;

    msg_config_t cfg;
    message_board_get_config(&cfg);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "text", cfg.text);
    cJSON_AddNumberToObject(root, "font_size", cfg.font_size);
    cJSON_AddNumberToObject(root, "align", (int)cfg.align);
    cJSON_AddNumberToObject(root, "color", cfg.color);
    cJSON_AddNumberToObject(root, "x_offset", cfg.x_offset);
    cJSON_AddNumberToObject(root, "y_offset", cfg.y_offset);
    char *str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!str) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, str, HTTPD_RESP_USE_STRLEN);
    free(str);
    return ESP_OK;
}

/* ── POST /msg_config ─────────────────────────────────────────────── */

static esp_err_t msg_config_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_MESSAGE)) return ESP_OK;
    /* A control character can occupy six bytes in a JSON string. */
    if (req->content_len == 0 || req->content_len > 6 * MSG_MAX_LEN + 256) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "留言请求长度无效");
        return ESP_OK;
    }
    size_t capacity = req->content_len + 1;
    char *buf = malloc(capacity);
    if (!buf) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "内存不足");
        return ESP_OK;
    }
    if (!http_read_request_body(req, buf, capacity, "请求体错误")) {
        free(buf);
        return ESP_OK;
    }

    cJSON *root = NULL;
    if (strlen(buf) == req->content_len && !utf8_json_has_nul(buf))
        root = cJSON_ParseWithOpts(buf, NULL, true);
    free(buf);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "留言配置格式错误");
    }

    msg_config_t cfg;
    message_board_get_config(&cfg);
    const cJSON *text = cJSON_GetObjectItem(root, "text");
    if (text) {
        const char *value = cJSON_GetStringValue(text);
        if (!utf8_text_fits(value, sizeof(cfg.text))) {
            cJSON_Delete(root);
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "请使用有效的 UTF-8 文字，限 500 字节");
        }
        memcpy(cfg.text, value, strlen(value) + 1);
    }
    cJSON *j;
    if ((j = cJSON_GetObjectItem(root, "font_size")) && cJSON_IsNumber(j))
        cfg.font_size = (uint8_t)j->valueint;
    if ((j = cJSON_GetObjectItem(root, "align")) && cJSON_IsNumber(j))
        cfg.align = (msg_align_t)j->valueint;
    if ((j = cJSON_GetObjectItem(root, "color")) && cJSON_IsNumber(j))
        cfg.color = (uint8_t)j->valueint;
    if ((j = cJSON_GetObjectItem(root, "x_offset")) && cJSON_IsNumber(j))
        cfg.x_offset = (int16_t)j->valueint;
    if ((j = cJSON_GetObjectItem(root, "y_offset")) && cJSON_IsNumber(j))
        cfg.y_offset = (int16_t)j->valueint;

    cJSON_Delete(root);

    return config_save_response(req, message_board_set_config(&cfg));
}

/* ── POST /msg_show ───────────────────────────────────────────────── */

static esp_err_t msg_show_post_run(httpd_req_t *req)
{
    if (!http_require_epd_ready(req))
        return ESP_OK;
    if (!http_require_service_available(req, APP_SERVICE_MESSAGE))
        return ESP_OK;

    if (!http_receive_drain(req)) return ESP_OK;

    display_result_t result = display_service_show_message();
    char json[160];
    snprintf(json, sizeof(json), "{\"ok\":%s,\"canceled\":%s,\"error\":\"%s\"}",
             result.state == DISPLAY_RESULT_OK ? "true" : "false",
             result.state == DISPLAY_RESULT_CANCELED ? "true" : "false",
             result.state == DISPLAY_RESULT_ERROR ? esp_err_to_name(result.error) : "");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t msg_show_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, msg_show_post_run, HTTP_ASYNC_SLOW);
}

/* ── POST /msg_image_show ───────────────────────────────────────────
 * Receive a browser-rendered PNG/JPEG/BMP message image and display it without
 * adding it to the gallery. This keeps decorative/user fonts out of firmware
 * fontfs while preserving message-board semantics.
 */
static esp_err_t msg_image_show_post_run(httpd_req_t *req)
{
    if (!http_require_service_available(req, APP_SERVICE_MESSAGE))
        return ESP_OK;
    if (req->content_len <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "empty image");
        return ESP_OK;
    }
    if (req->content_len > http_upload_max_bytes) {
        httpd_resp_send_err(req, HTTPD_413_CONTENT_TOO_LARGE, "image too large");
        return ESP_OK;
    }
    if (!http_require_epd_ready(req))
        return ESP_OK;

    uint8_t *img = (uint8_t *)heap_caps_malloc((size_t)req->content_len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!img)
        img = (uint8_t *)malloc((size_t)req->content_len);
    if (!img) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "image buffer alloc failed");
        return ESP_OK;
    }

    int remaining = req->content_len;
    int total = 0;
    bool ok = true;
    http_receive_t receive;
    http_receive_init(&receive, HTTP_RECEIVE_UPLOAD_MS);
    while (remaining > 0) {
        int got = http_receive_chunk(req, &receive, (char *)img + total, remaining);
        if (got <= 0) {
            ok = false;
            break;
        }
        total += got;
        remaining -= got;
    }
    if (!ok) {
        free(img);
        return ESP_FAIL;
    }

    const epd_refresh_mode_t refresh_mode = EPD_REFRESH_FAST;
    unsigned epoch = display_policy_begin_manual_display_mode(refresh_mode);
    const char *raw_path = "/spiffs/image.bin";
    fb_raw_file_lock();
    fb_t *fast_fb = NULL;
    image_prepared_t prepared = {0};
    esp_err_t cerr = image_prepare_memory(img, (size_t)total, &prepared);
    if (cerr == ESP_OK) {
        fast_fb = image_prepared_take_fb(&prepared);
        if (!fast_fb) cerr = ESP_ERR_INVALID_STATE;
        ESP_LOGI(TAG, "Upload framebuffer convert selected, refresh requested=%s",
                 epd_refresh_mode_name(refresh_mode));
    } else if (cerr == ESP_ERR_NOT_SUPPORTED && !prepared.compat.known) {
        cerr = image_convert_to_epd_raw(img, (size_t)total, raw_path);
    }
    image_prepared_release(&prepared);
    free(img);
    esp_err_t derr = ESP_OK;
    if (cerr == ESP_OK && display_policy_epoch_is_current(epoch)) {
        if (fast_fb) {
            derr = epd_display_fb_free_mode_epoch(fast_fb, refresh_mode, epoch);
            fast_fb = NULL;
        } else {
            fb_t *fb = fb_create();
            if (!fb) {
                derr = ESP_ERR_NO_MEM;
            } else {
                derr = fb_import(fb, raw_path);
                if (derr == ESP_OK)
                    derr = epd_display_fb_free_mode_epoch(fb, refresh_mode, epoch);
                else
                    fb_destroy(fb);
            }
        }
    }
    if (fast_fb) {
        fb_destroy(fast_fb);
        fast_fb = NULL;
    }
    fb_raw_file_unlock();

    if (cerr != ESP_OK) {
        (void)display_policy_finish_epoch(epoch, cerr, true);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "image convert failed");
        return ESP_OK;
    }
    if (derr != ESP_OK) {
        (void)display_policy_finish_epoch(epoch, derr, true);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "EPD display failed");
        return ESP_OK;
    }
    if (!display_policy_finish_epoch(epoch, ESP_OK, true)) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"display superseded\"}");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

static esp_err_t msg_image_show_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, msg_image_show_post_run, HTTP_ASYNC_SLOW);
}

/* calendar_show moved to http_features.c */

/* ── GET /panel_config ─────────────────────────────────────────────── */

static esp_err_t panel_config_error(httpd_req_t *req, const char *status,
                                    const char *message, esp_err_t error)
{
    char json[256];
    snprintf(json, sizeof(json), "{\"ok\":false,\"msg\":\"%s\",\"error\":\"%s\"}",
             message, esp_err_to_name(error));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_status(req, status);
    return httpd_resp_sendstr(req, json);
}

static esp_err_t panel_config_response(httpd_req_t *req, epd_panel_t pending_panel,
                                      int pending_busy, const char *pending_driver,
                                      const char *pending_ac057,
                                      bool reboot_required, bool reboot_scheduled,
                                      bool recovery_required)
{
#if defined(MSP_EDITION_42) && MSP_EDITION_42
    const char *edition = "msp42";
#else
    const char *edition = "all";
#endif
    char ac057[512] = "";
    epd_panel_t active_panel = epd_get_panel();
    const char *gray_method = epd_gray42_method(active_panel);
    const int active_busy = epd_busy_idle_level();
    const bool jd37 = active_panel == EPD_PANEL_REF_JD79668_42_BWRY;
    const bool smart_supported = jd37 && active_panel == pending_panel && active_busy == pending_busy &&
                                 !reboot_required && !reboot_scheduled && !recovery_required &&
                                 epd_supports_jd37_tone16(active_panel);
    if (pending_ac057) {
        int n = snprintf(ac057, sizeof(ac057),
            "\"active_ac057_driver\":\"%s\",\"pending_ac057_driver\":\"%s\","
            "\"ac057_driver_options\":["
            "{\"id\":\"ac057-waveshare-v3\",\"name\":\"Waveshare 基线\",\"experimental\":false},"
            "{\"id\":\"ac057-zephyr-init-v1\",\"name\":\"Zephyr AC057 初始化对照\",\"experimental\":true}],",
            epd_ac057_driver_id(), pending_ac057);
        if (n < 0 || (size_t)n >= sizeof(ac057))
            return panel_config_error(req, "500 Internal Server Error", "驱动配置响应过长", ESP_ERR_INVALID_SIZE);
    }
    char json[2048];
    int length = snprintf(json, sizeof(json),
             "{\"ok\":true,\"edition\":\"%s\",\"panel\":%d,\"active_panel\":%d,\"pending_panel\":%d,"
             "\"width\":%d,\"height\":%d,\"has_red\":%s,\"has_yellow\":%s,"
             "\"busy_idle\":%d,\"pending_busy_idle\":%d,"
             "\"default_busy_idle\":%d,\"pending_default_busy_idle\":%d,"
#if EPD_HAS_ROTATION_42
             "\"rotation\":%d,\"pending_rotation\":%d,"
#endif
             "\"jd37_smart_supported\":%s,\"jd37_smart\":%s,"
             "\"active_ac073_driver\":\"%s\",\"pending_ac073_driver\":\"%s\","
             "\"ac073_driver_options\":["
             "{\"id\":\"ac073-waveshare-v1\",\"name\":\"Waveshare 基线\",\"experimental\":false},"
             "{\"id\":\"p730010-qc-v0-adapter-v1\",\"name\":\"P730010 QC V0\",\"experimental\":true},"
             "{\"id\":\"ac073-inky-a-adapter-v1\",\"name\":\"Pimoroni 参考版\",\"experimental\":true}],"
             "%s\"gray42_trial\":\"%s\",%s%s\"reboot_required\":%s,\"reboot_scheduled\":%s}",
             edition, (int)pending_panel, (int)active_panel, (int)pending_panel,
             epd_width(), epd_height(), epd_has_red() ? "true" : "false",
             epd_has_yellow() ? "true" : "false", active_busy, pending_busy,
             epd_panel_default_busy_idle(active_panel), epd_panel_default_busy_idle(pending_panel),
#if EPD_HAS_ROTATION_42
             epd_rotation(), epd_pending_rotation(),
#endif
             smart_supported ? "true" : "false", jd37 && epd_jd37_smart_enabled() ? "true" : "false",
             epd_ac073_driver_id(), pending_driver, ac057,
             gray_method ? gray_method : "",
             epd_supports_bwr42_trial(active_panel) ? "\"bwr42_trial\":true,\"bwr42_trial_version\":2," :
             active_panel==EPD_PANEL_HINK_E0583A51_BW ? "\"gray61_trial\":true,\"gray61_trial_version\":2,\"gray61_grain_card\":true,\"gray61_lift\":true," : "",
             recovery_required ? "\"configuration_recovery_required\":true," : "",
             reboot_required ? "true" : "false", reboot_scheduled ? "true" : "false");
    if (length < 0 || (size_t)length >= sizeof(json))
        return panel_config_error(req, "500 Internal Server Error", "屏幕配置响应过长", ESP_ERR_INVALID_SIZE);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t panel_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;

    epd_panel_t pending_panel = epd_get_panel();
    int pending_busy = epd_busy_idle_level();
    const char *pending_driver = NULL;
    const char *pending_ac057 = NULL;
    esp_err_t err = epd_get_saved_panel_config(&pending_panel, &pending_busy);
    if ((err == ESP_ERR_INVALID_STATE || err == ESP_ERR_INVALID_SIZE) && epd_panel_config_can_recover()) {
        epd_panel_t fallback_panel = epd_get_panel();
        return panel_config_response(req, fallback_panel, epd_busy_idle_level(),
                                     epd_ac073_driver_id(), epd_ac057_driver_id(),
                                     false, false, true);
    }
    if (err == ESP_OK) err = epd_get_saved_ac073_driver(&pending_driver);
    if (err == ESP_OK && (pending_panel == EPD_PANEL_AC057TC1_7C || epd_get_panel() == EPD_PANEL_AC057TC1_7C))
        err = epd_get_saved_ac057_driver(&pending_ac057);
    if (err != ESP_OK)
        return panel_config_error(req, "500 Internal Server Error", "读取屏幕配置失败", err);

    bool reboot_required = epd_panel_config_boot_blocked() ||
#if EPD_HAS_ROTATION_42
                           epd_rotation() != epd_pending_rotation() ||
#endif
                           (pending_panel != epd_get_panel()) ||
                           (pending_busy != epd_busy_idle_level()) ||
                           (pending_panel == EPD_PANEL_AC073TC1_7C &&
                            strcmp(pending_driver, epd_ac073_driver_id()) != 0) ||
                           (pending_panel == EPD_PANEL_AC057TC1_7C &&
                            strcmp(pending_ac057, epd_ac057_driver_id()) != 0);
    return panel_config_response(req, pending_panel, pending_busy, pending_driver, pending_ac057,
                                 reboot_required, false, false);
}

/* ── POST /panel_config ────────────────────────────────────────────── */

static void panel_reboot_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(2000));
    if (epd_lock_for_config_restart()) esp_restart();
    http_async_note_reboot(false);
    vTaskDelete(NULL);
}

static esp_err_t panel_config_post_run(httpd_req_t *req)
{
    char buf[256] = {0};
    if (!http_read_request_body(req, buf, sizeof(buf), "invalid request body"))
        return ESP_OK;

    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(buf, req->content_len + 1, &end, true);
    if (!root || end != buf + req->content_len || strstr(buf, "\\u0000")) {
        cJSON_Delete(root);
        return panel_config_error(req, "400 Bad Request", "JSON 格式错误", ESP_ERR_INVALID_ARG);
    }

    /* Keep this setting separate from panel staging and recovery. Catch case
     * variants before they can fall through to the legacy configuration path. */
    cJSON *smart = cJSON_GetObjectItem(root, "jd37_smart");
    if (smart) {
        bool valid = cJSON_IsObject(root) && root->child == smart && !smart->next &&
                     !strcmp(smart->string, "jd37_smart") && cJSON_IsBool(smart);
        bool enable = cJSON_IsTrue(smart);
        cJSON_Delete(root);
        if (!valid)
            return panel_config_error(req, "400 Bad Request", "智能刷新须单独提交布尔值", ESP_ERR_INVALID_ARG);
        esp_err_t err = epd_set_jd37_smart(enable);
        if (err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_SUPPORTED)
            return panel_config_error(req, "409 Conflict", "当前屏幕状态不支持智能刷新", err);
        if (err == ESP_ERR_TIMEOUT)
            return panel_config_error(req, "504 Gateway Timeout", "保存超时，请刷新配置确认结果", err);
        if (err != ESP_OK)
            return panel_config_error(req, err == ESP_ERR_INVALID_ARG ? "400 Bad Request" : "500 Internal Server Error",
                                      "智能刷新设置保存失败", err);
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, enable ? "{\"ok\":true,\"jd37_smart\":true}" :
                                              "{\"ok\":true,\"jd37_smart\":false}");
    }

    epd_panel_t pending_panel = epd_get_panel();
    int pending_busy = epd_busy_idle_level();

    cJSON *jp = cJSON_GetObjectItem(root, "panel");
    cJSON *jr = cJSON_GetObjectItem(root, "recover");
    bool recover = cJSON_IsTrue(jr);
    esp_err_t cfg_err = ESP_OK;
    bool save_attempted = false;
    if (!cJSON_IsObject(root) || (jr && !cJSON_IsBool(jr)) || (recover && !jp))
        cfg_err = ESP_ERR_INVALID_ARG;
    if (jp && (!cJSON_IsNumber(jp) || jp->valuedouble != jp->valueint))
        cfg_err = ESP_ERR_INVALID_ARG;
    if (cfg_err == ESP_OK && jp) {
        pending_panel = (epd_panel_t)jp->valueint;
#if defined(MSP_EDITION_42) && MSP_EDITION_42
        if (epd_panel_default_busy_idle(pending_panel) < 0) {
            cJSON_Delete(root);
            return panel_config_error(req, "400 Bad Request", "当前固件仅支持 4.2 寸屏幕", ESP_ERR_INVALID_ARG);
        }
#endif
        if (pending_panel == EPD_PANEL_REF_SSD1683_42_LEGACY)
            pending_panel = EPD_PANEL_REF_SSD1683_42_BWR;
    }
    cJSON *rotation = cJSON_GetObjectItem(root, "rotation");
    if (rotation) {
#if EPD_HAS_ROTATION_42
        if (recover || !jp || !epd_panel_supports_rotation(pending_panel) ||
            strcmp(rotation->string, "rotation") || !cJSON_IsNumber(rotation) ||
            (rotation->valuedouble != 0 && rotation->valuedouble != 180))
            cfg_err = ESP_ERR_INVALID_ARG;
        for (cJSON *other = rotation->next; other; other = other->next)
            if (other->string && !strcasecmp(other->string, "rotation")) cfg_err = ESP_ERR_INVALID_ARG;
#else
        cfg_err = ESP_ERR_INVALID_ARG;
#endif
    }
    cJSON *jb = cJSON_GetObjectItem(root, "busy_idle");
    if (jb && (!cJSON_IsNumber(jb) || jb->valuedouble != jb->valueint))
        cfg_err = ESP_ERR_INVALID_ARG;
    if (cfg_err == ESP_OK && jb && cJSON_IsNumber(jb)) {
        pending_busy = jb->valueint;
    } else if (jp && cJSON_IsNumber(jp)) {
        int default_busy = epd_panel_default_busy_idle(pending_panel);
        if (default_busy >= 0)
            pending_busy = default_busy;
    }
    const char *pending_driver = NULL;
    char driver_identity[64];
    const char *pending_ac057 = NULL;
    char ac057_identity[64];
    if (cfg_err == ESP_OK) {
        pending_busy = epd_panel_config_busy_idle(pending_panel, pending_busy);
        if (recover) {
            pending_driver = epd_ac073_driver_id();
            pending_ac057 = epd_ac057_driver_id();
        } else {
            cfg_err = epd_get_saved_ac073_driver(&pending_driver);
            if (cfg_err == ESP_OK && (pending_panel == EPD_PANEL_AC057TC1_7C || epd_get_panel() == EPD_PANEL_AC057TC1_7C))
                cfg_err = epd_get_saved_ac057_driver(&pending_ac057);
        }
    }
    cJSON *jd = cJSON_GetObjectItem(root, "ac073_driver");
    if (jd && (!cJSON_IsString(jd) || !epd_ac073_driver_valid(jd->valuestring) ||
               pending_panel != EPD_PANEL_AC073TC1_7C)) cfg_err = ESP_ERR_INVALID_ARG;
    cJSON *ja = cJSON_GetObjectItem(root, "ac057_driver");
    if (ja && (!cJSON_IsString(ja) || !epd_ac057_driver_valid(ja->valuestring) ||
               pending_panel != EPD_PANEL_AC057TC1_7C)) cfg_err = ESP_ERR_INVALID_ARG;
    if (cfg_err == ESP_OK) {
        save_attempted = true;
        const char *driver = ja ? ja->valuestring : jd ? jd->valuestring : NULL;
#if EPD_HAS_ROTATION_42
        if (rotation)
            cfg_err = epd_stage_panel_rotation(pending_panel, pending_busy, rotation->valueint);
        else
#endif
            cfg_err = recover ? epd_recover_panel_config_with_driver(pending_panel, pending_busy, driver) :
                                epd_stage_panel_config_with_driver(pending_panel, pending_busy, driver);
    }
    /* Keep the validated identity after freeing JSON, without a fallible read
     * after the successful commit that could falsely report a failed save. */
    if (cfg_err == ESP_OK && jd) {
        snprintf(driver_identity, sizeof(driver_identity), "%s", jd->valuestring);
        pending_driver = driver_identity;
    }
    if (cfg_err == ESP_OK && ja) {
        snprintf(ac057_identity, sizeof(ac057_identity), "%s", ja->valuestring);
        pending_ac057 = ac057_identity;
    }
    cJSON_Delete(root);

    if (cfg_err != ESP_OK) {
        return panel_config_error(req,
            cfg_err == ESP_ERR_TIMEOUT && save_attempted ? "504 Gateway Timeout" :
            cfg_err == ESP_ERR_INVALID_STATE ? "409 Conflict" :
            cfg_err == ESP_ERR_INVALID_ARG ? "400 Bad Request" : "500 Internal Server Error",
            cfg_err == ESP_ERR_TIMEOUT && save_attempted ? "配置保存超时，请刷新配置确认结果后重试" :
            cfg_err == ESP_ERR_INVALID_STATE && recover ? "未执行恢复，请刷新并核对屏幕配置状态" :
            cfg_err == ESP_ERR_INVALID_STATE ? "屏幕配置当前不可修改，请稍后重试" :
            cfg_err == ESP_ERR_INVALID_ARG ? "屏幕或驱动配置无效" : "保存屏幕配置失败", cfg_err);
    }
    bool reboot_required = epd_panel_config_boot_blocked() ||
#if EPD_HAS_ROTATION_42
                           epd_rotation() != epd_pending_rotation() ||
#endif
                           (pending_panel != epd_get_panel()) ||
                           (pending_busy != epd_busy_idle_level()) ||
                           (pending_panel == EPD_PANEL_AC073TC1_7C &&
                            strcmp(pending_driver, epd_ac073_driver_id()) != 0) ||
                           (pending_panel == EPD_PANEL_AC057TC1_7C &&
                            strcmp(pending_ac057, epd_ac057_driver_id()) != 0);
    bool reboot_scheduled = false;
    if (reboot_required) {
        ESP_LOGI(TAG, "Panel config changed: active=%d pending=%d busy=%d, scheduling reboot",
                 (int)epd_get_panel(), (int)pending_panel, pending_busy);
        http_async_note_reboot(true);
        reboot_scheduled = xTaskCreate(panel_reboot_task, "panel_reboot", 2048,
                                       NULL, 5, NULL) == pdPASS;
        if (!reboot_scheduled) {
            http_async_note_reboot(false);
            ESP_LOGE(TAG, "Failed to create panel reboot task");
        }
    }
    return panel_config_response(req, pending_panel, pending_busy, pending_driver, pending_ac057,
                                 reboot_required, reboot_scheduled, false);
}

static esp_err_t panel_config_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    /* A dedicated single slot may commit alongside a weather/display HTTP task.
     * Reboot waits for display completion; staging never changes live pins. */
    return http_async_dispatch(req, panel_config_post_run, HTTP_ASYNC_CONFIG);
}

static esp_err_t ui_css_get_handler(httpd_req_t *req)
{
    return http_static_send(req,ui_css_start,ui_css_end,"text/css; charset=utf-8","public, no-cache");
}

static esp_err_t ui_js_get_handler(httpd_req_t *req)
{
    return http_static_send(req,ui_js_start,ui_js_end,"application/javascript; charset=utf-8","public, no-cache");
}

static esp_err_t ui_shell_css_get_handler(httpd_req_t *req)
{
    return http_static_send(req, ui_shell_css_start, ui_shell_css_end,
                            "text/css; charset=utf-8", "public, no-cache");
}

static esp_err_t ui_mobile_css_get_handler(httpd_req_t *req)
{
    return http_static_send(req, ui_mobile_css_start, ui_mobile_css_end,
                            "text/css; charset=utf-8", "public, no-cache");
}

static esp_err_t feature_help_js_get_handler(httpd_req_t *req)
{
    return http_static_send(req,feature_help_js_start,feature_help_js_end,"application/javascript; charset=utf-8","public, no-cache");
}

static esp_err_t image_processor_js_get_handler(httpd_req_t *req)
{
    return http_static_send(req,image_processor_js_start,image_processor_js_end,"application/javascript; charset=utf-8","public, no-cache");
}

static esp_err_t opendisplay_dither_js_get_handler(httpd_req_t *req)
{
    return http_static_send(req,opendisplay_dither_js_start,opendisplay_dither_js_end,"application/javascript; charset=utf-8","public, no-cache");
}

static esp_err_t ui_color_config_send(httpd_req_t *req, bool include_ok)
{
    ui_color_config_t cfg;
    ui_color_config_get(&cfg);

    cJSON *root = cJSON_CreateObject();
    cJSON *profiles = cJSON_CreateObject();
    if (!root || !profiles) {
        cJSON_Delete(root);
        cJSON_Delete(profiles);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "config response alloc failed");
    }

    if (include_ok)
        cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddNumberToObject(root, "panel", (int)epd_get_panel());
    cJSON_AddBoolToObject(root, "applicable", ui_color_theme_applicable());
    for (int i = 0; i < UI_COLOR_PAGE_COUNT; i++) {
        const char *key = ui_color_page_key((ui_color_page_t)i);
        if (key) cJSON_AddStringToObject(profiles, key, ui_color_profile_name(cfg.profiles[i]));
    }
    cJSON_AddItemToObject(root, "profiles", profiles);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json)
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "config response encode failed");

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_sendstr(req, json);
    free(json);
    return err;
}

static esp_err_t ui_color_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req))
        return ESP_OK;
    return ui_color_config_send(req, true);
}

static esp_err_t ui_color_config_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req))
        return ESP_OK;

    char buf[768] = {0};
    if (!http_read_request_body(req, buf, sizeof(buf), "invalid request body"))
        return ESP_OK;

    cJSON *root = cJSON_Parse(buf);
    if (!root || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "JSON format error");
        return ESP_OK;
    }

    cJSON *reset = cJSON_GetObjectItemCaseSensitive(root, "reset");
    if (reset) {
        if (!cJSON_IsBool(reset) || !cJSON_IsTrue(reset)) {
            cJSON_Delete(root);
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid reset value");
            return ESP_OK;
        }
        esp_err_t reset_err = ui_color_config_reset();
        cJSON_Delete(root);
        if (reset_err != ESP_OK) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                "color config reset failed");
            return ESP_OK;
        }
        return ui_color_config_send(req, true);
    }

    cJSON *profiles = cJSON_GetObjectItemCaseSensitive(root, "profiles");
    if (!profiles || !cJSON_IsObject(profiles)) {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "profiles object required");
        return ESP_OK;
    }

    ui_color_config_t next;
    ui_color_config_get(&next);
    int changed = 0;
    cJSON *item = NULL;
    cJSON_ArrayForEach(item, profiles) {
        ui_color_page_t page;
        ui_color_profile_t profile;
        const char *key = item->string;
        if (!key || !ui_color_page_from_key(key, &page) ||
            !cJSON_IsString(item) || !item->valuestring ||
            !ui_color_profile_from_name(item->valuestring, &profile)) {
            cJSON_Delete(root);
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                                "invalid page or color profile");
            return ESP_OK;
        }
        next.profiles[page] = profile;
        changed++;
    }
    cJSON_Delete(root);

    if (changed == 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "profiles is empty");
        return ESP_OK;
    }

    esp_err_t err = ui_color_config_set(&next);
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "color config save failed");
        return ESP_OK;
    }
    return ui_color_config_send(req, true);
}

static esp_err_t welcome_config_send(httpd_req_t *req, bool include_ok)
{
    welcome_config_t cfg;
    welcome_config_get(&cfg);

    cJSON *root = cJSON_CreateObject();
    if (!root)
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "config response alloc failed");
    if (include_ok)
        cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddBoolToObject(root, "enabled", cfg.enabled);
    cJSON_AddStringToObject(root, "title", cfg.title);
    cJSON_AddStringToObject(root, "message", cfg.message);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json)
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                                   "config response encode failed");
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_sendstr(req, json);
    free(json);
    return err;
}

static esp_err_t welcome_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req))
        return ESP_OK;
    return welcome_config_send(req, false);
}

static esp_err_t welcome_config_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req))
        return ESP_OK;

    char body[512] = {0};
    if (!http_read_request_body(req, body, sizeof(body), "invalid request body"))
        return ESP_OK;
    cJSON *root = cJSON_Parse(body);
    if (!root || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "JSON format error");
        return ESP_OK;
    }

    welcome_config_t cfg;
    welcome_config_get(&cfg);
    cJSON *item = cJSON_GetObjectItemCaseSensitive(root, "enabled");
    if (item) {
        if (!cJSON_IsBool(item))
            goto invalid;
        cfg.enabled = cJSON_IsTrue(item);
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "title");
    if (item) {
        if (!cJSON_IsString(item) || !item->valuestring)
            goto invalid;
        const char *value = item->valuestring;
        if (strlen(value) >= sizeof(cfg.title))
            goto invalid;
        snprintf(cfg.title, sizeof(cfg.title), "%s", value);
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "message");
    if (item) {
        if (!cJSON_IsString(item) || !item->valuestring)
            goto invalid;
        const char *value = item->valuestring;
        if (strlen(value) >= sizeof(cfg.message))
            goto invalid;
        snprintf(cfg.message, sizeof(cfg.message), "%s", value);
    }
    cJSON_Delete(root);

    esp_err_t err = welcome_config_set(&cfg);
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
                            "welcome config save failed");
        return ESP_OK;
    }
    return welcome_config_send(req, true);

invalid:
    cJSON_Delete(root);
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                        "invalid welcome config");
    return ESP_OK;
}

/* ── favicon (suppress 404 spam) ──────────────────────────────────── */

static esp_err_t favicon_get_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

/* ── power config handlers ─────────────────────────────────────────── */

static esp_err_t cpu_config_response(httpd_req_t *req, esp_err_t err, const cpu_freq_state_t *state)
{
    char body[192];
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (err == ESP_OK) {
        snprintf(body, sizeof(body), "{\"ok\":true,\"current_mhz\":%d,\"saved_mhz\":%d}",
                 state->active_mhz, state->saved_mhz);
    } else if (err == ESP_ERR_INVALID_ARG) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"主频须为 80、160 或 240 MHz\"}");
    } else {
        bool unavailable = err == ESP_ERR_INVALID_STATE || err == ESP_ERR_TIMEOUT || err == ESP_ERR_NOT_SUPPORTED;
        httpd_resp_set_status(req, unavailable ? "503 Service Unavailable" : "500 Internal Server Error");
        snprintf(body, sizeof(body), "{\"ok\":false,\"code\":\"%s\",\"error\":\"主频操作失败，请重新读取设备状态\"}",
                 esp_err_to_name(err));
    }
    return httpd_resp_sendstr(req, body);
}

static esp_err_t cpu_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    cpu_freq_state_t state;
    esp_err_t err = cpu_freq_get(&state);
    return cpu_config_response(req, err, &state);
}

static esp_err_t cpu_config_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    char body[96];
    if (!req->content_len || req->content_len >= sizeof(body))
        return cpu_config_response(req, ESP_ERR_INVALID_ARG, NULL);
    if (!http_read_request_body(req, body, sizeof(body), "主频请求无效")) return ESP_OK;
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(body, req->content_len + 1, &end, true);
    cJSON *mhz = cJSON_GetObjectItemCaseSensitive(root, "mhz");
    int value = 0;
    if (cJSON_IsObject(root) && root->child == mhz && mhz && !mhz->next && cJSON_IsNumber(mhz) &&
        end == body + req->content_len &&
        (mhz->valuedouble == 80 || mhz->valuedouble == 160 || mhz->valuedouble == 240))
        value = mhz->valueint;
    cJSON_Delete(root);
    if (!value) return cpu_config_response(req, ESP_ERR_INVALID_ARG, NULL);
    cpu_freq_state_t state;
    esp_err_t err = cpu_freq_set(value, &state);
    return cpu_config_response(req, err, &state);
}

static esp_err_t power_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;

    power_config_t pc;
    power_mgr_get_config(&pc);
    power_wake_plan_t plan;
    power_mgr_get_wake_plan(&plan);
    const bool wake_cycle = power_mgr_uses_wake_cycle();
    /* A cycle boundary is skipped if the device stays awake. Do not report it
     * as a confirmed wake time or use the browser's clock/time zone. */
    char boundary[20] = {0};
    if (pc.enabled && wake_cycle && !plan.display_pending && plan.time_trusted) {
        time_t at = time(NULL) + (time_t)((plan.sleep_us + 999999ULL) / 1000000ULL);
        struct tm local;
        if (localtime_r(&at, &local))
            strftime(boundary, sizeof(boundary), "%m-%d %H:%M", &local);
    }
    const char *policy = !pc.enabled ? "disabled" : plan.display_pending ? "pending" :
                         plan.calendar_midnight ? "calendar_midnight" : "interval";
    char buf[384];
    snprintf(buf, sizeof(buf),
             "{\"enabled\":%s,\"interval\":%d,\"idle\":%d,"
             "\"wake_policy\":\"%s\",\"active_mode\":%d,\"sleep_seconds\":%llu,"
             "\"interval_origin\":\"%s\",\"cycle_boundary\":\"%s\","
             "\"time_trusted\":%s,\"time_source\":\"%s\",\"mode_save_ok\":%s}",
             pc.enabled ? "true" : "false",
             pc.interval_min, pc.idle_timeout_s, policy, plan.active_mode,
             (unsigned long long)(plan.sleep_us / 1000000ULL),
             wake_cycle ? "wake" : "sleep", boundary,
             plan.time_trusted ? "true" : "false", time_sync_time_source(),
             power_mgr_mode_save_error() == ESP_OK ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

static esp_err_t power_config_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;

    char body[256] = {0};
    if (!http_read_request_body(req, body, sizeof(body), "请求为空"))
        return ESP_OK;

    cJSON *root = cJSON_Parse(body);
    if (!root) { httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "JSON 格式错误"); return ESP_OK; }

    power_config_t pc;
    power_mgr_get_config(&pc);

    cJSON *j;
    j = cJSON_GetObjectItem(root, "enabled");
    if (j) pc.enabled = cJSON_IsTrue(j);
    j = cJSON_GetObjectItem(root, "interval");
    if (j && cJSON_IsNumber(j)) pc.interval_min = j->valueint;
    j = cJSON_GetObjectItem(root, "idle");
    if (j && cJSON_IsNumber(j)) pc.idle_timeout_s = j->valueint;

    cJSON_Delete(root);

    esp_err_t err = power_mgr_set_config(&pc);
    if (err != ESP_OK) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"low-power task failed\"}");
        return ESP_OK;
    }
    (void)wifi_manager_set_power_save_enabled(pc.enabled);
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

/* ── physical button page cycle ───────────────────────────────────── */

static esp_err_t button_modes_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;

    cJSON *root = cJSON_CreateObject();
    cJSON *modes = cJSON_CreateArray();
    if (!root || !modes) {
        cJSON_Delete(root);
        cJSON_Delete(modes);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }

    uint16_t mask = button_get_enabled_mode_mask();
    cJSON_AddNumberToObject(root, "mask", mask);
    cJSON_AddItemToObject(root, "modes", modes);
    for (int i = 0; i < display_mode_count(); i++) {
        cJSON *mode = cJSON_CreateObject();
        if (!mode) {
            cJSON_Delete(root);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
            return ESP_OK;
        }
        cJSON_AddNumberToObject(mode, "id", i);
        cJSON_AddStringToObject(mode, "name", display_mode_name(i));
        cJSON_AddStringToObject(mode, "label", display_mode_label(i));
        cJSON_AddBoolToObject(mode, "enabled", (mask & (1U << i)) != 0);
        cJSON_AddItemToArray(modes, mode);
    }

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    free(json);
    return ESP_OK;
}

static esp_err_t button_modes_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;

    char body[256] = {0};
    if (!http_read_request_body(req, body, sizeof(body), "请求为空"))
        return ESP_OK;

    cJSON *root = cJSON_Parse(body);
    if (!root) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "JSON 格式错误");
        return ESP_OK;
    }
    cJSON *jmask = cJSON_GetObjectItem(root, "mask");
    if (!cJSON_IsNumber(jmask) || jmask->valueint <= 0 || jmask->valueint > UINT16_MAX) {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "至少选择一个按键页面");
        return ESP_OK;
    }
    uint16_t mask = (uint16_t)jmask->valueint;
    cJSON_Delete(root);

    esp_err_t err = button_set_enabled_mode_mask(mask);
    if (err == ESP_ERR_INVALID_ARG) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "至少选择一个按键页面");
        return ESP_OK;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "save button mode mask: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "按键页面配置保存失败");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

/* countdown handlers moved to http_features.c */

/* ── session open hook (reset inactivity timer) ───────────────────── */


/* ── server start ──────────────────────────────────────────────────── */

/* Binary v1: J37M or J37L, format byte 1, three REV bytes, then the capture. */
static esp_err_t jd37_read_work(httpd_req_t *req, bool register_lut)
{
    if(req->content_len) {
        httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Unexpected request body");
        return ESP_FAIL;
    }
    uint32_t hold=power_mgr_operation_begin(30000);
    if(!hold) {
        httpd_resp_set_status(req,"503 Service Unavailable");
        return httpd_resp_sendstr(req,"Device busy");
    }
    const size_t prefix_size = 5;
    const size_t reply_size = prefix_size + (register_lut ? sizeof(epd_jd37_reg_lut_t) : sizeof(epd_jd37_mtp_t));
    uint8_t *reply = malloc(reply_size);
    esp_err_t err = ESP_ERR_NO_MEM;
    if (reply) {
        void *capture = reply + prefix_size;
        err = register_lut ? epd_jd37_read_reg_lut(capture) : epd_jd37_read_mtp(capture);
    }
    if(err==ESP_OK) {
        memcpy(reply, register_lut ? "J37L" : "J37M", 4);
        reply[4] = 1;
        httpd_resp_set_type(req,"application/octet-stream");
        httpd_resp_set_hdr(req,"Cache-Control","no-store");
        err=httpd_resp_send(req,(const char *)reply,reply_size);
    }else{
        httpd_resp_set_status(req,err==ESP_ERR_NOT_SUPPORTED?"409 Conflict":
            err==ESP_ERR_NO_MEM?"503 Service Unavailable":"500 Internal Server Error");
        err=httpd_resp_sendstr(req,register_lut ? "JD37 register LUT read not verified" : "JD37 MTP read not verified");
    }
    free(reply);power_mgr_operation_end(hold);return err;
}

static esp_err_t jd37_mtp_work(httpd_req_t *req)
{
    return jd37_read_work(req, false);
}

static esp_err_t jd37_reg_lut_work(httpd_req_t *req)
{
    return jd37_read_work(req, true);
}

static esp_err_t jd37_gray_lut_work(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    if (req->content_len) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Only the built-in ID37 waveform is supported\"}");
    }
    uint32_t hold = power_mgr_operation_begin(180000);
    if (!hold) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Device busy\"}");
    }

    epd_jd37_gray_lut_result_t result = {0};
    unsigned epoch = display_policy_begin_manual_display();
    esp_err_t err = epoch ? epd_jd37_gray_lut_trial(epoch, &result) : ESP_ERR_INVALID_STATE;
    bool current = epoch && display_policy_finish_epoch(epoch, err, true);
    if (!current || err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_SUPPORTED)
        httpd_resp_set_status(req, "409 Conflict");
    else if (err != ESP_OK)
        httpd_resp_set_status(req, "500 Internal Server Error");

    char json[256];
    snprintf(json, sizeof(json),
             "{\"ok\":%s,\"trial\":\"jd37-lut-gray\",\"waveform\":\"register-lut\","
             "\"write_attempted\":%s,\"readback_matched\":%s,\"refresh_complete\":%s,"
             "\"refresh_ms\":%u,\"error\":\"%s\"}",
             current && err == ESP_OK ? "true" : "false",
             result.write_attempted ? "true" : "false",
             result.readback_matched ? "true" : "false",
             result.refresh_complete ? "true" : "false",
             (unsigned)result.refresh_ms,
             esp_err_to_name(current ? err : ESP_ERR_INVALID_STATE));
    esp_err_t ret = httpd_resp_sendstr(req, json);
    power_mgr_operation_end(hold);
    return ret;
}

#ifdef MSP_ID37_REFRESH_LAB
static bool jd37_refresh_mode(const char *mode, epd_jd37_trial_t *trial)
{
    static const struct {
        const char *name;
        epd_jd37_trial_t trial;
    } modes[] = {
        {"jd37-ref", EPD_JD37_REF},
        {"jd37-color-fast", EPD_JD37_COLOR_FAST},
        {"jd37-window", EPD_JD37_WINDOW},
        {"jd37-window-fast", EPD_JD37_WINDOW_FAST},
        {"jd37-bw-fast", EPD_JD37_BW_FAST},
        {"jd37-bw-window", EPD_JD37_BW_WINDOW},
        {"jd37-bw-tune", EPD_JD37_BW_TUNE},
        {"jd37-bw-14", EPD_JD37_BW_14},
        {"jd37-bw-20", EPD_JD37_BW_20},
        {"jd37-bw-kick", EPD_JD37_BW_KICK},
        {"jd37-bw-shape", EPD_JD37_BW_SHAPE},
        {"jd37-clock-cycle", EPD_JD37_CLOCK_CYCLE},
        {"jd37-clock-auto", EPD_JD37_CLOCK_AUTO},
    };
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        if (strcmp(mode, modes[i].name) == 0) {
            if (trial) *trial = modes[i].trial;
            return true;
        }
    }
    return false;
}

static esp_err_t jd37_refresh_work(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    char mode[24];
    epd_jd37_trial_t trial;
    if (!http_get_query_param(req, "mode", mode, sizeof(mode)) || !jd37_refresh_mode(mode, &trial)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Invalid ID37 trial\"}");
    }
    /* The driver bounds the whole sequence, including the clock cycle. */
    uint32_t hold = power_mgr_operation_begin(600000);
    if (!hold) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Device busy\"}");
    }
    epd_jd37_trial_result_t result = {0};
    unsigned epoch = display_policy_begin_manual_display();
    esp_err_t err = epoch ? epd_jd37_refresh_trial(trial, epoch, &result) : ESP_ERR_INVALID_STATE;
    enum { MAX_STEPS = sizeof(result.step_ms) / sizeof(result.step_ms[0]) };
    _Static_assert(MAX_STEPS == 7, "ID37 clock cycle length");
    bool cycle = trial == EPD_JD37_CLOCK_CYCLE || trial == EPD_JD37_CLOCK_AUTO;
    unsigned expected = cycle ? MAX_STEPS : 1;
    if (result.completed_steps > expected || (err == ESP_OK && result.completed_steps != expected)) {
        err = ESP_ERR_INVALID_RESPONSE;
        result.stage = "steps";
        result.completed_steps = 0;
        result.refresh_complete = false;
    }
    /* Only completed updates count, even when the last attempted LUT failed. */
    result.ink_only_mask &= (1u << result.completed_steps) - 1u;
    if (epoch && !display_policy_finish_epoch(epoch, err, true)) err = ESP_ERR_INVALID_STATE;
    if (err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_SUPPORTED)
        httpd_resp_set_status(req, "409 Conflict");
    else if (err != ESP_OK)
        httpd_resp_set_status(req, "500 Internal Server Error");

    /* One comma and up to ten decimal digits per uint32_t. */
    char steps[11 * MAX_STEPS + 1] = {0};
    size_t used = 0;
    for (unsigned i = 0; i < result.completed_steps; ++i) {
        int len = snprintf(steps + used, sizeof(steps) - used, "%s%u",
                           i ? "," : "", (unsigned)result.step_ms[i]);
        if (len < 0 || (size_t)len >= sizeof(steps) - used) {
            httpd_resp_set_status(req, "500 Internal Server Error");
            power_mgr_operation_end(hold);
            return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"ID37 timing overflow\"}");
        }
        used += (size_t)len;
    }
    char json[512];
    int n = snprintf(json, sizeof(json),
        "{\"ok\":%s,\"trial\":\"%s\",\"stage\":\"%s\","
        "\"base_ms\":%u,\"update_ms\":%u,\"refresh_ms\":%u,\"total_ms\":%u,"
        "\"completed_steps\":%u,\"step_ms\":[%s],\"ink_only_mask\":%u,"
        "\"x\":%u,\"y\":%u,\"w\":%u,\"h\":%u,"
        "\"readback_matched\":%s,\"refresh_complete\":%s,\"error\":\"%s\"}",
        err == ESP_OK ? "true" : "false", mode, result.stage ? result.stage : "begin",
        (unsigned)result.base_ms, (unsigned)result.update_ms, (unsigned)result.refresh_ms,
        (unsigned)result.total_ms, result.completed_steps, steps, result.ink_only_mask,
        (unsigned)result.x, (unsigned)result.y,
        (unsigned)result.w, (unsigned)result.h, result.readback_matched ? "true" : "false",
        result.refresh_complete ? "true" : "false", esp_err_to_name(err));
    if (n < 0 || (size_t)n >= sizeof(json)) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        strcpy(json, "{\"ok\":false,\"error\":\"ID37 response too long\"}");
    }
    esp_err_t ret = httpd_resp_sendstr(req, json);
    power_mgr_operation_end(hold);
    return ret;
}
#endif

static esp_err_t gray4_trial_work(httpd_req_t *req)
{
    char mode[24]={0};
    if (!http_get_query_param(req,"mode",mode,sizeof(mode))) {
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Missing Gray4 mode");
    }
    unsigned requested_hz = strcmp(mode,"jd37-gray-frame-120") == 0 ? 120u : 100u;
    const bool v2_photo = !strcmp(mode,"bwr42-v2-photo");
    const bool bwr_v2 = v2_photo || !strcmp(mode,"bwr42-v2-ramp");
    const bool bwr_photo = v2_photo || !strcmp(mode,"bwr42-photo");
    const bool tricolor = bwr_v2 || bwr_photo || !strcmp(mode,"bwr42-ramp");
    const bool hink_v2_photo = !strcmp(mode,"a51-gray16-v2-photo");
    const bool hink_v2 = hink_v2_photo || !strcmp(mode,"a51-gray16-v2-ramp");
    const bool lift_photo = !strcmp(mode,"a51-lift-photo");
    const bool lift = lift_photo || !strcmp(mode,"a51-lift-ramp");
    const bool hink_photo = lift_photo || hink_v2_photo || !strcmp(mode,"a51-gray16-photo");
    const bool grain_card = !strcmp(mode,"a51-grain-card");
    const bool hink = lift || grain_card || hink_v2 || hink_photo || !strcmp(mode,"a51-gray16-ramp");
    const bool lab_photo = hink_photo || bwr_photo || !strcmp(mode,"gray42-photo");
    const bool lab = hink || lab_photo || tricolor || !strcmp(mode,"gray42-ramp");
    const epd_panel_t active = epd_get_panel();
    bool highlight_frame = !strcmp(mode,"id26-gray16-v3-frame");
    bool highlight = highlight_frame || !strcmp(mode,"id26-gray16-v3");
    bool exposure_frame = highlight_frame || !strcmp(mode,"id26-gray16-v2-frame");
    bool exposure = highlight || exposure_frame || !strcmp(mode,"id26-gray16-v2");
    bool gray16_frame = exposure_frame || !strcmp(mode,"id26-gray16-frame");
    bool gray16 = exposure || gray16_frame || !strcmp(mode,"id26-gray16");
    bool id26 = gray16 || !strcmp(mode,"id26-gray4") || !strcmp(mode,"id26-gray-frame");
    bool photo = lab_photo || gray16_frame || requested_hz == 120 || !strcmp(mode,"jd37-gray-frame") || !strcmp(mode,"id26-gray-frame");
    if (!lab && !id26 && !photo && strcmp(mode,"jd37-gray-trial") != 0) {
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Unknown Gray4 mode");
    }
    char wanted[12]={0}, actual[12];
    snprintf(actual,sizeof(actual),"%d",(int)active);
    if (lab ? ((hink ? active!=EPD_PANEL_HINK_E0583A51_BW : !epd_gray42_method(active)) || (tricolor && !epd_supports_bwr42_trial(active)) ||
               !http_get_query_param(req,"panel",wanted,sizeof(wanted)) ||
               strcmp(wanted,actual)!=0) : active != (id26 ? EPD_PANEL_REF_UC8176_42_BW : EPD_PANEL_REF_JD79668_42_BWRY)) {
        httpd_resp_set_type(req,"application/json");
        httpd_resp_set_status(req,"409 Conflict");
        return httpd_resp_sendstr(req,"{\"ok\":false,\"error\":\"当前屏幕与测试波形不匹配\"}");
    }
    const size_t bytes = hink_photo ? 155520u : photo ? ((gray16 || lab_photo) ? 60000u : 30000u) : 0;
    if (req->content_len != bytes) {
        httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid grayscale frame length");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req,"application/json");
    uint32_t hold=power_mgr_operation_begin(600000);
    if (!hold) {
        httpd_resp_set_status(req,"503 Service Unavailable");
        return httpd_resp_sendstr(req,"{\"ok\":false,\"error\":\"设备正忙\"}");
    }
    uint8_t *frame=photo?malloc(bytes):NULL;
    esp_err_t ret=ESP_OK;
    unsigned epoch=0;
    if (photo && !frame) {
        httpd_resp_set_status(req,"503 Service Unavailable");
        ret=httpd_resp_sendstr(req,"{\"ok\":false,\"error\":\"灰阶帧内存不足\"}");
        goto done;
    }
    epoch=display_policy_begin_manual_display();
    if (photo && epoch) {
        http_receive_t rx;http_receive_init(&rx,HTTP_RECEIVE_UPLOAD_MS);
        for (size_t got=0;got<bytes;) {
            int n=http_receive_chunk(req,&rx,(char *)frame+got,bytes-got);
            if (n<=0) {
                display_policy_finish_epoch(epoch,ESP_FAIL,true);
                ret=ESP_FAIL;goto done;
            }
            got+=(size_t)n;
        }
    }
    esp_err_t err;
#if EPD_HAS_ROTATION_42
    if (frame && epoch) epd_orient_gray_frame(frame, bytes);
#endif
    if (!epoch) err=ESP_ERR_INVALID_STATE;
    else if (lift) err=epd_hink_gray_lift_trial(frame,bytes,epoch);
    else if (grain_card) err=epd_hink_gray_grain_card(epoch);
    else if (hink_v2) err=epd_hink_gray16_trial_v2(frame,bytes,epoch);
    else if (hink) err=epd_hink_gray16_trial(frame,bytes,epoch);
    else if (bwr_v2) err=epd_bwr42_trial_v2(active,frame,bytes,epoch);
    else if (tricolor) err=epd_bwr42_trial(active,frame,bytes,epoch);
    else if (lab) err=epd_gray42_trial(active,frame,bytes,epoch);
    else if (highlight) err=epd_id26_gray16_highlight_trial(frame,bytes,epoch);
    else if (exposure) err=epd_id26_gray16_exposure_trial(frame,bytes,epoch);
    else if (gray16) err=epd_id26_gray16_trial(frame,bytes,epoch);
    else if (id26) err=epd_id26_gray_trial(frame,bytes,epoch);
    else err=epd_jd37_gray_trial(frame,bytes,epoch,requested_hz);
    bool current=epoch && display_policy_finish_epoch(epoch,err,true);
    if (!current || err==ESP_ERR_INVALID_STATE || err==ESP_ERR_NOT_SUPPORTED)
        httpd_resp_set_status(req,"409 Conflict");
    else if (err!=ESP_OK) httpd_resp_set_status(req,"500 Internal Server Error");
    if (current && err==ESP_OK && tricolor) {
        char json[128];
        snprintf(json,sizeof(json),"{\"ok\":true,\"panel\":%d,\"method\":\"%s\",\"black_steps\":8,\"red_steps\":8}",
                 (int)active,bwr_v2 ? "ssd1619-bwr-single-v2" : "ssd1619-bwr-fade");
        ret=httpd_resp_sendstr(req,json);
    } else if (current && err==ESP_OK && grain_card) {
        ret=httpd_resp_sendstr(req,"{\"ok\":true,\"panel\":61,\"method\":\"a51-grain-card\",\"steps_per_row\":8}");
    } else if (current && err==ESP_OK && lab) {
        char json[128];
        const char *method=lift?"a51-lift-v1":hink_v2 ? "a51-gray16-v2" : hink ? "a51-gray16-v1" : epd_gray42_method(active);
        snprintf(json,sizeof(json),"{\"ok\":true,\"panel\":%d,\"input_levels\":16,\"method\":\"%s\"}",(int)active,method);
        ret=httpd_resp_sendstr(req,json);
    } else if (current && err==ESP_OK && highlight) {
        ret=httpd_resp_sendstr(req,"{\"ok\":true,\"trial\":\"id26-gray16-v3\",\"waveform\":\"register-lut\",\"passes\":6}");
    } else if (current && err==ESP_OK && exposure) {
        ret=httpd_resp_sendstr(req,"{\"ok\":true,\"trial\":\"id26-gray16-v2\",\"waveform\":\"register-lut\",\"passes\":6}");
    } else if (current && err==ESP_OK && gray16) {
        ret=httpd_resp_sendstr(req,"{\"ok\":true,\"trial\":\"id26-gray16-v1\",\"waveform\":\"register-lut\",\"passes\":3}");
    } else if (current && err==ESP_OK && id26) {
        ret=httpd_resp_sendstr(req,"{\"ok\":true,\"trial\":\"id26-gray4-v1\",\"waveform\":\"register-lut\",\"passes\":1}");
    } else if (current && err==ESP_OK) {
        char json[96];
        snprintf(json,sizeof(json),
                 "{\"ok\":true,\"trial\":\"jd37-bw-transition-v1\",\"passes\":2,\"requested_hz\":%u}",
                 requested_hz);
        ret=httpd_resp_sendstr(req,json);
    } else {
        ret=httpd_resp_sendstr(req,"{\"ok\":false,\"error\":\"实验刷新失败或已被取代\"}");
    }
done:
    free(frame);
    power_mgr_operation_end(hold);
    return ret;
}

static esp_err_t clear_screen_work(httpd_req_t *req)
{
    httpd_resp_set_type(req,"application/json");
    unsigned epoch=display_policy_begin_manual_display();
    esp_err_t err=epoch ? epd_clear_screen_epoch(epoch) : ESP_ERR_INVALID_STATE;
    bool current=epoch && display_policy_finish_epoch(epoch,err,true);
    if (!current || err==ESP_ERR_INVALID_STATE) {
        httpd_resp_set_status(req,"409 Conflict");
        return httpd_resp_sendstr(req,"{\"ok\":false,\"msg\":\"screen clear superseded\"}");
    }
    if (err!=ESP_OK) {
        char json[128];
        httpd_resp_set_status(req,"500 Internal Server Error");
        snprintf(json,sizeof(json),"{\"ok\":false,\"msg\":\"screen clear failed\",\"error\":\"%s\"}",esp_err_to_name(err));
        return httpd_resp_sendstr(req,json);
    }
    return httpd_resp_sendstr(req,"{\"ok\":true,\"mode\":\"clear\"}");
}

static esp_err_t epd_test_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_epd_ready(req))
        return ESP_OK;
    httpd_resp_set_type(req, "application/json");

    /* Retain enough space to reject removed trial modes without falling
     * through to the default diagnostic when a query value is truncated. */
    char mode[24] = {0};
    if (http_get_query_param(req, "mode", mode, sizeof(mode))) {
#ifdef MSP_ID37_REFRESH_LAB
        if (jd37_refresh_mode(mode, NULL)) {
            if (req->content_len) {
                httpd_resp_set_status(req, "400 Bad Request");
                httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Unexpected request body\"}");
                return ESP_FAIL; /* Close rather than retain unread bytes. */
            }
            if (epd_get_panel() != EPD_PANEL_REF_JD79668_42_BWRY) {
                httpd_resp_set_status(req, "409 Conflict");
                return httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"Only ID37 is supported\"}");
            }
            return http_async_dispatch(req, jd37_refresh_work, HTTP_ASYNC_SLOW);
        }
#endif
        const bool read_register_lut = !strcmp(mode,"jd37-read-reg-lut");
        const bool gray_register_lut = !strcmp(mode,"jd37-lut-gray");
        if (read_register_lut || gray_register_lut || !strcmp(mode,"jd37-read-mtp")) {
            if (epd_get_panel()!=EPD_PANEL_REF_JD79668_42_BWRY) {
                httpd_resp_set_status(req,"409 Conflict");
                return httpd_resp_sendstr(req,"{\"ok\":false,\"error\":\"仅支持 ID37\"}");
            }
            esp_err_t (*work)(httpd_req_t *) = jd37_mtp_work;
            if (read_register_lut) work = jd37_reg_lut_work;
            if (gray_register_lut) work = jd37_gray_lut_work;
            return http_async_dispatch(req,work,HTTP_ASYNC_SLOW);
        }
        if (!strcmp(mode,"a51-lift-ramp") || !strcmp(mode,"a51-lift-photo") ||
            !strcmp(mode,"a51-grain-card") || !strcmp(mode,"a51-gray16-ramp") || !strcmp(mode,"a51-gray16-photo") ||
            !strcmp(mode,"a51-gray16-v2-ramp") || !strcmp(mode,"a51-gray16-v2-photo") ||
            !strcmp(mode,"gray42-ramp") || !strcmp(mode,"gray42-photo") ||
            !strcmp(mode,"bwr42-ramp") || !strcmp(mode,"bwr42-photo") ||
            !strcmp(mode,"bwr42-v2-ramp") || !strcmp(mode,"bwr42-v2-photo") ||
            !strcmp(mode,"jd37-gray-trial") || !strcmp(mode,"jd37-gray-frame") ||
            !strcmp(mode,"jd37-gray-frame-120") || !strcmp(mode,"id26-gray4") ||
            !strcmp(mode,"id26-gray-frame") || !strcmp(mode,"id26-gray16") || !strcmp(mode,"id26-gray16-frame") ||
            !strcmp(mode,"id26-gray16-v2") || !strcmp(mode,"id26-gray16-v2-frame") ||
            !strcmp(mode,"id26-gray16-v3") || !strcmp(mode,"id26-gray16-v3-frame")) {
            return http_async_dispatch(req,gray4_trial_work,HTTP_ASYNC_SLOW);
        }
        if (strcmp(mode, "jd37-codes") == 0) {
            if (epd_get_panel() != EPD_PANEL_REF_JD79668_42_BWRY) {
                httpd_resp_set_status(req,"409 Conflict");
                return httpd_resp_sendstr(req,"{\"ok\":false,\"msg\":\"仅支持 ID37\"}");
            }
            unsigned epoch = display_policy_begin_manual_display();
            esp_err_t err = epd_jd37_code_bars(epoch);
            bool current = epoch && display_policy_finish_epoch(epoch, err, true);
            if (!current || err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_SUPPORTED)
                httpd_resp_set_status(req,"409 Conflict");
            else if (err != ESP_OK) httpd_resp_set_status(req,"500 Internal Server Error");
            return httpd_resp_sendstr(req, current && err==ESP_OK ?
                "{\"ok\":true,\"waveform\":\"mtp\",\"bytes\":30000}" :
                "{\"ok\":false,\"msg\":\"色带刷新未完成\"}");
        }
        if (strcmp(mode,"clear")==0) {
            if (epd_get_panel()==EPD_PANEL_HINK_E0583A51_BW)
                return http_async_dispatch(req,clear_screen_work,HTTP_ASYNC_SLOW);
            return clear_screen_work(req);
        }

        epd_refresh_mode_t candidate;
        if (strcmp(mode, "fast") == 0) {
            candidate = EPD_REFRESH_FAST;
        } else if (strcmp(mode, "partial") == 0) {
            candidate = EPD_REFRESH_PARTIAL;
        } else {
            httpd_resp_set_status(req, "400 Bad Request");
            httpd_resp_set_type(req, "application/json");
            httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"invalid refresh test mode\"}");
            return ESP_OK;
        }

        unsigned epoch = display_policy_begin_manual_display();
        epd_refresh_test_result_t result;
        esp_err_t err;
        switch (epd_get_panel()) {
        case EPD_PANEL_REF_UC8159_75_LOW_BW:
            err = epd_uc8159_refresh_test(candidate, &result);
            break;
        case EPD_PANEL_SSD16XX_213_BW:
            err = epd_ssd16xx_213_refresh_test(candidate, &result);
            break;
        case EPD_PANEL_GD7965_UC8179_75_BW:
            err = epd_gd7965_75_refresh_test(candidate, &result);
            break;
        default:
            err = ESP_ERR_NOT_SUPPORTED;
            break;
        }
        if (err != ESP_OK) {
            (void)display_policy_finish_epoch(epoch, err, true);
            httpd_resp_set_status(req, err == ESP_ERR_NOT_SUPPORTED
                                           ? "409 Conflict"
                                           : "500 Internal Server Error");
            httpd_resp_set_type(req, "application/json");
            char json[160];
            snprintf(json, sizeof(json),
                     "{\"ok\":false,\"msg\":\"refresh test failed\",\"error\":\"%s\"}",
                     esp_err_to_name(err));
            httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
            return ESP_OK;
        }

        if (!display_policy_finish_epoch(epoch, ESP_OK, true)) {
            httpd_resp_set_status(req, "409 Conflict");
            httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"refresh test superseded\"}");
            return ESP_OK;
        }
        char json[256];
        snprintf(json, sizeof(json),
                 "{\"ok\":true,\"panel\":%d,\"mode\":\"%s\",\"baseline_ms\":%lu,"
                 "\"candidate_ms\":%lu,\"baseline_busy_ok\":%s,"
                 "\"candidate_busy_ok\":%s,\"rect\":[%d,%d,%d,%d]}",
                 (int)epd_get_panel(),
                 epd_refresh_mode_name(candidate),
                 (unsigned long)result.baseline_ms,
                 (unsigned long)result.candidate_ms,
                 result.baseline_busy_ok ? "true" : "false",
                 result.candidate_busy_ok ? "true" : "false",
                 result.x, result.y, result.w, result.h);
        httpd_resp_set_type(req, "application/json");
        httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
        return ESP_OK;
    }

    unsigned epoch = display_policy_begin_manual_display();
    epd_ac073_diagnostic_t diag;
    esp_err_t err = epd_display_test_pattern_diagnostic_epoch(&diag, epoch);
    char driver_json[1024];
    if (!http_ac073_driver_json(driver_json, sizeof(driver_json), epd_get_panel(), &diag))
        snprintf(driver_json, sizeof(driver_json), "null");
    if (err != ESP_OK) {
        (void)display_policy_finish_epoch(epoch, err, true);
        ESP_LOGE(TAG, "EPD test pattern failed: panel=%d error=%s",
                 (int)epd_get_panel(), esp_err_to_name(err));
        httpd_resp_set_status(req, err == ESP_ERR_INVALID_STATE ? "409 Conflict" : "500 Internal Server Error");
        char json[1280];
        snprintf(json, sizeof(json),
                 "{\"ok\":false,\"msg\":\"EPD test failed\",\"error\":\"%s\",\"panel\":%d,\"epd_driver\":%s}",
                 esp_err_to_name(err), (int)epd_get_panel(), driver_json);
        httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
        return ESP_OK;
    }
    if (!display_policy_finish_epoch(epoch, ESP_OK, true)) {
        httpd_resp_set_status(req, "409 Conflict");
        char json[1280];
        snprintf(json, sizeof(json), "{\"ok\":false,\"msg\":\"test pattern superseded\",\"epd_driver\":%s}", driver_json);
        httpd_resp_sendstr(req, json);
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    char json[1280];
    snprintf(json, sizeof(json), "{\"ok\":true,\"epd_driver\":%s}", driver_json);
    httpd_resp_sendstr(req, json);
    return ESP_OK;
}

static esp_err_t font_test_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_epd_ready(req))
        return ESP_OK;

    font_ext_refresh();
    font_ext_info_t fonts[FONT_EXT_COUNT] = {0};
    font_ext_get_info(fonts);
    const font_ext_info_t *font24 = NULL;
    const font_ext_info_t *font32 = NULL;
    for (int i = 0; i < FONT_EXT_COUNT; i++) {
        if (fonts[i].px == 24)
            font24 = &fonts[i];
        else if (fonts[i].px == 32)
            font32 = &fonts[i];
    }

    fb_t *fb = fb_create();
    if (!fb) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "framebuffer alloc failed");
        return ESP_OK;
    }
    fb_clear(fb);

    const int W = fb->width;
    const int H = fb->height;
    const int m = (W >= 360) ? 14 : 8;
    int y = (H >= 300) ? 12 : 6;

    fb_rect(fb, 0, 0, W, H, COLOR_BLACK);
    ui_draw_text_px(fb, m, y, "字库预览", COLOR_BLACK,
                    (W >= 360) ? 30 : 24);
    y += (W >= 360) ? 31 : 26;

    char line[128];
    snprintf(line, sizeof(line), "16:BUILTIN 24:%s %luK 32:%s %luK",
             (font24 && font24->present) ? "OK" : "--",
             (font24 && font24->present) ? (unsigned long)(font24->file_size / 1024) : 0UL,
             (font32 && font32->present) ? "OK" : "--",
             (font32 && font32->present) ? (unsigned long)(font32->file_size / 1024) : 0UL);
    ui_draw_text_px_maxw(fb, m, y, line, COLOR_BLACK, 16, W - 2 * m);
    y += 18;

    fb_hline(fb, m, y, W - 2 * m, COLOR_BLACK);
    y += 7;

    const int label_w = (W >= 360) ? 54 : 42;
    const int sample_x = m + label_w;
    const int sample_w = W - sample_x - m;

    ui_draw_text_px(fb, m, y + 4, "24px", COLOR_BLACK, 16);
    fb_utf8_px_maxw(fb, sample_x, y, "日历 天气 待办",
                    COLOR_BLACK, 24, sample_w);
    y += 28;
    ui_draw_text_px(fb, m, y + 4, "24px", COLOR_BLACK, 16);
    fb_utf8_px_maxw(fb, sample_x, y, "0123456789 23:59", COLOR_BLACK, 24, sample_w);
    y += 28;
    ui_draw_text_px(fb, m, y + 4, "24px", COLOR_BLACK, 16);
    fb_utf8_px_maxw(fb, sample_x, y, "℃ ￥ ± % / () !?", COLOR_BLACK, 24, sample_w);
    y += 32;

    fb_hline(fb, m, y - 5, W - 2 * m, COLOR_BLACK);
    ui_draw_text_px(fb, m, y + 7, "32px", COLOR_BLACK, 16);
    fb_utf8_px_maxw(fb, sample_x, y, "2026-06-21", COLOR_BLACK, 32, sample_w);
    y += 38;
    ui_draw_text_px(fb, m, y + 7, "32px", COLOR_BLACK, 16);
    fb_utf8_px_maxw(fb, sample_x, y, "25℃ 88% ￥9.9", COLOR_BLACK, 32, sample_w);
    y += 40;

    fb_hline(fb, m, y - 5, W - 2 * m, COLOR_BLACK);
    if (H - y > 34) {
        ui_draw_text_px(fb, m, y + 7, "32px", COLOR_BLACK, 16);
        fb_utf8_px_maxw(fb, sample_x, y, "12:34 98%", COLOR_BLACK, 32, sample_w);
    }

    unsigned epoch = display_policy_begin_manual_display();
    esp_err_t err = epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, epoch);
    if (err != ESP_OK) {
        (void)display_policy_finish_epoch(epoch, err, true);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "font test failed");
        return ESP_OK;
    }
    if (!display_policy_finish_epoch(epoch, ESP_OK, true)) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "{\"ok\":false,\"msg\":\"font test superseded\"}");
        return ESP_OK;
    }

    char json[192];
    snprintf(json, sizeof(json),
             "{\"ok\":true,\"font16Builtin\":true,\"font24\":%s,\"font32\":%s}",
             (font24 && font24->present) ? "true" : "false",
             (font32 && font32->present) ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static void epd_repair_task(void *arg)
{
    int packed = (int)(intptr_t)arg;
    int cycles = packed & 0xFF;
    int pattern = (packed >> 8) & 0xFF;
    esp_err_t err = epd_repair_ghosting(cycles, pattern);
    if (!display_policy_finish_epoch(s_epd_repair_epoch, err, true))
        ESP_LOGI(TAG, "EPD ghost repair completed but was superseded");
    if (err != ESP_OK)
        ESP_LOGW(TAG, "EPD ghost repair failed: %s", esp_err_to_name(err));
    s_epd_repair_task = NULL;
    vTaskDelete(NULL);
}

static esp_err_t epd_repair_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!http_require_epd_ready(req))
        return ESP_OK;

    int cycles = 1;
    int pattern = 0;
    if (req->content_len > 0) {
        char buf[128] = {0};
        if (!http_read_request_body(req, buf, sizeof(buf), "invalid request body"))
            return ESP_OK;
        cJSON *root = cJSON_Parse(buf);
        if (root) {
            cJSON *jc = cJSON_GetObjectItem(root, "cycles");
            if (jc && cJSON_IsNumber(jc))
                cycles = jc->valueint;
            cJSON *jp = cJSON_GetObjectItem(root, "pattern");
            if (jp && cJSON_IsNumber(jp))
                pattern = jp->valueint;
            cJSON_Delete(root);
        }
    }
    if (cycles < 1) cycles = 1;
    if (cycles > 8) cycles = 8;
    if (pattern < 0 || pattern > 2) pattern = 0;

    if (s_epd_repair_task) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"busy\":true,\"msg\":\"repair already running\"}");
        return ESP_OK;
    }

    s_epd_repair_epoch = display_policy_begin_manual_display();
    int packed = (cycles & 0xFF) | ((pattern & 0xFF) << 8);
    BaseType_t ok = xTaskCreate(epd_repair_task, "epd_repair", EPD_REPAIR_TASK_STACK,
                                (void *)(intptr_t)packed, 4, &s_epd_repair_task);
    if (ok != pdPASS) {
        (void)display_policy_finish_epoch(s_epd_repair_epoch, ESP_ERR_NO_MEM, true);
        s_epd_repair_task = NULL;
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"ok\":false,\"busy\":false,\"msg\":\"task create failed\"}");
        return ESP_OK;
    }

    char json[96];
    snprintf(json, sizeof(json), "{\"ok\":true,\"busy\":true,\"cycles\":%d,\"pattern\":%d}",
             cycles, pattern);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static void send_spiffs_action_result(httpd_req_t *req, esp_err_t err, bool reboot_required)
{
    char json[160];
    snprintf(json, sizeof(json),
             "{\"ok\":%s,\"spiffs_ok\":%s,\"err\":\"%s\",\"reboot_required\":%s}",
             err == ESP_OK ? "true" : "false",
             spiffs_mount_is_mounted() ? "true" : "false",
             err == ESP_OK ? "ESP_OK" : esp_err_to_name(err),
             reboot_required ? "true" : "false");
    if (err != ESP_OK)
        httpd_resp_set_status(req, "500 Internal Server Error");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t spiffs_remount_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!drain_request_body(req)) return ESP_FAIL;

    esp_err_t err = spiffs_mount_retry();
    send_spiffs_action_result(req, err, err == ESP_OK);
    return ESP_OK;
}

static esp_err_t spiffs_format_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;

    char buf[128] = {0};
    if (!http_read_request_body(req, buf, sizeof(buf), "invalid request body"))
        return ESP_OK;

    cJSON *root = cJSON_Parse(buf);
    const char *confirm = root ? cJSON_GetStringValue(cJSON_GetObjectItem(root, "confirm")) : NULL;
    char confirm_norm[32] = {0};
    if (confirm) {
        size_t start = 0;
        size_t len = strlen(confirm);
        while (start < len && (unsigned char)confirm[start] <= ' ')
            start++;
        while (len > start && (unsigned char)confirm[len - 1] <= ' ')
            len--;
        size_t out_len = len - start;
        if (out_len >= sizeof(confirm_norm))
            out_len = sizeof(confirm_norm) - 1;
        for (size_t i = 0; i < out_len; i++) {
            char ch = confirm[start + i];
            confirm_norm[i] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 'a' + 'A') : ch;
        }
    }
    if (strcmp(confirm_norm, "FORMAT_SPIFFS") != 0) {
        if (root) cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing confirm");
        return ESP_OK;
    }
    cJSON_Delete(root);

    esp_err_t err = spiffs_mount_format_and_mount();
    send_spiffs_action_result(req, err, err == ESP_OK);
    if (err == ESP_OK) {
        http_async_note_reboot(true);
        if (xTaskCreate(reboot_task, "reboot", 2048, NULL, 5, NULL) != pdPASS)
            http_async_note_reboot(false);
    }
    return ESP_OK;
}

esp_err_t http_app_start(const http_app_config_t *cfg)
{
    if (!cfg || !cfg->mount_path || !cfg->upload_path) return ESP_ERR_INVALID_ARG;
    if (s_server) return ESP_ERR_INVALID_STATE;
    s_cfg = *cfg;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.uri_match_fn      = httpd_uri_match_wildcard;
    config.recv_wait_timeout  = 8;
    config.send_wait_timeout  = 15;
    config.stack_size         = 16384;
    config.lru_purge_enable   = true;
    config.max_open_sockets   = MSP_HTTP_MAX_OPEN_SOCKETS;

    http_auth_load_from_nvs();

    static const httpd_uri_t uris[] = {
        /* core pages */
        { "/",              HTTP_GET,  index_get_handler,          NULL },
        { "/config",        HTTP_GET,  config_get_handler,         NULL },
        { "/gallery",       HTTP_GET,  gallery_page_get_handler,   NULL },
        { "/weather",       HTTP_GET,  weather_page_get_handler,   NULL },
        { "/clock",         HTTP_GET,  clock_page_get_handler,     NULL },
        { "/calendar",      HTTP_GET,  calendar_page_get_handler,  NULL },
        { "/message",       HTTP_GET,  message_page_get_handler,   NULL },
        { "/favicon.ico",   HTTP_GET,  favicon_get_handler,        NULL },
        { "/miaooaim-mark.png", HTTP_GET, miaooaim_mark_png_get_handler, NULL },
        { "/ui.css", HTTP_GET, ui_css_get_handler, NULL },
        { "/ui-shell.css", HTTP_GET, ui_shell_css_get_handler, NULL },
        { "/ui-mobile.css", HTTP_GET, ui_mobile_css_get_handler, NULL },
        { "/ui.js", HTTP_GET, ui_js_get_handler, NULL },
        { "/feature_help.js", HTTP_GET, feature_help_js_get_handler, NULL },
        { "/image_processor.js", HTTP_GET, image_processor_js_get_handler, NULL },
        { "/opendisplay_dither.js", HTTP_GET, opendisplay_dither_js_get_handler, NULL },
        { "/status",        HTTP_GET,  status_get_handler,         NULL },
        { "/diagnostics",   HTTP_GET,  device_diagnostics_get,     NULL },
        /* gallery (http_gallery.c) */
        { "/gallery_save", HTTP_POST, gallery_snapshot_post_handler,     NULL },
        { "/upload",        HTTP_POST, gallery_upload_post_handler,       NULL },
        { "/images",        HTTP_GET,  gallery_images_get_handler,        NULL },
        { "/image",         HTTP_GET,  gallery_image_get_handler,         NULL },
        { "/show",          HTTP_POST, gallery_show_post_handler,         NULL },
        { "/delete_image",  HTTP_POST, gallery_delete_image_post_handler, NULL },
        { "/delete",        HTTP_POST, gallery_delete_post_handler,       NULL },
        /* wifi & panel config (http_app.c) */
        { "/wifi_status",   HTTP_GET,  wifi_status_get_handler,    NULL },
        { "/scan",          HTTP_GET,  scan_get_handler,           NULL },
        { "/wifi_connect",  HTTP_POST, wifi_connect_post_handler,  NULL },
        { "/wifi_forget",   HTTP_POST, wifi_forget_post_handler,   NULL },
        { "/panel_config",  HTTP_GET,  panel_config_get_handler,   NULL },
        { "/panel_config",  HTTP_POST, panel_config_post_handler,  NULL },
        { "/ui_color_config", HTTP_GET,  ui_color_config_get_handler,  NULL },
        { "/ui_color_config", HTTP_POST, ui_color_config_post_handler, NULL },
        { "/welcome_config", HTTP_GET,  welcome_config_get_handler,  NULL },
        { "/welcome_config", HTTP_POST, welcome_config_post_handler, NULL },
        /* slideshow, weather, clock, msg config (http_app.c) */
        { "/slideshow",     HTTP_GET,  slideshow_get_handler,      NULL },
        { "/slideshow",     HTTP_POST, slideshow_post_handler,     NULL },
        { "/weather_config", HTTP_GET,  weather_config_get_handler, NULL },
        { "/weather_locations", HTTP_POST, weather_locations_post_handler, NULL },
        { "/weather_regions.json", HTTP_GET, weather_regions_get_handler, NULL },
        { "/weather_config", HTTP_POST, weather_config_post_handler,NULL },
        { "/weather_show",   HTTP_POST, weather_show_post_handler,  NULL },
        { "/clock_config",   HTTP_GET,  clock_config_get_handler,   NULL },
        { "/clock_config",   HTTP_POST, clock_config_post_handler,  NULL },
        { "/clock_show",     HTTP_POST, clock_show_post_handler,    NULL },
        { "/msg_config",     HTTP_GET,  msg_config_get_handler,     NULL },
        { "/msg_config",     HTTP_POST, msg_config_post_handler,    NULL },
        { "/msg_show",       HTTP_POST, msg_show_post_handler,      NULL },
        { "/msg_image_show", HTTP_POST, msg_image_show_post_handler,NULL },
        /* canvas board (http_canvas.c) */
        { "/board",              HTTP_GET,  canvas_board_ui_get,      NULL },
        { "/canvas_layout",      HTTP_GET,  canvas_layout_get,        NULL },
        { "/canvas_layout",      HTTP_POST, canvas_layout_post,       NULL },
        { "/canvas_show",        HTTP_POST, canvas_show_post,         NULL },
        { "/canvas_icons",       HTTP_GET,  canvas_icons_get,         NULL },
        { "/canvas_icon_upload", HTTP_POST, canvas_icon_upload_post,  NULL },
        { "/canvas_icon_delete", HTTP_POST, canvas_icon_delete_post,  NULL },
        { "/canvas_image_list",   HTTP_GET,  canvas_image_list_get,    NULL },
        { "/canvas_image",        HTTP_GET,  canvas_image_get,         NULL },
        { "/canvas_image_upload", HTTP_POST, canvas_image_upload_post, NULL },
        { "/canvas_image_delete", HTTP_POST, canvas_image_delete_post, NULL },
        /* features (http_features.c) */
        { "/calendar_show",  HTTP_POST, feat_calendar_show_post,     NULL },
        { "/calendar_config", HTTP_GET, feat_calendar_config_get, NULL },
        { "/calendar_config", HTTP_POST, feat_calendar_config_post, NULL },
        { "/calendar_preview", HTTP_GET, feat_calendar_preview_get, NULL },
        { "/calendar_scene", HTTP_GET, feat_calendar_scene_get, NULL },
        { "/calendar_font", HTTP_GET, feat_calendar_font_get, NULL },
        { "/timetable",      HTTP_GET,  feat_timetable_ui_get,       NULL },
        { "/timetable.json", HTTP_GET,  feat_timetable_json_get,     NULL },
        { "/timetable",      HTTP_POST, feat_timetable_post,         NULL },
        { "/timetable_show", HTTP_POST, feat_timetable_show_post,    NULL },
        { "/todo",           HTTP_GET,  feat_todo_ui_get,            NULL },
        { "/todo.json",      HTTP_GET,  feat_todo_json_get,          NULL },
        { "/todo",           HTTP_POST, feat_todo_post,              NULL },
        { "/todo_show",      HTTP_POST, feat_todo_show_post,         NULL },
        { "/countdown",      HTTP_GET,  feat_countdown_ui_get,       NULL },
        { "/countdown_config", HTTP_GET,  feat_countdown_config_get,  NULL },
        { "/countdown_config", HTTP_POST, feat_countdown_config_post, NULL },
        { "/countdown_show", HTTP_POST, feat_countdown_show_post,    NULL },
        /* system */
        { "/version",       HTTP_GET,  version_get_handler,        NULL },
        { "/epd_test",      HTTP_POST, epd_test_post_handler,      NULL },
        { "/font_test",     HTTP_POST, font_test_post_handler,     NULL },
        { "/epd_repair",    HTTP_POST, epd_repair_post_handler,    NULL },
        { "/spiffs_remount", HTTP_POST, spiffs_remount_post_handler, NULL },
        { "/spiffs_format", HTTP_POST, spiffs_format_post_handler, NULL },
        { "/auth_config",   HTTP_GET,  auth_config_get_handler,    NULL },
        { "/auth_config",   HTTP_POST, auth_config_post_handler,   NULL },
        { "/power_config",  HTTP_GET,  power_config_get_handler,   NULL },
        { "/power_config",  HTTP_POST, power_config_post_handler,  NULL },
        { "/cpu_config",    HTTP_GET,  cpu_config_get_handler,     NULL },
        { "/cpu_config",    HTTP_POST, cpu_config_post_handler,    NULL },
        { "/button_modes",  HTTP_GET,  button_modes_get_handler,   NULL },
        { "/button_modes",  HTTP_POST, button_modes_post_handler,  NULL },
    };
    config.max_uri_handlers = sizeof(uris) / sizeof(uris[0]);
    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) return err;
    int registered = 0;
    for (int i = 0; i < (int)(sizeof(uris) / sizeof(uris[0])); i++) {
        esp_err_t rerr = httpd_register_uri_handler(s_server, &uris[i]);
        if (rerr == ESP_OK) {
            registered++;
        } else {
            ESP_LOGE(TAG, "Failed to register %s (%d): %s",
                     uris[i].uri, uris[i].method, esp_err_to_name(rerr));
            /* A partial route table is not a started application. Stopping
             * removes the already registered handlers and permits a retry. */
            esp_err_t stop_err = httpd_stop(s_server);
            if (stop_err == ESP_OK) s_server = NULL;
            else ESP_LOGE(TAG, "Failed to stop incomplete HTTP server: %s", esp_err_to_name(stop_err));
            return rerr;
        }
    }

    ESP_LOGI(TAG, "HTTP server started (%d/%d routes)",
             registered, (int)(sizeof(uris) / sizeof(uris[0])));
    return ESP_OK;
}
