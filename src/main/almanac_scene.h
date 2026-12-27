#pragma once
#include "almanac.h"

#define ALMANAC_SCENE_MAX_COMMANDS 48
#define ALMANAC_SCENE_TEXT_BYTES 96
#define ALMANAC_SCENE_REVISION "native42-v2"

typedef struct {
    bool text;
    uint16_t x, y, width, height, px;
    uint8_t stroke;
    fb_color_t ink;
    char value[ALMANAC_SCENE_TEXT_BYTES];
} almanac_command_t;

typedef struct {
    int year, month, day;
    unsigned count, omitted_yi, omitted_ji;
    bool red, yellow;
    almanac_command_t commands[ALMANAC_SCENE_MAX_COMMANDS];
} almanac_scene_t;

esp_err_t almanac_scene_create(int year, int month, int day,
    const almanac_options_t *options, bool red, bool yellow, almanac_scene_t *scene);
esp_err_t almanac_scene_draw(const almanac_scene_t *scene, fb_t *fb);
esp_err_t almanac_scene_write_json(const almanac_scene_t *scene, almanac_write_fn write, void *context);
