#include "sdkconfig.h"
#include "http_internal.h"
#include "gallery_store.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdatomic.h>
#include <sys/stat.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_rom_crc.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_spiffs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "clock_display.h"
#include "display_policy.h"
#include "epd.h"
#include "fb_render.h"
#include "image_convert.h"
#include "image_png_decode.h"
#include "scheduler.h"
#include "spiffs_mount.h"
#include "weather.h"
#include "button.h"
#include "display_mode.h"
#include "power_mgr.h"

static const char *TAG = "http_gal";
static atomic_bool s_upload_active;
static atomic_bool s_show_active;
static atomic_uint s_show_epoch;

typedef struct {
    char name[64];
    char path[160];
    int size;
    unsigned upload_epoch;
    unsigned display_epoch;
    unsigned show_epoch;
    display_request_token_t display_token;
    image_prepared_t prepared;
} gallery_show_job_t;

static esp_err_t gallery_send_empty(httpd_req_t *req, bool spiffs_ok)
{
    char json[192];
    snprintf(json, sizeof(json), "{\"items\":[],\"spiffs_ok\":%s,\"count\":0,\"limit\":null,\"capacity\":null,\"free_bytes\":0,\"can_add\":false,\"storage_available\":false}",
             spiffs_ok ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}
static atomic_uint s_upload_epoch;

static unsigned gallery_upload_begin(void)
{
    atomic_store(&s_upload_active, true);
    return atomic_fetch_add(&s_upload_epoch, 1) + 1;
}

static void gallery_upload_end(unsigned epoch)
{
    if (atomic_load(&s_upload_epoch) == epoch)
        atomic_store(&s_upload_active, false);
}

static bool gallery_upload_busy(void)
{
    return atomic_load(&s_upload_active);
}

static unsigned gallery_upload_epoch(void)
{
    return atomic_load(&s_upload_epoch);
}

/* 白名单验证文件名：只允许字母、数字、点、下划线、连字符 */
static bool is_safe_filename(const char *name)
{
    if (!name || name[0] == '\0') return false;
    size_t len = strlen(name);
    if (len > 60 || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return false;
    for (const char *p = name; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
            return false;
    }
    return true;
}

/** Image focus is transient. Display policy pauses background weather without rewriting NVS. */
static void weather_disable_if_enabled_for_image_focus(void)
{
    /* Kept as a call-site marker; do not disable the user's weather configuration here. */
}

static bool gallery_needs_precise_image_clear(void)
{
    return epd_get_panel() == EPD_PANEL_ATC_SSD1619_29_BWR;
}

static esp_err_t gallery_prepare_image_refresh(const char *reason, unsigned epoch)
{
    if (!gallery_needs_precise_image_clear()) {
        epd_request_full_refresh_next();
        return ESP_OK;
    }

    ESP_LOGI(TAG, "%s: clearing 2.9 SSD1619 before manual image refresh", reason);
    esp_err_t err = epd_clear_screen_epoch(epoch);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "%s: pre-clear failed: %s", reason, esp_err_to_name(err));
        return err;
    }
    epd_request_full_refresh_next();
    return ESP_OK;
}

static esp_err_t gallery_display_raw_like_canvas(const char *raw_path, unsigned epoch)
{
    fb_t *fb = fb_create();
    if (!fb)
        return ESP_ERR_NO_MEM;

    esp_err_t err = fb_import(fb, raw_path);
    if (err != ESP_OK) {
        fb_destroy(fb);
        return err;
    }
    return epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, epoch);
}


static esp_err_t gallery_send_incompatible_response(httpd_req_t *req,
                                                    const image_panel_compat_t *info)
{
    if (info && info->requires_jd37_tone16) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, "{\"ok\":false,\"err\":\"requires_jd37_tone16\"}");
    }
    char json[160];
    snprintf(json, sizeof(json),
             "{\"ok\":false,\"err\":\"image_colors_exceed_panel\",\"image_colors\":%d,\"panel_colors\":%d}",
             info ? info->image_colors : 0,
             info ? info->panel_colors : 0);
    httpd_resp_set_status(req, "409 Conflict");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
    return ESP_OK;
}

static bool gallery_show_begin(unsigned *epoch_out)
{
    bool expected = false;
    if (!atomic_compare_exchange_strong(&s_show_active, &expected, true))
        return false;
    *epoch_out = atomic_fetch_add(&s_show_epoch, 1) + 1;
    return true;
}

static void gallery_show_end(unsigned epoch)
{
    if (atomic_load(&s_show_epoch) == epoch)
        atomic_store(&s_show_active, false);
}

static bool gallery_show_job_current(const gallery_show_job_t *job)
{
    return atomic_load(&s_show_epoch) == job->show_epoch &&
           gallery_upload_epoch() == job->upload_epoch &&
           !gallery_upload_busy() &&
           display_policy_epoch_is_current(job->display_epoch);
}

static void gallery_show_job_release(gallery_show_job_t *job)
{
    gallery_show_end(job->show_epoch);
    image_prepared_release(&job->prepared);
    free(job);
}

/* Caller owns the raw-file lock and the optional prepared framebuffer. */
static void gallery_conversion_end(image_prepared_t *prepared)
{
    image_prepared_release(prepared);
    fb_raw_file_unlock();
}

static void gallery_upload_cancel_conversion(image_prepared_t *prepared,
                                             const char *temporary, unsigned upload_epoch,
                                             const display_request_token_t *token, esp_err_t err)
{
    gallery_conversion_end(prepared);
    if (temporary)
        remove(temporary);
    gallery_upload_end(upload_epoch);
    (void)display_policy_finish_request(token, err, true);
}

static void gallery_show_task(void *arg)
{
    gallery_show_job_t *job = (gallery_show_job_t *)arg;
    const char *raw_path = "/spiffs/image.bin";
    int64_t t0 = esp_timer_get_time();
    esp_err_t cerr = ESP_OK;
    esp_err_t perr = ESP_OK;
    esp_err_t derr = ESP_OK;
    bool skipped = false;

    ESP_LOGI(TAG, "Gallery show task start: '%s', bytes=%d, show_epoch=%u, display_epoch=%u, upload_epoch=%u",
             job->name, job->size, job->show_epoch, job->display_epoch, job->upload_epoch);

    fb_raw_file_lock();
    int64_t t_lock = esp_timer_get_time();
    ESP_LOGI(TAG, "Gallery show raw-file lock acquired in %lld ms",
             (long long)((t_lock - t0) / 1000LL));

    if (!gallery_show_job_current(job)) {
        skipped = true;
        ESP_LOGI(TAG, "Gallery show '%s' skipped before convert: newer request owns display",
                 job->name);
    }

    if (!skipped) {
        ESP_LOGI(TAG, "Gallery show convert begin: %s", job->path);
        if (job->prepared.fb) {
            if (!image_prepared_is_current(&job->prepared))
                cerr = ESP_ERR_INVALID_STATE;
            ESP_LOGI(TAG, "Gallery show reuses request-prepared framebuffer");
        } else {
            cerr = image_convert_file_to_epd_raw(job->path, raw_path);
        }
        int64_t t_convert = esp_timer_get_time();
        if (cerr == ESP_OK) {
            ESP_LOGI(TAG, "Gallery show convert done in %lld ms",
                     (long long)((t_convert - t_lock) / 1000LL));
        } else {
            ESP_LOGW(TAG, "Gallery show convert failed after %lld ms: %s",
                     (long long)((t_convert - t_lock) / 1000LL), esp_err_to_name(cerr));
        }
    }

    if (!skipped && cerr == ESP_OK) {
        if (!gallery_show_job_current(job)) {
            skipped = true;
            ESP_LOGI(TAG, "Gallery show '%s' skipped after convert: newer request owns display",
                     job->name);
        } else {
            int64_t t_prepare0 = esp_timer_get_time();
            ESP_LOGI(TAG, "Gallery show prepare refresh begin");
            perr = gallery_prepare_image_refresh("gallery show async", job->display_epoch);
            int64_t t_prepare1 = esp_timer_get_time();
            if (perr == ESP_OK) {
                ESP_LOGI(TAG, "Gallery show prepare refresh done in %lld ms",
                         (long long)((t_prepare1 - t_prepare0) / 1000LL));
            } else {
                ESP_LOGW(TAG, "Gallery show prepare refresh failed after %lld ms: %s",
                         (long long)((t_prepare1 - t_prepare0) / 1000LL), esp_err_to_name(perr));
            }
        }
    }

    if (!skipped && cerr == ESP_OK && perr == ESP_OK) {
        if (!gallery_show_job_current(job)) {
            skipped = true;
            ESP_LOGI(TAG, "Gallery show '%s' skipped before display: newer request owns display",
                     job->name);
        } else {
            int64_t t_display0 = esp_timer_get_time();
            ESP_LOGI(TAG, "Gallery show display begin from %s",
                     job->prepared.fb ? "fast framebuffer" : "raw file");
            if (job->prepared.fb) {
                fb_t *fb = image_prepared_take_fb(&job->prepared);
                derr = fb ? epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL,
                                                            job->display_epoch)
                          : ESP_ERR_INVALID_STATE;
            } else {
                derr = epd_display_from_file_mode_epoch(raw_path, EPD_REFRESH_FULL,
                                                        job->display_epoch);
            }
            int64_t t_display1 = esp_timer_get_time();
            if (derr == ESP_OK) {
                ESP_LOGI(TAG, "Gallery show display done in %lld ms, total %lld ms",
                         (long long)((t_display1 - t_display0) / 1000LL),
                         (long long)((t_display1 - t0) / 1000LL));
            } else {
                ESP_LOGW(TAG, "Gallery show display failed after %lld ms: %s",
                         (long long)((t_display1 - t_display0) / 1000LL), esp_err_to_name(derr));
            }
        }
    }

    gallery_conversion_end(&job->prepared);

    esp_err_t final_err = cerr != ESP_OK ? cerr : (perr != ESP_OK ? perr : derr);
    if (skipped && final_err == ESP_OK) final_err = ESP_ERR_INVALID_STATE;
    bool committed = !skipped && final_err == ESP_OK &&
                     display_policy_finish_request(&job->display_token,
                                                   ESP_OK, scheduler_manual_screen_after_show()) &&
                     display_policy_epoch_is_current(job->display_epoch);
    if (final_err != ESP_OK)
        (void)display_policy_finish_request(&job->display_token, final_err, true);
    if (committed) {
        scheduler_set_current_image_name(job->name);
        weather_disable_if_enabled_for_image_focus();
        scheduler_notify_manual_show();
        if (display_policy_publish_mode_if_current(DISPLAY_MODE_SLIDESHOW, job->display_epoch, button_set_current_mode))
            (void)power_mgr_try_save_mode(DISPLAY_MODE_SLIDESHOW, job->display_epoch);
    } else if (!skipped) {
        ESP_LOGI(TAG, "Gallery show '%s' completed but was superseded", job->name);
    }

    ESP_LOGI(TAG, "Gallery show task finish: '%s', result convert=%s prepare=%s display=%s",
             job->name, esp_err_to_name(cerr), esp_err_to_name(perr), esp_err_to_name(derr));
    gallery_show_job_release(job);
    vTaskDelete(NULL);
}

/* Store codes are fixed literals. Keep them through admission and publication
 * so the client can distinguish transient pressure from a persistent fault. */
static esp_err_t gallery_send_store_error(httpd_req_t *req, esp_err_t err, const char *code)
{
    if (!code) code = "storage_error";
    const char *status = "500 Internal Server Error";
    const char *message = "图库存储操作失败，请检查设备存储";
    if (!strcmp(code, "gallery_busy")) {
        status = "503 Service Unavailable";
        message = "图库正忙，请稍后重试";
        httpd_resp_set_hdr(req, "Retry-After", "1");
    } else if (!strcmp(code, "name_conflict") || !strcmp(code, "gallery_full")) {
        status = "409 Conflict";
        message = !strcmp(code, "name_conflict") ? "已有同名图片，请使用新文件名" : "图库已满";
    } else if (!strcmp(code, "storage_full")) {
        status = "507 Insufficient Storage";
        message = "图片存储空间不足，请先删除不需要的图片";
    } else if (!strcmp(code, "invalid_filename")) {
        status = "400 Bad Request";
        message = "图片文件名无效或使用了保留后缀";
    } else if (err == ESP_ERR_NO_MEM || !strcmp(code, "storage_unavailable")) {
        status = "503 Service Unavailable";
        message = err == ESP_ERR_NO_MEM ? "设备内存不足，请稍后重试" : "图库存储暂不可用";
    }
    char body[256];
    snprintf(body, sizeof(body), "{\"ok\":false,\"code\":\"%s\",\"error\":\"%s\",\"capacity\":null}", code, message);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    return httpd_resp_sendstr(req, body);
}

/* SPIFFS stores the path including the staging suffix but not /spiffs. */
static unsigned gallery_restore_name_max(void)
{
    return CONFIG_SPIFFS_OBJ_NAME_LEN - sizeof("/images/.tmp");
}

esp_err_t gallery_images_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    if (!spiffs_mount_is_mounted()) return gallery_send_empty(req, false);

    gallery_list_entry_t *items = NULL;
    size_t count = 0;
    gallery_store_info_t info;
    esp_err_t err = gallery_store_list_images(&items, &count, &info);
    if (err != ESP_OK) {
        const char *code = err == ESP_ERR_TIMEOUT ? "gallery_busy" :
                           err == ESP_ERR_NO_MEM ? "memory_unavailable" : "storage_error";
        ESP_LOGW(TAG, "Gallery list failed: %s (%s)", esp_err_to_name(err), code);
        return gallery_send_store_error(req, err, code);
    }

    /* Send the sorted snapshot outside the store lock. Batch small entries
     * without holding a second gallery-sized allocation for the JSON body. */
    httpd_resp_set_type(req, "application/json");
    char chunk[512] = "{\"items\":[";
    size_t used = strlen(chunk);
    for (size_t i = 0; i < count; ++i) {
        if (sizeof(chunk) - used < sizeof(items[i].name) + 48) {
            err = httpd_resp_send_chunk(req, chunk, used);
            if (err != ESP_OK) break;
            used = 0;
        }
        /* Published names contain only ASCII letters, digits, '.', '_' and '-'. */
        int n = snprintf(chunk + used, sizeof(chunk) - used,
                         "%s{\"name\":\"%s\",\"bytes\":%zu}", i ? "," : "", items[i].name, items[i].bytes);
        if (n < 0 || (size_t)n >= sizeof(chunk) - used) { err = ESP_FAIL; break; }
        used += (size_t)n;
    }
    free(items);
    if (err != ESP_OK) return err;
    err = httpd_resp_send_chunk(req, chunk, used);
    if (err != ESP_OK) return err;

    int n = snprintf(chunk, sizeof(chunk),
        "],\"count\":%zu,\"capacity\":null,\"limit\":null,"
        "\"total_bytes\":%zu,\"free_bytes\":%zu,\"can_add\":%s,\"storage_available\":%s,"
             "\"restore_supported\":true,\"restore_name_max\":%u}",
        count, info.total_bytes, info.free_bytes,
        info.available && info.free_bytes > 16384 ? "true" : "false", info.available ? "true" : "false", gallery_restore_name_max());
    if (n < 0 || (size_t)n >= sizeof(chunk)) return ESP_FAIL;
    err = httpd_resp_send_chunk(req, chunk, n);
    return err == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : err;
}

static esp_err_t gallery_image_get_run(httpd_req_t *req)
{

    char name[64];
    if (!http_get_query_param(req, "name", name, sizeof(name))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "缺少文件名");
        return ESP_OK;
    }
    if (!is_safe_filename(name)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "文件名无效");
        return ESP_OK;
    }

    char path[160];
    snprintf(path, sizeof(path), "%s/%s", http_images_dir, name);

    char meta[8];
    if (http_get_query_param(req, "meta", meta, sizeof(meta)) && !strcmp(meta, "1")) {
        if (!gallery_store_is_published_name(name))
            return gallery_send_store_error(req, ESP_ERR_INVALID_ARG, "invalid_filename");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        if (!spiffs_mount_is_mounted())
            return gallery_send_store_error(req, ESP_ERR_INVALID_STATE, "storage_unavailable");
        struct stat st;
        bool found = stat(path, &st) == 0;
        if (!found && errno != ENOENT) {
            ESP_LOGW(TAG, "Gallery metadata stat failed: '%s' errno=%d", name, errno);
            return gallery_send_store_error(req, ESP_FAIL, "storage_error");
        }
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, found && S_ISREG(st.st_mode)
                                      ? "{\"published\":true}" : "{\"published\":false}");
    }

    FILE *f = fopen(path, "rb");
    if (!f) {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "文件未找到");
        return ESP_OK;
    }

    const char *mime = "image/jpeg";
    size_t nlen = strlen(name);
    if (nlen > 4 && strcasecmp(name + nlen - 4, ".png") == 0) mime = "image/png";
    if (nlen > 4 && strcasecmp(name + nlen - 4, ".bmp") == 0) mime = "image/bmp";
    httpd_resp_set_type(req, mime);

    char buf[1024];
    size_t r;
    while ((r = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (httpd_resp_send_chunk(req, buf, r) != ESP_OK) {
            fclose(f);
            httpd_resp_send_chunk(req, NULL, 0);
            return ESP_OK;
        }
    }
    fclose(f);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

esp_err_t gallery_image_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, gallery_image_get_run, HTTP_ASYNC_FILE);
}

esp_err_t gallery_show_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    unsigned observed_epoch = display_policy_display_epoch();
    unsigned upload_epoch = gallery_upload_epoch();
    if (gallery_upload_busy()) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "图片正在上传，请稍后再显示图库图片");
        return ESP_OK;
    }
    if (!http_require_epd_ready(req))
        return ESP_OK;
    if (!http_require_mode_available(req, DISPLAY_MODE_SLIDESHOW))
        return ESP_OK;

    char name[64];
    if (!http_get_query_param(req, "name", name, sizeof(name))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "缺少文件名");
        return ESP_OK;
    }
    if (!is_safe_filename(name)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "文件名无效");
        return ESP_OK;
    }

    char jpeg_path[160];
    snprintf(jpeg_path, sizeof(jpeg_path), "%s/%s", http_images_dir, name);
    int sz = http_stat_size_or_neg(jpeg_path);
    if (sz <= 0) {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "文件未找到");
        return ESP_OK;
    }

    unsigned show_epoch = 0;
    if (!gallery_show_begin(&show_epoch)) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "gallery show already running");
        return ESP_OK;
    }

    gallery_show_job_t *job = calloc(1, sizeof(*job));
    if (!job) {
        gallery_show_end(show_epoch);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no memory for gallery show job");
        return ESP_OK;
    }
    job->show_epoch = show_epoch;
    esp_err_t prep_err = image_prepare_file(jpeg_path, &job->prepared);
    if (job->prepared.compat.known && !job->prepared.compat.compatible) {
        gallery_send_incompatible_response(req, &job->prepared.compat);
        gallery_show_job_release(job);
        return ESP_OK;
    }
    if (prep_err != ESP_OK && prep_err != ESP_ERR_NOT_SUPPORTED) {
        gallery_show_job_release(job);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "图片准备失败");
        return ESP_OK;
    }
    display_request_token_t display_token;
    if (!display_policy_try_begin_request(DISPLAY_MODE_SLIDESHOW, observed_epoch,
                                          EPD_REFRESH_FULL, &display_token)) {
        gallery_show_job_release(job);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "gallery show superseded during image preparation");
        return ESP_OK;
    }
    unsigned display_epoch = display_token.epoch;

    strncpy(job->name, name, sizeof(job->name) - 1);
    strncpy(job->path, jpeg_path, sizeof(job->path) - 1);
    job->size = sz;
    job->upload_epoch = upload_epoch;
    job->display_epoch = display_epoch;
    job->display_token = display_token;

    BaseType_t ok = xTaskCreate(gallery_show_task, "gal_show", 10240, job, 4, NULL);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "Failed to create gallery show task for '%s'", name);
        (void)display_policy_finish_request(&display_token, ESP_ERR_NO_MEM, true);
        gallery_show_job_release(job);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "failed to start gallery show task");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Gallery show queued: '%s', bytes=%d, show_epoch=%u", name, sz, show_epoch);
    httpd_resp_set_type(req, "application/json");
    char response[96];
    snprintf(response, sizeof(response), "{\"ok\":true,\"queued\":true,\"epoch\":%u}",
             display_epoch);
    httpd_resp_sendstr(req, response);
    return ESP_OK;
}

esp_err_t gallery_delete_image_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    char name[64];
    if (!http_get_query_param(req, "name", name, sizeof(name))) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "缺少文件名");
        return ESP_OK;
    }
    if (!is_safe_filename(name)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "文件名无效");
        return ESP_OK;
    }

    const char *error_code = NULL;
    esp_err_t result = gallery_store_delete(name, &error_code);
    if (result != ESP_OK) {
        httpd_resp_send_err(req, result == ESP_ERR_NOT_FOUND ? HTTPD_404_NOT_FOUND : HTTPD_500_INTERNAL_SERVER_ERROR,
                            result == ESP_ERR_NOT_FOUND ? "image not found" : "image delete failed; original data preserved when possible");
        return ESP_OK;
    }
    char msg[96];
    snprintf(msg, sizeof(msg), "delete %.40s: ok", name);
    httpd_resp_sendstr(req, msg);
    return ESP_OK;
}

static esp_err_t gallery_delete_post_run(httpd_req_t *req)
{
    if (!http_receive_drain(req)) return ESP_FAIL;
    if (!http_receive_recover_upload(http_app_cfg.mount_path, http_app_cfg.upload_path))
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "恢复上传缓存失败");

    /* Capture request order before waiting for another renderer's raw-file lock. */
    display_request_token_t token = display_policy_begin_request(
        DISPLAY_MODE_CLOCK, EPD_REFRESH_FULL);
    bool skip_upload = !display_policy_epoch_is_current(token.epoch);
    int err1 = skip_upload ? 0 : remove(http_app_cfg.upload_path) == 0 ? 0 : errno;
    fb_raw_file_lock();
    bool skip_raw = !display_policy_epoch_is_current(token.epoch);
    int err2 = skip_raw ? 0 : remove("/spiffs/image.bin") == 0 ? 0 : errno;
    fb_raw_file_unlock();

    esp_err_t clear_err = epd_is_ready() && display_policy_epoch_is_current(token.epoch)
        ? epd_clear_screen_epoch(token.epoch) : ESP_ERR_INVALID_STATE;
    bool committed = display_policy_finish_request(&token, clear_err, false);
    if (clear_err == ESP_OK && committed &&
        display_policy_publish_mode_if_current(DISPLAY_MODE_CLOCK, token.epoch, button_set_current_mode)) {
        (void)power_mgr_try_save_mode(DISPLAY_MODE_CLOCK, token.epoch);
    }
    clock_display_notify_home_changed();

    bool superseded = !committed || !display_policy_epoch_is_current(token.epoch);
    if (superseded)
        httpd_resp_set_status(req, "409 Conflict");
    else if (clear_err != ESP_OK || (err1 && err1 != ENOENT) || (err2 && err2 != ENOENT))
        httpd_resp_set_status(req, "500 Internal Server Error");
    char msg[256];
    snprintf(msg, sizeof(msg), "upload.jpg=%s，image.bin=%s；清屏=%s%s",
             skip_upload ? "未执行" : err1 == 0 ? "已删除" : err1 == ENOENT ? "不存在" : "删除失败",
             skip_raw ? "未执行" : err2 == 0 ? "已删除" : err2 == ENOENT ? "不存在" : "删除失败",
             superseded ? "已被新请求替换" : clear_err == ESP_OK ? "完成" : "失败：",
             !superseded && clear_err != ESP_OK ? esp_err_to_name(clear_err) : "");
    httpd_resp_sendstr(req, msg);
    return ESP_OK;
}

esp_err_t gallery_delete_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    /* The upload and clear operations share a single cache and slow slot. */
    return http_async_dispatch(req, gallery_delete_post_run, HTTP_ASYNC_SLOW);
}

static esp_err_t gallery_upload_storage_failure(httpd_req_t *req, int error,
                                                const char *stage)
{
    size_t total = 0, used = 0;
    esp_err_t info = esp_spiffs_info("spiffs", &total, &used);
    ESP_LOGE(TAG, "Upload storage failure: stage=%s errno=%d info=%s total=%lu used=%lu",
             stage, error, esp_err_to_name(info), (unsigned long)total, (unsigned long)used);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_set_status(req, error == ENOSPC ? "507 Insufficient Storage" : "500 Internal Server Error");
    httpd_resp_sendstr(req, error == ENOSPC
        ? "{\"ok\":false,\"code\":\"storage_full\",\"error\":\"图片存储空间不足，请在图库删除不需要的图片后重试；已有图库未删除\"}"
        : "{\"ok\":false,\"code\":\"storage_error\",\"error\":\"图片存储写入失败，请检查设备存储；已有图库未删除\"}");
    /* Send the reason before httpd closes the request, including an unread body. */
    return ESP_FAIL;
}

uint32_t gallery_upload_workspace_bytes(void)
{
    epd_image_profile_t profile;
    if (!epd_panel_image_profile(epd_get_panel(), &profile) || profile.width <= 0 || profile.height <= 0)
        return 0;
    unsigned planes = 1 + (profile.has_red ? 1 : 0) + (profile.has_yellow ? 1 : 0) +
                      (profile.color_type && strcmp(profile.color_type, "e7") == 0 ? 3 :
                       profile.color_type && strcmp(profile.color_type, "e6") == 0 ? 2 : 0);
    return ((uint32_t)profile.width + 7) / 8 * profile.height * planes + 16384;
}

static bool gallery_upload_check_space(httpd_req_t *req)
{
    size_t total = 0, used = 0;
    uint32_t workspace = gallery_upload_workspace_bytes();
    if (!workspace || esp_spiffs_info("spiffs", &total, &used) != ESP_OK || !total || used > total) {
        (void)gallery_upload_storage_failure(req, EIO, "capacity");
        return false;
    }
    /* Keep old files during publication, allow the raw fallback, and leave GC headroom.
     * This is a conservative admission estimate, not a filesystem reservation. */
    uint64_t required = (uint64_t)req->content_len * 2 + workspace;
    size_t available = total - used;
    if (required <= available) return true;
    ESP_LOGW(TAG, "Upload rejected before receive: body=%u free=%lu required=%llu total=%lu used=%lu",
             (unsigned)req->content_len, (unsigned long)available,
             (unsigned long long)required, (unsigned long)total, (unsigned long)used);
    char response[448];
    snprintf(response, sizeof(response),
             "{\"ok\":false,\"code\":\"storage_full\",\"free_bytes\":%lu,\"required_bytes\":%llu,"
             "\"error\":\"图片存储空间不足，还需释放 %llu KiB。请在图库删除不需要的图片后重试\"}",
             (unsigned long)available, (unsigned long long)required,
             (unsigned long long)((required - available + 1023) / 1024));
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_status(req, "507 Insufficient Storage");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_sendstr(req, response);
    return false;
}

static esp_err_t gallery_upload_post_admitted(httpd_req_t *req, gallery_upload_ticket_t *ticket)
{
    /* The upload ticket excludes other writers. Retry a failed cleanup before
     * opening a new staging file or superseding the current display. */
    if (!http_receive_recover_upload(http_app_cfg.mount_path, http_app_cfg.upload_path))
        return gallery_upload_storage_failure(req, errno, "recover upload");
    int64_t upload_start_us = esp_timer_get_time();
    unsigned upload_epoch = gallery_upload_begin();
    display_request_token_t upload_token = display_policy_begin_request(
        DISPLAY_MODE_SLIDESHOW, EPD_REFRESH_FULL);
    unsigned display_epoch = upload_token.epoch;

    char temporary[160], backup[160];
    snprintf(temporary, sizeof(temporary), "%s/http_upload.tmp", http_app_cfg.mount_path);
    snprintf(backup, sizeof(backup), "%s/http_upload.bak", http_app_cfg.mount_path);
    FILE *f = fopen(temporary, "wb");
    if (!f) {
        int error = errno;
        ESP_LOGE(TAG, "fopen(%s) failed: errno=%d", temporary, error);
        gallery_upload_end(upload_epoch);
        (void)display_policy_finish_request(&upload_token, ESP_FAIL, true);
        return gallery_upload_storage_failure(req, error, "open upload");
    }

    char buf[1024];
    int remaining = req->content_len;
    size_t total_written = 0;
    bool first_chunk = true;
    http_receive_t receive;
    http_receive_init(&receive, HTTP_RECEIVE_UPLOAD_MS);
    while (remaining > 0) {
        int to_recv = remaining > (int)sizeof(buf) ? (int)sizeof(buf) : remaining;
        int r = http_receive_chunk(req, &receive, buf, to_recv);
        if (r <= 0) {
            fclose(f);
            remove(temporary);
            gallery_upload_end(upload_epoch);
            (void)display_policy_finish_request(&upload_token, ESP_FAIL, true);
            return ESP_FAIL;
        }
        if (first_chunk && r >= 4) {
            ESP_LOGI(TAG, "First chunk magic: %02X %02X %02X %02X (recv %d bytes)",
                     (uint8_t)buf[0], (uint8_t)buf[1], (uint8_t)buf[2], (uint8_t)buf[3], r);
            first_chunk = false;
        }
        errno = 0;
        size_t written = fwrite(buf, 1, (size_t)r, f);
        if (written != (size_t)r) {
            int error = errno ? errno : EIO;
            ESP_LOGE(TAG, "fwrite failed: wrote %u of %d, saved_before=%u, errno=%d",
                     (unsigned)written, r, (unsigned)total_written, error);
            fclose(f);
            remove(temporary);
            gallery_upload_end(upload_epoch);
            (void)display_policy_finish_request(&upload_token, ESP_FAIL, true);
            return gallery_upload_storage_failure(req, error, "write upload");
        }
        total_written += written;
        remaining -= r;
    }
    errno = 0;
    bool closed = fclose(f) == 0;
    if (!closed || !http_receive_commit_file(temporary, http_app_cfg.upload_path, backup)) {
        int error = errno ? errno : EIO;
        remove(temporary);
        gallery_upload_end(upload_epoch);
        (void)display_policy_finish_request(&upload_token, ESP_FAIL, true);
        return gallery_upload_storage_failure(req, error, "commit upload");
    }
    ESP_LOGI(TAG, "Saved upload to %s (%u bytes written)", http_app_cfg.upload_path, (unsigned)total_written);
    ESP_LOGI(TAG, "Upload receive+save: %u bytes in %lld ms",
             (unsigned)total_written,
             (long long)((esp_timer_get_time() - upload_start_us) / 1000LL));

    /* verify the written file */
    {
        struct stat vst;
        if (stat(http_app_cfg.upload_path, &vst) == 0) {
            ESP_LOGI(TAG, "Verify: file size on disk = %ld", (long)vst.st_size);
        } else {
            ESP_LOGE(TAG, "Verify: stat failed errno=%d", errno);
        }
        FILE *vf = fopen(http_app_cfg.upload_path, "rb");
        if (vf) {
            uint8_t hd[4] = {0};
            fread(hd, 1, 4, vf);
            fclose(vf);
            ESP_LOGI(TAG, "Verify: file magic = %02X %02X %02X %02X", hd[0], hd[1], hd[2], hd[3]);
        }
    }

    char name[64];
    if (!http_get_query_param(req, "name", name, sizeof(name))) {
        const char *ext = "jpg";
        uint8_t hdr[4] = {0};
        FILE *hf = fopen(http_app_cfg.upload_path, "rb");
        if (hf) { fread(hdr, 1, 4, hf); fclose(hf); }
        if (hdr[0] == 0x89 && hdr[1] == 0x50) ext = "png";
        if (hdr[0] == 0x42 && hdr[1] == 0x4D) ext = "bmp";
        snprintf(name, sizeof(name), "img_%d.%s", (int)esp_random(), ext);
    }
    if (!is_safe_filename(name)) {
        snprintf(name, sizeof(name), "img_%d.jpg", (int)esp_random());
    }
    char final_path[160];
    snprintf(final_path, sizeof(final_path), "%s/%s", http_images_dir, name);
    char gallery_temporary[192];
    snprintf(gallery_temporary, sizeof(gallery_temporary), "%s.tmp", final_path);
    struct stat stage_stat;
    if (stat(gallery_temporary, &stage_stat) == 0 || errno != ENOENT) {
        gallery_upload_end(upload_epoch);
        (void)display_policy_finish_request(&upload_token, ESP_FAIL, true);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "gallery staging path unavailable");
        return ESP_FAIL;
    }
    int64_t copy_start_us = esp_timer_get_time();
    FILE *src = fopen(http_app_cfg.upload_path, "rb");
    FILE *dst = src ? fopen(gallery_temporary, "wb") : NULL;
    int copy_error = src && dst ? 0 : errno ? errno : EIO;
    bool copy_ok = false;
    if (src && dst) {
        char cbuf[512];
        size_t r;
        copy_ok = true;
        while ((r = fread(cbuf, 1, sizeof(cbuf), src)) > 0) {
            errno = 0;
            if (fwrite(cbuf, 1, r, dst) != r) {
                copy_error = errno ? errno : EIO;
                copy_ok = false;
                break;
            }
        }
        if (ferror(src)) { copy_ok = false; if (!copy_error) copy_error = errno ? errno : EIO; }
        errno = 0;
        if (fclose(dst) != 0) { copy_ok = false; if (!copy_error) copy_error = errno ? errno : EIO; }
        if (copy_ok) {
            ESP_LOGI(TAG, "Staged gallery copy at %s", gallery_temporary);
        } else {
            ESP_LOGE(TAG, "Failed while copying gallery image to %s", final_path);
        }
    }
    if (src) fclose(src);
    if (!copy_ok) {
        remove(gallery_temporary);
        gallery_upload_end(upload_epoch);
        (void)display_policy_finish_request(&upload_token, ESP_FAIL, true);
        return gallery_upload_storage_failure(req, copy_error, "copy gallery");
    }

    ESP_LOGI(TAG, "Upload gallery copy done in %lld ms",
             (long long)((esp_timer_get_time() - copy_start_us) / 1000LL));
    ESP_LOGI(TAG, "Free heap before convert: %lu bytes",
             (unsigned long)esp_get_free_heap_size());

    const char *raw_path = "/spiffs/image.bin";
    int64_t lock_start_us = esp_timer_get_time();
    image_prepared_t prepared = {0};
    fb_raw_file_lock();
    ESP_LOGI(TAG, "Upload raw-file lock acquired in %lld ms",
             (long long)((esp_timer_get_time() - lock_start_us) / 1000LL));
    if (!display_policy_epoch_is_current(display_epoch) ||
        gallery_upload_epoch() != upload_epoch) {
        gallery_upload_cancel_conversion(&prepared, gallery_temporary, upload_epoch,
                                         &upload_token, ESP_ERR_INVALID_STATE);
        ESP_LOGI(TAG, "Upload '%s' display skipped: newer request owns display", name);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "upload received, gallery commit skipped by newer request");
        return ESP_OK;
    }
    int64_t convert_start_us = esp_timer_get_time();
    esp_err_t cerr = image_prepare_file(http_app_cfg.upload_path, &prepared);
    if (prepared.compat.known && !prepared.compat.compatible) {
        gallery_upload_cancel_conversion(&prepared, gallery_temporary, upload_epoch,
                                         &upload_token, ESP_ERR_NOT_SUPPORTED);
        return gallery_send_incompatible_response(req, &prepared.compat);
    }
    if (cerr == ESP_OK && (!prepared.fb || !image_prepared_is_current(&prepared)))
        cerr = ESP_ERR_INVALID_STATE;
    if (cerr == ESP_ERR_NOT_SUPPORTED && !prepared.compat.known)
        cerr = image_convert_file_to_epd_raw(http_app_cfg.upload_path, raw_path);
    ESP_LOGI(TAG, "Upload convert: path=%s duration=%lld ms result=%s",
             prepared.fb ? "framebuffer" : "raw file",
             (long long)((esp_timer_get_time() - convert_start_us) / 1000LL),
             esp_err_to_name(cerr));
    if (cerr != ESP_OK) {
        gallery_upload_cancel_conversion(&prepared, gallery_temporary, upload_epoch,
                                         &upload_token, cerr);
        if (cerr == ESP_ERR_INVALID_STATE) {
            httpd_resp_set_status(req, "409 Conflict");
            httpd_resp_sendstr(req, "upload preparation superseded or panel changed");
            return ESP_OK;
        }
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                            "图片转换失败：请上传标准的 JPEG、PNG 或 BMP 图片");
        return ESP_OK;
    }

    if (!display_policy_epoch_is_current(display_epoch) ||
        gallery_upload_epoch() != upload_epoch) {
        gallery_upload_cancel_conversion(&prepared, gallery_temporary, upload_epoch,
                                         &upload_token, ESP_ERR_INVALID_STATE);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "upload converted, gallery commit skipped by newer request");
        return ESP_OK;
    }

    const char *publication_error = NULL;
    esp_err_t commit_err = gallery_store_upload_commit(ticket, gallery_temporary, name, &publication_error);
    if (commit_err != ESP_OK) {
        ESP_LOGW(TAG, "Gallery upload commit failed: '%s' %s (%s)", name,
                 esp_err_to_name(commit_err), publication_error ? publication_error : "storage_error");
        gallery_upload_cancel_conversion(&prepared, gallery_temporary, upload_epoch,
                                         &upload_token, commit_err);
        return gallery_send_store_error(req, commit_err, publication_error);
    }

    httpd_resp_set_hdr(req, "X-MSP-Gallery-Saved", "1");
    ESP_LOGI(TAG, "Upload display ready: %s, free heap: %lu",
             prepared.fb ? "framebuffer (raw file skipped)" : raw_path,
             (unsigned long)esp_get_free_heap_size());

    if (!display_policy_epoch_is_current(display_epoch) ||
        gallery_upload_epoch() != upload_epoch) {
        gallery_upload_cancel_conversion(&prepared, NULL, upload_epoch,
                                         &upload_token, ESP_ERR_INVALID_STATE);
        ESP_LOGI(TAG, "Upload '%s' display skipped after convert: newer request owns display", name);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "upload saved, display skipped by newer request");
        return ESP_OK;
    }

    int64_t display_start_us = esp_timer_get_time();
    esp_err_t derr = gallery_prepare_image_refresh("upload", display_epoch);
    bool upload_skipped_by_newer = false;
    if (derr == ESP_OK && display_policy_epoch_is_current(display_epoch) &&
        gallery_upload_epoch() == upload_epoch) {
        if (prepared.fb) {
            fb_t *fb = image_prepared_take_fb(&prepared);
            derr = fb ? epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, display_epoch)
                      : ESP_ERR_INVALID_STATE;
        } else {
            derr = gallery_display_raw_like_canvas(raw_path, display_epoch);
        }
    } else if (derr == ESP_OK) {
        upload_skipped_by_newer = true;
    }
    gallery_conversion_end(&prepared);
    ESP_LOGI(TAG, "Upload refresh: duration=%lld ms result=%s total=%lld ms",
             (long long)((esp_timer_get_time() - display_start_us) / 1000LL),
             upload_skipped_by_newer ? "canceled" : esp_err_to_name(derr),
             (long long)((esp_timer_get_time() - upload_start_us) / 1000LL));
    if (upload_skipped_by_newer) {
        gallery_upload_end(upload_epoch);
        (void)display_policy_finish_request(&upload_token,
                                            ESP_ERR_INVALID_STATE, true);
        ESP_LOGI(TAG, "Upload '%s' display skipped after pre-clear: newer request owns display", name);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "upload saved, display skipped by newer request");
        return ESP_OK;
    }
    if (derr != ESP_OK) {
        ESP_LOGW(TAG, "EPD display failed: %s", esp_err_to_name(derr));
        gallery_upload_end(upload_epoch);
        bool canceled = !display_policy_finish_request(&upload_token, derr, true);
        char busy[192] = "", reply[384];
        if (!canceled) http_busy_result_json(busy, sizeof(busy), display_epoch);
        snprintf(reply, sizeof(reply),
                 "{\"ok\":false,\"saved\":true,\"canceled\":%s,\"epoch\":%lu,\"error\":\"%s\"%s}",
                 canceled ? "true" : "false", (unsigned long)display_epoch,
                 esp_err_to_name(canceled ? ESP_ERR_INVALID_STATE : derr), busy);
        httpd_resp_set_status(req, canceled ? "409 Conflict" : "500 Internal Server Error");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, reply);
        return ESP_OK;
    }

    if (!display_policy_epoch_is_current(display_epoch) ||
        gallery_upload_epoch() != upload_epoch) {
        gallery_upload_end(upload_epoch);
        (void)display_policy_finish_request(&upload_token,
                                            ESP_ERR_INVALID_STATE, true);
        ESP_LOGI(TAG, "Upload '%s' display completed but was superseded", name);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "upload display superseded");
        return ESP_OK;
    }
    if (!display_policy_finish_request(&upload_token, ESP_OK, scheduler_manual_screen_after_show())) {
        gallery_upload_end(upload_epoch);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "upload display superseded");
        return ESP_OK;
    }
    if (!display_policy_epoch_is_current(display_epoch)) {
        gallery_upload_end(upload_epoch);
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_sendstr(req, "upload display superseded");
        return ESP_OK;
    }
    scheduler_set_current_image_name(name);
    weather_disable_if_enabled_for_image_focus();
    scheduler_notify_manual_show();
    if (display_policy_publish_mode_if_current(DISPLAY_MODE_SLIDESHOW, display_epoch, button_set_current_mode))
        (void)power_mgr_try_save_mode(DISPLAY_MODE_SLIDESHOW, display_epoch);
    gallery_upload_end(upload_epoch);
    httpd_resp_sendstr(req, "OK — 已转换并触发墨水屏刷新。");
    return ESP_OK;
}

/* The browser supplies a native canvas PNG. Decode the staged file before
 * publishing it so a truncated upload never becomes a slideshow entry. */
static esp_err_t gallery_validate_snapshot_row(void *ctx, const uint8_t *rgba, unsigned y)
{
    (void)ctx; (void)rgba; (void)y;
    return ESP_OK;
}

static esp_err_t gallery_validate_snapshot(const char *path)
{
    image_png_source_t src = {.path = path};
    image_png_output_t png = {0};
    image_decode_stats_t stats = {0};
    esp_err_t err = image_png_probe(&src, &png);
    if (err != ESP_OK) return err;
#ifdef CONFIG_MIAOOAIM_PNG_OFFICIAL
    const bool official = true;
#else
    const bool official = false;
#endif
    err = image_png_decode(&src, official, png.width, png.height,
                           gallery_validate_snapshot_row, NULL, &png, &stats);
    free(png.rgba);
    return err;
}

static uint32_t gallery_bmp_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

/* Validate staged bytes, without publishing to upload.jpg or the display. */
static esp_err_t gallery_validate_restore(const char *path, const char *name,
                                          size_t expected, uint32_t checksum)
{
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_FAIL;
    uint8_t bytes[512], head[54] = {0};
    size_t n, total = 0;
    uint32_t crc = 0;
    while ((n = fread(bytes, 1, sizeof(bytes), f)) > 0) {
        if (!total) memcpy(head, bytes, n < sizeof(head) ? n : sizeof(head));
        total += n;
        crc = esp_rom_crc32_le(crc, bytes, n);
    }
    bool failed = ferror(f);
    if (fclose(f) || failed || total != expected || crc != checksum) return ESP_FAIL;
    const char *ext = strrchr(name, '.');
    if (!ext) return ESP_ERR_INVALID_ARG;
    if (!strcasecmp(ext, ".png") && !memcmp(head, "\x89PNG\r\n\x1a\n", 8))
        return gallery_validate_snapshot(path);
    if ((!strcasecmp(ext, ".jpg") || !strcasecmp(ext, ".jpeg")) &&
        head[0] == 0xff && head[1] == 0xd8 && head[2] == 0xff) {
        image_prepared_t prepared = {0};
        esp_err_t result = image_prepare_file(path, &prepared);
        image_prepared_release(&prepared);
        return result;
    }
    /* BMP conversion writes a display file. Check the supported uncompressed
     * 24/32-bit layout directly to leave the current display file intact. */
    if (!strcasecmp(ext, ".bmp") && total >= sizeof(head) && !memcmp(head, "BM", 2)) {
        uint32_t offset = gallery_bmp_u32(head+10), dib = gallery_bmp_u32(head+14);
        uint32_t width = gallery_bmp_u32(head+18), height = gallery_bmp_u32(head+22);
        if (height > INT32_MAX) height = 0u - height;
        unsigned bpp = head[28] | ((unsigned)head[29] << 8);
        if (dib < 40 || dib > total-14 || offset < 14+dib || !width || width > 16384 ||
            !height || height > 16384 || head[26] != 1 || head[27] || gallery_bmp_u32(head+30) ||
            (bpp != 24 && bpp != 32)) return ESP_ERR_INVALID_ARG;
        uint32_t stride = (width * (bpp / 8) + 3) & ~3u;
        if (offset + (uint64_t)stride * height <= total) return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

static esp_err_t gallery_snapshot_admitted(httpd_req_t *req, gallery_upload_ticket_t *ticket,
                                           const char *name, bool restore, uint32_t checksum)
{
    char path[160];
    snprintf(path, sizeof(path), "%s/%s.tmp", http_images_dir, name);
    struct stat st;
    if (stat(path, &st) == 0 || errno != ENOENT)
        return gallery_upload_storage_failure(req, EIO, "snapshot staging");
    FILE *f = fopen(path, "wb");
    if (!f) return gallery_upload_storage_failure(req, errno, "open snapshot");

    char chunk[1024];
    size_t left = req->content_len;
    int io_error = 0;
    http_receive_t receive;
    http_receive_init(&receive, HTTP_RECEIVE_UPLOAD_MS);
    while (left) {
        int n = http_receive_chunk(req, &receive, chunk, left < sizeof(chunk) ? left : sizeof(chunk));
        if (n <= 0) break;
        errno = 0;
        if (fwrite(chunk, 1, n, f) != (size_t)n) {
            io_error = errno ? errno : EIO;
            break;
        }
        left -= (size_t)n;
    }
    if (fclose(f) != 0 && !io_error) io_error = errno ? errno : EIO;
    if (left || io_error) {
        remove(path);
        return io_error ? gallery_upload_storage_failure(req, io_error, "write snapshot") : ESP_FAIL;
    }
    esp_err_t err = restore ? gallery_validate_restore(path, name, req->content_len, checksum)
                            : gallery_validate_snapshot(path);
    if (err != ESP_OK) {
        remove(path);
        httpd_resp_set_status(req, err == ESP_ERR_NO_MEM ? "503 Service Unavailable" : "400 Bad Request");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, err == ESP_ERR_NO_MEM
            ? "{\"ok\":false,\"error\":\"设备内存不足\"}"
            : restore ? "{\"ok\":false,\"error\":\"原图格式或校验失败\"}"
                      : "{\"ok\":false,\"error\":\"图片不是完整的 PNG\"}");
    }
    const char *code = NULL;
    err = gallery_store_upload_commit(ticket, path, name, &code);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Gallery snapshot commit failed: '%s' %s (%s)", name,
                 esp_err_to_name(err), code ? code : "storage_error");
        remove(path);
        return gallery_send_store_error(req, err, code);
    }
    char result[100];
    snprintf(result, sizeof(result), "{\"ok\":true,\"name\":\"%s\"}", name);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, result);
}

static esp_err_t gallery_upload_post_run(httpd_req_t *req, bool snapshot)
{
    if (!snapshot && (!http_require_epd_ready(req) ||
                      !http_require_mode_available(req, DISPLAY_MODE_SLIDESHOW))) return ESP_OK;
    if (req->content_len <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "请求体为空");
        return ESP_OK;
    }
    /* An ordinary /gallery_save is an unnamed PNG. A malformed restore
     * query must never silently create a random duplicate. */
    char name[64] = {0};
    bool restore = snapshot && httpd_req_get_url_query_len(req) > 0;
    uint32_t checksum = 0;
    if (restore) {
        char flag[2], crc[9];
        if (!http_get_query_param(req, "restore", flag, sizeof(flag)) || strcmp(flag, "1") ||
            !http_get_query_param(req, "crc", crc, sizeof(crc)) || strlen(crc) != 8 ||
            strspn(crc, "0123456789abcdef") != 8 ||
            !http_get_query_param(req, "name", name, sizeof(name)) ||
            strlen(name) > gallery_restore_name_max() || !gallery_store_is_published_name(name)) {
            (void)gallery_send_store_error(req, ESP_ERR_INVALID_ARG, "invalid_filename");
            return ESP_FAIL;
        }
        checksum = (uint32_t)strtoul(crc, NULL, 16);
    }
    const char *ext = strrchr(name, '.');
    bool png = snapshot && (!restore || (ext && !strcasecmp(ext, ".png")));
    if (req->content_len > http_upload_max_bytes || (png && req->content_len > IMAGE_PNG_MAX_BYTES)) {
        httpd_resp_send_err(req, HTTPD_413_CONTENT_TOO_LARGE, "文件过大");
        return ESP_OK;
    }
    if (!snapshot && !gallery_upload_check_space(req)) return ESP_FAIL;
    bool named = true;
    if (snapshot) {
        if (!restore) snprintf(name, sizeof(name), "snap_%08x.png", (unsigned)esp_random());
    } else {
        named = http_get_query_param(req, "name", name, sizeof(name));
    }
    gallery_upload_ticket_t ticket = {0};
    const char *code = NULL;
    esp_err_t err = gallery_store_upload_begin((size_t)req->content_len, named ? name : NULL, &ticket, &code);
    if (err != ESP_OK) {
        httpd_resp_set_hdr(req,"Connection","close");
        (void)gallery_send_store_error(req, err, code);
        return ESP_FAIL; /* No display token/cache write; reject unread body. */
    }
    err = snapshot ? gallery_snapshot_admitted(req, &ticket, name, restore, checksum) : gallery_upload_post_admitted(req, &ticket);
    gallery_store_upload_end(&ticket);
    return err;
}

static esp_err_t gallery_upload_with_lease(httpd_req_t *req, bool snapshot)
{
    uint32_t hold = power_mgr_operation_begin(600000);
    if (!hold) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_sendstr(req, "Device is sleeping or busy");
        return ESP_OK;
    }
    esp_err_t err = gallery_upload_post_run(req, snapshot);
    power_mgr_operation_end(hold);
    return err;
}

static esp_err_t gallery_snapshot_post_work(httpd_req_t *req)
{
    return gallery_upload_with_lease(req, true);
}

static esp_err_t gallery_upload_post_work(httpd_req_t *req)
{
    return gallery_upload_with_lease(req, false);
}

esp_err_t gallery_snapshot_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, gallery_snapshot_post_work, HTTP_ASYNC_SLOW);
}

esp_err_t gallery_upload_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    return http_async_dispatch(req, gallery_upload_post_work, HTTP_ASYNC_SLOW);
}
