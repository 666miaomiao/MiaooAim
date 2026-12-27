#include "network_resources.h"
#include <string.h>
#include <stdio.h>

#include "esp_err.h"
#include "esp_system.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "device_identity.h"
#include "device_usage.h"
#include "wifi_manager.h"
#include "spiffs_mount.h"
#include "http_app.h"
#include "mdns.h"
#include "epd.h"
#include "time_sync.h"
#include "scheduler.h"
#include "weather.h"
#include "clock_display.h"
#include "message_board.h"
#include "canvas_board.h"
#include "calendar_display.h"
#include "timetable.h"
#include "todo.h"
#include "countdown.h"
#include "nvs_utils.h"
#include "display_mode.h"
#include "battery_mon.h"
#include "button.h"
#include "fb_render.h"
#include "font_ext.h"
#include "ui_theme.h"
#include "ui_miaoyue_pages.h"
#include "ui_color_theme.h"
#include "welcome_config.h"
#include "display_policy.h"
#include "power_mgr.h"
#include "cpu_freq_config.h"
#include "service_status.h"
#include "esp_ota_ops.h"
#include "ota_boot.h"
#include "device_diagnostics.h"
#include "esp_app_desc.h"
#ifdef MSP_ID37_USB_LUT_LAB
#include "jd37_usb_lab.h"
#endif

static const char *TAG = "app";

#define BOOT_WELCOME_HOLD_MS 10000
#define BOOT_CLOCK_WEATHER_WAIT_MS 3000
#define BOOT_CALENDAR_WEATHER_WAIT_MS 20000
#define AP_WEB_IP "192.168.4.1"
static bool s_mdns_started;

/* Prefer the current router address, never a cached/disconnected STA address.
 * The hotspot remains the setup/recovery entry when STA has no usable lease. */
static bool app_primary_web_ip(char *out, size_t capacity)
{
    const char *sta_ip = wifi_manager_get_sta_ip();
    bool sta_ready = wifi_manager_sta_connected() && sta_ip && sta_ip[0] &&
                     strcmp(sta_ip, "0.0.0.0") != 0;
    snprintf(out, capacity, "%s", sta_ready ? sta_ip : AP_WEB_IP);
    return sta_ready;
}

static void log_web_access(void)
{
    char ip[20];
    bool sta_ready = app_primary_web_ip(ip, sizeof(ip));
    ESP_LOGI(TAG, "Ready. http://%s/ (%s)", ip,
             sta_ready ? "same router network" : "device hotspot");
    if (sta_ready) {
        ESP_LOGI(TAG, "After setup: join the same WiFi on your phone/computer and bookmark http://%s/", ip);
        if (s_mdns_started)
            ESP_LOGI(TAG, "Alternative address (mDNS): http://%s.local/", device_identity_get_mdns_hostname());
    }
    ESP_LOGI(TAG, "Setup/recovery: connect to hotspot \"%s\", then http://" AP_WEB_IP "/",
             device_identity_get_ap_ssid());
}

typedef esp_err_t (*optional_init_fn_t)(void);

static bool init_optional_service(app_service_t service, optional_init_fn_t init_fn)
{
    esp_err_t err = init_fn ? init_fn() : ESP_ERR_INVALID_ARG;
    bool available = err == ESP_OK;
    app_service_set_available(service, available);
    if (!available)
        ESP_LOGW(TAG, "Optional service %s unavailable: %s",
                 app_service_name(service), esp_err_to_name(err));
    return available;
}

static int count_bits8(uint8_t v)
{
    int n = 0;
    while (v) {
        n += v & 1u;
        v >>= 1;
    }
    return n;
}

static void log_welcome_fb_stats(const fb_t *fb)
{
    int black = 0;
    int red = 0;
    for (int i = 0; i < fb->plane_bytes; i++) {
        black += 8 - count_bits8(fb->black[i]);
        red += count_bits8(fb->red[i]);
    }
    ESP_LOGI(TAG, "Welcome FB stats: %dx%d black_px=%d red_px=%d",
             fb->width, fb->height, black, red);
}

static int welcome_draw_text(fb_t *fb, int x, int y, const char *text,
                             fb_color_t color, int scale)
{
    return ui_draw_fixed_text(fb, x, y, text, color, scale);
}

static int welcome_draw_text_maxw(fb_t *fb, int x, int y, const char *text,
                                  fb_color_t color, int scale, int max_w)
{
    return ui_draw_fixed_text_maxw(fb, x, y, text, color, scale, max_w);
}

static void welcome_draw_section_label(fb_t *fb, int x, int y,
                                       const char *label, fb_color_t color,
                                       int scale)
{
    ui_draw_section_label(fb, x, y, label, color, scale);
}

static void welcome_draw_footer(fb_t *fb, const char *left, const char *right)
{
    ui_draw_footer(fb, left, right);
}

static int normalize_saved_mode(int saved_mode, int mode_count, bool *write_back)
{
    if (write_back)
        *write_back = false;

    /* Keep a retired mode in NVS for rollback. It must never be restored
     * on a normal boot or on a timer wake with this firmware. */
    if (saved_mode == DISPLAY_MODE_RETIRED_7)
        return DISPLAY_MODE_CLOCK;

    if (saved_mode < 0 || saved_mode >= mode_count) {
        if (write_back)
            *write_back = true;
        return DISPLAY_MODE_CLOCK;
    }

    if (saved_mode == DISPLAY_MODE_SLIDESHOW && !power_mgr_saved_mode_has_marker()) {
        ESP_LOGW(TAG, "Saved slideshow mode has no v2 marker; treating it as legacy stale state");
        if (write_back)
            *write_back = true;
        return DISPLAY_MODE_CLOCK;
    }

    return saved_mode;
}

static esp_err_t render_welcome_screen(const welcome_config_t *welcome_cfg, unsigned epoch)
{
    fb_t *fb = fb_create_ui();
    if (!fb) { ESP_LOGE(TAG, "FB alloc failed"); return ESP_ERR_NO_MEM; }
    fb_clear(fb);

    if (ui426_is_target(fb)) {
        char ip[20], alternate[64] = "";
        bool connected = app_primary_web_ip(ip, sizeof(ip));
        if (connected && s_mdns_started)
            snprintf(alternate, sizeof(alternate), "%s.local", device_identity_get_mdns_hostname());
        battery_mon_poll();
        battery_status_t battery;
        battery_mon_get_status(&battery);
        ui426_connection_t view = {
            .connected = connected,
            .title = welcome_cfg && strcmp(welcome_cfg->title,"喵哎-MiaooAim") != 0
                         ? welcome_cfg->title : "MiaooAim",
            .message = welcome_cfg ? welcome_cfg->message : NULL,
            .ip = ip, .ssid = wifi_manager_get_sta_ssid(),
            .ap = device_identity_get_ap_ssid(), .password = device_identity_get_ap_password(),
            .alternate = alternate, .version = esp_app_get_description()->version,
            .battery_percent = battery.valid ? battery.percent : -1,
        };
        ui426_draw_connection(fb, &view);
        goto welcome_render_done;
    }

    int W = fb->width;
    int H = fb->height;
    int sc = ui_scale_for(fb);
    int body_sc = 1;
    int ln = 16 * body_sc;
    int gap = 4 * sc;
    int pad = 18 * sc;

    const fb_color_t accent = ui_color_resolve(UI_COLOR_PAGE_WELCOME,
                                                UI_COLOR_ROLE_ACCENT,
                                                COLOR_RED);
    const fb_color_t notice = ui_color_resolve(UI_COLOR_PAGE_WELCOME,
                                                UI_COLOR_ROLE_NOTICE,
                                                COLOR_BLACK);
    ui_draw_page_frame_for(fb, UI_COLOR_PAGE_WELCOME,
                           UI_FRAME_RED_ACCENT | UI_FRAME_THIN);
    {
        const char *title = welcome_cfg && welcome_cfg->title[0]
                                ? welcome_cfg->title
                                : "喵哎-MiaooAim";
        const int title_px = ui_layout_is_wide(fb) ? 32 : 24;
        const int title_x = 14 * sc;
        const int title_y = ui_layout_is_wide(fb) ? 14 * sc : 6 * sc;
        const int battery_right = W - 14 * sc;
        const int battery_w = ui_draw_battery_badge_for(
            fb, UI_COLOR_PAGE_WELCOME, battery_right, title_y + 2);
        const int title_max_w = battery_right - battery_w - 10 * sc - title_x;
        fb_fill_rect(fb, title_x - 6 * sc, title_y + 3, 2 * sc,
                     title_px - 8, accent);
        ui_draw_text_px_maxw(fb, title_x, title_y, title, COLOR_BLACK,
                             title_px, title_max_w);
        ui_draw_dotted_hline(fb, 12 * sc, title_y + title_px + 8 * sc,
                             W - 24 * sc, COLOR_BLACK, 6);
    }

    int card_gap = 10 * sc;
    int card_w = (W - 2 * pad - card_gap) / 2;
    int top_y = ui_layout_is_wide(fb) ? 58 * sc : 44 * sc;
    int card_h = H - top_y - 54 * sc;

    ui_draw_card_for(fb, UI_COLOR_PAGE_WELCOME,
                     pad, top_y, card_w, card_h, true);
    ui_draw_card_for(fb, UI_COLOR_PAGE_WELCOME,
                     pad + card_w + card_gap, top_y, card_w, card_h, false);

    int y = top_y + 12 * sc;
    int left_x = pad + 10 * sc;
    int right_x = pad + card_w + card_gap + 10 * sc;
    int text_w = card_w - 20 * sc;

    welcome_draw_section_label(fb, left_x, y, "网络信息",
                               accent, body_sc);
    y += ln + gap;

    char web_ip[20];
    bool sta = app_primary_web_ip(web_ip, sizeof(web_ip));
    if (sta) {
        char buf[80];
        snprintf(buf, sizeof(buf), "STA:%s",
                 wifi_manager_get_sta_ssid());
        welcome_draw_text_maxw(fb, left_x, y, buf, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
        snprintf(buf, sizeof(buf), "IP:%s",
                 web_ip);
        welcome_draw_text_maxw(fb, left_x, y, buf, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
    } else {
        welcome_draw_text(fb, left_x, y, "STA:离线", notice, body_sc);
        y += ln + gap;
    }
    {
        char line[80];
        snprintf(line, sizeof(line), "AP:%s",
                 device_identity_get_ap_ssid());
        welcome_draw_text_maxw(fb, left_x, y, line, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
    }
    {
        char line[80];
        snprintf(line, sizeof(line), "PW:%s",
                 device_identity_get_ap_password());
        welcome_draw_text_maxw(fb, left_x, y, line, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
    }
    {
        char line[80];
        snprintf(line, sizeof(line), "%s%s", sta ? "AP IP:" : "IP:", AP_WEB_IP);
        welcome_draw_text_maxw(fb, left_x, y, line, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
    }

    battery_mon_poll();
    battery_status_t battery;
    battery_mon_get_status(&battery);
    fb_color_t battery_color = COLOR_BLACK;
    if (!battery.valid || battery.percent <= 20) {
        battery_color = ui_color_resolve(UI_COLOR_PAGE_WELCOME,
                                         UI_COLOR_ROLE_WARNING, COLOR_BLACK);
    } else if (battery.charging) {
        battery_color = ui_color_resolve(UI_COLOR_PAGE_WELCOME,
                                         UI_COLOR_ROLE_NOTICE, COLOR_BLACK);
    }
    battery_mon_draw_on_fb(fb, left_x, y, battery_color, body_sc);

    y = top_y + 12 * sc;
    welcome_draw_section_label(fb, right_x, y, "使用步骤",
                               accent, body_sc);
    y += ln + gap;

    {
        char line[88];
        snprintf(line, sizeof(line), "%s", sta ? "1.连接同一 WiFi" : "1.连接左侧 AP");
        welcome_draw_text_maxw(fb, right_x, y, line, COLOR_BLACK, body_sc, text_w);
    }
    y += ln + gap;
    welcome_draw_text(fb, right_x, y, "2.打开左侧 IP",
                      COLOR_BLACK, body_sc);
    y += ln + gap;
    welcome_draw_text(fb, right_x, y, sta ? "3.收藏访问地址" : "3.配置家庭 WiFi",
                      COLOR_BLACK, body_sc);
    y += ln + gap;
    welcome_draw_text(fb, right_x, y, sta ? "4.进入设备配置" : "4.按配网提示访问",
                      COLOR_BLACK, body_sc);
    y += ln + gap;
    if (sta && s_mdns_started) {
        char line[64];
        snprintf(line, sizeof(line), "备:%s.local", device_identity_get_mdns_hostname());
        welcome_draw_text_maxw(fb, right_x, y, line, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
    }
    y += gap;
    ui_draw_dotted_hline(fb, right_x, y, text_w, COLOR_BLACK, 6);
    y += gap * 2;
    const char *message = welcome_cfg && welcome_cfg->message[0]
                              ? welcome_cfg->message
                              : "键: 模式 / 上 / 下";
    welcome_draw_text_maxw(fb, right_x, y, message,
                           notice, body_sc, text_w);

    {
        const esp_app_desc_t *app = esp_app_get_description();
        char info[80];
        snprintf(info, sizeof(info), "v%s | %dx%d | %s",
                 app->version, W, H,
                 epd_has_red() ? "BW+Red" : "BW");
        welcome_draw_footer(fb, "SETUP", info);
    }

welcome_render_done:
    log_welcome_fb_stats(fb);
    epd_request_full_refresh_next();
    esp_err_t err = epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, epoch);
    if (err == ESP_OK)
        ESP_LOGI(TAG, "Welcome screen displayed");
    else
        ESP_LOGW(TAG, "Welcome screen refresh failed: %s", esp_err_to_name(err));
    return err;
}

static esp_err_t render_spiffs_recovery_screen(esp_err_t spiffs_err, unsigned epoch)
{
    fb_t *fb = fb_create_ui();
    if (!fb) {
        ESP_LOGE(TAG, "SPIFFS recovery FB alloc failed");
        return ESP_ERR_NO_MEM;
    }
    fb_clear(fb);

    if (ui426_is_target(fb)) {
        char ip[20];
        app_primary_web_ip(ip, sizeof(ip));
        ui426_connection_t view = {
            .ip = ip, .ap = device_identity_get_ap_ssid(),
            .password = device_identity_get_ap_password(),
        };
        ui426_draw_recovery(fb, &view, esp_err_to_name(spiffs_err));
        return epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, epoch);
    }

    int W = fb->width;
    int H = fb->height;
    const int body_sc = 1;
    const int ln = 16 * body_sc;
    const int gap = 3;
    const int pad = ui_layout_is_wide(fb) ? 24 : 12;
    const int header_y = (H >= 430) ? 16 : 14;
    const int divider_y = header_y + 21;
    const int card_y = divider_y + 7;
    const int card_h = H - card_y - ((H >= 430) ? 30 : 14);

    const fb_color_t warning = ui_color_resolve(UI_COLOR_PAGE_SYSTEM,
                                                 UI_COLOR_ROLE_WARNING,
                                                 COLOR_RED);
    ui_draw_page_frame_for(fb, UI_COLOR_PAGE_SYSTEM,
                           UI_FRAME_RED_ACCENT | UI_FRAME_THIN);
    fb_fill_rect(fb, 12, header_y + 1, 2, 12, warning);
    ui_draw_fixed_text_maxw(fb, 20, header_y, "文件系统恢复",
                            COLOR_BLACK, 1, W / 2 - 28);
    {
        int battery_w = ui_draw_battery_badge_for(
            fb, UI_COLOR_PAGE_SYSTEM, W - 14, header_y);
        int tag_w = 6 * 8;
        int tag_x = W - 14 - battery_w - 8 - tag_w;
        if (tag_x < W / 2)
            tag_x = W / 2;
        ui_draw_fixed_text_maxw(fb, tag_x, header_y + 1, "SPIFFS",
                                COLOR_BLACK, 1,
                                W - 14 - battery_w - 8 - tag_x);
    }
    ui_draw_dotted_hline(fb, 12, divider_y, W - 24, COLOR_BLACK, 6);

    ui_draw_card_for(fb, UI_COLOR_PAGE_SYSTEM,
                     pad, card_y, W - 2 * pad, card_h, true);
    int tx = pad + 12;
    int text_w = W - tx - pad - 8;
    int y = card_y + 12;

    ui_draw_fixed_text(fb, tx, y, "文件系统挂载失败",
                       COLOR_BLACK, body_sc);
    y += ln + gap;
    ui_draw_fixed_text(fb, tx, y, "用户数据未被格式化",
                       warning, body_sc);
    y += ln + gap;

    {
        char line[96];
        snprintf(line, sizeof(line), "热点: %s",
                 device_identity_get_ap_ssid());
        ui_draw_fixed_text_maxw(fb, tx, y, line, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
        snprintf(line, sizeof(line), "密码: %s",
                 device_identity_get_ap_password());
        ui_draw_fixed_text_maxw(fb, tx, y, line, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
    }

    {
        char ip[20], line[64];
        app_primary_web_ip(ip, sizeof(ip));
        snprintf(line, sizeof(line), "打开网页: %s/config", ip);
        ui_draw_fixed_text_maxw(fb, tx, y, line, COLOR_BLACK, body_sc, text_w);
    }
    y += ln + gap;
    ui_draw_fixed_text(fb, tx, y, "1.先点重试文件系统",
                       COLOR_BLACK, body_sc);
    y += ln + gap;
    ui_draw_fixed_text(fb, tx, y, "2.确认不要图片后再格式化",
                       COLOR_BLACK, body_sc);
    y += ln + gap;
    ui_draw_fixed_text(fb, tx, y, "确认词: FORMAT_SPIFFS",
                       warning, body_sc);
    y += ln + gap;

    {
        char info[96];
        ui_draw_dotted_hline(fb, tx, y, text_w, COLOR_BLACK, 6);
        y += gap * 2;
        snprintf(info, sizeof(info), "错误:%s",
                 esp_err_to_name(spiffs_err));
        ui_draw_fixed_text_maxw(fb, tx, y, info, COLOR_BLACK, body_sc, text_w);
        y += ln + gap;
        ui_draw_fixed_text_maxw(fb, tx, y, "状态: 等待网页恢复",
                                COLOR_BLACK, body_sc, text_w);
    }

    return epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, epoch);
}

static void try_show_spiffs_recovery_screen(esp_err_t spiffs_err)
{
    ESP_LOGW(TAG, "SPIFFS diagnostic: trying to show recovery screen");

    fb_reserve_planes_early();
    esp_err_t epd_err = epd_init();
    app_service_set_available(APP_SERVICE_EPD, epd_err == ESP_OK);
    if (epd_err != ESP_OK) {
        ESP_LOGW(TAG, "SPIFFS diagnostic display skipped: EPD init failed (%s)",
                 esp_err_to_name(epd_err));
        fb_release_reserved_planes();
        return;
    }

    display_request_token_t token = display_policy_begin_request(
        DISPLAY_POLICY_KEEP_MODE, EPD_REFRESH_FULL);
    esp_err_t disp_err = render_spiffs_recovery_screen(spiffs_err, token.epoch);
    (void)display_policy_finish_request(&token, disp_err, true);
    if (disp_err == ESP_OK) {
        ESP_LOGI(TAG, "SPIFFS recovery screen displayed");
    } else {
        ESP_LOGW(TAG, "SPIFFS recovery screen failed: %s",
                 esp_err_to_name(disp_err));
    }
    fb_release_reserved_planes();
}

static bool app_weather_config_ready(void)
{
    weather_config_t cfg;
    if (weather_get_config(&cfg) != ESP_OK)
        return false;
    return cfg.enabled && cfg.city_name[0];
}

static void boot_prepare_weather(int mode, bool hold_welcome)
{
    if ((mode != DISPLAY_MODE_CLOCK && mode != DISPLAY_MODE_CALENDAR) ||
        !display_mode_is_available(mode) || !app_service_is_available(APP_SERVICE_WEATHER) ||
        !wifi_manager_sta_connected())
        return;

    uint32_t wait_ms = BOOT_CALENDAR_WEATHER_WAIT_MS;
    if (mode == DISPLAY_MODE_CLOCK) {
        clock_config_t cfg;
        if (clock_display_get_config(&cfg) != ESP_OK || !cfg.show_weather ||
            !weather_embedded_config_ready())
            return;
        /* Reuse the welcome screen dwell. With no welcome, bound the extra
         * delay and let the worker deliver slower results asynchronously. */
        wait_ms = hold_welcome ? BOOT_WELCOME_HOLD_MS : BOOT_CLOCK_WEATHER_WAIT_MS;
    } else if (!calendar_display_style_uses_weather() || !app_weather_config_ready()) {
        return;
    }
    weather_summary_t cached;
    weather_get_summary_copy(&cached);
    if (cached.valid) return;

    esp_err_t err = weather_request_cache_fetch_wait(wait_ms);
    ESP_LOGI(TAG, "Boot mode %d weather prefetch: %s (budget %lu ms)",
             mode, esp_err_to_name(err), (unsigned long)wait_ms);
}

static esp_err_t boot_display_route(unsigned boot_epoch)
{
    ESP_LOGI(TAG, "boot_display_route: starting");
    if (!display_policy_epoch_is_current(boot_epoch)) {
        ESP_LOGI(TAG, "boot_display_route: canceled before start by newer display request");
        return ESP_ERR_INVALID_STATE;
    }

    bool hold_welcome = false;
    TickType_t welcome_finished_at = 0;
    welcome_config_t welcome_cfg;
    welcome_config_get(&welcome_cfg);
    if (!welcome_cfg.enabled) {
        ESP_LOGI(TAG, "boot_display_route: welcome disabled for panel %d",
                 (int)epd_get_panel());
    } else {
        ESP_LOGI(TAG, "boot_display_route: showing welcome screen");
        display_request_token_t welcome;
        if (!display_policy_try_begin_request(DISPLAY_POLICY_KEEP_MODE, boot_epoch,
                                               EPD_REFRESH_FULL, &welcome)) {
            ESP_LOGI(TAG, "boot_display_route: welcome canceled by newer display request");
            return ESP_ERR_INVALID_STATE;
        }
        esp_err_t welcome_err = render_welcome_screen(&welcome_cfg, welcome.epoch);
        if (!display_policy_finish_request(&welcome, welcome_err, true)) {
            ESP_LOGI(TAG, "boot_display_route: welcome superseded");
            return ESP_ERR_INVALID_STATE;
        }
        boot_epoch = welcome.epoch;
        if (welcome_err == ESP_OK) {
            welcome_finished_at = xTaskGetTickCount();
            hold_welcome = true;
            ESP_LOGI(TAG, "boot_display_route: welcome screen done");
        } else {
            ESP_LOGW(TAG, "boot_display_route: welcome failed, restoring mode immediately");
        }

    }

    if (display_policy_display_epoch() != boot_epoch) {
        ESP_LOGI(TAG, "boot_display_route: canceled before saved-mode restore");
        return ESP_ERR_INVALID_STATE;
    }

    boot_prepare_weather(normalize_saved_mode(power_mgr_load_mode(), display_mode_count(), NULL),
                         hold_welcome);

    /* Use the existing welcome dwell for HTTPS after the EPD transaction commits. */
    if (hold_welcome) {
        TickType_t elapsed = xTaskGetTickCount() - welcome_finished_at;
        TickType_t hold = pdMS_TO_TICKS(BOOT_WELCOME_HOLD_MS);
        if (elapsed < hold)
            vTaskDelay(hold - elapsed);
    }
    if (!display_policy_epoch_is_current(boot_epoch)) {
        ESP_LOGI(TAG, "boot_display_route: restore superseded while preparing saved mode");
        return ESP_ERR_INVALID_STATE;
    }
    int saved_mode = power_mgr_load_mode();
    int n = display_mode_count();
    bool write_mode_back = false;
    int mode = normalize_saved_mode(saved_mode, n, &write_mode_back);
    ESP_LOGI(TAG, "boot_display_route: switching to mode %d (%s)",
             mode, display_mode_name(mode));

    slideshow_config_t slideshow_cfg = {0};
    bool restore_last_image = mode == DISPLAY_MODE_SLIDESHOW &&
                              display_mode_is_available(mode) &&
                              scheduler_get_config(&slideshow_cfg) == ESP_OK &&
                              !slideshow_cfg.enabled;
    esp_err_t err;
    if (!display_mode_is_available(mode)) {
        err = ESP_ERR_INVALID_STATE;
    } else if (restore_last_image) {
        display_request_token_t token;
        if (!display_policy_try_begin_request(DISPLAY_MODE_SLIDESHOW, boot_epoch,
                                               EPD_REFRESH_FULL, &token)) {
            ESP_LOGI(TAG, "boot_display_route: image restore canceled by newer display request");
            return ESP_ERR_INVALID_STATE;
        }
        boot_epoch = token.epoch;
        err = scheduler_restore_last_image_epoch(token.epoch);
        if (!display_policy_finish_request(&token, err,
                                           scheduler_manual_screen_after_show()))
            err = ESP_ERR_INVALID_STATE;
    } else {
        err = display_mode_show_if_current(mode, boot_epoch, &boot_epoch);
    }
    if (err == ESP_OK && mode == DISPLAY_MODE_CALENDAR)
        calendar_display_wait_render_idle();
    if (display_policy_display_epoch() != boot_epoch) {
        ESP_LOGI(TAG, "boot_display_route: mode restore canceled by newer display request");
        return ESP_ERR_INVALID_STATE;
    }

    /* Keep the saved preference when a mode is temporarily unavailable. */
    if (err != ESP_OK && mode != DISPLAY_MODE_CLOCK) {
        ESP_LOGW(TAG, "boot_display_route: mode %d unavailable (%s), falling back to clock",
                 mode, esp_err_to_name(err));
        esp_err_t fallback_err = display_mode_show_if_current(DISPLAY_MODE_CLOCK,
                                                              boot_epoch, &boot_epoch);
        if (fallback_err == ESP_OK) {
            mode = DISPLAY_MODE_CLOCK;
            err = ESP_OK;
            if (restore_last_image)
                write_mode_back = true;
        } else {
            ESP_LOGW(TAG, "boot_display_route: clock fallback failed (%s)",
                     esp_err_to_name(fallback_err));
            err = fallback_err;
        }
    }

    if (err == ESP_OK) {
        if (!display_policy_publish_mode_if_current(mode, boot_epoch, button_set_current_mode)) {
            ESP_LOGI(TAG, "boot_display_route: final mode commit superseded");
            return ESP_ERR_INVALID_STATE;
        }
        if (write_mode_back) (void)power_mgr_try_save_mode(mode, boot_epoch);
    }
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "boot_display_route: done, mode %d active%s",
                 mode, (mode != saved_mode) ? " (fallback)" : "");
    } else {
        ESP_LOGW(TAG, "boot_display_route: no active mode (%s)",
                 esp_err_to_name(err));
    }
    return err;
}

/* ── Quick-refresh path: minimal init, refresh content, back to sleep ── */

static bool mode_releases_manual_screen(void) { return false; }
static bool mode_holds_manual_screen(void) { return true; }
static bool slideshow_manual_screen_policy(void)
{
    return scheduler_manual_screen_after_show();
}

static void register_display_modes(void)
{
    display_mode_register(&(display_mode_entry_t){ "clock", "时钟", clock_display_show, mode_releases_manual_screen, app_service_is_available(APP_SERVICE_CLOCK), NULL });
    display_mode_register(&(display_mode_entry_t){ "calendar", "日历", calendar_display_show_current, mode_holds_manual_screen, app_service_is_available(APP_SERVICE_CALENDAR), calendar_display_wait_render_result });
    display_mode_register(&(display_mode_entry_t){ "timetable", "课程表", timetable_show, mode_holds_manual_screen, app_service_is_available(APP_SERVICE_TIMETABLE), NULL });
    display_mode_register(&(display_mode_entry_t){ "weather", "天气", weather_display_cached, mode_holds_manual_screen, app_service_is_available(APP_SERVICE_WEATHER), NULL });
    display_mode_register(&(display_mode_entry_t){ "slideshow", "轮播图", scheduler_show_next_image, slideshow_manual_screen_policy, app_service_is_available(APP_SERVICE_SCHEDULER), NULL });
    display_mode_register(&(display_mode_entry_t){ "todo", "待办事项", todo_show, mode_holds_manual_screen, app_service_is_available(APP_SERVICE_TODO), NULL });
    display_mode_register(&(display_mode_entry_t){ "countdown", "倒计时", countdown_show, mode_holds_manual_screen, app_service_is_available(APP_SERVICE_COUNTDOWN), NULL });
}

static bool quick_mode_needs_wifi(int mode, bool time_valid, bool *needs_weather)
{
    bool weather_needed = false;
    bool wifi_needed = false;

    switch (mode) {
    case DISPLAY_MODE_WEATHER:
        weather_needed = app_weather_config_ready();
        wifi_needed = weather_needed;
        break;
    case DISPLAY_MODE_CLOCK: {
        clock_config_t cc;
        if (!time_valid)
            wifi_needed = true;
        if (clock_display_get_config(&cc) == ESP_OK && cc.show_weather) {
            weather_needed = weather_embedded_config_ready();
            wifi_needed = wifi_needed || weather_needed;
        }
        break;
    }
    case DISPLAY_MODE_CALENDAR:
        if (!time_valid)
            wifi_needed = true;
        if (calendar_display_style_uses_weather()) {
            weather_needed = app_weather_config_ready();
            wifi_needed = wifi_needed || weather_needed;
        }
        break;
    case DISPLAY_MODE_TIMETABLE:
    case DISPLAY_MODE_TODO:
    case DISPLAY_MODE_COUNTDOWN:
        wifi_needed = !time_valid;
        break;
    case DISPLAY_MODE_SLIDESHOW: {
        slideshow_config_t sc;
        if (scheduler_get_config(&sc) == ESP_OK && sc.clock_overlay && !time_valid)
            wifi_needed = true;
        break;
    }
    default:
        wifi_needed = !time_valid;
        break;
    }

    if (needs_weather)
        *needs_weather = weather_needed;
    return wifi_needed;
}

static void quick_refresh_and_sleep(void)
{
    ESP_LOGI(TAG, "Quick-refresh path: timer wake-up, normal AP/HTTP backend is intentionally skipped");
    int mode = power_mgr_load_mode();

    esp_err_t spiffs_err = spiffs_mount_init();
    if (spiffs_err != ESP_OK) {
        ESP_LOGE(TAG, "Quick-refresh: SPIFFS unavailable (%s), sleeping instead of rebooting",
                 esp_err_to_name(spiffs_err));
        power_mgr_enter_sleep();
        return;
    }
    display_policy_init();
    font_ext_init();
    display_policy_set_quick_refresh_active(true);
    device_identity_init();

    epd_load_panel_from_nvs();
    fb_reserve_planes_early();
    esp_err_t epd_err = epd_init();
    app_service_set_available(APP_SERVICE_EPD, epd_err == ESP_OK);
    if (epd_err != ESP_OK) {
        ESP_LOGE(TAG, "Quick-refresh: EPD init failed (%s), sleeping instead of rebooting",
                 esp_err_to_name(epd_err));
        power_mgr_enter_sleep();
        return;
    }

    /* Init content modules (they load NVS config) */
    init_optional_service(APP_SERVICE_SCHEDULER, scheduler_init);
    /* NOTE: do NOT call scheduler_boot_complete() here.
     * The slideshow_task must stay blocked — we only need
     * scheduler_show_next_image() which works without it. */
    weather_skip_initial_task_fetch_once();
    weather_set_quick_refresh_network_allowed(false);
    init_optional_service(APP_SERVICE_WEATHER, weather_init);
    init_optional_service(APP_SERVICE_CLOCK, clock_display_init);
    /* 与 full_boot 一致：日历依赖 s_mutex，未 init 则 calendar_display_show 直接失败并触发回退到时钟 */
    init_optional_service(APP_SERVICE_CALENDAR, calendar_display_init);
    init_optional_service(APP_SERVICE_TIMETABLE, timetable_init);
    init_optional_service(APP_SERVICE_TODO, todo_init);
    init_optional_service(APP_SERVICE_COUNTDOWN, countdown_init);

    register_display_modes();

    int saved_mode = mode;
    int n = display_mode_count();
    bool write_mode_back = false;
    mode = normalize_saved_mode(saved_mode, n, &write_mode_back);

    bool time_valid = time_sync_time_trusted();

    bool prefetch_weather = false;
    bool need_wifi = quick_mode_needs_wifi(mode, time_valid, &prefetch_weather);
    weather_set_quick_refresh_network_allowed(need_wifi);

    display_policy_set_manual_screen_active(true);

    ESP_LOGI(TAG, "Quick-refresh: restoring mode %d (%s)",
             mode, display_mode_name(mode));

    if (need_wifi) {
        ESP_LOGI(TAG, "Quick-refresh: WiFi enabled for mode %s (time_valid=%d)",
                 display_mode_name(mode), time_valid ? 1 : 0);
        esp_err_t wifi_err = wifi_manager_init_sta_only();
        if (wifi_err != ESP_OK) {
            ESP_LOGW(TAG, "Quick-refresh: STA-only WiFi unavailable: %s",
                     esp_err_to_name(wifi_err));
        }

        if (wifi_err == ESP_OK && wifi_manager_sta_connected()) {
            time_sync_init();
            for (int i = 0; i < 80; i++) {
                struct tm tm;
                if (time_sync_get_local(&tm)) break;
                vTaskDelay(pdMS_TO_TICKS(100));
            }
        }
    } else {
        ESP_LOGI(TAG, "Quick-refresh: WiFi skipped for mode %s (time_valid=%d)",
                 display_mode_name(mode), time_valid ? 1 : 0);
    }

    if (prefetch_weather && need_wifi && wifi_manager_sta_connected()) {
        esp_err_t wx_err = weather_request_cache_fetch_wait(120000);
        if (wx_err != ESP_OK)
            ESP_LOGW(TAG, "Quick-refresh: weather prefetch failed: %s",
                     esp_err_to_name(wx_err));
    }

    esp_err_t err;
    if (!display_mode_is_available(mode)) {
        ESP_LOGW(TAG, "Quick-refresh: saved mode %d is unavailable", mode);
        err = ESP_ERR_INVALID_STATE;
    } else if (mode == DISPLAY_MODE_WEATHER) {
        /* Deep sleep clears the in-RAM weather cache; timer wake must fetch
         * on the weather task stack, then sleep after the EPD update finishes. */
        display_request_token_t token = display_policy_begin_request(
            DISPLAY_MODE_WEATHER, EPD_REFRESH_FULL);
        err = weather_request_fullscreen_fetch_wait(90000);
        if (!display_policy_finish_request(&token, err, true))
            err = ESP_ERR_INVALID_STATE;
    } else if (mode == DISPLAY_MODE_SLIDESHOW) {
        slideshow_config_t cfg;
        if (scheduler_get_config(&cfg) == ESP_OK && !cfg.enabled) {
            display_request_token_t token = display_policy_begin_request(
                DISPLAY_MODE_SLIDESHOW, EPD_REFRESH_FULL);
            err = scheduler_restore_last_image_epoch(token.epoch);
            if (err == ESP_ERR_NOT_FOUND || err == ESP_ERR_NOT_SUPPORTED)
                write_mode_back = true;
            if (!display_policy_finish_request(
                    &token, err, scheduler_manual_screen_after_show()))
                err = ESP_ERR_INVALID_STATE;
        } else {
            err = display_mode_show_request(mode, NULL);
        }
    } else {
        err = display_mode_show_request(mode, NULL);
    }
    bool used_fallback = false;

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Quick-refresh: mode %d failed, trying clock", mode);
        err = display_mode_show_request(0, NULL);
        used_fallback = true;
    }

    bool displayed = false;
    if (err == ESP_OK) {
        displayed = true;
        if (write_mode_back)
            power_mgr_save_mode(used_fallback ? DISPLAY_MODE_CLOCK : mode);
        if (!used_fallback) {
            /* Original mode succeeded — no need to update NVS */
            ESP_LOGI(TAG, "Quick-refresh: mode %d displayed", mode);
        } else {
            /* Fell back to clock for *this* wake-up only.
             * Keep the user's preferred mode in NVS so next wake-up
             * retries it (e.g. SNTP may succeed by then). */
            ESP_LOGW(TAG, "Quick-refresh: showing clock as fallback, "
                     "keeping saved mode %d for next wake", mode);
        }
        if (strcmp(display_mode_name(used_fallback ? 0 : mode), "calendar") == 0)
            calendar_display_wait_render_idle();
    } else {
        ESP_LOGW(TAG, "Quick-refresh: clock fallback also failed");
    }

    if (displayed) {
        ESP_LOGI(TAG, "Quick-refresh: display complete, sleep guard will wait for EPD settle");
    }

    ESP_LOGI(TAG, "Quick-refresh done, going back to sleep");
    power_mgr_enter_sleep();
}

/* ── Full boot path (normal operation) ─────────────────────────────── */

static void start_mdns(void)
{
    s_mdns_started = false;
    esp_err_t err = mdns_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mDNS init failed; IP access remains available: %s", esp_err_to_name(err));
        return;
    }
    err = mdns_hostname_set(device_identity_get_mdns_hostname());
    if (err == ESP_OK) err = mdns_instance_name_set(device_identity_get_mdns_instance());
    if (err == ESP_OK) err = mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mDNS setup failed; IP access remains available: %s", esp_err_to_name(err));
        mdns_free();
        return;
    }
    s_mdns_started = true;
}

/* If a user clicked another page during restore, wait for that actual
 * transaction before accepting its screen as the new startup result. */
static bool boot_display_recovered(esp_err_t restore_result)
{
    if (restore_result == ESP_OK) return true;
    if (restore_result != ESP_ERR_INVALID_STATE) return false;
    TickType_t start = xTaskGetTickCount();
    for (;;) {
        display_snapshot_t snapshot = display_policy_snapshot();
        if (!snapshot.pending) {
            return snapshot.epoch && (snapshot.active_mode >= 0 || snapshot.content_owner) &&
                   display_policy_get_result(snapshot.epoch).state == DISPLAY_RESULT_OK &&
                   display_policy_epoch_is_current(snapshot.epoch);
        }
        if (xTaskGetTickCount() - start >= pdMS_TO_TICKS(180000)) return false;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static bool ota_local_services_healthy(void)
{
    /* Local initialization only: no dependence on a router, SNTP, a weather
     * account, a remote calendar renderer or the availability of the cloud. */
    static const app_service_t required[] = {
        APP_SERVICE_EPD, APP_SERVICE_SCHEDULER, APP_SERVICE_CLOCK, APP_SERVICE_MESSAGE,
        APP_SERVICE_CANVAS, APP_SERVICE_CALENDAR, APP_SERVICE_TIMETABLE, APP_SERVICE_TODO,
        APP_SERVICE_COUNTDOWN, APP_SERVICE_WEATHER, APP_SERVICE_BUTTON,
    };
    for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); ++i) {
        if (!app_service_is_available(required[i])) {
            ESP_LOGE(TAG, "OTA local service unavailable: %s", app_service_name(required[i]));
            return false;
        }
    }
    if (!epd_is_ready() || !spiffs_mount_is_mounted()) return false;
    epd_panel_t saved_panel;
    if (epd_get_saved_panel_config(&saved_panel, NULL) != ESP_OK) return false;

    font_ext_info_t fonts[FONT_EXT_COUNT] = {0};
    font_ext_get_info(fonts);
    bool has24 = false, has32 = false;
    for (size_t i = 0; i < FONT_EXT_COUNT; ++i) {
        if (!fonts[i].present) continue;
        if (fonts[i].px == 24) has24 = true;
        if (fonts[i].px == 32) has32 = true;
    }
    return has24 && has32;
}

static void full_boot(bool settings_ok)
{
    ESP_LOGI(TAG, "Full boot path: normal startup, AP+STA/HTTP backend and mDNS alternative will stay available");
    esp_err_t spiffs_err = spiffs_mount_init();
    const bool spiffs_ok = (spiffs_err == ESP_OK);
    if (!spiffs_ok) {
        ESP_LOGE(TAG, "SPIFFS unavailable (%s); booting AP/Web diagnostics without formatting",
                 esp_err_to_name(spiffs_err));
    }
    display_policy_init();
    const unsigned boot_display_guard_epoch = display_policy_display_epoch();
    font_ext_init();
    device_identity_init();

    ESP_ERROR_CHECK(wifi_manager_init(device_identity_get_ap_ssid(),
                                      device_identity_get_ap_password()));
    wifi_manager_set_sta_hostname(device_identity_get_mdns_hostname());
    esp_err_t time_err = time_sync_init();
    if (time_err != ESP_OK)
        ESP_LOGW(TAG, "Time sync initialization degraded: %s",
                 esp_err_to_name(time_err));

    power_config_t power_cfg = {0};
    esp_err_t power_config_err = power_mgr_get_config(&power_cfg);
    bool low_power_enabled = power_config_err == ESP_OK && power_cfg.enabled;
    if (low_power_enabled) {
        ESP_LOGI(TAG, "Low-power button is enabled: normal boot keeps AP/HTTP online, WiFi uses power-save");
        (void)wifi_manager_set_power_save_enabled(true);
    } else {
        ESP_LOGI(TAG, "Low-power button is disabled: normal boot uses WiFi max-performance mode");
        (void)wifi_manager_set_power_save_enabled(false);
    }

    start_mdns();
    if (wifi_manager_sta_connected()) {
        ESP_LOGI(TAG, "Connected to \"%s\", STA IP: %s",
                 wifi_manager_get_sta_ssid(), wifi_manager_get_sta_ip());
    } else {
        ESP_LOGI(TAG, "AP-only: connect to SSID \"%s\" (default AP password)",
                 wifi_manager_get_ap_ssid());
    }

    /* 先读 NVS 再起 HTTP：换屏后 NVS 未改时 epd_init 可能长时间等 BUSY，httpd 仍可响应 */
    epd_load_panel_from_nvs();
    ESP_LOGI(TAG, "Selected panel: %d (%dx%d) — open /config.html if hardware differs",
             (int)epd_get_panel(), epd_width(), epd_height());
    /* Reserve display planes only when the filesystem is usable; diagnostic
     * mode keeps RAM available for HTTP and recovery actions. */
    if (spiffs_ok) {
        fb_reserve_planes_early();
    }

    http_app_config_t cfg = {
        .mount_path = "/spiffs",
        .upload_path = "/spiffs/upload.jpg",
    };
    ESP_ERROR_CHECK(http_app_start(&cfg));

    if (!spiffs_ok) {
        (void)ota_boot_finish(false);
        display_policy_set_manual_screen_active(true);
        try_show_spiffs_recovery_screen(spiffs_err);
        init_optional_service(APP_SERVICE_SCHEDULER, scheduler_init);
        weather_set_quick_refresh_network_allowed(true);
        init_optional_service(APP_SERVICE_WEATHER, weather_init);
        init_optional_service(APP_SERVICE_CLOCK, clock_display_init);
        init_optional_service(APP_SERVICE_MESSAGE, message_board_init);
        init_optional_service(APP_SERVICE_CANVAS, canvas_board_init);
        init_optional_service(APP_SERVICE_CALENDAR, calendar_display_init);
        init_optional_service(APP_SERVICE_TIMETABLE, timetable_init);
        init_optional_service(APP_SERVICE_TODO, todo_init);
        init_optional_service(APP_SERVICE_COUNTDOWN, countdown_init);
        ESP_LOGW(TAG, "SPIFFS diagnostic mode: content display and sleep arming are disabled");
        log_web_access();
        return;
    }

    esp_err_t epd_err = epd_init();
    app_service_set_available(APP_SERVICE_EPD, epd_err == ESP_OK);
    if (epd_err != ESP_OK) {
        ESP_LOGE(TAG, "EPD init failed (%s); keeping AP/Web online for diagnostics",
                 esp_err_to_name(epd_err));
    }

    display_policy_set_manual_screen_active(true);

    init_optional_service(APP_SERVICE_SCHEDULER, scheduler_init);
    init_optional_service(APP_SERVICE_CLOCK, clock_display_init);
    init_optional_service(APP_SERVICE_MESSAGE, message_board_init);
    init_optional_service(APP_SERVICE_CANVAS, canvas_board_init);
    init_optional_service(APP_SERVICE_CALENDAR, calendar_display_init);
    init_optional_service(APP_SERVICE_TIMETABLE, timetable_init);
    init_optional_service(APP_SERVICE_TODO, todo_init);
    init_optional_service(APP_SERVICE_COUNTDOWN, countdown_init);
    /* The restore path now owns the initial fetch. A separate startup poll
     * could contend with the welcome page or duplicate a cache request. */
    weather_skip_initial_task_fetch_once();
    weather_set_quick_refresh_network_allowed(true);
    init_optional_service(APP_SERVICE_WEATHER, weather_init);

    register_display_modes();

    esp_err_t restore_result = epd_err;
    if (epd_err == ESP_OK) {
        restore_result = boot_display_route(boot_display_guard_epoch);
    } else {
        ESP_LOGW(TAG, "Skipping boot display because EPD is not ready");
    }
    scheduler_boot_complete();

    init_optional_service(APP_SERVICE_BUTTON, button_init);


    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running) {
        ESP_LOGI(TAG, "Running from partition '%s' @ 0x%lx",
                 running->label, (unsigned long)running->address);
    }
    log_web_access();

#ifdef MSP_ID37_USB_LUT_LAB
    esp_err_t lab_err = jd37_usb_lab_start();
    if (lab_err != ESP_OK)
        ESP_LOGW(TAG, "ID37 USB lab unavailable: %s", esp_err_to_name(lab_err));
#endif
    esp_err_t arm_err = power_mgr_arm();
    if (arm_err != ESP_OK)
        ESP_LOGW(TAG, "Power manager arm failed: %s", esp_err_to_name(arm_err));

    /* HTTP registration and local Wi-Fi initialization have already succeeded.
     * No candidate may be confirmed until the complete boot path has returned
     * from its first display and initialized the remaining local services. */
    bool healthy = settings_ok && power_config_err == ESP_OK && arm_err == ESP_OK &&
                   epd_err == ESP_OK && ota_local_services_healthy();
    if (healthy && ota_boot_pending()) healthy = boot_display_recovered(restore_result);
    (void)ota_boot_finish(healthy);
    if (healthy) device_usage_start();
}

/* ── Entry point ───────────────────────────────────────────────────── */

void app_main(void)
{
    static const char *const reasons[] = {
        [ESP_RST_UNKNOWN] = "unknown", [ESP_RST_POWERON] = "power-on",
        [ESP_RST_EXT] = "external pin", [ESP_RST_SW] = "software",
        [ESP_RST_PANIC] = "panic", [ESP_RST_INT_WDT] = "interrupt watchdog",
        [ESP_RST_TASK_WDT] = "task watchdog", [ESP_RST_WDT] = "watchdog",
        [ESP_RST_DEEPSLEEP] = "deep-sleep wake", [ESP_RST_BROWNOUT] = "brownout",
        [ESP_RST_SDIO] = "SDIO", [ESP_RST_USB] = "USB", [ESP_RST_JTAG] = "JTAG",
        [ESP_RST_EFUSE] = "eFuse", [ESP_RST_PWR_GLITCH] = "power glitch",
        [ESP_RST_CPU_LOCKUP] = "CPU lockup",
    };
    unsigned reset = (unsigned)esp_reset_reason();
    const char *reason = reset < sizeof(reasons)/sizeof(reasons[0]) ? reasons[reset] : NULL;
    ESP_LOGI(TAG, "ESP32 reset reason=%u (%s)", reset, reason ? reason : "unknown");
    ota_boot_begin();
    ESP_ERROR_CHECK(network_resources_init());
    app_service_status_init();
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS initialization failed: %s. Data preserved; startup stopped. "
                 "Back up NVS and recover with compatible firmware before explicit reset.",
                 esp_err_to_name(err));
        (void)ota_boot_finish(false);
        return;
    }
    ESP_ERROR_CHECK(nvs_utils_init());
    esp_err_t defaults_err=power_mgr_prepare_factory_policy();
    if(defaults_err!=ESP_OK)ESP_LOGW(TAG,"Factory wake policy unavailable: %s",esp_err_to_name(defaults_err));
    /* The factory policy must inspect pristine NVS before any diagnostics write. */
    device_diagnostics_init();
    esp_err_t cpu_err = cpu_freq_init();
    if (cpu_err != ESP_OK) ESP_LOGW(TAG, "CPU frequency startup: %s", esp_err_to_name(cpu_err));
    ESP_ERROR_CHECK(ui_color_theme_init());
    esp_err_t welcome_err = welcome_config_init();
    if (welcome_err != ESP_OK)
        ESP_LOGW(TAG, "Welcome config unavailable, using defaults: %s",
                 esp_err_to_name(welcome_err));

    ESP_ERROR_CHECK(power_mgr_init());

    esp_err_t offline_time_err = time_sync_restore_offline_time();
    if (offline_time_err != ESP_OK)
        ESP_LOGW(TAG, "Offline time bootstrap unavailable: %s",
                 esp_err_to_name(offline_time_err));

    if (battery_mon_init() != ESP_OK) {
        app_service_set_available(APP_SERVICE_BATTERY, false);
        ESP_LOGW(TAG, "Battery monitor unavailable (check BAT_DET / ADC pin)");
    } else {
        app_service_set_available(APP_SERVICE_BATTERY, true);
    }

    if (ota_boot_allow_quick_wake() && power_mgr_is_timer_wake() && !power_mgr_uses_wake_cycle()) {
        ESP_LOGI(TAG, "Boot route: low-power timer wake -> quick refresh");
        quick_refresh_and_sleep();
    } else {
        ESP_LOGI(TAG, "Boot route: normal boot/button wake -> full backend startup");
        full_boot(defaults_err == ESP_OK && cpu_err == ESP_OK && welcome_err == ESP_OK);
    }
}
