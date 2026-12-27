#pragma once
#include <time.h>
#include "ui_miaoyue.h"
#include "message_board.h"
#include "weather.h"

typedef struct {
    bool connected;
    const char *title;
    const char *message;
    const char *ip;
    const char *ssid;
    const char *ap;
    const char *password;
    const char *alternate;
    const char *version;
    int battery_percent; /* -1 when unavailable */
} ui426_connection_t;

void ui426_draw_connection(fb_t *fb, const ui426_connection_t *data);
void ui426_draw_recovery(fb_t *fb, const ui426_connection_t *data, const char *error);
void ui426_draw_clock(fb_t *fb, const struct tm *now, bool trusted,
                     bool show_weather, const weather_summary_t *weather,
                     const char *city, bool connected, int battery_percent);
int ui426_draw_message(fb_t *fb, const msg_config_t *cfg, const struct tm *now);
void ui426_draw_photo_clock(fb_t *fb, const struct tm *now);
