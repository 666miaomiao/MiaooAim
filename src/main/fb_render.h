#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>

#define FB_MAX_WIDTH   960
#define FB_MAX_HEIGHT  720
#define FB_MAX_PLANE_BYTES  ((FB_MAX_WIDTH / 8) * FB_MAX_HEIGHT)

typedef enum {
    COLOR_WHITE = 0,
    COLOR_BLACK = 1,
    COLOR_RED   = 2,
    COLOR_YELLOW = 3,
    COLOR_BLUE   = 4,
    COLOR_GREEN  = 5,
    COLOR_ORANGE = 6,
} fb_color_t;

/* Text and pencil swatches: for each pigment, three native tones followed by
 * the corresponding paper/ink dot patterns. IDs 16..31 are internal UI grays. */
enum { FB_TONE_GRAY_LIGHT = 32, FB_TONE_GRAY_DOTS_LIGHT = 35,
       FB_TONE_PINK_LIGHT = 38, FB_TONE_RED_DOTS_LIGHT = 41, FB_TONE_RED_DOTS_DARK = 43 };
static inline bool fb_is_tone_ink(int value)
{
    return value >= FB_TONE_GRAY_LIGHT && value <= FB_TONE_RED_DOTS_DARK;
}

/* Normal framebuffers own black + red planes. Small render-only views may omit
 * red on BW panels. E6 panels allocate three optional accent planes so built-in
 * UI can use yellow, blue, and green too. AC073TC1 adds an independent orange plane.
 */
typedef struct {
    uint8_t *black;
    uint8_t *red;
    uint8_t *yellow;
    uint8_t *blue;
    uint8_t *green;
    uint8_t *orange; /* AC073TC1 only, independent sixth plane after green. */
    int      width;
    int      height;
    int      plane_bytes;
    int      row_bytes;
    bool     planes_split; /* true: black/red 是两次独立 malloc，需分别 free */
    bool     uses_reserved;/* true: 使用 fb_reserve_planes_early() 预留块，fb_destroy 不 free 平面 */
    uint8_t *photo_gray16; /* Optional native gray plane; high nibble first, owned by this framebuffer. */
    uint8_t *jd37_tone16; /* Owned native 400x300 byte indices: W/K/R/Y family * 16 + level. */
    uint8_t *photo_bwr; /* ID0/36 photo samples, high nibble first; owned by fb. */
    uint8_t photo_bwr_version; /* Waveform selected by the tagged PNG. */
    int photo_bwr_panel;   /* Preserve the decode target across a panel switch. */
    bool gray_clock;       /* Retain static gray outside monochrome minute-update windows. */
    uint8_t gray61_photo_version; /* msPG on 648x480 ID61: 2 = V2, 3 = low-grain portrait. */
    bool tone_photo_attempted; /* A text or pencil stroke requested the default waveform. */
    bool has_ink_dots; /* Block whole-region smoothing over intentional black/white dots. */
    /* Runtime-only provenance from the 400x300 clock renderer, never serialized. */
    uint16_t jd37_clock_x, jd37_clock_y;
} fb_t;

/* UI-only drawing inks. Stored palette IDs and the raw B/W plane format stay stable. */
static inline fb_color_t fb_ui_gray(const fb_t *fb, unsigned shade, fb_color_t fallback)
{
    return fb && fb->photo_gray16 && shade <= 15 ? (fb_color_t)(16 + shade) : fallback;
}

/**
 * 在 WiFi/HTTP 等大块分配之前调用（需已 epd_load_panel_from_nvs），
 * 按当前面板尺寸预留 2×plane 连续 RAM，减轻碎片导致 5.83" 无法分配 2×38880。
 */
void        fb_reserve_planes_early(void);
/** 切换面板类型时释放预留（由 epd_set_panel 调用） */
void        fb_release_reserved_planes(void);
void        fb_raw_file_lock(void);
void        fb_raw_file_unlock(void);

fb_t       *fb_create(void);
fb_t       *fb_create_ui(void);
void        fb_destroy(fb_t *fb);
void        fb_clear(fb_t *fb);
bool        fb_enable_id26_gray16(fb_t *fb);
/* Enable the matching 400x300 BWR or 648x480 Hink plane, preserving existing
 * pixels. A tagged image takes precedence over a waveform selected by text. */
bool        fb_enable_photo_plane(fb_t *fb, bool bwr, unsigned version);
void        fb_gray16_pixel(fb_t *fb, int x, int y, uint8_t shade);
void        fb_gray16_blend(fb_t *fb, int x, int y, uint8_t shade, unsigned coverage);
void        fb_gray16_soften(fb_t *fb, int x, int y, int w, int h);

void        fb_pixel(fb_t *fb, int x, int y, fb_color_t c);
void        fb_hline(fb_t *fb, int x, int y, int w, fb_color_t c);
void        fb_vline(fb_t *fb, int x, int y, int h, fb_color_t c);
void        fb_rect(fb_t *fb, int x, int y, int w, int h, fb_color_t c);
void        fb_fill_rect(fb_t *fb, int x, int y, int w, int h, fb_color_t c);

void        fb_bitmap(fb_t *fb, int x, int y, int w, int h,
                      const uint8_t *data, fb_color_t c);

int         fb_char(fb_t *fb, int x, int y, char ch, fb_color_t c);
int         fb_string(fb_t *fb, int x, int y, const char *s, fb_color_t c);
int         fb_utf8(fb_t *fb, int x, int y, const char *s, fb_color_t c);

int         fb_char_2x(fb_t *fb, int x, int y, char ch, fb_color_t c);
int         fb_utf8_2x(fb_t *fb, int x, int y, const char *s, fb_color_t c);
int         fb_utf8_scaled(fb_t *fb, int x, int y, const char *s,
                           fb_color_t c, int scale);
int         fb_utf8_scaled_builtin(fb_t *fb, int x, int y, const char *s,
                                   fb_color_t c, int scale);
int         fb_utf8_scaled_builtin_maxw(fb_t *fb, int x, int y,
                                        const char *s, fb_color_t c,
                                        int scale, int max_w);
int         fb_utf8_scaled_builtin_width(const char *s, int scale);
int         fb_utf8_scaled_width(const char *s, int scale);
int         fb_codepoint_scaled_width(int cp, int scale, bool styled);
int         fb_utf8_scaled_styled(fb_t *fb, int x, int y, const char *s,
                                  fb_color_t c, int scale);
int         fb_utf8_scaled_styled_width(const char *s, int scale);
/** 同上，但超出 max_w 像素宽度则截断（不画半个字） */
int         fb_utf8_scaled_maxw(fb_t *fb, int x, int y, const char *s,
                                fb_color_t c, int scale, int max_w);
int         fb_utf8_scaled_styled_maxw(fb_t *fb, int x, int y, const char *s,
                                       fb_color_t c, int scale, int max_w);
int         fb_utf8_px(fb_t *fb, int x, int y, const char *s,
                       fb_color_t c, int target_px);
int         fb_utf8_px_width(const char *s, int target_px);
int         fb_utf8_px_maxw(fb_t *fb, int x, int y, const char *s,
                            fb_color_t c, int target_px, int max_w);

int         fb_digit7_width(int scale);
int         fb_number7_height(int scale);
int         fb_number7_width(const char *s, int scale);
int         fb_number7(fb_t *fb, int x, int y, const char *s,
                       fb_color_t c, int scale);

esp_err_t   fb_export(const fb_t *fb, const char *path);
esp_err_t   fb_import(fb_t *fb, const char *path);
