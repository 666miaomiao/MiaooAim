#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include "almanac.h"

typedef enum {
    CAL_STYLE_CLASSIC = 0,
    CAL_STYLE_OVERVIEW = 1,
    CAL_STYLE_ALMANAC = 2,
    CAL_STYLE_AGENDA = 3, /* ID64 native month + current todo snapshot. */
    CAL_STYLE_COUNT
} calendar_style_t;
typedef struct {
    uint8_t style;
    almanac_options_t content;
    bool auto_refresh;
} calendar_config_t;

void calendar_display_get_config(calendar_config_t *out);
bool calendar_display_style_supported(unsigned style);
esp_err_t calendar_display_set_config(const calendar_config_t *cfg);
esp_err_t calendar_display_show_date(int year,int month,int day);
/* Called on a render-capable worker. Returns the result of this exact request. */
esp_err_t calendar_display_render_date_epoch(int year, int month, int day, unsigned epoch,
                                             const char **source);
esp_err_t calendar_display_preview(int year,int month,int day,
                                   const calendar_config_t *cfg,fb_t **out,const char **source);
const char *calendar_display_last_source(void);

esp_err_t calendar_display_init(void);
esp_err_t calendar_display_show(int year, int month);
esp_err_t calendar_display_show_current(void);
esp_err_t calendar_display_toggle_style(void);
bool calendar_display_style_uses_weather(void);
bool calendar_display_needs_midnight_refresh(void);

/* Block until the async calendar render task has finished. */
void calendar_display_wait_render_idle(void);
esp_err_t calendar_display_wait_render_result(void);
