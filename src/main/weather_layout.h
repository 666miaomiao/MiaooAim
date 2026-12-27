#pragma once

#include <time.h>
#include "weather.h"

typedef struct {
    int count;
    bool history;
    int temp[25];
    char time[25][6];
} weather_layout_trend_t;

bool weather_layout_supported(int width, int height);
bool weather_layout_id26_icon(fb_t *fb, int x, int y, int code);
bool weather_layout_id26_hourly(fb_t *fb, const weather_data_t *data, int x, int y, int w);
/* Native monochrome outline icon, width=size, height=3*size/4. */
void weather_layout_icon426(fb_t *fb, int x, int y, int size, int code);
void weather_layout_unavailable426(fb_t *fb, const weather_config_t *cfg,
                                  const struct tm *local_time, const char *address);
void weather_layout_draw(fb_t *fb, const weather_config_t *cfg,
                        const weather_data_t *data, const struct tm *local_time,
                        const weather_layout_trend_t *trend);
