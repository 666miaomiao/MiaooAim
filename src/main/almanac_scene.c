#include "almanac_scene.h"
#include "calendar_marks.h"
#include "font_ext.h"
#include "lunar.h"
#include "utf8_text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef ALMANAC_DATA_PATH
#define ALMANAC_DATA_PATH "/fontfs/almanac.bin"
#endif
#ifndef ALMANAC_DIGITS_PATH
#define ALMANAC_DIGITS_PATH FONT_EXT_BASE_PATH "/almanac84.mef"
#endif

/* Dedicated, bounded calendar fonts keep the new bold face out of the
 * shared font cache and leave all other pages' MEF resources unchanged. */
typedef struct { uint16_t px, glyph_bytes; uint32_t count; uint8_t *records; } scene_font_t;
typedef struct { scene_font_t sizes[5]; size_t bytes; } scene_fonts_t;
typedef struct { almanac_scene_t *scene; scene_fonts_t *fonts; esp_err_t error; } layout_t;

static unsigned le16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

static void scene_fonts_free(scene_fonts_t *fonts)
{
    if (!fonts) return;
    for (unsigned i = 0; i < 5; i++) free(fonts->sizes[i].records);
    free(fonts);
}

static esp_err_t scene_font_load(scene_fonts_t *fonts, unsigned index, int px, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return ESP_ERR_NOT_FOUND;
    uint8_t header[12];
    const unsigned glyph_bytes = (unsigned)((px + 7) / 8) * px;
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "MEF2", 4) || le16(header + 4) != (unsigned)px || le16(header + 6) != glyph_bytes) {
        fclose(file); return ESP_FAIL;
    }
    unsigned count = le32(header + 8);
    if (!count || count > 1024 || (px == 84 && count != 10)) { fclose(file); return ESP_FAIL; }
    size_t bytes = (size_t)count * (glyph_bytes + 5);
    if (fonts->bytes + bytes > 384 * 1024) { fclose(file); return ESP_ERR_INVALID_SIZE; }
    uint8_t *records = malloc(bytes);
    if (!records) { fclose(file); return ESP_ERR_NO_MEM; }
    bool valid = fread(records, 1, bytes, file) == bytes && fgetc(file) == EOF;
    fclose(file);
    uint32_t previous = 0;
    for (unsigned i = 0; valid && i < count; i++) {
        const uint8_t *record = records + (size_t)i * (glyph_bytes + 5);
        uint32_t cp = le32(record);
        unsigned advance = record[4];
        valid = cp <= 0x10ffff && !(cp >= 0xd800 && cp <= 0xdfff) && (!i || cp > previous) &&
            advance > 0 && advance <= (unsigned)px && (px != 84 || (cp == '0' + i && advance <= 78));
        previous = cp;
        for (int y = 0; valid && y < px; y++) for (unsigned x = advance; x < (unsigned)((px + 7) / 8) * 8; x++)
            if (record[5 + y * ((px + 7) / 8) + x / 8] & (0x80 >> (x % 8))) valid = false;
    }
    if (!valid) { free(records); return ESP_FAIL; }
    fonts->sizes[index] = (scene_font_t){.px=px, .glyph_bytes=glyph_bytes, .count=count, .records=records};
    fonts->bytes += bytes;
    return ESP_OK;
}

static scene_fonts_t *scene_fonts_load(esp_err_t *error)
{
    static const int sizes[] = {16, 24, 32, 48, 84};
    static const char *paths[] = {FONT_EXT_BASE_PATH "/alm16.mef", FONT_EXT_BASE_PATH "/alm24.mef",
        FONT_EXT_BASE_PATH "/alm32.mef", FONT_EXT_BASE_PATH "/alm48.mef", ALMANAC_DIGITS_PATH};
    scene_fonts_t *fonts = calloc(1, sizeof(*fonts));
    if (!fonts) { *error = ESP_ERR_NO_MEM; return NULL; }
    for (unsigned i = 0; i < 5; i++) {
        *error = scene_font_load(fonts, i, sizes[i], paths[i]);
        if (*error != ESP_OK) { scene_fonts_free(fonts); return NULL; }
    }
    return fonts;
}

static bool scene_glyph(const scene_fonts_t *fonts, uint32_t cp, int px,
                        const uint8_t **bitmap, int *advance)
{
    for (unsigned i = 0; i < 5; i++) {
        const scene_font_t *font = &fonts->sizes[i];
        if (font->px != px) continue;
        unsigned left = 0, right = font->count;
        while (left < right) {
            unsigned middle = left + (right - left) / 2;
            const uint8_t *record = font->records + (size_t)middle * (font->glyph_bytes + 5);
            uint32_t found = le32(record);
            if (found < cp) left = middle + 1;
            else if (found > cp) right = middle;
            else { *bitmap = record + 5; *advance = record[4]; return true; }
        }
        return false;
    }
    return false;
}

static uint32_t next_cp(const char **value)
{
    const unsigned char *p = (const unsigned char *)*value;
    unsigned n = p[0] < 128 ? 1 : p[0] < 224 ? 2 : p[0] < 240 ? 3 : 4;
    uint32_t cp = p[0] & (n == 1 ? 127 : n == 2 ? 31 : n == 3 ? 15 : 7);
    for (unsigned i = 1; i < n; i++) cp = (cp << 6) | (p[i] & 63);
    *value += n;
    return cp;
}

static int measure(layout_t *layout, const char *value, int px)
{
    if (!utf8_text_fits(value, ALMANAC_SCENE_TEXT_BYTES)) { layout->error = ESP_ERR_INVALID_ARG; return -1; }
    const uint8_t *bitmap;
    int width = 0;
    while (*value) {
        uint32_t cp = next_cp(&value);
        int advance;
        if (!scene_glyph(layout->fonts, cp, px, &bitmap, &advance)) {
            layout->error = ESP_ERR_NOT_FOUND; return -1;
        }
        width += advance;
    }
    return width;
}

static almanac_command_t *command(layout_t *layout, int x, int y, int w, int h, fb_color_t ink)
{
    if (layout->error != ESP_OK) return NULL;
    if (x < 0 || y < 0 || w < 1 || h < 1 || x + w > 400 || y + h > 300 ||
        layout->scene->count >= ALMANAC_SCENE_MAX_COMMANDS || ink > COLOR_YELLOW ||
        (ink == COLOR_RED && !layout->scene->red) || (ink == COLOR_YELLOW && !layout->scene->yellow)) {
        layout->error = ESP_ERR_INVALID_SIZE; return NULL;
    }
    almanac_command_t *c = &layout->scene->commands[layout->scene->count++];
    *c = (almanac_command_t){.x=x, .y=y, .width=w, .height=h, .ink=ink};
    return c;
}

static void label(layout_t *layout, const char *value, int x, int y, int w, int px, fb_color_t ink, int align)
{
    if (layout->error != ESP_OK) return;
    int used = measure(layout, value, px);
    if (used <= 0) return;
    if (used > w) { layout->error = ESP_ERR_INVALID_SIZE; return; }
    x += align == 1 ? (w - used) / 2 : align == 2 ? w - used : 0;
    almanac_command_t *c = command(layout, x, y, used, px, ink);
    if (c) {
        c->text = true; c->px = px;
        c->stroke = 0;
        memcpy(c->value, value, strlen(value) + 1);
    }
}

static void scene_mark(layout_t *layout, const calendar_mark_t *mark, int x, int y, fb_color_t ink)
{
    for (size_t i = 0; i < mark->count; ++i) {
        const calendar_mark_rect_t *r = &mark->rects[i];
        command(layout, x + r->x, y + r->y, r->w, r->h, ink);
    }
}

static unsigned activity_row(layout_t *layout, const char *name, const char *words,
                             int y, fb_color_t heading_ink)
{
    label(layout, name, 16, y, 40, 32, heading_ink, 0);
    char word[ALMANAC_SCENE_TEXT_BYTES];
    int x = 80;
    unsigned shown = 0, total = 0;
    while (*words) {
        while (*words == ' ') words++;
        if (!*words) break;
        size_t n = strcspn(words, " ");
        total++;
        if (shown < 2 && n < sizeof(word)) {
            memcpy(word, words, n); word[n] = 0;
            int width = measure(layout, word, 32);
            if (width > 0 && x + width <= 384) {
                label(layout, word, x, y, width, 32, COLOR_BLACK, 0);
                x += width + 20;
                shown++;
            }
        }
        words += n;
    }
    return total - shown;
}

esp_err_t almanac_scene_create(int year, int month, int day, const almanac_options_t *options,
                             bool red, bool yellow, almanac_scene_t *scene)
{
    if (!options || !scene || !almanac_valid_date(year, month, day)) return ESP_ERR_INVALID_ARG;
    memset(scene, 0, sizeof(*scene));
    almanac_day_t data;
    esp_err_t err = almanac_load(ALMANAC_DATA_PATH, year, month, day, &data);
    if (err != ESP_OK) return err;
    lunar_date_t lunar;
    if (!lunar_from_solar(year, month, day, &lunar)) return ESP_ERR_NOT_SUPPORTED;
    scene_fonts_t *fonts = scene_fonts_load(&err);
    if (!fonts) return err;
    scene->year = year; scene->month = month; scene->day = day; scene->red = red; scene->yellow = yellow;
    layout_t layout = {.scene=scene, .fonts=fonts, .error=ESP_OK};
    fb_color_t accent = red ? COLOR_RED : COLOR_BLACK;
    char value[ALMANAC_SCENE_TEXT_BYTES];
    scene_mark(&layout, &calendar_page_mark, 16, 14, accent);
    label(&layout, "老黄历", 38, 6, 104, 32, accent, 0);
    snprintf(value, sizeof(value), "%d年%d月", year, month);
    label(&layout, value, 144, 6, 240, 32, COLOR_BLACK, 2);
    command(&layout, 16, 44, 368, 2, COLOR_BLACK);

    /* Center the date block between the masthead and the first activity row,
     * or the bottom margin when the user hides the activities. */
    const int date_area_top = 48;
    const int date_area_bottom = options->yiji ? 180 : 284;
    const int date_block_height = 84 + (options->lunar ? 40 : 0);
    const int date_y = date_area_top + (date_area_bottom - date_area_top - date_block_height) / 2;
    snprintf(value, sizeof(value), "%02d", day);
    label(&layout, value, 16, date_y, 156, 84, COLOR_BLACK, 1);
    static const char *week[] = {"星期日","星期一","星期二","星期三","星期四","星期五","星期六"};
    int a = (14 - month) / 12, yy = year + 4800 - a, mm = month + 12 * a - 3;
    int jdn = day + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
    label(&layout, week[(jdn + 1) % 7], 216, date_y + (options->terms ? 0 : 18), 168, 48, COLOR_BLACK, 0);
    if (options->lunar) {
        snprintf(value, sizeof(value), "农历%s%s%s", lunar.is_leap ? "闰" : "", lunar_month_str(lunar.month), lunar_day_str(lunar.day));
        scene_mark(&layout, &calendar_moon_mark, 18, date_y + 102, COLOR_BLACK);
        label(&layout, value, 36, date_y + 92, 236, 32, COLOR_BLACK, 0);
        snprintf(value, sizeof(value), "%s年", lunar_year_gz(lunar.year));
        label(&layout, value, 288, date_y + 92, 96, 32, COLOR_BLACK, 2);
    }
    if (options->terms) {
        if (yellow) command(&layout, 191, date_y + 58, 19, 20, COLOR_YELLOW);
        scene_mark(&layout, &calendar_leaf_mark, 194, date_y + 61, yellow ? COLOR_BLACK : accent);
        snprintf(value, sizeof(value), "时节·%s", data.term);
        label(&layout, value, 216, date_y + 52, 168, 32, COLOR_BLACK, 0);
    }
    if (options->yiji) {
        command(&layout, 16, 186, 368, 2, COLOR_BLACK);
        scene->omitted_yi = activity_row(&layout, "宜", data.yi, 199, accent);
        command(&layout, 80, 241, 304, 1, COLOR_BLACK);
        scene->omitted_ji = activity_row(&layout, "忌", data.ji, 251, COLOR_BLACK);
    }
    scene_fonts_free(fonts);
    return layout.error;
}

esp_err_t almanac_scene_draw(const almanac_scene_t *scene, fb_t *fb)
{
    if (!scene || !fb || fb->width != 400 || fb->height != 300 || scene->count > ALMANAC_SCENE_MAX_COMMANDS)
        return ESP_ERR_INVALID_ARG;
    esp_err_t err = ESP_OK;
    scene_fonts_t *fonts = scene_fonts_load(&err);
    if (!fonts) return err;
    fb_clear(fb);
    for (unsigned i = 0; i < scene->count && err == ESP_OK; i++) {
        const almanac_command_t *c = &scene->commands[i];
        if (!c->width || !c->height || c->x+c->width>400 || c->y+c->height>300 || c->ink>COLOR_YELLOW ||
            (!c->text && c->stroke) ||
            (c->ink==COLOR_RED && !fb->red) || (c->ink==COLOR_YELLOW && !fb->yellow) ||
            (c->text && (!memchr(c->value,0,sizeof(c->value)) || !utf8_text_fits(c->value,sizeof(c->value)) ||
             (c->px!=16 && c->px!=24 && c->px!=32 && c->px!=48 && c->px!=84) || c->height!=c->px ||
             c->stroke > (c->px == 84 ? 2 : c->px >= 24 ? 1 : 0)))) {
            err=ESP_ERR_INVALID_ARG;break;
        }
        if (!c->text) {
            /* Only long dividers use gray ink; keep the small icon strokes solid. */
            fb_color_t rule = c->height <= 2 && c->width > 32 ? fb_ui_gray(fb,7,c->ink) : c->ink;
            fb_fill_rect(fb, c->x, c->y, c->width, c->height, rule);
            continue;
        }
        const char *value = c->value;
        int x = c->x;
        while (*value) {
            uint32_t cp = next_cp(&value);
            const uint8_t *bitmap;
            int advance, stride = (c->px + 7) / 8;
            if (!scene_glyph(fonts, cp, c->px, &bitmap, &advance)) { err = ESP_ERR_NOT_FOUND; break; }
            if(x+advance>c->x+c->width){err=ESP_ERR_INVALID_SIZE;break;}
            /* Embolden only this calendar glyph, without changing shared MEF
             * resources or letting ink escape its measured native cell. */
            for (int y = 0; y < c->px; y++) for (int xx = 0; xx < advance; xx++) {
                if (!(bitmap[y * stride + xx / 8] & (0x80 >> (xx % 8)))) continue;
                for (int dy = -(int)c->stroke; dy <= c->stroke; dy++)
                    for (int dx = -(int)c->stroke; dx <= c->stroke; dx++)
                        if (xx + dx >= 0 && xx + dx < advance && y + dy >= 0 && y + dy < c->px)
                            fb_pixel(fb, x + xx + dx, c->y + y + dy, c->ink);
            }
            if (fb->photo_gray16 && c->px>=32)
                fb_gray16_soften(fb,x,c->y,advance,c->px);
            x += advance;
        }
    }
    scene_fonts_free(fonts);
    return err;
}

esp_err_t almanac_scene_write_json(const almanac_scene_t *scene, almanac_write_fn write, void *context)
{
    if (!scene || !write || scene->count > ALMANAC_SCENE_MAX_COMMANDS) return ESP_ERR_INVALID_ARG;
    for (unsigned i = 0; i < scene->count; i++) {
        const almanac_command_t *c = &scene->commands[i];
        if ((!c->text && c->stroke) || (c->text &&
            ((c->px!=16 && c->px!=24 && c->px!=32 && c->px!=48 && c->px!=84) ||
             c->stroke > (c->px == 84 ? 2 : c->px >= 24 ? 1 : 0)))) return ESP_ERR_INVALID_ARG;
    }
    char buffer[768];
    int n = snprintf(buffer, sizeof(buffer), "{\"version\":1,\"revision\":\"%s\",\"width\":400,\"height\":300,\"date\":\"%04d-%02d-%02d\",\"omitted_yi\":%u,\"omitted_ji\":%u,\"commands\":[",
        ALMANAC_SCENE_REVISION, scene->year, scene->month, scene->day, scene->omitted_yi, scene->omitted_ji);
    if (write(buffer, n, context) != ESP_OK) return ESP_FAIL;
    for (unsigned i = 0; i < scene->count; i++) {
        const almanac_command_t *c = &scene->commands[i];
        if(!memchr(c->value,0,sizeof(c->value)) || !utf8_text_fits(c->value,sizeof(c->value)))return ESP_ERR_INVALID_ARG;
        char escaped[ALMANAC_SCENE_TEXT_BYTES * 6 + 1]; size_t pos = 0;
        for (const unsigned char *p = (const unsigned char *)c->value; *p; p++) {
            if (*p == '"' || *p == '\\') escaped[pos++] = '\\';
            if (*p < 32) { snprintf(escaped + pos, 7, "\\u%04x", *p); pos += 6; }
            else escaped[pos++] = *p;
        }
        escaped[pos] = 0;
        n = snprintf(buffer, sizeof(buffer), "%s{\"type\":\"%s\",\"x\":%u,\"y\":%u,\"width\":%u,\"height\":%u,\"px\":%u,\"ink\":%u,\"stroke\":%u,\"text\":\"%s\"}",
            i ? "," : "", c->text ? "text" : "rect", c->x, c->y, c->width, c->height, c->px, (unsigned)c->ink, c->stroke, escaped);
        if (n < 0 || (size_t)n >= sizeof(buffer) || write(buffer, n, context) != ESP_OK) return ESP_FAIL;
    }
    return write("]}", 2, context);
}
