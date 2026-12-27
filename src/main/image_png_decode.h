#pragma once
#include "image_convert.h"

#define IMAGE_PNG_MAX_BYTES (1024u * 1024u)
#define IMAGE_PNG_MAX_PIXELS (1000u * 1000u)
#define IMAGE_PNG_MAX_SIDE 4096u

typedef struct {
    const char *path; /* Exactly one of path and data. Borrowed for this call. */
    const uint8_t *data;
    size_t length;
} image_png_source_t;

typedef enum {
    IMAGE_PNG_PHOTO_DEFAULT,
    IMAGE_PNG_PHOTO_BWR_V2,
    IMAGE_PNG_PHOTO_HINK_GRAY_V2,
    IMAGE_PNG_PHOTO_HINK_PORTRAIT,
    IMAGE_PNG_PHOTO_BWR_V1,
    IMAGE_PNG_PHOTO_JD37_TONE16
} image_png_photo_profile_t;

typedef struct {
    unsigned width, height, depth, interlace;
    image_png_photo_profile_t photo_profile; /* MSP photo profile chunk immediately following IHDR. */
    uint8_t *rgba; /* Caller frees; NULL on successful row decode. */
} image_png_output_t;

typedef esp_err_t (*image_png_row_fn)(void *context, const uint8_t *rgba, unsigned y);
esp_err_t image_png_probe(const image_png_source_t *source, image_png_output_t *out);
/* Return the native SSD1619 photo nibble for an opaque palette sample, or -1. */
int image_png_bwr_photo_code(const uint8_t rgba[4]);
/* Opaque persisted RGB -> native L04 family*16 + level. */
int image_png_jd37_tone16_code(const uint8_t rgba[4]);

/* One backend attempt, never automatic fallback. Output pointers clear on error. */
esp_err_t image_png_decode(const image_png_source_t *source, bool official,
                          unsigned native_width, unsigned native_height,
                          image_png_row_fn row, void *context,
                          image_png_output_t *out, image_decode_stats_t *stats);
