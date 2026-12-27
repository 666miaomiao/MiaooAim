#include "scheduler.h"

#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"
#include "nvs_utils.h"
#include "nvs.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"

#include "image_convert.h"
#include "epd.h"
#include "clock_display.h"
#include "display_policy.h"
#include "display_mode.h"
#include "gallery_store.h"
#include "power_mgr.h"
#include "button.h"
#include "weather.h"
#include "fb_render.h"
#include "time_sync.h"
#include "ui_theme.h"
#include "ui_miaoyue_pages.h"

static const char *TAG        = "scheduler";
static const char *IMAGES_DIR = "/spiffs/images";
static const char *NVS_NS     = "slideshow";

#define BIT_CFG_CHANGED   BIT0
#define BIT_MANUAL_SHOW   BIT1
#define BIT_BOOT_COMPLETE BIT2
#include <limits.h>

static slideshow_config_t s_config = {
    .enabled      = false,
    .interval_sec = 3600,
    .mode         = SLIDESHOW_SEQ,
};

static EventGroupHandle_t s_event;
static portMUX_TYPE       s_cfg_mux = portMUX_INITIALIZER_UNLOCKED;
static char  s_current_image[64];
static char  s_last_image[64];
static int   s_current_index;
static esp_err_t s_selection_save_error;
static esp_err_t s_selection_load_error;
typedef struct { int32_t next_index; char last_image[64]; } slideshow_selection_t;

#define NVS_KEY_INDEX  "cur_idx"
#define NVS_KEY_LAST_IMAGE "last_img"

/* ── NVS helpers ──────────────────────────────────────────────────── */

static bool selection_valid(const slideshow_selection_t *selection)
{
    /* An index of INT32_MAX would require more than INT32_MAX entries. */
    return selection->next_index >= 0 && selection->next_index < INT32_MAX &&
           memchr(selection->last_image, '\0', sizeof(selection->last_image)) != NULL;
}

static void nvs_load_selection(void)
{
    slideshow_selection_t selection = {0};
    esp_err_t err = nvs_config_lock();
    if (err == ESP_OK) {
        err = nvs_record_load(NVS_NS, "selection_v1", &selection, sizeof(selection));
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            nvs_handle_t h;
            err = nvs_open(NVS_NS, NVS_READONLY, &h);
            if (err == ESP_OK) {
                esp_err_t index_err = nvs_get_i32(h, NVS_KEY_INDEX, &selection.next_index);
                size_t last_len = sizeof(selection.last_image);
                esp_err_t image_err = nvs_get_str(h, NVS_KEY_LAST_IMAGE,
                                                selection.last_image, &last_len);
                nvs_close(h);
                if (index_err != ESP_OK && index_err != ESP_ERR_NVS_NOT_FOUND)
                    err = index_err;
                if (image_err != ESP_OK && image_err != ESP_ERR_NVS_NOT_FOUND)
                    err = image_err;
            } else if (err == ESP_ERR_NVS_NOT_FOUND) {
                /* A new device has no saved selection yet. */
                err = ESP_OK;
            }
        }
        if (err == ESP_OK && !selection_valid(&selection))
            err = ESP_ERR_INVALID_STATE;

        portENTER_CRITICAL(&s_cfg_mux);
        if (err == ESP_OK) {
            s_current_index = (int)selection.next_index;
            memcpy(s_last_image, selection.last_image, sizeof(s_last_image));
        }
        s_selection_save_error = err;
        s_selection_load_error = err;
        portEXIT_CRITICAL(&s_cfg_mux);
        nvs_config_unlock();
    } else {
        portENTER_CRITICAL(&s_cfg_mux);
        s_selection_save_error = err;
        s_selection_load_error = err;
        portEXIT_CRITICAL(&s_cfg_mux);
    }
    if (err != ESP_OK)
        ESP_LOGW(TAG, "Image resume record unreadable; data retained: %s", esp_err_to_name(err));
}

static bool config_valid(const slideshow_config_t *config)
{
    /* Inspect bool object bytes before evaluating a possibly corrupt NVS value. */
    const bool off = false, on = true;
    return (memcmp(&config->enabled, &off, sizeof(off)) == 0 ||
            memcmp(&config->enabled, &on, sizeof(on)) == 0) &&
           (memcmp(&config->clock_overlay, &off, sizeof(off)) == 0 ||
            memcmp(&config->clock_overlay, &on, sizeof(on)) == 0) &&
           config->interval_sec >= 60 && config->interval_sec <= 86400 &&
           (config->mode == SLIDESHOW_SEQ || config->mode == SLIDESHOW_RANDOM);
}

static void nvs_load_config(void)
{
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Config load lock failed: %s", esp_err_to_name(err));
        return;
    }

    slideshow_config_t config;
    portENTER_CRITICAL(&s_cfg_mux);
    config = s_config;
    portEXIT_CRITICAL(&s_cfg_mux);
    err = nvs_config_load(NVS_NS, &config, sizeof(config));
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_handle_t h;
        err = nvs_open(NVS_NS, NVS_READONLY, &h);
        if (err == ESP_OK) {
            uint8_t enabled = config.enabled, mode = (uint8_t)config.mode;
            uint8_t overlay = config.clock_overlay;
            esp_err_t enabled_err = nvs_get_u8(h, "enabled", &enabled);
            esp_err_t interval_err = nvs_get_u32(h, "interval", &config.interval_sec);
            esp_err_t mode_err = nvs_get_u8(h, "mode", &mode);
            esp_err_t overlay_err = nvs_get_u8(h, "clk_ovl", &overlay);
            nvs_close(h);
            const esp_err_t reads[] = {enabled_err, interval_err, mode_err, overlay_err};
            for (size_t i = 0; i < sizeof(reads) / sizeof(reads[0]); ++i) {
                if (reads[i] != ESP_OK && reads[i] != ESP_ERR_NVS_NOT_FOUND)
                    err = reads[i];
            }
            if (enabled > 1 || overlay > 1)
                err = ESP_ERR_INVALID_STATE;
            config.enabled = enabled == 1;
            config.clock_overlay = overlay == 1;
            config.mode = (slideshow_mode_t)mode;
        } else if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK;
        }
    }
    if (err == ESP_OK && !config_valid(&config))
        err = ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        portENTER_CRITICAL(&s_cfg_mux);
        s_config = config;
        portEXIT_CRITICAL(&s_cfg_mux);
    }
    nvs_config_unlock();
    if (err != ESP_OK)
        ESP_LOGW(TAG, "Config not loaded; current settings retained: %s", esp_err_to_name(err));
}

static void nvs_load(void)
{
    nvs_load_selection();
    nvs_load_config();
}

static esp_err_t nvs_save(const slideshow_config_t *config)
{
    return nvs_config_save(NVS_NS, config, sizeof(*config));
}

/* ── gallery listing ──────────────────────────────────────────────── */

static void nvs_save_index(void)
{
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) {
        portENTER_CRITICAL(&s_cfg_mux); s_selection_save_error = err; portEXIT_CRITICAL(&s_cfg_mux);
        return;
    }
    slideshow_selection_t selection = {0};
    portENTER_CRITICAL(&s_cfg_mux);
    selection.next_index = s_current_index;
    memcpy(selection.last_image, s_last_image, sizeof(selection.last_image));
    portEXIT_CRITICAL(&s_cfg_mux);
    err = nvs_record_save(NVS_NS, "selection_v1", &selection, sizeof(selection));
    portENTER_CRITICAL(&s_cfg_mux);
    s_selection_save_error = err;
    if (err == ESP_OK) s_selection_load_error = ESP_OK;
    portEXIT_CRITICAL(&s_cfg_mux);
    nvs_config_unlock();
    if (err != ESP_OK) ESP_LOGW(TAG, "Image displayed but resume record not saved: %s", esp_err_to_name(err));
}

esp_err_t scheduler_resume_save_error(void)
{
    portENTER_CRITICAL(&s_cfg_mux);
    esp_err_t err = s_selection_save_error;
    portEXIT_CRITICAL(&s_cfg_mux);
    return err;
}

/* The gallery lists the newest first. Sequential playback starts with the oldest. */
static esp_err_t list_images(gallery_list_entry_t **items, int *count)
{
    size_t total = 0;
    *count = 0;
    esp_err_t err = gallery_store_list_images(items, &total, NULL);
    if (err != ESP_OK) return err;
    if (total > INT_MAX) {
        free(*items);
        *items = NULL;
        return ESP_ERR_INVALID_SIZE;
    }
    for (size_t i = 0; i < total / 2; ++i) {
        size_t other = total - 1 - i;
        gallery_list_entry_t tmp = (*items)[i];
        (*items)[i] = (*items)[other];
        (*items)[other] = tmp;
    }
    *count = (int)total;
    return ESP_OK;
}

static int next_sequence_index(const gallery_list_entry_t *items, int count)
{
    /* Insertions and deletions may move the saved index between cycles. */
    char last[sizeof(s_last_image)];
    portENTER_CRITICAL(&s_cfg_mux);
    memcpy(last, s_last_image, sizeof(last));
    int next = s_current_index;
    portEXIT_CRITICAL(&s_cfg_mux);
    for (int i = 0; i < count; ++i) {
        if (strcmp(items[i].name, last) == 0) return (i + 1) % count;
    }
    return next % count;
}

static bool slideshow_image_compatible_for_panel(const char *path, const char *name,
                                                 image_prepared_t *prepared)
{
    image_prepared_release(prepared);
    *prepared = (image_prepared_t){0};
    esp_err_t err = image_prepare_file(path, prepared);
    image_panel_compat_t info = prepared->compat;
    if (info.known && !info.compatible) {
        ESP_LOGW(TAG,
                 "Skip slideshow image '%s': image colors=%d mask=0x%02lx exceed panel colors=%d mask=0x%02lx",
                 name ? name : path, info.image_colors, (unsigned long)info.image_mask,
                 info.panel_colors, (unsigned long)info.panel_mask);
        return false;
    }
    if (err == ESP_OK || err == ESP_ERR_NOT_SUPPORTED) return true;
    ESP_LOGW(TAG, "Image prepare failed for '%s': %s", name, esp_err_to_name(err));
    return false;
}

static esp_err_t slideshow_consume_prepared(image_prepared_t *prepared, const char *path,
                                            const char *raw_path, fb_t **fb)
{
    *fb = NULL;
    if (prepared->fb) {
        *fb = image_prepared_take_fb(prepared);
        return *fb ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    return image_convert_file_to_epd_raw(path, raw_path);
}

/* The caller owns the raw-file lock and the returned framebuffer.
 * Keep the raw image available when the optional overlay cannot be loaded. */
static fb_t *slideshow_overlay_clock(fb_t *fb, const char *raw_path, bool enabled)
{
    struct tm tm;
    if (!enabled || !time_sync_get_local(&tm))
        return fb;
    if (!fb) {
        fb = fb_create();
        if (!fb)
            return NULL;
        if (fb_import(fb, raw_path) != ESP_OK) {
            fb_destroy(fb);
            return NULL;
        }
    }
    if (ui426_is_target(fb)) {
        ui426_draw_photo_clock(fb, &tm);
    } else {
        char time_text[8];
        snprintf(time_text, sizeof(time_text), "%02d:%02d", tm.tm_hour, tm.tm_min);
        const int text_width = 8 * 2 * 5;
        int x = epd_width() - text_width - 8;
        fb_fill_rect(fb, x - 4, 2, text_width + 12, 22, COLOR_WHITE);
        ui_draw_fixed_text(fb, x, 4, time_text, COLOR_BLACK, 2);
    }
    return fb;
}

/* ── show next image ──────────────────────────────────────────────── */

static void show_next_image(void)
{
    unsigned observed_epoch = display_policy_display_epoch();
    if (display_policy_manual_screen_active()) {
        ESP_LOGI(TAG, "Slideshow skipped: manual screen active");
        return;
    }
    slideshow_mode_t mode;
    bool clock_ovl;
    portENTER_CRITICAL(&s_cfg_mux);
    mode       = s_config.mode;
    clock_ovl  = s_config.clock_overlay;
    portEXIT_CRITICAL(&s_cfg_mux);

    gallery_list_entry_t *items = NULL;
    int count;
    esp_err_t list_err = list_images(&items, &count);
    if (list_err != ESP_OK) {
        ESP_LOGE(TAG, "Gallery list unavailable: %s", esp_err_to_name(list_err));
        return;
    }
    if (count == 0) {
        free(items);
        ESP_LOGW(TAG, "Gallery empty, skipping cycle");
        return;
    }

    char path[160];
    char picked[64];
    image_prepared_t prepared = {0};
    int idx = -1;
    int start_idx = mode == SLIDESHOW_RANDOM
        ? (int)(esp_random() % (uint32_t)count) : next_sequence_index(items, count);
    for (int attempt = 0; attempt < count; attempt++) {
        int cand = (start_idx + attempt) % count;
        strncpy(picked, items[cand].name, sizeof(picked) - 1);
        picked[sizeof(picked) - 1] = '\0';
        snprintf(path, sizeof(path), "%s/%s", IMAGES_DIR, picked);
        if (slideshow_image_compatible_for_panel(path, picked, &prepared)) {
            idx = cand;
            break;
        }
    }
    if (idx < 0) {
        image_prepared_release(&prepared);
        free(items);
        ESP_LOGW(TAG, "No gallery image compatible with current panel, skipping cycle");
        return;
    }
    ESP_LOGI(TAG, "Slideshow: '%s' (%d/%d)", picked, idx + 1, count);

    free(items);

    int64_t t0 = esp_timer_get_time();
    display_request_token_t token;
    if (!display_policy_try_begin_background(DISPLAY_MODE_SLIDESHOW, observed_epoch,
                                              EPD_REFRESH_FULL, &token)) {
        image_prepared_release(&prepared);
        return;
    }
    unsigned epoch = token.epoch;

    const char *raw_path = "/spiffs/image.bin";
    fb_raw_file_lock();
    if (display_policy_display_epoch() != epoch) {
        image_prepared_release(&prepared);
        fb_raw_file_unlock();
        ESP_LOGI(TAG, "Slideshow skipped after lock: manual screen active");
        (void)display_policy_finish_request(&token, ESP_ERR_INVALID_STATE,
                                            scheduler_manual_screen_after_show());
        return;
    }
    ESP_LOGI(TAG, "Slideshow convert begin");
    fb_t *fast_fb = NULL;
    esp_err_t err = slideshow_consume_prepared(&prepared, path, raw_path, &fast_fb);
    if (err != ESP_OK) {
        fb_raw_file_unlock();
        (void)display_policy_finish_request(&token, err,
                                            scheduler_manual_screen_after_show());
        ESP_LOGW(TAG, "Convert failed: %s", esp_err_to_name(err));
        return;
    }
    int64_t t_convert = esp_timer_get_time();
    ESP_LOGI(TAG, "Slideshow convert done in %lld ms, display begin",
             (long long)((t_convert - t0) / 1000LL));

    fast_fb = slideshow_overlay_clock(fast_fb, raw_path, clock_ovl);

    if (display_policy_display_epoch() != epoch) {
        if (fast_fb)
            fb_destroy(fast_fb);
        fb_raw_file_unlock();
        ESP_LOGI(TAG, "Slideshow display canceled by newer request");
        (void)display_policy_finish_request(&token, ESP_ERR_INVALID_STATE,
                                            scheduler_manual_screen_after_show());
        return;
    }
    if (fast_fb) {
        err = epd_display_fb_free_mode_epoch(fast_fb, EPD_REFRESH_FULL, epoch);
        fast_fb = NULL;
    } else {
        err = epd_display_from_file_mode_epoch(raw_path, EPD_REFRESH_FULL, epoch);
    }
    fb_raw_file_unlock();
    if (err != ESP_OK) {
        (void)display_policy_finish_request(&token, err,
                                            scheduler_manual_screen_after_show());
        ESP_LOGW(TAG, "Display failed: %s", esp_err_to_name(err));
        return;
    }
    if (!display_policy_finish_request(&token, ESP_OK,
                                       scheduler_manual_screen_after_show())) {
        ESP_LOGI(TAG, "Slideshow display completed but was superseded");
        return;
    }
    int64_t t_display = esp_timer_get_time();
    ESP_LOGI(TAG, "Slideshow display done in %lld ms, total %lld ms",
             (long long)((t_display - t_convert) / 1000LL),
             (long long)((t_display - t0) / 1000LL));

    if (!display_policy_publish_mode_if_current(DISPLAY_MODE_SLIDESHOW, epoch, button_set_current_mode))
        return;

    /* 顺序模式：仅在转换+刷屏均成功后再前进索引并落盘，避免失败时跳过画廊项 */
    portENTER_CRITICAL(&s_cfg_mux);
    if (mode != SLIDESHOW_RANDOM)
        s_current_index = (idx + 1) % count;
    strncpy(s_current_image, picked, sizeof(s_current_image) - 1);
    s_current_image[sizeof(s_current_image) - 1] = '\0';
    strncpy(s_last_image, picked, sizeof(s_last_image) - 1);
    s_last_image[sizeof(s_last_image) - 1] = '\0';
    portEXIT_CRITICAL(&s_cfg_mux);
    nvs_save_index();
}

/* ── FreeRTOS task ────────────────────────────────────────────────── */

static void slideshow_task(void *arg)
{
    ESP_LOGI(TAG, "Slideshow task running");

    /* 等主流程完成欢迎屏/切到记忆模式后再判断 manual，避免首帧被跳过后又睡满 interval */
    if (s_event) {
        (void)xEventGroupWaitBits(s_event, BIT_BOOT_COMPLETE,
                                  pdTRUE, pdFALSE, portMAX_DELAY);
    }

    slideshow_config_t boot_snap;
    portENTER_CRITICAL(&s_cfg_mux);
    boot_snap = s_config;
    bool already_showed_image = s_current_image[0] != '\0';
    portEXIT_CRITICAL(&s_cfg_mux);
    if (boot_snap.enabled && !already_showed_image &&
        !display_policy_manual_screen_active()) {
        ESP_LOGI(TAG, "Boot complete, showing first slideshow image now");
        show_next_image();
        already_showed_image = s_current_image[0] != '\0';
    }

    bool shorten_first_interval = !already_showed_image;

    for (;;) {
        slideshow_config_t snap;
        portENTER_CRITICAL(&s_cfg_mux);
        snap = s_config;
        portEXIT_CRITICAL(&s_cfg_mux);

        if (!snap.enabled) {
            xEventGroupWaitBits(s_event, BIT_CFG_CHANGED,
                                pdTRUE, pdFALSE, portMAX_DELAY);
            portENTER_CRITICAL(&s_cfg_mux);
            snap = s_config;
            portEXIT_CRITICAL(&s_cfg_mux);
            if (snap.enabled && !display_policy_manual_screen_active()) {
                ESP_LOGI(TAG, "Slideshow enabled, showing first image now");
                show_next_image();
            }
            continue;
        }

        uint32_t wait_ms = snap.interval_sec * 1000;
        if (shorten_first_interval) {
            shorten_first_interval = false;
            if (wait_ms > 15000)
                wait_ms = 15000;
        }

        EventBits_t bits = xEventGroupWaitBits(
            s_event, BIT_CFG_CHANGED | BIT_MANUAL_SHOW,
            pdTRUE, pdFALSE, pdMS_TO_TICKS(wait_ms));

        if (bits & BIT_CFG_CHANGED) {
            portENTER_CRITICAL(&s_cfg_mux);
            snap = s_config;
            portEXIT_CRITICAL(&s_cfg_mux);
            if (snap.enabled && s_current_image[0] == '\0' &&
                !display_policy_manual_screen_active()) {
                ESP_LOGI(TAG, "Config changed, showing first slideshow image");
                show_next_image();
            }
            continue;
        }
        if (bits & BIT_MANUAL_SHOW) continue;

        if (!snap.enabled) continue;

        /* 全页天气/日历等占屏时暂停切下一张，避免与 HTTPS 刷新同一时段抢网络与刷屏 */
        if (display_policy_manual_screen_active()) {
            (void)xEventGroupWaitBits(s_event, BIT_CFG_CHANGED | BIT_MANUAL_SHOW,
                                    pdTRUE, pdFALSE, pdMS_TO_TICKS(500));
            continue;
        }

        show_next_image();
    }
}

/* ── public API ───────────────────────────────────────────────────── */

esp_err_t scheduler_init(void)
{
    s_event = xEventGroupCreate();
    if (!s_event) return ESP_ERR_NO_MEM;

    s_current_image[0] = '\0';
    s_last_image[0] = '\0';
    s_current_index    = 0;
    s_selection_save_error = ESP_OK;
    s_selection_load_error = ESP_OK;

    nvs_load();

    BaseType_t ok = xTaskCreate(slideshow_task, "slideshow", 10240, NULL, 4, NULL);
    if (ok != pdPASS) {
        vEventGroupDelete(s_event);
        s_event = NULL;
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Scheduler initialized (enabled=%d)", s_config.enabled);
    return ESP_OK;
}

void scheduler_boot_complete(void)
{
    if (s_event)
        xEventGroupSetBits(s_event, BIT_BOOT_COMPLETE);
}

esp_err_t scheduler_get_config(slideshow_config_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&s_cfg_mux);
    *out = s_config;
    portEXIT_CRITICAL(&s_cfg_mux);
    return ESP_OK;
}

esp_err_t scheduler_set_config(const slideshow_config_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;

    if (!config_valid(cfg)) return ESP_ERR_INVALID_ARG;
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    err = nvs_save(cfg);
    if (err != ESP_OK) { nvs_config_unlock(); return err; }

    portENTER_CRITICAL(&s_cfg_mux);
    bool slideshow_was_on = s_config.enabled;
    s_config = *cfg;
    bool slideshow_stopped = slideshow_was_on && !s_config.enabled;
    portEXIT_CRITICAL(&s_cfg_mux);
    nvs_config_unlock();

    if (cfg->enabled && !slideshow_was_on)
        display_policy_resume_slideshow();
    ESP_LOGI(TAG, "Config updated: enabled=%d, interval=%lus, mode=%d",
             s_config.enabled, (unsigned long)s_config.interval_sec, s_config.mode);
    /* Enabling slideshow config no longer changes last_mode; explicit image show does. */
    if (slideshow_stopped && display_mode_active() == DISPLAY_MODE_SLIDESHOW) {
        clock_config_t cc;
        if (clock_display_get_config(&cc) == ESP_OK && cc.enabled &&
            display_mode_is_available(DISPLAY_MODE_CLOCK)) {
            unsigned epoch = 0;
            esp_err_t show_err = display_mode_show_request(DISPLAY_MODE_CLOCK,
                                                           &epoch);
            if (show_err == ESP_OK &&
                display_policy_publish_mode_if_current(DISPLAY_MODE_CLOCK, epoch, button_set_current_mode)) {
                (void)power_mgr_try_save_mode(DISPLAY_MODE_CLOCK, epoch);
            } else {
                ESP_LOGW(TAG, "Clock restore after slideshow stop failed: %s",
                         esp_err_to_name(show_err));
            }
        }
    }
    /* HTTP may call this before scheduler_init() creates the event group (see app_main order). */
    if (s_event)
        xEventGroupSetBits(s_event, BIT_CFG_CHANGED);
    clock_display_notify_home_changed();
    if (slideshow_stopped)
        weather_notify_slideshow_stopped();
    return ESP_OK;
}

void scheduler_set_current_image_name(const char *basename)
{
    if (!basename || !basename[0]) {
        portENTER_CRITICAL(&s_cfg_mux);
        s_current_image[0] = '\0';
        s_last_image[0] = '\0';
        portEXIT_CRITICAL(&s_cfg_mux);
        nvs_save_index();
        return;
    }

    int next_index = -1;
    gallery_list_entry_t *items = NULL;
    int count;
    esp_err_t list_err = list_images(&items, &count);
    if (list_err == ESP_OK) {
        for (int i = 0; i < count; i++) {
            if (strcmp(items[i].name, basename) == 0) {
                next_index = (i + 1) % count;
                break;
            }
        }
        free(items);
    }

    portENTER_CRITICAL(&s_cfg_mux);
    strncpy(s_current_image, basename, sizeof(s_current_image) - 1);
    s_current_image[sizeof(s_current_image) - 1] = '\0';
    strncpy(s_last_image, basename, sizeof(s_last_image) - 1);
    s_last_image[sizeof(s_last_image) - 1] = '\0';
    if (next_index >= 0) {
        s_current_index = next_index;
    }
    portEXIT_CRITICAL(&s_cfg_mux);

    nvs_save_index();
}

void scheduler_notify_manual_show(void)
{
    /* 轮播未开启时无需置位；避免在无意义路径上频繁 xEventGroupSetBits（SMP 下偶发损坏等待链表） */
    bool en;
    portENTER_CRITICAL(&s_cfg_mux);
    en = s_config.enabled;
    portEXIT_CRITICAL(&s_cfg_mux);
    if (!en)
        return;
    if (!s_event)
        return;
    xEventGroupSetBits(s_event, BIT_MANUAL_SHOW);
}

const char *scheduler_get_current_image(void)
{
    /* The web status endpoint only needs a short-lived best-effort pointer. */
    return s_current_image[0] ? s_current_image : NULL;
}

bool scheduler_manual_screen_after_show(void)
{
    slideshow_config_t cfg;
    return scheduler_get_config(&cfg) != ESP_OK || !cfg.enabled;
}

esp_err_t scheduler_restore_last_image(void)
{
    return scheduler_restore_last_image_epoch(display_mode_render_epoch());
}

esp_err_t scheduler_restore_last_image_epoch(unsigned epoch)
{
    if (!epd_is_ready() || !display_policy_epoch_is_current(epoch))
        return ESP_ERR_INVALID_STATE;

    portENTER_CRITICAL(&s_cfg_mux);
    esp_err_t load_error = s_selection_load_error;
    portEXIT_CRITICAL(&s_cfg_mux);
    if (load_error != ESP_OK)
        return load_error;

    gallery_list_entry_t *items = NULL;
    int count;
    esp_err_t list_err = list_images(&items, &count);
    if (list_err != ESP_OK) return list_err;
    if (count <= 0) {
        free(items);
        return ESP_ERR_NOT_FOUND;
    }

    char saved_last[64];
    int saved_index;
    slideshow_mode_t saved_mode;
    bool clock_ovl;
    portENTER_CRITICAL(&s_cfg_mux);
    snprintf(saved_last, sizeof(saved_last), "%s", s_last_image);
    saved_index = s_current_index;
    saved_mode = s_config.mode;
    clock_ovl = s_config.clock_overlay;
    portEXIT_CRITICAL(&s_cfg_mux);

    char picked[64] = {0};
    int picked_index = -1;
    image_prepared_t prepared = {0};
    bool picked_prepared = false;
    for (int i = 0; i < count; i++) {
        if (saved_last[0] && strcmp(items[i].name, saved_last) == 0) {
            picked_index = i;
            break;
        }
    }
    if (picked_index < 0) {
        if (saved_last[0]) {
            free(items);
            if (!display_policy_epoch_is_current(epoch))
                return ESP_ERR_INVALID_STATE;
            portENTER_CRITICAL(&s_cfg_mux);
            s_last_image[0] = '\0';
            portEXIT_CRITICAL(&s_cfg_mux);
            nvs_save_index();
            return ESP_ERR_NOT_FOUND;
        }
        if (saved_mode == SLIDESHOW_SEQ) {
            picked_index = (saved_index % count + count - 1) % count;
        } else {
            for (int i = 0; i < count; i++) {
                char candidate_path[160];
                snprintf(candidate_path, sizeof(candidate_path), "%s/%s",
                         IMAGES_DIR, items[i].name);
                if (slideshow_image_compatible_for_panel(candidate_path,
                                                         items[i].name, &prepared)) {
                    picked_index = i;
                    picked_prepared = true;
                    break;
                }
            }
            if (picked_index < 0) {
                image_prepared_release(&prepared);
                free(items);
                return ESP_ERR_NOT_SUPPORTED;
            }
        }
        ESP_LOGI(TAG, "Migrating missing last_img from gallery index %d",
                 picked_index);
    }
    snprintf(picked, sizeof(picked), "%s", items[picked_index].name);
    free(items);

    char path[160];
    snprintf(path, sizeof(path), "%s/%s", IMAGES_DIR, picked);
    if (!picked_prepared && !slideshow_image_compatible_for_panel(path, picked, &prepared)) {
        image_prepared_release(&prepared);
        if (!prepared.compat.known || prepared.compat.compatible) return ESP_FAIL;
        if (!display_policy_epoch_is_current(epoch))
            return ESP_ERR_INVALID_STATE;
        portENTER_CRITICAL(&s_cfg_mux);
        s_last_image[0] = '\0';
        portEXIT_CRITICAL(&s_cfg_mux);
        nvs_save_index();
        return ESP_ERR_NOT_SUPPORTED;
    }

    fb_raw_file_lock();
    if (!display_policy_epoch_is_current(epoch)) {
        image_prepared_release(&prepared);
        fb_raw_file_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    const char *raw_path = "/spiffs/image.bin";
    fb_t *fb = NULL;
    esp_err_t err = slideshow_consume_prepared(&prepared, path, raw_path, &fb);
    if (err == ESP_OK && display_policy_epoch_is_current(epoch)) {
        fb = slideshow_overlay_clock(fb, raw_path, clock_ovl);
        if (fb) {
            err = epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, epoch);
            fb = NULL;
        } else {
            err = epd_display_from_file_mode_epoch(raw_path, EPD_REFRESH_FULL, epoch);
        }
    } else if (err == ESP_OK) {
        err = ESP_ERR_INVALID_STATE;
    }
    if (fb)
        fb_destroy(fb);
    fb_raw_file_unlock();

    if (err != ESP_OK || !display_policy_epoch_is_current(epoch))
        return err == ESP_OK ? ESP_ERR_INVALID_STATE : err;
    if (!display_policy_finish_epoch(epoch, ESP_OK,
                                     scheduler_manual_screen_after_show()))
        return ESP_ERR_INVALID_STATE;

    if (!display_policy_epoch_is_current(epoch))
        return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&s_cfg_mux);
    snprintf(s_current_image, sizeof(s_current_image), "%s", picked);
    snprintf(s_last_image, sizeof(s_last_image), "%s", picked);
    portEXIT_CRITICAL(&s_cfg_mux);
    nvs_save_index();
    ESP_LOGI(TAG, "Restored last gallery image: %s", picked);
    return ESP_OK;
}

esp_err_t scheduler_show_next_image(void)
{
    if (!epd_is_ready())
        return ESP_ERR_INVALID_STATE;
    unsigned epoch = display_mode_render_epoch();

    slideshow_mode_t mode;
    bool clock_ovl;
    portENTER_CRITICAL(&s_cfg_mux);
    mode = s_config.mode;
    clock_ovl = s_config.clock_overlay;
    portEXIT_CRITICAL(&s_cfg_mux);

    gallery_list_entry_t *items = NULL;
    int count;
    esp_err_t list_err = list_images(&items, &count);
    if (list_err != ESP_OK) return list_err;
    if (count == 0) {
        free(items);
        ESP_LOGW(TAG, "Gallery empty");
        return ESP_ERR_NOT_FOUND;
    }

    char path[160];
    char picked[64];
    image_prepared_t prepared = {0};
    int idx = -1;
    int start_idx = mode == SLIDESHOW_RANDOM
        ? (int)(esp_random() % (uint32_t)count) : next_sequence_index(items, count);
    for (int attempt = 0; attempt < count; attempt++) {
        int cand = (start_idx + attempt) % count;
        strncpy(picked, items[cand].name, sizeof(picked) - 1);
        picked[sizeof(picked) - 1] = '\0';
        snprintf(path, sizeof(path), "%s/%s", IMAGES_DIR, picked);
        if (slideshow_image_compatible_for_panel(path, picked, &prepared)) {
            idx = cand;
            break;
        }
    }
    if (idx < 0) {
        image_prepared_release(&prepared);
        free(items);
        ESP_LOGW(TAG, "No gallery image compatible with current panel");
        return ESP_ERR_NOT_SUPPORTED;
    }
    ESP_LOGI(TAG, "Manual show: '%s' (%d/%d)", picked, idx + 1, count);

    free(items);

    const char *raw_path = "/spiffs/image.bin";
    fb_raw_file_lock();
    fb_t *fast_fb = NULL;
    esp_err_t err = slideshow_consume_prepared(&prepared, path, raw_path, &fast_fb);
    if (err == ESP_OK) {
        if (display_policy_display_epoch() != epoch) {
            if (fast_fb)
                fb_destroy(fast_fb);
            fb_raw_file_unlock();
            ESP_LOGI(TAG, "Manual slideshow display canceled by newer request");
            return ESP_ERR_INVALID_STATE;
        }
        fast_fb = slideshow_overlay_clock(fast_fb, raw_path, clock_ovl);
        if (fast_fb) {
            ESP_LOGI(TAG, "Manual slideshow framebuffer display");
            err = epd_display_fb_free_mode_epoch(fast_fb, EPD_REFRESH_FULL, epoch);
            fast_fb = NULL;
        } else {
            err = epd_display_from_file_mode_epoch(raw_path, EPD_REFRESH_FULL, epoch);
        }
    }
    fb_raw_file_unlock();
    if (err != ESP_OK)
        return err;

    if (!display_policy_epoch_is_current(epoch)) {
        ESP_LOGI(TAG, "Manual slideshow display completed but was superseded");
        return ESP_ERR_INVALID_STATE;
    }
    if (!display_policy_finish_epoch(epoch, ESP_OK,
                                     scheduler_manual_screen_after_show()))
        return ESP_ERR_INVALID_STATE;

    if (!display_policy_epoch_is_current(epoch))
        return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&s_cfg_mux);
    if (mode != SLIDESHOW_RANDOM)
        s_current_index = (idx + 1) % count;
    strncpy(s_current_image, picked, sizeof(s_current_image) - 1);
    s_current_image[sizeof(s_current_image) - 1] = '\0';
    strncpy(s_last_image, picked, sizeof(s_last_image) - 1);
    s_last_image[sizeof(s_last_image) - 1] = '\0';
    portEXIT_CRITICAL(&s_cfg_mux);
    nvs_save_index();

    return ESP_OK;
}
