/**
 * @file canvas_board.c
 *
 * WYSIWYG 画布留言板渲染器。
 * 解析来自 Web 编辑器的 JSON 布局数组，逐元素绘制到 fb_t，再推送墨水屏。
 *
 * 支持的元素类型：
 *   text    — UTF-8 文本（含汉字），scale=1..6
 *   rect    — 矩形（fill/stroke，可圆角：radius 字段）
 *   ellipse — 椭圆/圆（fill/stroke，rx/ry）
 *   line    — Bresenham 直线
 *   icon    — 内置或用户上传的 16×16 1-bit 图标，scale=1..4，可旋转和镜像
 *   image   — 缩放、源图裁剪、镜像及绕中心旋转（保留原始墨色和灰阶）
 */

#include "canvas_board.h"
#include "canvas_image_format.h"
#include "http_receive.h"
#include "canvas_icons.h"
#include "fb_render.h"
#include "epd.h"
#include "display_policy.h"
#include "scheduler.h"
#include "ui_theme.h"
#include "spiffs_mount.h"

#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"

static const char *TAG = "canvas";
static SemaphoreHandle_t s_layout_file_mutex;

#define CANVAS_RENDER_YIELD_ROWS 8

static SemaphoreHandle_t layout_file_mutex(void)
{
    if (!s_layout_file_mutex) {
        s_layout_file_mutex = xSemaphoreCreateMutex();
    }
    return s_layout_file_mutex;
}

static bool layout_file_lock(TickType_t timeout)
{
    SemaphoreHandle_t m = layout_file_mutex();
    return m && xSemaphoreTake(m, timeout) == pdTRUE;
}

static void layout_file_unlock(void)
{
    if (s_layout_file_mutex) {
        xSemaphoreGive(s_layout_file_mutex);
    }
}

static esp_err_t write_layout_bytes(const char *path, const char *buf, size_t len)
{
    FILE *out = fopen(path, "w");
    if (!out) {
        ESP_LOGE(TAG, "commit: fopen(%s) failed errno=%d", path, errno);
        return ESP_FAIL;
    }
    size_t nw = fwrite(buf, 1, len, out);
    bool write_failed = ferror(out) != 0;
    int close_rc = fclose(out);
    if (nw != len || write_failed || close_rc != 0) {
        ESP_LOGE(TAG, "commit: write %s failed %zu/%zu close=%d errno=%d",
                 path, nw, len, close_rc, errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static bool is_valid_name(const char *name)
{
    if (!name || name[0] == '\0') return false;
    for (const char *p = name; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
    }
    return true;
}

#define LAYOUT_PATH      "/spiffs/canvas_layout.json"
#define LAYOUT_BAK_PATH  "/spiffs/canvas_layout.bak"
#define LAYOUT_TXN_PATH  "/spiffs/canvas_layout.txn"

static esp_err_t layout_file_exists(const char *path, bool *exists);

/* ── 渲染互斥 ───────────────────────────────────────────────────────── */

static SemaphoreHandle_t s_mutex;

/* ── Bresenham 直线（支持线宽：垂直方向扩展半径） ─────────────────── */

static void draw_line_core(fb_t *fb, int x0, int y0, int x1, int y1, fb_color_t c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int steps = 0;
    for (;;) {
        fb_pixel(fb, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
        if ((++steps & 0x3F) == 0)
            vTaskDelay(1);
    }
}

static void draw_line(fb_t *fb, int x0, int y0, int x1, int y1,
                      fb_color_t c, int sw)
{
    if (sw < 1) sw = 1;
    if (fb->photo_gray16 && !fb_is_tone_ink(c) && x0!=x1 && y0!=y1) {
        bool steep=fabs((double)y1-y0)>fabs((double)x1-x0);
        int a=steep?y0:x0, b=steep?y1:x1, u=steep?x0:y0, v=steep?x1:y1;
        if(a>b){int t=a;a=b;b=t;t=u;u=v;v=t;}
        int end=steep?fb->height:fb->width, cross=steep?fb->width:fb->height;
        double slope=((double)v-u)/((double)b-a);
        uint8_t shade=c==COLOR_WHITE?15:(unsigned)c>=16 && (unsigned)c<32?(unsigned)c-16:0;
        for(int i=a<0?0:a;i<=b && i<end;i++){
            double center=u+((double)i-a)*slope, radius=sw*.5;
            if(center-radius>=cross || center+radius<0)continue;
            int first=(int)fmax(0,floor(center-radius)), last=(int)fmin(cross-1,ceil(center+radius));
            for(int j=first;j<=last;j++){
                double weight=fmin(1.0,radius+.5-fabs(j-center));
                if(weight>0)fb_gray16_blend(fb,steep?j:i,steep?i:j,shade,(unsigned)(weight*16+.5));
            }
        }
        return;
    }
    if (sw == 1) { draw_line_core(fb, x0, y0, x1, y1, c); return; }
    int half = sw / 2;
    /* 根据直线方向决定垂直扩展方向 */
    int ddx = abs(x1 - x0), ddy = abs(y1 - y0);
    int last = fb_is_tone_ink(c) ? sw - half - 1 : half;
    for (int t = -half; t <= last; t++) {
        if (ddx >= ddy) /* 偏水平，垂直方向偏移 */
            draw_line_core(fb, x0, y0 + t, x1, y1 + t, c);
        else            /* 偏垂直，水平方向偏移 */
            draw_line_core(fb, x0 + t, y0, x1 + t, y1, c);
    }
}

/* ── 加粗矩形描边（按线宽向内收缩逐圈绘制） ────────────────────────── */

static void draw_rect_stroked(fb_t *fb, int x, int y, int w, int h,
                               fb_color_t c, int sw)
{
    if (sw < 1) sw = 1;
    for (int i = 0; i < sw && w - 2*i > 0 && h - 2*i > 0; i++)
        fb_rect(fb, x + i, y + i, w - 2*i, h - 2*i, c);
}

/* ── 圆角矩形（Bresenham 四分之一圆弧 + hline 填充/描边） ──────────── */

static void draw_rounded_rect(fb_t *fb, int x, int y, int w, int h,
                               int r, fb_color_t c, bool fill, int sw)
{
    if (r <= 0) {
        if (fill) fb_fill_rect(fb, x, y, w, h, c);
        else draw_rect_stroked(fb, x, y, w, h, c, sw);
        return;
    }
    r = r < w/2 ? r : w/2;
    r = r < h/2 ? r : h/2;

    /* 四个圆弧中心 */
    int cx0 = x + r,         cy0 = y + r;
    int cx1 = x + w - 1 - r;
    int cx2 = x + r,         cy2 = y + h - 1 - r;
    int cx3 = x + w - 1 - r;

    if (fill) {
        /* 水平填充行 */
        for (int dy = 0; dy <= r; dy++) {
            /* Bresenham: dx = sqrt(r^2 - dy^2) */
            int dx = (int)sqrtf((float)(r * r - dy * dy));
            fb_hline(fb, cx0 - dx, cy0 - dy, cx1 - cx0 + 2 * dx + 1, c);
            fb_hline(fb, cx2 - dx, cy2 + dy, cx3 - cx2 + 2 * dx + 1, c);
        }
        /* 中间实心区域 */
        if (cy0 + 1 <= cy2 - 1)
            for (int row = cy0 + 1; row <= cy2 - 1; row++)
                fb_hline(fb, x, row, w, c);
    } else {
        /* 描边：逐层收缩 */
        if (sw < 1) sw = 1;
        for (int s = 0; s < sw; s++) {
            int xs = x + s, ys = y + s, ws = w - 2*s, hs = h - 2*s;
            int rs = r - s; if (rs < 0) rs = 0;
            int cxa = xs + rs, cya = ys + rs;
            int cxb = xs + ws - 1 - rs, cyb = ys + hs - 1 - rs;
            /* 水平/垂直直线段 */
            fb_hline(fb, cxa, ys,     ws - 2*rs, c);
            fb_hline(fb, xs+rs, ys+hs-1, ws - 2*rs, c);
            fb_vline(fb, xs,     cya, hs - 2*rs, c);
            fb_vline(fb, xs+ws-1, cya, hs - 2*rs, c);
            /* 四段圆弧（Midpoint） */
            int px = 0, py = rs, p2 = 1 - rs;
            while (px <= py) {
                fb_pixel(fb, cxa - px, cya - py, c);
                fb_pixel(fb, cxa - py, cya - px, c);
                fb_pixel(fb, cxb + px, cya - py, c);
                fb_pixel(fb, cxb + py, cya - px, c);
                fb_pixel(fb, cxa - px, cyb + py, c);
                fb_pixel(fb, cxa - py, cyb + px, c);
                fb_pixel(fb, cxb + px, cyb + py, c);
                fb_pixel(fb, cxb + py, cyb + px, c);
                px++;
                if (p2 < 0) p2 += 2*px + 1;
                else { py--; p2 += 2*(px - py) + 1; }
            }
        }
    }
}

/* ── 椭圆（Midpoint 算法，支持线宽：逐层收缩） ─────────────────────── */

static void draw_ellipse_pts(fb_t *fb, int cx, int cy, int x, int y,
                              fb_color_t c, bool fill)
{
    if (fill) {
        fb_hline(fb, cx - x, cy + y, 2 * x + 1, c);
        if (y != 0)
            fb_hline(fb, cx - x, cy - y, 2 * x + 1, c);
    } else {
        fb_pixel(fb, cx + x, cy + y, c);
        fb_pixel(fb, cx - x, cy + y, c);
        fb_pixel(fb, cx + x, cy - y, c);
        fb_pixel(fb, cx - x, cy - y, c);
    }
}

static void draw_ellipse_one(fb_t *fb, int cx, int cy, int rx, int ry,
                              fb_color_t c, bool fill)
{
    if (rx <= 0 || ry <= 0) return;
    long rx2 = (long)rx * rx;
    long ry2 = (long)ry * ry;
    long x = 0, y = ry;
    long p = ry2 - rx2 * ry + rx2 / 4;
    while (2 * ry2 * x < 2 * rx2 * y) {
        draw_ellipse_pts(fb, cx, cy, (int)x, (int)y, c, fill);
        x++;
        if (p < 0) {
            p += 2 * ry2 * x + ry2;
        } else {
            y--;
            p += 2 * ry2 * x - 2 * rx2 * y + ry2;
        }
    }
    p = (long)(x + 0.5) * (long)(x + 0.5) * ry2
      + (y - 1) * (y - 1) * rx2 - rx2 * ry2;
    while (y >= 0) {
        draw_ellipse_pts(fb, cx, cy, (int)x, (int)y, c, fill);
        y--;
        if (p > 0) {
            p -= 2 * rx2 * y + rx2;
        } else {
            x++;
            p += 2 * ry2 * x - 2 * rx2 * y + rx2;
        }
    }
}

static void draw_ellipse(fb_t *fb, int cx, int cy, int rx, int ry,
                          fb_color_t c, bool fill, int sw)
{
    if (fill) { draw_ellipse_one(fb, cx, cy, rx, ry, c, true); return; }
    if (sw < 1) sw = 1;
    for (int i = 0; i < sw; i++) {
        int r2x = rx - i, r2y = ry - i;
        if (r2x <= 0 || r2y <= 0) break;
        draw_ellipse_one(fb, cx, cy, r2x, r2y, c, false);
    }
}

/* ── 颜色映射（JSON color: 0=黑 1=红 2=白） ──────────────────────── */

static fb_color_t json_color(const fb_t *fb,int v)
{
    if (fb->photo_gray16) {
        /* Relative lightness of the existing editor swatches: black, red,
         * white, yellow, blue, green, orange. */
        static const uint8_t shade[] = {0,5,15,13,4,8,10};
        if (v==0) return COLOR_BLACK;
        if (v==2) return COLOR_WHITE;
        if ((unsigned)v < sizeof(shade)) return fb_ui_gray(fb,shade[v],COLOR_BLACK);
    }
    bool is_e6 = epd_panel_has_full_color(epd_get_panel());
    switch (v) {
    case 1:  return COLOR_RED;
    case 2:  return COLOR_WHITE;
    case 3:  return epd_has_yellow() ? COLOR_YELLOW : COLOR_RED;
    case 4:  return is_e6 ? COLOR_BLUE : COLOR_BLACK;
    case 5:  return is_e6 ? COLOR_GREEN : COLOR_BLACK;
    case 6:  return epd_panel_has_seven_color(epd_get_panel()) ? COLOR_ORANGE : COLOR_BLACK;
    default: return COLOR_BLACK;
    }
}

/* ── 加载用户图标（16×16, 32 字节 1-bit） ───────────────────────── */

/* A reset can occur between moving the old icon aside and publishing its
 * replacement. A published primary has already been written and closed. */
static esp_err_t recover_icon_locked(const char *primary, const char *backup)
{
    struct stat st;
    if (stat(backup, &st) != 0) return errno == ENOENT ? ESP_OK : ESP_FAIL;
    if (stat(primary, &st) == 0) return remove(backup) == 0 ? ESP_OK : ESP_FAIL;
    if (errno != ENOENT) return ESP_FAIL;
    return rename(backup, primary) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t canvas_board_read_user_icon(const char *name, uint8_t bmp[32])
{
    if (!bmp || !is_valid_name(name) || strlen(name) > 32) return ESP_ERR_INVALID_ARG;
    char path[128], backup[128];
    snprintf(path, sizeof(path), "%s/%s.bin", CANVAS_ICONS_DIR, name);
    snprintf(backup, sizeof(backup), "%s/%s.bak", CANVAS_ICONS_DIR, name);
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    esp_err_t err = recover_icon_locked(path, backup);
    if (err == ESP_OK) {
        FILE *f = fopen(path, "rb");
        if (!f) err = errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
        else {
            bool ok = fread(bmp, 1, 32, f) == 32 && fgetc(f) == EOF && !ferror(f);
            if (fclose(f) != 0 || !ok) err = ESP_FAIL;
        }
    }
    layout_file_unlock();
    return err;
}

/* ── 元素渲染 ───────────────────────────────────────────────────────── */

#define CANVAS_COORD_MIN  (-2000)
#define CANVAS_COORD_MAX  (2000)
#define CANVAS_DIM_MAX    (2000)
#define CANVAS_STROKE_MAX 64

static inline int clamp_stroke(int sw)
{
    if (sw < 1) return 1;
    if (sw > CANVAS_STROKE_MAX) return CANVAS_STROKE_MAX;
    return sw;
}

static inline int clamp_coord(int v) {
    if (v < CANVAS_COORD_MIN) return CANVAS_COORD_MIN;
    if (v > CANVAS_COORD_MAX) return CANVAS_COORD_MAX;
    return v;
}
static inline int clamp_dim(int v) {
    if (v < 0) return 0;
    if (v > CANVAS_DIM_MAX) return CANVAS_DIM_MAX;
    return v;
}

static int canvas_text_px_for_scale(int scale)
{
    if (scale < 1) scale = 1;
    if (scale > 6) scale = 6;
    static const uint8_t px_by_scale[] = { 16, 24, 32, 40, 48, 56 };
    return px_by_scale[scale - 1];
}

/* Enable the same full-frame photo paths used by the tagged PNG decoder.
 * Seed a new plane from the already composited layers, not a blank screen. */
static esp_err_t canvas_photo_mode(fb_t *fb, unsigned kind, bool *use_photo)
{
    *use_photo = false;
    const epd_panel_t panel = epd_get_panel();
    if (kind == CANVAS_PHOTO_ID26 && panel == EPD_PANEL_REF_UC8176_42_BW && fb->width == 400 &&
        fb->height == 300) {
        *use_photo = fb_enable_id26_gray16(fb);
        return *use_photo ? ESP_OK : ESP_ERR_NO_MEM;
    }
    const bool bwr = (kind == CANVAS_PHOTO_BWR_V1 || kind == CANVAS_PHOTO_BWR_V2) &&
                     epd_supports_bwr42_trial(panel) && fb->width == 400 && fb->height == 300;
    const bool hink = (kind == CANVAS_PHOTO_ID61_V2 || kind == CANVAS_PHOTO_ID61_PORTRAIT) &&
                      panel == EPD_PANEL_HINK_E0583A51_BW && fb->width == 648 && fb->height == 480;
    if (!bwr && !hink) return ESP_OK;
    unsigned version = bwr ? (kind == CANVAS_PHOTO_BWR_V1 ? 1 : 2) : (kind == CANVAS_PHOTO_ID61_V2 ? 2 : 3);
    *use_photo = fb_enable_photo_plane(fb, bwr, version);
    if (*use_photo) fb->tone_photo_attempted = false;
    return *use_photo ? ESP_OK : ESP_ERR_NO_MEM;
}

/* The layout keeps x/y and dw/dh in the unrotated coordinate system.
 * Use the same Q16 inverse map as the browser. Destination pixel centres
 * select a local pixel first, preserving the legacy integer scaler. */
#define CANVAS_Q16 65536

typedef struct {
    int width, height;
    int crop_x, crop_y, crop_w, crop_h;
    int cos_q, sin_q, center_x2, center_y2;
    int x0, y0, x1, y1;
    bool flip_x, flip_y;
} canvas_transform_t;

static bool canvas_integer(const cJSON *el, const char *name, int fallback, int *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(el, name);
    if (item && (!cJSON_IsNumber(item) || item->valuedouble != item->valueint)) return false;
    *out = item ? item->valueint : fallback;
    return true;
}

static bool canvas_transform_init(canvas_transform_t *t, const cJSON *el, const fb_t *fb,
                                  int x, int y, int dw, int dh, int sw, int sh, bool crop)
{
    int angle;
    const cJSON *fx = cJSON_GetObjectItemCaseSensitive(el, "flipX");
    const cJSON *fy = cJSON_GetObjectItemCaseSensitive(el, "flipY");
    if ((fx && !cJSON_IsBool(fx)) || (fy && !cJSON_IsBool(fy)) ||
        !canvas_integer(el, "angle", 0, &angle)) return false;

    *t = (canvas_transform_t){
        .width = dw, .height = dh, .crop_w = sw, .crop_h = sh,
        .center_x2 = 2*x + dw, .center_y2 = 2*y + dh,
        .flip_x = cJSON_IsTrue(fx), .flip_y = cJSON_IsTrue(fy)
    };
    if (crop) {
        if (!canvas_integer(el, "cropX", 0, &t->crop_x) || t->crop_x < 0 || t->crop_x >= sw ||
            !canvas_integer(el, "cropY", 0, &t->crop_y) || t->crop_y < 0 || t->crop_y >= sh ||
            !canvas_integer(el, "cropW", sw-t->crop_x, &t->crop_w) ||
            !canvas_integer(el, "cropH", sh-t->crop_y, &t->crop_h) ||
            t->crop_w <= 0 || t->crop_w > sw-t->crop_x ||
            t->crop_h <= 0 || t->crop_h > sh-t->crop_y) return false;
    }

    angle %= 360;
    if (angle < 0) angle += 360;
    switch (angle) {
        case 0:   t->cos_q = CANVAS_Q16; break;
        case 90:  t->sin_q = CANVAS_Q16; break;
        case 180: t->cos_q = -CANVAS_Q16; break;
        case 270: t->sin_q = -CANVAS_Q16; break;
        default: {
            double radians = angle * (3.14159265358979323846 / 180.0);
            t->cos_q = (int)lround(cos(radians) * CANVAS_Q16);
            t->sin_q = (int)lround(sin(radians) * CANVAS_Q16);
        }
    }

    /* Round rotated bounds outwards. An exact half-pixel on the far edge
     * may be inside after inversion (e.g. 90 degrees, mixed odd/even sizes).
     * The sampler rejects pixels outside the actual rotated rectangle. */
    int w = (abs(t->cos_q)*dw + abs(t->sin_q)*dh + CANVAS_Q16-1) / CANVAS_Q16;
    int h = (abs(t->sin_q)*dw + abs(t->cos_q)*dh + CANVAS_Q16-1) / CANVAS_Q16;
    t->x0 = (t->center_x2 - w) / 2;
    t->y0 = (t->center_y2 - h) / 2;
    t->x1 = (t->center_x2 + w + 1) / 2;
    t->y1 = (t->center_y2 + h + 1) / 2;
    if (t->x0 < 0) t->x0 = 0;
    if (t->y0 < 0) t->y0 = 0;
    if (t->x1 > fb->width) t->x1 = fb->width;
    if (t->y1 > fb->height) t->y1 = fb->height;
    return true;
}

static inline bool canvas_sample(const canvas_transform_t *t, int x, int y, int *sx, int *sy)
{
    /* Clamped dw/dh <= 2000. Even inside the bounding box of a diagonal
     * rectangle both doubled offsets are <= 2830, keeping products in int32. */
    int u = 2*x + 1 - t->center_x2, v = 2*y + 1 - t->center_y2;
    int a = u*t->cos_q + v*t->sin_q + t->width*CANVAS_Q16;
    int b = v*t->cos_q - u*t->sin_q + t->height*CANVAS_Q16;
    if (a < 0 || b < 0) return false;
    int ix = a >> 17, iy = b >> 17;
    if (ix >= t->width || iy >= t->height) return false;
    if (t->flip_x) ix = t->width - 1 - ix;
    if (t->flip_y) iy = t->height - 1 - iy;
    *sx = t->crop_x + ix*t->crop_w / t->width;
    *sy = t->crop_y + iy*t->crop_h / t->height;
    return true;
}

static esp_err_t compose_canvas_icon(fb_t *fb, const cJSON *el, const uint8_t *bmp,
                                     int x, int y, int scale, fb_color_t color)
{
    canvas_transform_t t;
    if (!canvas_transform_init(&t, el, fb, x, y, 16*scale, 16*scale, 16, 16, false))
        return ESP_ERR_INVALID_ARG;
    for (int dy = t.y0; dy < t.y1; ++dy) {
        for (int dx = t.x0; dx < t.x1; ++dx) {
            int sx, sy;
            if (!canvas_sample(&t, dx, dy, &sx, &sy)) continue;
            if (bmp[2*sy + sx/8] & (0x80u >> (sx & 7)))
                fb_pixel(fb, dx, dy, color);
        }
    }
    return ESP_OK;
}

static const uint8_t *canvas_image_span(FILE *f, const uint8_t *cache, size_t base, size_t offset,
                                        uint8_t *scratch, size_t size)
{
    if (cache) return cache + offset;
    if (fseek(f, (long)(base + offset), SEEK_SET) || fread(scratch, 1, size, f) != size) return NULL;
    return scratch;
}

static esp_err_t compose_canvas_image(fb_t *fb, FILE *f, const canvas_image_info_t *info,
                                      const cJSON *el, int x, int y, int dw, int dh, fb_color_t color)
{
    canvas_transform_t t;
    if (!canvas_transform_init(&t, el, fb, x, y, dw, dh, info->width, info->height, true))
        return ESP_ERR_INVALID_ARG;
    if (t.x0 >= t.x1 || t.y0 >= t.y1) return ESP_OK;
    bool photo;
    esp_err_t result = canvas_photo_mode(fb, info->kind, &photo);
    if (result != ESP_OK) return result;
    unsigned planes = 1 + !!(info->flags & 1) + !!(info->flags & 2);
    size_t bytes = photo ? ((size_t)info->width * info->height + 1) / 2 : planes * info->plane_size;
    size_t base = photo ? info->photo_offset : info->planes_offset;
    uint8_t *cache = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *scratch = NULL;
    if (cache) {
        if (fseek(f, (long)base, SEEK_SET) || fread(cache, 1, bytes, f) != bytes) {
            free(cache);
            return ESP_FAIL;
        }
    } else {
        /* Only horizontal rows can stream without a seek for each pixel.
         * Rotated layers fail as a whole rather than publish a partial frame. */
        if (t.sin_q != 0) return ESP_ERR_NO_MEM;
        scratch = malloc(photo ? (info->width + 2) / 2 : planes * info->stride);
        if (!scratch) return ESP_ERR_NO_MEM;
    }

    const uint8_t *row[3] = {0};
    int last_sy = -1;
    for (int dy = t.y0; dy < t.y1; ++dy) {
        for (int dx = t.x0; dx < t.x1; ++dx) {
            int sx, sy;
            if (!canvas_sample(&t, dx, dy, &sx, &sy)) continue;
            size_t first = (size_t)sy * info->width;
            if (sy != last_sy) {
                for (unsigned plane = 0; plane < (photo ? 1u : planes); ++plane) {
                    size_t offset = photo ? first / 2 : plane * info->plane_size + (size_t)sy * info->stride;
                    size_t count = photo ? ((first & 1) + info->width + 1) / 2 : info->stride;
                    row[plane] = canvas_image_span(f, cache, base, offset,
                                                   scratch ? scratch + plane * info->stride : NULL, count);
                    if (!row[plane]) {
                        result = ESP_FAIL;
                        goto done;
                    }
                }
                last_sy = sy;
            }
            if (photo) {
                size_t i = (first & 1) + (unsigned)sx;
                uint8_t sample = (row[0][i / 2] >> ((i & 1) ? 0 : 4)) & 15;
                if (fb->photo_gray16) {
                    fb_gray16_pixel(fb, dx, dy, sample);
                } else {
                    /* Keep the base planes usable and overwrite the quantized
                     * endpoint that fb_pixel wrote with the exact BWR code. */
                    fb_pixel(fb, dx, dy,
                             (sample & 7) == 0 ? COLOR_WHITE
                             : (sample & 8)    ? COLOR_RED
                                               : COLOR_BLACK);
                    size_t dest = (size_t)dy * fb->width + dx;
                    uint8_t *p = fb->photo_bwr + dest / 2;
                    *p = (dest & 1) ? ((*p & 0xf0) | sample) : ((*p & 0x0f) | (sample << 4));
                }
            } else {
                uint8_t mask = 0x80u >> (sx % 8);
                size_t byte = (unsigned)sx / 8;
                if ((info->flags & 2) && (row[planes - 1][byte] & mask))
                    fb_pixel(fb, dx, dy, COLOR_YELLOW);
                else if ((info->flags & 1) && (row[1][byte] & mask))
                    fb_pixel(fb, dx, dy, COLOR_RED);
                else if (row[0][byte] & mask)
                    fb_pixel(fb, dx, dy, (info->flags || info->kind) ? COLOR_BLACK : color);
                else if (info->kind)
                    fb_pixel(fb, dx, dy, COLOR_WHITE);
            }
        }
        if (((dy - t.y0) & (CANVAS_RENDER_YIELD_ROWS - 1)) == 0) vTaskDelay(1);
    }
done:
    free(cache);
    free(scratch);
    return result;
}

static esp_err_t render_element(fb_t *fb, cJSON *el)
{
    const char *type_str = cJSON_GetStringValue(cJSON_GetObjectItem(el, "type"));
    if (!type_str || cJSON_IsTrue(cJSON_GetObjectItem(el, "hidden"))) return ESP_OK;

    cJSON *jc = cJSON_GetObjectItem(el, "color");
    const int ink = cJSON_IsNumber(jc) ? jc->valueint : 0;
    fb_color_t color = json_color(fb, ink);

    /* ── text ──────────────────────────────────────────────────────── */
    if (strcmp(type_str, "text") == 0) {
        const char *text = cJSON_GetStringValue(cJSON_GetObjectItem(el, "text"));
        if (!text || text[0] == '\0') return ESP_OK;
        cJSON *jx = cJSON_GetObjectItem(el, "x");
        cJSON *jy = cJSON_GetObjectItem(el, "y");
        cJSON *js = cJSON_GetObjectItem(el, "scale");
        int x = clamp_coord(jx && cJSON_IsNumber(jx) ? jx->valueint : 0);
        int y = clamp_coord(jy && cJSON_IsNumber(jy) ? jy->valueint : 0);
        int scale = js && cJSON_IsNumber(js) ? js->valueint : 1;
        if (scale < 1) scale = 1;
        if (scale > 6) scale = 6;
        if (fb_is_tone_ink(ink)) color = (fb_color_t)ink;
        ui_draw_text_px(fb, x, y, text, color, canvas_text_px_for_scale(scale));
        return ESP_OK;
    }

    /* ── rect ──────────────────────────────────────────────────────── */
    if (strcmp(type_str, "rect") == 0) {
        cJSON *jx  = cJSON_GetObjectItem(el, "x");
        cJSON *jy  = cJSON_GetObjectItem(el, "y");
        cJSON *jw  = cJSON_GetObjectItem(el, "w");
        cJSON *jh  = cJSON_GetObjectItem(el, "h");
        cJSON *jf  = cJSON_GetObjectItem(el, "fill");
        cJSON *jsw = cJSON_GetObjectItem(el, "sw");
        cJSON *jr  = cJSON_GetObjectItem(el, "radius");
        int x  = clamp_coord(jx  && cJSON_IsNumber(jx)  ? jx->valueint  : 0);
        int y  = clamp_coord(jy  && cJSON_IsNumber(jy)  ? jy->valueint  : 0);
        int w  = clamp_dim(jw  && cJSON_IsNumber(jw)  ? jw->valueint  : 0);
        int h  = clamp_dim(jh  && cJSON_IsNumber(jh)  ? jh->valueint  : 0);
        int sw = jsw && cJSON_IsNumber(jsw) ? jsw->valueint : 1;
        int r  = jr  && cJSON_IsNumber(jr)  ? jr->valueint  : 0;
        bool fill = jf && cJSON_IsTrue(jf);
        if (w <= 0 || h <= 0) return ESP_OK;
        draw_rounded_rect(fb, x, y, w, h, r, color, fill, sw);
        return ESP_OK;
    }

    /* ── ellipse ───────────────────────────────────────────────────── */
    if (strcmp(type_str, "ellipse") == 0) {
        cJSON *jx  = cJSON_GetObjectItem(el, "x");
        cJSON *jy  = cJSON_GetObjectItem(el, "y");
        cJSON *jrx = cJSON_GetObjectItem(el, "rx");
        cJSON *jry = cJSON_GetObjectItem(el, "ry");
        cJSON *jf  = cJSON_GetObjectItem(el, "fill");
        cJSON *jsw = cJSON_GetObjectItem(el, "sw");
        int cx = clamp_coord(jx  && cJSON_IsNumber(jx)  ? jx->valueint  : 0);
        int cy = clamp_coord(jy  && cJSON_IsNumber(jy)  ? jy->valueint  : 0);
        int rx = clamp_dim(jrx && cJSON_IsNumber(jrx) ? jrx->valueint : 0);
        int ry = clamp_dim(jry && cJSON_IsNumber(jry) ? jry->valueint : 0);
        int sw = clamp_stroke(jsw && cJSON_IsNumber(jsw) ? jsw->valueint : 1);
        bool fill = jf && cJSON_IsTrue(jf);
        draw_ellipse(fb, cx, cy, rx, ry, color, fill, sw);
        return ESP_OK;
    }

    /* ── line ──────────────────────────────────────────────────────── */
    if (strcmp(type_str, "line") == 0) {
        cJSON *jx1 = cJSON_GetObjectItem(el, "x1");
        cJSON *jy1 = cJSON_GetObjectItem(el, "y1");
        cJSON *jx2 = cJSON_GetObjectItem(el, "x2");
        cJSON *jy2 = cJSON_GetObjectItem(el, "y2");
        cJSON *jsw = cJSON_GetObjectItem(el, "sw");
        int x1 = clamp_coord(jx1 && cJSON_IsNumber(jx1) ? jx1->valueint : 0);
        int y1 = clamp_coord(jy1 && cJSON_IsNumber(jy1) ? jy1->valueint : 0);
        int x2 = clamp_coord(jx2 && cJSON_IsNumber(jx2) ? jx2->valueint : 0);
        int y2 = clamp_coord(jy2 && cJSON_IsNumber(jy2) ? jy2->valueint : 0);
        int sw = clamp_stroke(jsw && cJSON_IsNumber(jsw) ? jsw->valueint : 1);
        draw_line(fb, x1, y1, x2, y2, color, sw);
        return ESP_OK;
    }

    /* ── icon ──────────────────────────────────────────────────────── */
    if (strcmp(type_str, "icon") == 0) {
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(el, "name"));
        if (!name || name[0] == '\0') return ESP_OK;
        cJSON *jx = cJSON_GetObjectItem(el, "x");
        cJSON *jy = cJSON_GetObjectItem(el, "y");
        cJSON *js = cJSON_GetObjectItem(el, "scale");
        int x = clamp_coord(jx && cJSON_IsNumber(jx) ? jx->valueint : 0);
        int y = clamp_coord(jy && cJSON_IsNumber(jy) ? jy->valueint : 0);
        int scale = js && cJSON_IsNumber(js) ? js->valueint : 1;
        if (scale < 1) scale = 1;
        if (scale > 4) scale = 4;

        const uint8_t *bmp = canvas_find_builtin_icon(name);
        uint8_t user_bmp[32];
        if (!bmp) {
            esp_err_t err = canvas_board_read_user_icon(name, user_bmp);
            /* Old layouts may still refer to a deleted icon. A failed read
             * of an existing icon must not publish an incomplete frame. */
            if (err == ESP_ERR_NOT_FOUND) return ESP_OK;
            if (err != ESP_OK) return err;
            bmp = user_bmp;
        }

        return compose_canvas_icon(fb, el, bmp, x, y, scale, color);
    }

    /* ── image ─────────────────────────────────────────────────────── */
    if (strcmp(type_str, "image") == 0) {
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(el, "name"));
        if (!is_valid_name(name)) return ESP_OK;
        cJSON *jx  = cJSON_GetObjectItem(el, "x");
        cJSON *jy  = cJSON_GetObjectItem(el, "y");
        cJSON *jdw = cJSON_GetObjectItem(el, "dw");
        cJSON *jdh = cJSON_GetObjectItem(el, "dh");
        int x  = clamp_coord(jx  && cJSON_IsNumber(jx)  ? jx->valueint  : 0);
        int y  = clamp_coord(jy  && cJSON_IsNumber(jy)  ? jy->valueint  : 0);
        int dw = jdw && cJSON_IsNumber(jdw) ? jdw->valueint : 0;
        int dh = jdh && cJSON_IsNumber(jdh) ? jdh->valueint : 0;

        char path[128];
        snprintf(path, sizeof(path), "%s/%s.bin", CANVAS_IMAGES_DIR, name);
        if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
        FILE *f = fopen(path, "rb");
        if (!f) {
            esp_err_t result = errno == ENOENT ? ESP_OK : ESP_FAIL;
            layout_file_unlock();
            return result;
        }

        canvas_image_info_t image;
        esp_err_t result = ESP_ERR_INVALID_SIZE;
        if (canvas_image_read_info(f, &image)) {
            dw = clamp_dim(dw > 0 ? dw : (int)image.width);
            dh = clamp_dim(dh > 0 ? dh : (int)image.height);
            result = compose_canvas_image(fb, f, &image, el, x, y, dw, dh, color);
        }
        if (fclose(f) != 0 && result == ESP_OK) result = ESP_FAIL;
        layout_file_unlock();
        return result;
    }

    if (strcmp(type_str, "path") == 0) {
        if (fb_is_tone_ink(ink)) color = (fb_color_t)ink;
        /* pts 是 [[x0,y0],[x1,y1],...] 数组 */
        cJSON *jpts = cJSON_GetObjectItem(el, "pts");
        cJSON *jsw  = cJSON_GetObjectItem(el, "sw");
        int sw = clamp_stroke(jsw && cJSON_IsNumber(jsw) ? jsw->valueint : 1);
        if (!cJSON_IsArray(jpts)) return ESP_OK;
        int n = cJSON_GetArraySize(jpts);
        if (n < 2) return ESP_OK;
        for (int k = 0; k < n - 1; k++) {
            cJSON *p0 = cJSON_GetArrayItem(jpts, k);
            cJSON *p1 = cJSON_GetArrayItem(jpts, k + 1);
            if (!cJSON_IsArray(p0) || !cJSON_IsArray(p1)) continue;
            cJSON *x0j = cJSON_GetArrayItem(p0, 0), *y0j = cJSON_GetArrayItem(p0, 1);
            cJSON *x1j = cJSON_GetArrayItem(p1, 0), *y1j = cJSON_GetArrayItem(p1, 1);
            if (!x0j || !y0j || !x1j || !y1j) continue;
            if (!cJSON_IsNumber(x0j) || !cJSON_IsNumber(y0j) ||
                !cJSON_IsNumber(x1j) || !cJSON_IsNumber(y1j)) continue;
            int xa = clamp_coord(x0j->valueint);
            int ya = clamp_coord(y0j->valueint);
            int xb = clamp_coord(x1j->valueint);
            int yb = clamp_coord(y1j->valueint);
            draw_line(fb, xa, ya, xb, yb, color, sw);
        }
        return ESP_OK;
    }

    /* 未知类型忽略 */
    ESP_LOGW(TAG, "Unknown element type: %s", type_str);
    return ESP_OK;
}

/* ── 渲染全帧 ───────────────────────────────────────────────────────── */

static void do_render(unsigned epoch)
{
    /* 先确认布局文件存在并读取大小：避免无布局时白白占用 78KB 帧缓冲。 */
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) {
        ESP_LOGW(TAG, "Layout file busy, skip render");
        (void)display_policy_finish_epoch(epoch, ESP_ERR_TIMEOUT, true);
        return;
    }
    bool backup;
    esp_err_t backup_err = layout_file_exists(LAYOUT_TXN_PATH, &backup);
    if (backup_err != ESP_OK || backup) {
        layout_file_unlock();
        (void)display_policy_finish_epoch(epoch,
            backup_err == ESP_OK ? ESP_ERR_INVALID_STATE : backup_err, true);
        return;
    }
    FILE *f = fopen(LAYOUT_PATH, "r");
    if (!f) {
        layout_file_unlock();
        ESP_LOGW(TAG, "No layout file, nothing to render");
        (void)display_policy_finish_epoch(epoch, ESP_ERR_NOT_FOUND, true);
        return;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);
    if (sz <= 0 || sz > CANVAS_LAYOUT_MAX_BYTES) {
        fclose(f);
        layout_file_unlock();
        ESP_LOGE(TAG, "Layout file size invalid: %ld", sz);
        (void)display_policy_finish_epoch(epoch, ESP_ERR_INVALID_SIZE, true);
        return;
    }

    /* 关键：先分配最大的那块（帧缓冲，约 78KB），再去解析 JSON。
     * 这样 fb_create 拿到尽可能大的连续块，避免被 cJSON 节点先撑碎堆。 */
    fb_t *fb = fb_create_ui();
    if (!fb) {
        ESP_LOGE(TAG, "fb_create failed (free=%lu, largest=%lu)",
                 (unsigned long)esp_get_free_heap_size(),
                 (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        fclose(f);
        layout_file_unlock();
        (void)display_policy_finish_epoch(epoch, ESP_ERR_NO_MEM, true);
        return;
    }

    char *json_str = malloc((size_t)sz + 1);
    if (!json_str) {
        fclose(f);
        layout_file_unlock();
        fb_destroy(fb);
        ESP_LOGE(TAG, "malloc failed for layout (%ld bytes)", sz);
        (void)display_policy_finish_epoch(epoch, ESP_ERR_NO_MEM, true);
        return;
    }
    size_t nr = fread(json_str, 1, (size_t)sz, f);
    fclose(f);
    layout_file_unlock();
    json_str[nr] = '\0';
    if ((long)nr != sz) {
        ESP_LOGE(TAG, "Layout read incomplete: %zu/%ld", nr, sz);
        free(json_str);
        fb_destroy(fb);
        (void)display_policy_finish_epoch(epoch, ESP_FAIL, true);
        return;
    }

    /* 解析前后采样堆状态，便于区分「JSON 损坏」和「内存不足」 */
    size_t free_before = esp_get_free_heap_size();
    size_t lblk_before = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    cJSON *root = cJSON_Parse(json_str);
    if (!root) {
        const char *errp = cJSON_GetErrorPtr();
        long offset = (errp && errp >= json_str) ? (long)(errp - json_str) : -1;
        size_t free_after = esp_get_free_heap_size();
        size_t lblk_after = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
        ESP_LOGE(TAG, "JSON parse failed at offset %ld of %ld bytes; "
                      "heap free: %u→%u, largest: %u→%u",
                 offset, sz,
                 (unsigned)free_before, (unsigned)free_after,
                 (unsigned)lblk_before, (unsigned)lblk_after);
        /* 打印失败位置附近的内容（最多 64 字节），帮助判断文件损坏 */
        if (offset >= 0 && offset < sz) {
            long start = offset > 16 ? offset - 16 : 0;
            long end   = offset + 48 < sz ? offset + 48 : sz;
            char snippet[80];
            long m = end - start;
            if (m >= (long)sizeof(snippet)) m = sizeof(snippet) - 1;
            memcpy(snippet, json_str + start, (size_t)m);
            snippet[m] = '\0';
            for (long i = 0; i < m; i++) {
                if ((unsigned char)snippet[i] < 0x20) snippet[i] = '?';
            }
            ESP_LOGE(TAG, "  context: \"%s\"", snippet);
        }
        free(json_str);
        fb_destroy(fb);
        (void)display_policy_finish_epoch(epoch, ESP_ERR_INVALID_ARG, true);
        return;
    }
    free(json_str);
    if (!cJSON_IsArray(root)) {
        ESP_LOGE(TAG, "Layout root is not an array");
        cJSON_Delete(root);
        fb_destroy(fb);
        (void)display_policy_finish_epoch(epoch, ESP_ERR_INVALID_ARG, true);
        return;
    }

    esp_err_t image_result = ESP_OK;
    int n = cJSON_GetArraySize(root);
    ESP_LOGI(TAG, "Rendering %d elements", n);
    for (int i = 0; i < n; i++) {
        cJSON *el = cJSON_GetArrayItem(root, i);
        if (el && (image_result = render_element(fb, el)) != ESP_OK) break;
        vTaskDelay(1);
    }
    cJSON_Delete(root);
    if (image_result != ESP_OK) {
        ESP_LOGE(TAG, "Canvas image could not be rendered: %s", esp_err_to_name(image_result));
        fb_destroy(fb);
        (void)display_policy_finish_epoch(epoch, image_result, true);
        return;
    }

    if (!display_policy_epoch_is_current(epoch)) {
        fb_destroy(fb);
        ESP_LOGI(TAG, "skip stale canvas render");
        return;
    }

    esp_err_t err = epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FAST, epoch);
    if (err == ESP_OK && !display_policy_epoch_is_current(epoch)) {
        ESP_LOGI(TAG, "Canvas refresh completed but was superseded");
        return;
    }
    if (err == ESP_OK) {
        (void)display_policy_finish_epoch(epoch, ESP_OK, true);
        scheduler_notify_manual_show();
        ESP_LOGI(TAG, "Canvas rendered (%d elements)", n);
    } else {
        (void)display_policy_finish_epoch(epoch, err, true);
        ESP_LOGE(TAG, "epd_display_fb_free: %s", esp_err_to_name(err));
    }
}

/* ── 渲染任务 ───────────────────────────────────────────────────────── */

static void render_task(void *arg)
{
    unsigned epoch = (unsigned)(uintptr_t)arg;
    do_render(epoch);
    xSemaphoreGive(s_mutex);
    vTaskDelete(NULL);
}

/* ── 图片目录确保存在 ───────────────────────────────────────────────── */

static void ensure_images_dir(void)
{
    struct stat st;
    if (stat(CANVAS_IMAGES_DIR, &st) != 0)
        mkdir(CANVAS_IMAGES_DIR, 0755);
}

/* A reset between the two commit renames can leave only <name>.bin.bak.
 * Images are served after canvas initialization. Never replace a present
 * primary with an unverified backup. */
static void recover_image_files(void)
{
    DIR *dir = opendir(CANVAS_IMAGES_DIR);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        const char *file = entry->d_name;
        size_t len = strlen(file);
        if (len <= 8 || len - 8 > 16) continue;
        const char *suffix = file + len - 8;
        bool backup = strcmp(suffix, ".bin.bak") == 0;
        if (!backup && strcmp(suffix, ".bin.tmp") && strcmp(suffix, ".bin.mem")) continue;
        char name[17];
        memcpy(name, file, len - 8);
        name[len - 8] = 0;
        if (!is_valid_name(name)) continue;
        char primary[64], staged[72];
        snprintf(primary, sizeof(primary), "%s/%s.bin", CANVAS_IMAGES_DIR, name);
        snprintf(staged, sizeof(staged), "%s/%s%s", CANVAS_IMAGES_DIR, name, suffix);
        if (backup) {
            struct stat st;
            if (stat(primary, &st) != 0) {
                if (errno != ENOENT || rename(staged, primary) != 0)
                    ESP_LOGW(TAG, "Could not recover canvas image %s: errno=%d", name, errno);
                continue;
            }
            /* A published file was fully validated before the second rename.
             * Keep the backup for recovery if that primary is unreadable. */
            FILE *f = fopen(primary, "rb");
            if (!f) continue;
            canvas_image_info_t info;
            bool valid = canvas_image_read_info(f, &info);
            if (fclose(f) != 0 || !valid) continue;
        }
        if (remove(staged) != 0)
            ESP_LOGW(TAG, "Could not clear canvas image staging %s: errno=%d", name, errno);
    }
    closedir(dir);
}

static esp_err_t layout_file_exists(const char *path, bool *exists)
{
    struct stat st;
    if (stat(path, &st) == 0) {
        *exists = true;
        return ESP_OK;
    }
    int stat_error = errno;
    if (stat_error == ENOENT) {
        *exists = false;
        return ESP_OK;
    }
    ESP_LOGE(TAG, "Layout stat failed: %s errno=%d", path, stat_error);
    return ESP_FAIL;
}

static esp_err_t layout_validate_json(const char *json, size_t len)
{
    if (memchr(json, '\0', len)) return ESP_ERR_INVALID_ARG;
    const char *end = NULL;
    cJSON *probe = cJSON_ParseWithLengthOpts(json, len, &end, false);
    bool valid = cJSON_IsArray(probe);
    if (valid) {
        while (end < json + len && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n'))
            end++;
        valid = end == json + len;
    }
    cJSON_Delete(probe);
    return valid ? ESP_OK : ESP_ERR_INVALID_ARG;
}

static esp_err_t read_layout_file(const char *path, char **json, size_t *length)
{
    FILE *f = fopen(path, "r");
    if (!f) return ESP_FAIL;
    long size = -1;
    if (fseek(f, 0, SEEK_END) == 0)
        size = ftell(f);
    esp_err_t err = ESP_FAIL;
    char *buf = NULL;
    if (size > 0 && size <= CANVAS_LAYOUT_MAX_BYTES && fseek(f, 0, SEEK_SET) == 0) {
        buf = malloc((size_t)size + 1);
        if (!buf) {
            err = ESP_ERR_NO_MEM;
        } else if (fread(buf, 1, (size_t)size, f) == (size_t)size && !ferror(f)) {
            buf[size] = '\0';
            err = layout_validate_json(buf, (size_t)size);
        }
    } else if (size == 0 || size > CANVAS_LAYOUT_MAX_BYTES) {
        err = ESP_ERR_INVALID_SIZE;
    }
    if (fclose(f) != 0) err = ESP_FAIL;
    if (err != ESP_OK) {
        free(buf);
        return err;
    }
    if (json) {
        *json = buf;
        *length = (size_t)size;
    } else {
        free(buf);
    }
    return ESP_OK;
}

static esp_err_t move_layout_backup_locked(const char *backup_path)
{
    if (unlink(LAYOUT_PATH) != 0 && errno != ENOENT) {
        ESP_LOGE(TAG, "Failed to remove incomplete layout: errno=%d", errno);
        return ESP_FAIL;
    }
    if (rename(backup_path, LAYOUT_PATH) != 0) {
        ESP_LOGE(TAG, "Failed to restore canvas layout backup: errno=%d", errno);
        return ESP_FAIL;
    }
    ESP_LOGW(TAG, "Restored canvas layout from backup");
    return ESP_OK;
}

static esp_err_t restore_valid_layout_backup_locked(const char *backup_path)
{
    esp_err_t err = read_layout_file(backup_path, NULL, NULL);
    return err == ESP_OK ? move_layout_backup_locked(backup_path) : err;
}

static esp_err_t recover_layout_locked(void)
{
    bool pending;
    esp_err_t err = layout_file_exists(LAYOUT_TXN_PATH, &pending);
    if (err != ESP_OK) return err;

    /* A .txn belongs to the current write and must be resolved first. A
     * legacy .bak could remain after the old firmware acknowledged a save. */
    if (pending) {
        err = restore_valid_layout_backup_locked(LAYOUT_TXN_PATH);
        if (err != ESP_OK) return err;
    }

    bool primary;
    err = layout_file_exists(LAYOUT_PATH, &primary);
    if (err != ESP_OK) return err;
    if (primary) {
        err = read_layout_file(LAYOUT_PATH, NULL, NULL);
        if (err == ESP_OK) {
            if (unlink(LAYOUT_BAK_PATH) != 0 && errno != ENOENT)
                ESP_LOGW(TAG, "Legacy canvas backup retained: errno=%d", errno);
            return ESP_OK;
        }
        if (err != ESP_ERR_INVALID_ARG && err != ESP_ERR_INVALID_SIZE)
            return err; /* A read error does not prove corruption. */
    }

    bool legacy;
    esp_err_t legacy_err = layout_file_exists(LAYOUT_BAK_PATH, &legacy);
    if (legacy_err != ESP_OK) return legacy_err;
    return legacy ? restore_valid_layout_backup_locked(LAYOUT_BAK_PATH) : err;
}

static esp_err_t restore_layout_backup_if_needed(void)
{
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    esp_err_t err = recover_layout_locked();
    layout_file_unlock();
    return err;
}

/* ── 图片管理 ───────────────────────────────────────────────────────── */

/* Append one complete JSON name, reserving the closing bracket and NUL. */
static bool append_resource_name(char *buf, size_t size, size_t *pos, const char *name)
{
    size_t n = strlen(name), separator = *pos > 1 ? 1 : 0;
    if (*pos >= size || n > size - *pos || size - *pos - n < separator + 4) return false;
    if (separator) buf[(*pos)++] = ',';
    buf[(*pos)++] = '"';
    memcpy(buf + *pos, name, n); *pos += n;
    buf[(*pos)++] = '"';
    return true;
}

static esp_err_t list_resource_names(const char *directory, char *buf, size_t size)
{
    if (!buf || size < 4) return ESP_ERR_INVALID_ARG;
    size_t pos = 1; buf[0] = '[';
    DIR *d = opendir(directory);
    if (d) {
        struct dirent *entry;
        while ((entry = readdir(d)) != NULL) {
            size_t n = strlen(entry->d_name);
            if (n < 5 || strcmp(entry->d_name + n - 4, ".bin") != 0 || n - 4 >= 64) continue;
            char name[64]; memcpy(name, entry->d_name, n - 4); name[n - 4] = 0;
            if (!is_valid_name(name)) continue;
            if (!append_resource_name(buf, size, &pos, name)) break;
        }
        closedir(d);
    }
    buf[pos++] = ']'; buf[pos] = 0;
    return ESP_OK;
}

esp_err_t canvas_board_list_images(char *buf, size_t buf_len)
{
    return list_resource_names(CANVAS_IMAGES_DIR, buf, buf_len);
}

esp_err_t canvas_board_commit_image_file(const char *temp, const char *path, const char *backup)
{
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    bool ok = http_receive_commit_file(temp, path, backup);
    layout_file_unlock();
    return ok ? ESP_OK : ESP_FAIL;
}

esp_err_t canvas_board_save_image(const char *name, const uint8_t *data, size_t len)
{
    if (!name || !data) return ESP_ERR_INVALID_ARG;
    if (!is_valid_name(name) || strlen(name) > 16) return ESP_ERR_INVALID_ARG;
    if (len < 5 || len > CANVAS_IMAGE_MAX_BYTES) return ESP_ERR_INVALID_SIZE;
    ensure_images_dir();
    char path[128], temp[160], backup[160];
    snprintf(path, sizeof(path), "%s/%s.bin", CANVAS_IMAGES_DIR, name);
    snprintf(temp, sizeof(temp), "%s.mem", path);
    snprintf(backup, sizeof(backup), "%s.bak", path);
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    esp_err_t err = ESP_FAIL;
    FILE *f = fopen(temp, "w+b");
    if (f) {
        canvas_image_info_t info;
        if (fwrite(data, 1, len, f) == len && fflush(f) == 0)
            err = canvas_image_read_info(f, &info) ? ESP_OK : ESP_ERR_INVALID_ARG;
        if (fclose(f) != 0) err = ESP_FAIL;
        if (err == ESP_OK && !http_receive_commit_file(temp, path, backup)) err = ESP_FAIL;
        if (err != ESP_OK) (void)remove(temp);
    }
    layout_file_unlock();
    return err;
}

esp_err_t canvas_board_get_image_data(const char *name, uint8_t *buf, size_t buf_len, size_t *out_len)
{
    if (!out_len) return ESP_ERR_INVALID_ARG;
    *out_len = 0;
    if (!buf || !is_valid_name(name)) return ESP_ERR_INVALID_ARG;
    char path[128];
    snprintf(path, sizeof(path), "%s/%s.bin", CANVAS_IMAGES_DIR, name);
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    FILE *f = fopen(path, "rb");
    esp_err_t result = ESP_FAIL;
    if (f) {
        long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
        if (size >= 0 && (size_t)size > buf_len)
            result = ESP_ERR_INVALID_SIZE;
        else if (size > 0 && !fseek(f, 0, SEEK_SET) && fread(buf, 1, size, f) == (size_t)size)
            result = ESP_OK;
        if (fclose(f) != 0) result = ESP_FAIL;
        if (result == ESP_OK) *out_len = (size_t)size;
    }
    layout_file_unlock();
    return result;
}

esp_err_t canvas_board_delete_image(const char *name)
{
    if (!name) return ESP_ERR_INVALID_ARG;
    if (!is_valid_name(name)) return ESP_ERR_INVALID_ARG;
    char path[128];
    snprintf(path, sizeof(path), "%s/%s.bin", CANVAS_IMAGES_DIR, name);
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    esp_err_t result = remove(path) == 0 ? ESP_OK : ESP_FAIL;
    layout_file_unlock();
    return result;
}

static void ensure_icons_dir(void)
{
    struct stat st;
    if (stat(CANVAS_ICONS_DIR, &st) != 0) {
        mkdir(CANVAS_ICONS_DIR, 0755);
    }
}

static void recover_user_icons(void)
{
    DIR *dir = opendir(CANVAS_ICONS_DIR);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        const char *file = entry->d_name;
        size_t len = strlen(file);
        if (len <= 4 || len > 36) continue;
        const char *ext = file + len - 4;
        if (strcmp(ext, ".bak") && strcmp(ext, ".tmp")) continue;
        char name[33], staged[128], primary[128];
        memcpy(name, file, len - 4);
        name[len - 4] = 0;
        if (!is_valid_name(name)) continue;
        snprintf(staged, sizeof(staged), "%s/%s%s", CANVAS_ICONS_DIR, name, ext);
        if (!strcmp(ext, ".tmp")) { (void)remove(staged); continue; }
        snprintf(primary, sizeof(primary), "%s/%s.bin", CANVAS_ICONS_DIR, name);
        if (recover_icon_locked(primary, staged) != ESP_OK)
            ESP_LOGW(TAG, "Could not recover icon %s", name);
    }
    closedir(dir);
}

/* ── 公开 API ───────────────────────────────────────────────────────── */

esp_err_t canvas_board_init(void)
{
    if (!spiffs_mount_is_mounted()) return ESP_ERR_INVALID_STATE;
    s_mutex = xSemaphoreCreateBinary();
    if (!s_mutex) return ESP_ERR_NO_MEM;
    xSemaphoreGive(s_mutex);
    ensure_icons_dir();
    recover_user_icons();
    ensure_images_dir();
    recover_image_files();
    esp_err_t err = restore_layout_backup_if_needed();
    if (err != ESP_OK) {
        vSemaphoreDelete(s_mutex);
        s_mutex = NULL;
    }
    return err;
}

esp_err_t canvas_board_get_layout(char *buf, size_t buf_len)
{
    if (!buf || buf_len == 0) return ESP_ERR_INVALID_ARG;
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    bool backup;
    esp_err_t err = layout_file_exists(LAYOUT_TXN_PATH, &backup);
    if (err != ESP_OK || backup) {
        buf[0] = '\0';
        layout_file_unlock();
        return err == ESP_OK ? ESP_ERR_INVALID_STATE : err;
    }
    FILE *f = fopen(LAYOUT_PATH, "r");
    if (!f) {
        int open_error = errno;
        if (open_error == ENOENT)
            err = layout_file_exists(LAYOUT_BAK_PATH, &backup);
        layout_file_unlock();
        if (open_error != ENOENT) {
            buf[0] = '\0';
            ESP_LOGE(TAG, "Layout open failed: errno=%d", open_error);
            return ESP_FAIL;
        }
        if (err != ESP_OK || backup) {
            buf[0] = '\0';
            return err == ESP_OK ? ESP_ERR_INVALID_STATE : err;
        }
        strncpy(buf, "[]", buf_len - 1);
        buf[buf_len - 1] = '\0';
        return ESP_OK;
    }
    size_t r = fread(buf, 1, buf_len - 1, f);
    bool read_failed = ferror(f) != 0;
    bool too_long = !read_failed && r == buf_len - 1 && fgetc(f) != EOF;
    read_failed = read_failed || ferror(f) != 0;
    bool close_failed = fclose(f) != 0;
    layout_file_unlock();
    if (read_failed || close_failed) {
        buf[0] = '\0';
        ESP_LOGE(TAG, "Layout read failed: read_error=%d close_error=%d",
                 read_failed, close_failed);
        return ESP_FAIL;
    }
    if (too_long) {
        buf[0] = '\0';
        return ESP_ERR_INVALID_SIZE;
    }
    buf[r] = '\0';
    return ESP_OK;
}

/* SPIFFS on the target does not reliably rename the upload to the primary
 * path, so write the validated bytes directly after securing the old layout.
 * Successful backup removal marks the write committed. */
static esp_err_t replace_layout_locked(const char *json, size_t len)
{
    bool backup, had_old;
    esp_err_t err = layout_file_exists(LAYOUT_TXN_PATH, &backup);
    if (err != ESP_OK || backup) return err == ESP_OK ? ESP_ERR_INVALID_STATE : err;

    err = layout_file_exists(LAYOUT_PATH, &had_old);
    if (err != ESP_OK) return err;
    if (!had_old) {
        err = layout_file_exists(LAYOUT_BAK_PATH, &backup);
        if (err != ESP_OK || backup) return err == ESP_OK ? ESP_ERR_INVALID_STATE : err;
    }
    if (had_old && rename(LAYOUT_PATH, LAYOUT_TXN_PATH) != 0) {
        ESP_LOGE(TAG, "Layout backup failed: errno=%d", errno);
        return ESP_FAIL;
    }

    err = write_layout_bytes(LAYOUT_PATH, json, len);
    if (err != ESP_OK) {
        if (had_old) {
            /* The original has already been saved. If rollback cannot finish,
             * retain the backup as a marker for initialization recovery. */
            (void)move_layout_backup_locked(LAYOUT_TXN_PATH);
        } else if (unlink(LAYOUT_PATH) != 0 && errno != ENOENT) {
            ESP_LOGE(TAG, "Failed to remove incomplete layout: errno=%d", errno);
        }
        return err;
    }
    if (had_old && unlink(LAYOUT_TXN_PATH) != 0) {
        ESP_LOGE(TAG, "Layout commit could not clear backup: errno=%d", errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t canvas_board_set_layout(const char *json, size_t len)
{
    if (!json) return ESP_ERR_INVALID_ARG;
    if (len == 0) len = strlen(json);
    if (len > CANVAS_LAYOUT_MAX_BYTES) return ESP_ERR_INVALID_SIZE;

    esp_err_t err = layout_validate_json(json, len);
    if (err != ESP_OK) return err;

    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    err = replace_layout_locked(json, len);
    layout_file_unlock();
    return err;
}

esp_err_t canvas_board_commit_layout_from_file(const char *tmp_path)
{
    if (!tmp_path || !strcmp(tmp_path, LAYOUT_PATH) ||
        !strcmp(tmp_path, LAYOUT_BAK_PATH) || !strcmp(tmp_path, LAYOUT_TXN_PATH))
        return ESP_ERR_INVALID_ARG;

    char *json;
    size_t length;
    esp_err_t err = read_layout_file(tmp_path, &json, &length);
    if (err == ESP_OK) {
        if (layout_file_lock(pdMS_TO_TICKS(5000))) {
            err = replace_layout_locked(json, length);
            layout_file_unlock();
        } else {
            err = ESP_ERR_TIMEOUT;
        }
        free(json);
    }
    unlink(tmp_path);
    return err;
}

esp_err_t canvas_board_show_queued(unsigned *out_epoch)
{
    if (out_epoch)
        *out_epoch = 0;
    if (!s_mutex) return ESP_ERR_INVALID_STATE;
    if (!epd_is_ready()) {
        ESP_LOGW(TAG, "EPD not ready");
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_mutex, 0) != pdTRUE) {
        ESP_LOGW(TAG, "render already in progress");
        return ESP_ERR_INVALID_STATE;
    }
    unsigned epoch = display_policy_begin_manual_display_mode(EPD_REFRESH_FAST);
    if (out_epoch)
        *out_epoch = epoch;
    if (xTaskCreate(render_task, "canvas_render", 8192,
                    (void *)(uintptr_t)epoch, 5, NULL) != pdPASS) {
        xSemaphoreGive(s_mutex);
        (void)display_policy_finish_epoch(epoch, ESP_ERR_NO_MEM, true);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t canvas_board_show(void)
{
    return canvas_board_show_queued(NULL);
}

display_result_t canvas_board_wait_result(unsigned epoch)
{
    return display_policy_wait_result(epoch);
}

void canvas_board_wait_idle(void)
{
    if (!s_mutex) return;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    xSemaphoreGive(s_mutex);
}

/* ── 图标管理 ───────────────────────────────────────────────────────── */

esp_err_t canvas_board_list_builtin_icons(char *buf, size_t buf_len)
{
    if (!buf || buf_len < 4) return ESP_ERR_INVALID_ARG;
    size_t pos = 1; buf[0] = '[';
    for (int i = 0; i < CANVAS_BUILTIN_ICON_COUNT; i++) {
        if (!append_resource_name(buf, buf_len, &pos, CANVAS_BUILTIN_ICONS[i].name)) break;
    }
    buf[pos++] = ']'; buf[pos] = 0;
    return ESP_OK;
}

esp_err_t canvas_board_list_user_icons(char *buf, size_t buf_len)
{
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    esp_err_t err = list_resource_names(CANVAS_ICONS_DIR, buf, buf_len);
    layout_file_unlock();
    return err;
}

esp_err_t canvas_board_save_user_icon(const char *name, const uint8_t *data, size_t len)
{
    if (!data || !is_valid_name(name) || strlen(name) > 32) return ESP_ERR_INVALID_ARG;
    if (len != 32) return ESP_ERR_INVALID_SIZE;
    char path[128], temp[128], backup[128];
    snprintf(path, sizeof(path), "%s/%s.bin", CANVAS_ICONS_DIR, name);
    snprintf(temp, sizeof(temp), "%s/%s.tmp", CANVAS_ICONS_DIR, name);
    snprintf(backup, sizeof(backup), "%s/%s.bak", CANVAS_ICONS_DIR, name);

    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    ensure_icons_dir();
    esp_err_t err = recover_icon_locked(path, backup);
    if (err == ESP_OK) {
        FILE *f = fopen(temp, "wb");
        err = ESP_FAIL;
        if (f) {
            bool written = fwrite(data, 1, len, f) == len && !ferror(f);
            if (fclose(f) == 0 && written && http_receive_commit_file(temp, path, backup))
                err = ESP_OK;
            if (err != ESP_OK) (void)remove(temp);
        }
    }
    layout_file_unlock();
    return err;
}

esp_err_t canvas_board_delete_user_icon(const char *name)
{
    if (!is_valid_name(name) || strlen(name) > 32) return ESP_ERR_INVALID_ARG;
    char path[128], backup[128];
    snprintf(path, sizeof(path), "%s/%s.bin", CANVAS_ICONS_DIR, name);
    snprintf(backup, sizeof(backup), "%s/%s.bak", CANVAS_ICONS_DIR, name);
    if (!layout_file_lock(pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    esp_err_t err = recover_icon_locked(path, backup);
    if (err == ESP_OK && remove(path) != 0) err = ESP_FAIL;
    layout_file_unlock();
    return err;
}
