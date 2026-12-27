#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "fb_render.h"

typedef struct {
    char yi[512];
    char ji[512];
    char term[32];
    char day_gz[8];
    char month_gz[8];
} almanac_day_t;

typedef struct {
    bool lunar;
    bool terms;
    bool yiji;
} almanac_options_t;

bool almanac_valid_date(int year, int month, int day);
esp_err_t almanac_load(const char *path, int year, int month, int day,
                       almanac_day_t *out);
esp_err_t almanac_draw(fb_t *fb, int year, int month, int day,
                       const almanac_options_t *options);
/* Shared indexed BMP encoder for device preview and host visual regression. */
typedef esp_err_t (*almanac_write_fn)(const void *, size_t, void *);
esp_err_t almanac_write_bmp(const fb_t *fb, almanac_write_fn write, void *context);
