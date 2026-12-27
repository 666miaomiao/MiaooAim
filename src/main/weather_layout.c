#include "weather_layout.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "font_ext.h"
#include "utf8_text.h"
#include "weather_icons_qw.h"
#include "ui_miaoyue.h"
#include "ui_theme.h"

enum { LEFT, CENTER, RIGHT };
enum { DIGIT_PX = 84, DIGIT_BYTES = 924, DIGIT_RECORD = 929 };

#ifdef WEATHER_LAYOUT_TEST
void weather_layout_note(int x, int y, int w, int h, const char *text);
#else
#define weather_layout_note(x, y, w, h, text) ((void)0)
#endif

bool weather_layout_supported(int width, int height)
{
    return (width == 600 && height == 448) || (width == 648 && height == 480) ||
           ui426_panel_supported(epd_get_panel(),width,height);
}

static uint32_t next_cp(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    unsigned n = p[0] < 0x80 ? 1 : p[0] < 0xe0 ? 2 : p[0] < 0xf0 ? 3 : 4;
    uint32_t cp = p[0] & (n == 1 ? 0x7f : n == 2 ? 0x1f : n == 3 ? 0x0f : 7);
    for (unsigned i = 1; i < n; ++i) cp = (cp << 6) | (p[i] & 0x3f);
    *s += n;
    return cp;
}

static bool glyph(uint32_t cp, int px, uint8_t *bitmap, int *advance)
{
    if (cp == ' ') {
        memset(bitmap, 0, FONT_EXT_MAX_GLYPH_BYTES);
        *advance = px / 2;
        return true;
    }
    return font_ext_glyph_exact(cp, px, bitmap, FONT_EXT_MAX_GLYPH_BYTES, advance);
}

static int native_width(const char *text, int px)
{
    uint8_t bitmap[FONT_EXT_MAX_GLYPH_BYTES];
    int x = 0, right = 0;
    while (*text) {
        int advance;
        if (!glyph(next_cp(&text), px, bitmap, &advance)) return -1;
        for (int y = 0; y < px; ++y) for (int bx = 0; bx < px; ++bx)
            if (bitmap[y * ((px + 7) / 8) + bx / 8] & (0x80u >> (bx % 8)))
                if (x + bx + 1 > right) right = x + bx + 1;
        x += advance;
    }
    return x > right ? x : right;
}

/* A whole label uses one native face. Missing fonts fall back as a whole line;
 * overflowing labels end at a complete UTF-8 glyph, never at a clipped stroke. */
static int label(fb_t *fb, int x, int y, int max_w, const char *text,
                 int px, fb_color_t ink, int align)
{
    if (!text || max_w <= 0) return 0;
    char value[128];
    size_t length = utf8_text_prefix(text, sizeof(value) - 1);
    memcpy(value, text, length);
    value[length] = 0;
    bool native = native_width(value, px) >= 0;
    int width = native ? native_width(value, px) : fb_utf8_scaled_builtin_width(value, 1);
    if (!native) { y += (px - 16) / 2; px = 16; }
    if (width > max_w) {
        char fitted[128] = "";
        const char *cursor = value;
        while (*cursor) {
            next_cp(&cursor);
            size_t n = (size_t)(cursor - value);
            if (n + 3 > sizeof(fitted)) break;
            char trial[128];
            memcpy(trial, value, n);
            memcpy(trial + n, "..", 3);
            int tw = native ? native_width(trial, px) : fb_utf8_scaled_builtin_width(trial, 1);
            if (tw < 0 || tw > max_w) break;
            memcpy(fitted, trial, n + 3);
        }
        snprintf(value, sizeof(value), "%s", fitted);
        width = native ? native_width(value, px) : fb_utf8_scaled_builtin_width(value, 1);
    }
    if (width <= 0) return 0;
    if (align == RIGHT) x += max_w - width;
    if (align == CENTER) x += (max_w - width) / 2;
    weather_layout_note(x, y, width, px, value);
    if (!native) return fb_utf8_scaled_builtin_maxw(fb, x, y, value, ink, 1, max_w);
    const char *cursor = value;
    int used = 0;
    uint8_t bitmap[FONT_EXT_MAX_GLYPH_BYTES];
    while (*cursor) {
        int advance;
        if (!glyph(next_cp(&cursor), px, bitmap, &advance)) break;
        fb_bitmap(fb, x + used, y, px, px, bitmap, ink);
        used += advance;
    }
    return width;
}

static void rule(fb_t *fb, int y)
{
    fb_hline(fb, 20, y, fb->width - 40, COLOR_BLACK);
}

static void icon(fb_t *fb, int x, int y, int code, int px)
{
    const uint8_t *bitmap = qw_icon_bitmap(code, px, NULL);
    if (!bitmap) bitmap = qw_icon_bitmap(999, px, NULL);
    weather_layout_note(x, y, px, px, "icon");
    if (bitmap) fb_bitmap(fb, x, y, px, px, bitmap,
                          code == 100 ? COLOR_RED : COLOR_BLACK);
}

static unsigned le16(const uint8_t *p) { return p[0] | ((unsigned)p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | ((uint32_t)le16(p + 2) << 16); }

static uint8_t *digits_load(void)
{
    FILE *file = fopen(FONT_EXT_BASE_PATH "/almanac84.mef", "rb");
    if (!file) return NULL;
    uint8_t header[12], *records = NULL;
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "MEF2", 4) || le16(header + 4) != DIGIT_PX ||
        le16(header + 6) != DIGIT_BYTES || le32(header + 8) != 10) goto done;
    records = malloc(10 * DIGIT_RECORD);
    if (!records) goto done;
    if (fread(records, 1, 10 * DIGIT_RECORD, file) != 10 * DIGIT_RECORD ||
        fgetc(file) != EOF || ferror(file)) goto invalid;
    for (int i = 0; i < 10; ++i) {
        const uint8_t *r = records + i * DIGIT_RECORD;
        if (le32(r) != (uint32_t)('0' + i) || !r[4] || r[4] > DIGIT_PX) goto invalid;
    }
    goto done;
invalid:
    free(records);
    records = NULL;
done:
    fclose(file);
    return records;
}

static void temperature(fb_t *fb, int x, int y, int max_w, int value, bool valid)
{
    char text[24];
    if (valid) snprintf(text, sizeof(text), "%d", value);
    else snprintf(text, sizeof(text), "--");
    uint8_t *digits = valid ? digits_load() : NULL;
    int width = 0, right = 0;
    if (digits) {
        for (const char *p = text; *p; ++p) {
            if (*p == '-') { width += 38; continue; }
            const uint8_t *r = digits + (*p - '0') * DIGIT_RECORD;
            for (int yy = 0; yy < DIGIT_PX; ++yy) for (int xx = 0; xx < DIGIT_PX; ++xx)
                if (r[5 + yy * 11 + xx / 8] & (0x80u >> (xx % 8)))
                    if (width + xx + 1 > right) right = width + xx + 1;
            width += r[4];
        }
        if (right > width) width = right;
    }
    int unit = native_width("°C", 32);
    if (unit < 0) unit = 32;
    if (digits && width + unit + 4 <= max_w) {
        int cursor = x;
        for (const char *p = text; *p; ++p) {
            if (*p == '-') {
                fb_fill_rect(fb, cursor + 3, y + 40, 28, 6, COLOR_BLACK);
                cursor += 38;
            } else {
                const uint8_t *r = digits + (*p - '0') * DIGIT_RECORD;
                fb_bitmap(fb, cursor, y, DIGIT_PX, DIGIT_PX, r + 5, COLOR_BLACK);
                cursor += r[4];
            }
        }
        weather_layout_note(x, y, width, DIGIT_PX, "temperature");
        label(fb, x + width + 4, y + 15, max_w - width - 4, "°C", 32, COLOR_BLACK, LEFT);
    } else {
        int px = native_width(text, 48) >= 0 && native_width(text, 48) + unit + 4 <= max_w ? 48 : 32;
        int used = label(fb, x, y + (DIGIT_PX - px) / 2, max_w - unit - 4, text, px, COLOR_BLACK, LEFT);
        label(fb, x + used + 4, y + (DIGIT_PX - 32) / 2, unit, "°C", 32, COLOR_BLACK, LEFT);
    }
    free(digits);
}

static const weather_daily_t *daily(const weather_data_t *data, int index)
{
    return data->valid && index >= 0 && index < data->daily_count && index < 3 ? &data->daily[index] : NULL;
}

static void range_text(const weather_daily_t *day, char *text, size_t capacity)
{
    if (day) snprintf(text, capacity, "%d~%d°C", day->temp_min, day->temp_max);
    else snprintf(text, capacity, "-- / --");
}

static void metric_text(const weather_data_t *data, int index, char *text, size_t n)
{
    const weather_now_t *now = &data->now;
    if (!data->valid) { snprintf(text, n, "--"); return; }
    switch (index) {
    case 0: snprintf(text, n, "%d°C", now->feels_like); break;
    case 1: snprintf(text, n, "%d%%", now->humidity); break;
    case 2: snprintf(text, n, "%d级", now->wind_scale); break;
    default: snprintf(text, n, "%dhPa", now->pressure); break;
    }
}

static const char *condition(const weather_data_t *data)
{
    return data->valid ? weather_text_localized(data->now.icon, data->now.text) : "暂无数据";
}

static void common(fb_t *fb, const weather_config_t *cfg, const weather_data_t *data, const struct tm *tm)
{
    char date[48], updated[64], refresh[48];
    if (tm && tm->tm_wday >= 0 && tm->tm_wday < 7) {
        static const char *const weekdays[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
        snprintf(date, sizeof(date), "%d月%d日  %s", tm->tm_mon + 1, tm->tm_mday, weekdays[tm->tm_wday]);
    } else snprintf(date, sizeof(date), "时间未同步");
    int date_w = native_width(date, 24);
    if (date_w < 0) date_w = fb_utf8_scaled_builtin_width(date, 1);
    label(fb, 20, 12, fb->width - date_w - 60, cfg->city_name[0] ? cfg->city_name : "天气", 32, COLOR_BLACK, LEFT);
    label(fb, fb->width - 20 - date_w, 20, date_w, date, 24, COLOR_BLACK, RIGHT);
    rule(fb, 58);
    fb_fill_rect(fb, 20, 57, 64, 3, COLOR_RED);
    rule(fb, fb->height - 38);
    snprintf(updated, sizeof(updated), "%s", data->update_time[0] ? data->update_time : "尚未更新");
    /* Providers can return HH:MM or YYYY-MM-DD HH:MM. Keep the real timestamp. */
    if (strlen(updated) == 5) snprintf(updated, sizeof(updated), "%.5s 更新", data->update_time);
    snprintf(refresh, sizeof(refresh), "%s", cfg->refresh_min ? "自动更新" : "手动更新");
    label(fb, 20, fb->height - 31, fb->width - 176, updated, 24, COLOR_BLACK, LEFT);
    label(fb, fb->width - 148, fb->height - 31, 128, refresh, 24, COLOR_BLACK, RIGHT);
}

static void forecast_columns(fb_t *fb, const weather_data_t *data, int top, bool compact)
{
    static const char *const names[] = {"今天", "明天", "后天"};
    for (int i = 0; i < 3; ++i) {
        const weather_daily_t *day = daily(data, i);
        int cw = (fb->width - 40) / 3, x = 20 + i * cw;
        char temp[40];
        range_text(day, temp, sizeof(temp));
        if (compact) {
            icon(fb, x + 4, top + 12, day ? day->icon_day : 999, 24);
            label(fb, x + 42, top + 12, cw - 54, names[i], 24, COLOR_BLACK, LEFT);
            label(fb, x + 4, top + 42, cw - 14, temp, 24, COLOR_BLACK, LEFT);
        } else {
            if (i) fb_vline(fb, x - 4, top + 4, fb->height - 53 - top - 4, COLOR_BLACK);
            label(fb, x + 6, top, 55, names[i], 24, i ? COLOR_BLACK : COLOR_RED, LEFT);
            label(fb, x + 65, top + 5, cw - 77, day && strlen(day->date) == 10 ? day->date + 5 : "--", 16, COLOR_BLACK, RIGHT);
            icon(fb, x + 6, top + 39, day ? day->icon_day : 999, 48);
            label(fb, x + 70, top + 49, cw - 82, day ? weather_text_localized(day->icon_day, day->text_day) : "--", 24, COLOR_BLACK, LEFT);
            label(fb, x + 6, fb->height - 78, cw - 18, temp, 24, COLOR_BLACK, LEFT);
        }
    }
}

static void simple(fb_t *fb, const weather_data_t *data)
{
    int w = fb->width, extra = fb->height - 448;
    char value[64], temp[40];
    temperature(fb, 24, 76, w - 244, data->now.temp, data->valid);
    icon(fb, w - 182, 80, data->valid ? data->now.icon : 999, 48);
    label(fb, w - 114, 89, 94, condition(data), 32, COLOR_RED, RIGHT);
    range_text(daily(data, 0), temp, sizeof(temp));
    snprintf(value, sizeof(value), "今日 %s", temp);
    label(fb, 26, 175 + extra / 4, w / 2 - 30, value, 24, COLOR_BLACK, LEFT);
    metric_text(data, 0, temp, sizeof(temp));
    snprintf(value, sizeof(value), "体感 %s", temp);
    label(fb, w / 2, 175 + extra / 4, w / 2 - 24, value, 24, COLOR_BLACK, RIGHT);
    rule(fb, 216 + extra / 3);
    for (int i = 0; i < 3; ++i) {
        metric_text(data, i + 1, temp, sizeof(temp));
        const char *name = i == 0 ? "湿度" : i == 1 ? weather_wind_dir_localized(data->now.wind_degree, data->now.wind_dir) : "";
        snprintf(value, sizeof(value), "%s%s%s", name, *name ? " " : "", temp);
        int cw = (w - 40) / 3;
        label(fb, 20 + i * cw, 230 + extra / 3, cw - 8, value, 24, COLOR_BLACK, CENTER);
    }
    rule(fb, 267 + extra / 2);
    forecast_columns(fb, data, 280 + extra / 2, false);
}

static void balanced(fb_t *fb, const weather_data_t *data)
{
    int w = fb->width, extra = fb->height - 448, split = w * 55 / 100;
    temperature(fb, 22, 80, split - 100, data->now.temp, data->valid);
    icon(fb, split - 67, 91, data->valid ? data->now.icon : 999, 48);
    label(fb, 24, 181 + extra / 4, 108, condition(data), 32, COLOR_RED, LEFT);
    char value[40];
    range_text(daily(data, 0), value, sizeof(value));
    label(fb, 140, 190 + extra / 4, split - 160, value, 24, COLOR_BLACK, RIGHT);
    fb_vline(fb, split, 78, 145 + extra / 4, COLOR_BLACK);
    const char *names[] = {"体感", "湿度", weather_wind_dir_localized(data->now.wind_degree, data->now.wind_dir), "气压"};
    for (int i = 0; i < 4; ++i) {
        int y = 77 + i * (36 + extra / 12);
        label(fb, split + 20, y, 80, names[i], 24, COLOR_BLACK, LEFT);
        metric_text(data, i, value, sizeof(value));
        label(fb, split + 104, y, w - split - 128, value, 24, i ? COLOR_BLACK : COLOR_RED, RIGHT);
    }
    int top = 243 + extra / 3;
    rule(fb, top);
    label(fb, 24, top + 9, 180, "三日预报", 24, COLOR_RED, LEFT);
    label(fb, w - 210, top + 9, 186, "最低 / 最高", 24, COLOR_BLACK, RIGHT);
    rule(fb, top + 40);
    static const char *const days[] = {"今天", "明天", "后天"};
    for (int i = 0; i < 3; ++i) {
        const weather_daily_t *day = daily(data, i);
        int y = top + 49 + i * (38 + extra / 6);
        label(fb, 24, y, 60, days[i], 24, COLOR_BLACK, LEFT);
        label(fb, 88, y + 5, 72, day && strlen(day->date) == 10 ? day->date + 5 : "--", 16, COLOR_BLACK, LEFT);
        icon(fb, w / 2 - 90, y, day ? day->icon_day : 999, 24);
        label(fb, w / 2 - 45, y, 100, day ? weather_text_localized(day->icon_day, day->text_day) : "--", 24, COLOR_BLACK, LEFT);
        if (day) snprintf(value, sizeof(value), "%d°", day->temp_min);
        else snprintf(value, sizeof(value), "--");
        label(fb, w - 222, y, 88, value, 24, COLOR_BLACK, RIGHT);
        if (day) snprintf(value, sizeof(value), "%d°C", day->temp_max);
        else snprintf(value, sizeof(value), "--");
        label(fb, w - 130, y, 106, value, 24, COLOR_RED, RIGHT);
    }
}

static void line(fb_t *fb, int x, int y, int end_x, int end_y)
{
    int dx = abs(end_x - x), dy = -abs(end_y - y);
    int sx = x < end_x ? 1 : -1, sy = y < end_y ? 1 : -1, err = dx + dy;
    for (;;) {
        fb_fill_rect(fb, x, y, 2, 2, COLOR_RED);
        if (x == end_x && y == end_y) break;
        int e = err * 2;
        if (e >= dy) { err += dy; x += sx; }
        if (e <= dx) { err += dx; y += sy; }
    }
}

static void trend_plot(fb_t *fb, const weather_layout_trend_t *trend)
{
    int w = fb->width, y0 = 248, y1 = 299 + (fb->height - 448) / 2;
    label(fb, 24, 209, 300, trend && trend->history ? "已记录温度 (°C)" : "逐时预报 (°C)", 24, COLOR_RED, LEFT);
    int count = trend ? trend->count : 0;
    if (count < 2 || count > 25) {
        label(fb, 24, 265, w - 48, "暂无温度趋势数据", 24, COLOR_BLACK, CENTER);
        return;
    }
    int minute[25], low = trend->temp[0], high = low;
    for (int i = 0; i < count; ++i) {
        if (trend->temp[i] < -200 || trend->temp[i] > 200) return;
        if (trend->temp[i] < low) low = trend->temp[i];
        if (trend->temp[i] > high) high = trend->temp[i];
        int hour, min, consumed = 0;
        if (sscanf(trend->time[i], "%2d:%2d%n", &hour, &min, &consumed) != 2 || consumed != 5 ||
            hour < 0 || hour > 23 || min < 0 || min > 59) return;
        minute[i] = hour * 60 + min;
        if (i) while (minute[i] <= minute[i - 1]) minute[i] += 1440;
    }
    if (minute[count - 1] - minute[0] > 1440) return;
    if (low == high) { --low; ++high; }
    char value[16];
    snprintf(value, sizeof(value), "%d", high);
    label(fb, 20, y0 - 5, 40, value, 16, COLOR_BLACK, LEFT);
    snprintf(value, sizeof(value), "%d", low);
    label(fb, 20, y1 - 8, 40, value, 16, COLOR_BLACK, LEFT);
    int px[25], py[25];
    for (int i = 0; i < count; ++i) {
        px[i] = 67 + (minute[i] - minute[0]) * (w - 103) / (minute[count - 1] - minute[0]);
        py[i] = y1 - (trend->temp[i] - low) * (y1 - y0) / (high - low);
        if (i) line(fb, px[i - 1], py[i - 1], px[i], py[i]);
    }
    fb_hline(fb, 67, y1 + 6, w - 103, COLOR_BLACK);
    int last_right = -1;
    for (int t = 0; t < 5; ++t) {
        int i = t * (count - 1) / 4;
        int left = px[i] - 26;
        if (left <= last_right + 8) continue;
        fb_fill_rect(fb, px[i] - 2, py[i] - 2, 5, 5, COLOR_RED);
        label(fb, left, y1 + 13, 52, trend->time[i], 16, COLOR_BLACK, CENTER);
        last_right = left + 52;
    }
}

static void trend_page(fb_t *fb, const weather_data_t *data, const weather_layout_trend_t *trend)
{
    int w = fb->width;
    temperature(fb, 22, 68, w - 260, data->now.temp, data->valid);
    icon(fb, w - 220, 80, data->valid ? data->now.icon : 999, 48);
    label(fb, w - 148, 72, 124, condition(data), 32, COLOR_RED, LEFT);
    char value[64], metric[40];
    range_text(daily(data, 0), value, sizeof(value));
    label(fb, w - 220, 135, 196, value, 24, COLOR_BLACK, RIGHT);
    for (int i = 0; i < 3; ++i) {
        metric_text(data, i, metric, sizeof(metric));
        snprintf(value, sizeof(value), "%s %s", i == 0 ? "体感" : i == 1 ? "湿度" : weather_wind_dir_localized(data->now.wind_degree, data->now.wind_dir), metric);
        int cw = (w - 40) / 3;
        label(fb, 20 + i * cw, 166, cw - 8, value, 24, COLOR_BLACK, i == 2 ? RIGHT : i == 1 ? CENTER : LEFT);
    }
    rule(fb, 199);
    metric_text(data, 3, value, sizeof(value));
    label(fb, w - 140, 214, 116, value, 16, COLOR_BLACK, RIGHT);
    trend_plot(fb, trend);
    int bottom = 344 + (fb->height - 448) / 2;
    rule(fb, bottom);
    forecast_columns(fb, data, bottom, true);
}

static bool weather_trend_axis(const weather_layout_trend_t *trend,int minute[25],int *lo,int *hi)
{
    if(!trend||trend->count<2||trend->count>25)return false;
    *lo=*hi=trend->temp[0];
    for(int i=0;i<trend->count;i++) {
        int hour,min,n=0;
        if(trend->temp[i]<-200||trend->temp[i]>200||
           trend->time[i][0]<'0'||trend->time[i][0]>'9'||
           trend->time[i][1]<'0'||trend->time[i][1]>'9'||trend->time[i][2]!=':'||
           trend->time[i][3]<'0'||trend->time[i][3]>'9'||
           trend->time[i][4]<'0'||trend->time[i][4]>'9'||
           sscanf(trend->time[i],"%2d:%2d%n",&hour,&min,&n)!=2||n!=5||
           trend->time[i][5]||hour<0||hour>23||min<0||min>59)return false;
        minute[i]=hour*60+min;
        if(i&&minute[i]==minute[i-1]%1440)return false;
        if(i)while(minute[i]<minute[i-1])minute[i]+=1440;
        if(trend->temp[i]<*lo)*lo=trend->temp[i];
        if(trend->temp[i]>*hi)*hi=trend->temp[i];
    }
    if(minute[trend->count-1]-minute[0]>1440)return false;
    if(*lo==*hi){--*lo;++*hi;}
    return true;
}

#include "weather_layout_426.inc"
#include "weather_layout_id26.inc"

void weather_layout_draw(fb_t *fb, const weather_config_t *cfg,
                        const weather_data_t *data, const struct tm *local_time,
                        const weather_layout_trend_t *trend)
{
    if (!fb || !cfg || !data || !weather_layout_supported(fb->width, fb->height)) return;
    fb_clear(fb);
    if (ui426_is_target(fb)) {
        weather426_draw(fb, cfg, data, local_time, trend, NULL);
        return;
    }
    common(fb, cfg, data, local_time);
    switch (cfg->style) {
    case WEATHER_STYLE_SIMPLE: simple(fb, data); break;
    case WEATHER_STYLE_TREND: trend_page(fb, data, trend); break;
    default: balanced(fb, data); break;
    }
}
