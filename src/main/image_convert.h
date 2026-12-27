#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "fb_render.h"

typedef struct {
    bool known;
    bool compatible;
    bool requires_jd37_tone16;
    int image_colors;
    int panel_colors;
    uint32_t image_mask;
    uint32_t panel_mask;
} image_panel_compat_t;

typedef struct {
    const char *backend;
    unsigned decode_count;
    unsigned fallback_count;
    bool full_rgba;
    size_t tracked_peak_bytes; /* Observed decoder buffers only, excluding opaque codec internals and FB. */
    int64_t read_us, decode_us, pack_us;
} image_decode_stats_t;

/* Request-local owner. Initialize to zero. Successful prepare owns a framebuffer;
 * decode failures preserve diagnostics and hold no framebuffer. */
typedef struct {
    fb_t *fb;
    int panel, width, height;
    image_panel_compat_t compat;
    image_decode_stats_t stats;
} image_prepared_t;

esp_err_t image_prepare_file(const char *path, image_prepared_t *out);
esp_err_t image_prepare_memory(const uint8_t *data, size_t length, image_prepared_t *out);
bool image_prepared_is_current(const image_prepared_t *prepared);
fb_t *image_prepared_take_fb(image_prepared_t *prepared);
void image_prepared_release(image_prepared_t *prepared);

esp_err_t image_convert_jpeg_to_epd_raw(const uint8_t *jpeg, size_t jpeg_len, const char *out_path);
esp_err_t image_convert_png_to_epd_raw(const uint8_t *png, size_t png_len, const char *out_path);
esp_err_t image_convert_bmp_to_epd_raw(const uint8_t *bmp, size_t bmp_len, const char *out_path);

/* Auto-detect format (JPEG/PNG/BMP) by magic bytes and convert. */
esp_err_t image_convert_to_epd_raw(const uint8_t *data, size_t len, const char *out_path);
esp_err_t image_convert_to_epd_fb(const uint8_t *data, size_t len, fb_t **out_fb);

/* Read image from file, auto-detect format, convert. Low-memory path. */
esp_err_t image_convert_file_to_epd_raw(const char *input_path, const char *out_path);

/* Native-size PNG compatibility entry; general input callers use image_prepare_file. */
esp_err_t image_convert_file_to_epd_fb(const char *input_path, fb_t **out_fb);

/* Detect preprocessed gallery PNG color requirements against the active panel. */
esp_err_t image_file_check_panel_compat(const char *input_path, image_panel_compat_t *out);
