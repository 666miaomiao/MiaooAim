#pragma once

/* Native 4.26-inch layout. Resolution alone must never select this profile. */
#include <stddef.h>
#include <string.h>
#include "epd.h"
#include "ui_theme.h"

int ui426_font_width(const char *text, int px);
int ui426_font_draw(fb_t *fb, int x, int y, const char *text,
                   int px, int max_w, fb_color_t color);

static inline bool ui426_panel_supported(epd_panel_t panel, int width, int height)
{
    return width == 800 && height == 480 &&
           (panel == EPD_PANEL_WS_426_BW ||
            panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW);
}

static inline bool ui426_is_target(const fb_t *fb)
{
    return fb && ui426_panel_supported(epd_get_panel(), fb->width, fb->height);
}

/* Display-only UTF-8 ellipsis: retain storage unchanged and never draw half a glyph. */
static inline int ui426_text(fb_t *fb, int x, int y, const char *text,
                            int px, int max_w, fb_color_t color)
{
    if (!text || max_w <= 0) return 0;
    if (ui426_font_width(text, px) <= max_w)
        return ui426_font_draw(fb, x, y, text, px, max_w, color);
    char fitted[256];
    size_t used = 0;
    const unsigned char *p = (const unsigned char *)text;
    while (*p && used + 8 < sizeof(fitted)) {
        size_t n = *p < 0x80 ? 1 : ((*p & 0xe0) == 0xc0 ? 2 :
                   ((*p & 0xf0) == 0xe0 ? 3 : ((*p & 0xf8) == 0xf0 ? 4 : 1)));
        size_t valid = 1;
        while (valid < n && p[valid] && (p[valid] & 0xc0) == 0x80) valid++;
        if (valid != n) n = 1;
        memcpy(fitted + used, p, n);
        memcpy(fitted + used + n, "...", 4);
        if (ui426_font_width(fitted, px) > max_w) break;
        used += n;
        p += n;
    }
    memcpy(fitted + used, "...", 4);
    return ui426_font_draw(fb, x, y, fitted, px, max_w, color);
}

static inline void ui426_header(fb_t *fb, const char *title, const char *right)
{
    int rw = right ? ui426_font_width(right, 24) : 0;
    if (rw > 360) rw = 360;
    ui426_text(fb, 24, 20, title, 32, 752 - (rw ? rw + 24 : 0), COLOR_BLACK);
    if (rw) ui426_text(fb, 776 - rw, 24, right, 24, rw, COLOR_BLACK);
    fb_hline(fb, 24, 64, 752, COLOR_BLACK);
}

static inline void ui426_footer(fb_t *fb, const char *left, const char *right)
{
    int rw = right ? ui426_font_width(right, 24) : 0;
    if (rw > 360) rw = 360;
    fb_hline(fb, 24, 426, 752, COLOR_BLACK);
    ui426_text(fb, 24, 438, left, 24, 752 - (rw ? rw + 24 : 0), COLOR_BLACK);
    if (rw) ui426_text(fb, 776 - rw, 438, right, 24, rw, COLOR_BLACK);
}
