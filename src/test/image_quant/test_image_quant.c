#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Include the whole production file, including its static quantizers. */
#include "../../main/image_convert.c"

static epd_panel_t panel;
static int width = 400, height = 300;
static bool accent_red = true, accent_yellow = true;
static size_t fail_size;
static bool fail_frame;
static bool change_panel_on_alloc;
static unsigned failed_allocs, fs_allocs;
static char logs[16384];
static size_t log_len;

epd_panel_t epd_get_panel(void) { return panel; }
int epd_width(void) { return width; }
int epd_height(void) { return height; }
bool epd_has_red(void) { return accent_red; }
bool epd_has_yellow(void) { return accent_yellow; }
static bool jd37_sample_verified;
bool epd_supports_jd37_tone16(epd_panel_t id) { return jd37_sample_verified && id == 37 && panel == id; }

void host_log(const char *tag, const char *fmt, ...)
{
    (void)tag;
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(logs + log_len, sizeof(logs) - log_len, fmt, args);
    va_end(args);
    if (n > 0 && (size_t)n < sizeof(logs) - log_len) log_len += (size_t)n;
}

void *heap_caps_malloc(size_t size, unsigned caps)
{
    (void)caps;
    if (change_panel_on_alloc) { panel=53; change_panel_on_alloc=false; }
    if (size == ((size_t)width + 2) * sizeof(fs_err_t)) fs_allocs++;
    if (fail_size && size == fail_size) { failed_allocs++; return NULL; }
    return malloc(size);
}

typedef struct { uint8_t *p[6]; size_t bytes; } planes_t;

static planes_t make_planes(int w, int h)
{
    planes_t out = { .bytes = (size_t)(w / 8) * h };
    for (int i = 0; i < 6; i++) {
        out.p[i] = malloc(out.bytes);
        assert(out.p[i]);
        memset(out.p[i], i ? 0 : 255, out.bytes);
    }
    return out;
}

static void free_planes(planes_t *p)
{ for (int i = 0; i < 6; i++) free(p->p[i]); }

/* Host allocation only; PNG decoding and framebuffer packing remain production code. */
fb_t *fb_create(void)
{
    if (fail_frame) return NULL;
    fb_t *fb = calloc(1,sizeof(*fb));
    if (!fb) return NULL;
    fb->width = width; fb->height = height;
    fb->row_bytes = width/8; fb->plane_bytes = fb->row_bytes*height;
    uint8_t **planes[] = {&fb->black,&fb->red,&fb->yellow,&fb->blue,&fb->green,&fb->orange};
    bool present[] = {true,accent_red,accent_yellow,image_panel_is_e6_6c(),image_panel_is_e6_6c(),epd_panel_has_seven_color(panel)};
    for (int i = 0; i < 6; ++i) if (present[i]) {
        *planes[i] = malloc(fb->plane_bytes);
        if (!*planes[i]) { fb_destroy(fb); return NULL; }
        memset(*planes[i],i ? 0 : 255,fb->plane_bytes);
    }
    return fb;
}

void fb_destroy(fb_t *fb)
{
    if (!fb) return;
    free(fb->photo_gray16);
    free(fb->photo_bwr);
    free(fb->jd37_tone16);
    free(fb->black); free(fb->red); free(fb->yellow); free(fb->blue); free(fb->green); free(fb->orange); free(fb);
}

static void valid_planes(const planes_t *p)
{
    for (size_t j = 0; j < p->bytes; j++) {
        unsigned colors = 0;
        for (int i = 1; i < 6; i++) {
            assert(!(colors & p->p[i][j]));
            assert(!(p->p[i][j] & (uint8_t)~p->p[0][j]));
            colors |= p->p[i][j];
        }
    }
}

static planes_t quantize(const uint8_t *rgb, int w, int h, bool bayer)
{
    planes_t out = make_planes(w, h);
    fs_err_t *ec = calloc((size_t)w + 2, sizeof(*ec));
    fs_err_t *en = calloc((size_t)w + 2, sizeof(*en));
    assert(ec && en);
    const image_quant_profile_t *q = image_quant_profile_current();
    bool e6 = image_panel_is_e6_6c();
    for (int y = 0; y < h; y++) {
        const uint8_t *row = rgb + (size_t)y * w * 3;
        memset(en, 0, ((size_t)w + 2) * sizeof(*en));
        if (epd_panel_has_seven_color(panel)) {
            if (!bayer) ac073_fs_row(row,ec,en,out.p,y,w);
            else for(int x=0;x<w;++x) ac073_low_memory_pixel(out.p,x,y,w,row[x*3],row[x*3+1],row[x*3+2]);
        } else if (bayer) {
            for (int x = 0; x < w; x++)
                dither_pixel_bayer(out.p[0], out.p[1], out.p[2], out.p[3], out.p[4],
                    x, y, w, row[x*3], row[x*3+1], row[x*3+2],
                    accent_red, accent_yellow, e6, e6, q);
        } else if (e6) {
            e6_37_fs_dither_row(row, ec, en, out.p[0], out.p[1], out.p[2],
                                out.p[3], out.p[4], y, w);
        } else if (!bayer && (panel == EPD_PANEL_REF_JD79665_75_BWRY ||
                             panel == EPD_PANEL_REF_JD79668_42_BWRY ||
                             panel == EPD_PANEL_REF_SSD2677_97_BWRY)) {
            four_color_perceptual_fs_row(row, ec, en, out.p[0], out.p[1],
                                         out.p[2], y, w, q);
        } else {
            fs_dither_row(row, ec, en, out.p[0], out.p[1], out.p[2],
                            y, w, accent_red, accent_yellow, q);
        }
        fs_err_t *tmp = ec; ec = en; en = tmp;
    }
    valid_planes(&out);
    free(ec); free(en);
    return out;
}

static uint64_t fingerprint(const planes_t *p)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (int i = 0; i < (epd_panel_has_seven_color(panel) ? 6 : 5); i++)
        for (size_t j = 0; j < p->bytes; j++) {
            hash ^= p->p[i][j];
            hash *= UINT64_C(1099511628211);
        }
    return hash;
}

static uint8_t *mixed_image(int w, int h)
{
    uint8_t *rgb = malloc((size_t)w * h * 3);
    assert(rgb);
    uint32_t state = 0x79665;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t *p = rgb + ((size_t)y * w + x) * 3;
            for (int c = 0; c < 3; c++) {
                state = state * 1664525u + 1013904223u;
                p[c] = (uint8_t)(state >> 24);
            }
            if (y < h / 4) memset(p, x * 255 / (w - 1), 3);
            else if (y < h / 2) { p[0] = 255; p[1] = (x & 1) ? 255 : 0; p[2] = 0; }
            if (x == 0 || y == 0 || x == w-1 || y == h-1) memset(p, 0, 3);
        }
    return rgb;
}

static int pixel_color(const planes_t *p, int w, int x, int y)
{
    size_t pos = (size_t)y * (w / 8) + (x >> 3);
    uint8_t bit = 0x80u >> (x & 7);
    if (!(p->p[0][pos] & bit)) return 0;
    for (int i = 1; i < 6; i++) if (p->p[i][pos] & bit) return i + 1;
    return 1;
}

static unsigned white_pixels(const planes_t *p)
{
    unsigned n = 0;
    for (size_t i = 0; i < p->bytes; i++) {
        for (int c = 1; c < 5; c++) assert(p->p[c][i] == 0);
        n += (unsigned)__builtin_popcount(p->p[0][i]);
    }
    return n;
}

static void same_planes(const planes_t *a, const planes_t *b)
{
    assert(a->bytes == b->bytes);
    for (int i = 0; i < 6; i++) assert(!memcmp(a->p[i], b->p[i], a->bytes));
}

static void test_legacy(void)
{
    uint8_t *rgb = mixed_image(400, 300);
    /* Recorded from the current production quantizer, all five planes in
       B/R/Y/blue/green order. E6 includes solid-color anchoring. */
    const uint64_t golden[2][2] = {
        { UINT64_C(0xd8c274c422e73aa5), UINT64_C(0x3fb2ba03812418a5) },
        { UINT64_C(0xe181e0d56f698de8), UINT64_C(0x342923d0f10c46a8) }
    };
    for (int id = 0; id < EPD_PANEL_COUNT; id++) {
        if (id == 34 || id == 37 || id == 44 || epd_panel_has_seven_color(id) || epd_panel_uses_el073tf1_encoding(id)) continue;
        panel = (epd_panel_t)id;
        assert(image_quant_profile_current() == &s_quant_default);
        assert(image_quant_profile_current()->neutral_chroma_threshold == 0);
        for (int mode = 0; mode < 2; mode++) {
            planes_t p = quantize(rgb, 400, 300, mode);
            assert(fingerprint(&p) == golden[image_panel_is_e6_6c()][mode]);
            free_planes(&p);
        }
    }
    /* Same 400x300 geometry and color capabilities do not select ID37. */
    panel = EPD_PANEL_REF_JD79668_42_BWRY;
    planes_t improved = quantize(rgb, 400, 300, false);
    assert(fingerprint(&improved) != golden[0][0]);
    free_planes(&improved);
    free(rgb);
    puts("PASS: other panel IDs retain baseline; E6 anchored FS/Bayer fingerprints passed");
}

static void test_e6_solid_colors(void)
{
    enum { W = 64, H = 32 };
    const uint8_t colors[6][3] = {
        {  17,  17,  17 }, { 245, 245, 245 }, { 196,  36,  28 },
        { 255, 232,   0 }, {  20,  80, 185 }, {  40, 150,  90 },
    };
    panel = EPD_PANEL_E6_GDEH037E01_480X720;
    width = W;
    height = H;
    accent_red = true;
    accent_yellow = true;
    uint8_t *rgb = malloc((size_t)W * H * 3);
    assert(rgb);
    for (int c = 0; c < 6; c++) {
        for (int i = 0; i < W * H; i++)
            memcpy(rgb + (size_t)i * 3, colors[c], 3);
        planes_t p = quantize(rgb, W, H, false);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++)
                assert(pixel_color(&p, W, x, y) == c);
        free_planes(&p);
    }
    free(rgb);
    puts("PASS: ID49 E6 solid color patches remain single-color");
}

static void test_profile(int id)
{
    panel = (epd_panel_t)id;
    const image_quant_profile_t *q = image_quant_profile_current();
    assert(q == (id == 34 ? &s_quant_jd79665_75 : &s_quant_jd79668_42));
    assert(q->bw_luma_threshold == 104);
    assert(q->fs_error_gain_q8 == (id == 34 ? 192 : 256));
    assert(q->red_gain_q8 == (id == 34 ? 280 : 256));
    assert(q->yellow_gain_q8 == (id == 34 ? 288 : 256));
    assert(q->neutral_chroma_threshold == 20);
    assert(q->neutral_luma_threshold == 128);
    assert(q->neutral_fs_error_gain_q8 == 256);
    assert(image_quant_source_is_neutral(120, 100, 100, q));
    assert(!image_quant_source_is_neutral(121, 100, 100, q));
    log_len = 0; logs[0] = 0;
    image_quant_log_profile("host", q);
    assert(strstr(logs, id == 34 ? "JD79665 ID34 7.5" : "JD79668 ID37 4.2"));
    assert(strstr(logs, "simulated gray (B/W dots, not native grayscale)"));
    assert(strstr(logs, "source chroma<=20 neutral bw=128 serpentine fs=256/256, exact B/W preserved; perceptual floor=24"));

    const uint8_t samples[4][3] = { {127,127,127}, {128,128,128}, {120,100,100}, {121,100,100} };
    for (int i = 0; i < 4; i++) {
        uint8_t row[24];
        memset(row, 255, sizeof(row));
        memcpy(row, samples[i], 3);
        planes_t p = quantize(row, 8, 1, false);
        int actual = pixel_color(&p, 8, 0, 0);
        assert(actual < 2);
        free_planes(&p);
    }
}

static void test_gray_patches(void)
{
    enum { W = 256, H = 128 };
    uint8_t *rgb = malloc(W * H * 3);
    assert(rgb);
    for (int mode = 0; mode < 2; mode++) {
        unsigned previous = 0;
        double worst = 0;
        for (int gray = 0; gray < 256; gray++) {
            memset(rgb, gray, W * H * 3);
            planes_t p = quantize(rgb, W, H, mode);
            unsigned count = white_pixels(&p);
            double simulated_luma = 255.0 * count / (W * H);
            double error = simulated_luma - gray;
            if (error < 0) error = -error;
            if (error > worst) worst = error;
            if (count < previous || error > 3.0)
                fprintf(stderr, "ID%d mode%d gray%d white%u previous%u luma%.3f\n",
                        panel, mode, gray, count, previous, simulated_luma);
            assert(count >= previous);
            assert(error <= ((panel == EPD_PANEL_REF_JD79665_75_BWRY ||
                              panel == EPD_PANEL_REF_JD79668_42_BWRY) ? 5.0 : 3.0));
            if (gray == 0) assert(count == 0);
            if (gray == 255) assert(count == W * H);
            previous = count;
            free_planes(&p);
        }
        printf("PASS: ID%d %s all 256 gray levels monotonic, max luminance error %.3f/255\n",
               panel, mode ? "Bayer" : "FS", worst);
    }
    free(rgb);
}

static void test_diffusion_and_endpoints(void)
{
    const image_quant_profile_t *q = image_quant_profile_current();
    for (int y = 0; y < 2; y++) {
        uint8_t rgb[8 * 3];
        memset(rgb, 255, sizeof(rgb));
        memset(rgb + 3 * 3, 100, 3);
        fs_err_t ec[10] = {0}, en[10] = {0};
        planes_t p = make_planes(8, 2);
        fs_dither_row(rgb, ec, en, p.p[0], p.p[1], p.p[2], y, 8, true, true, q);
        int dir = y ? -1 : 1;
        assert(pixel_color(&p, 8, 3, y) == 0);
        assert(ec[4 + dir].r == 700);
        assert(en[4 - dir].r == 300);
        assert(en[4].r == 500);
        assert(en[4 + dir].r == 100);
        free_planes(&p);
    }
    for (int mode = 0; mode < 2; mode++) {
        uint8_t rgb[8 * 3];
        fs_err_t ec[10] = {0}, en[10] = {0};
        planes_t p = make_planes(8, 2);
        memset(p.p[1], 255, p.bytes);
        memset(p.p[2], 255, p.bytes);
        for (int x = 0; x < 8; x++) {
            memset(rgb + 3*x, (x & 1) ? 255 : 0, 3);
            ec[x+1].r = (x & 1) ? -4080 : 4080;
            ec[x+1].g = 30000; ec[x+1].b = -30000;
        }
        for (int y = 0; y < 2; y++) {
            if (mode) {
                for (int x = 0; x < 8; x++)
                    dither_pixel_bayer(p.p[0], p.p[1], p.p[2], NULL, NULL, x, y, 8,
                        rgb[x*3], rgb[x*3+1], rgb[x*3+2], true, true, false, false, q);
            } else {
                fs_dither_row(rgb, ec, en, p.p[0], p.p[1], p.p[2], y, 8, true, true, q);
            }
            for (int x = 0; x < 8; x++) assert(pixel_color(&p, 8, x, y) == (x & 1));
        }
        valid_planes(&p);
        for (int x = 0; x < 10; x++) assert(en[x].r == 0);
        free_planes(&p);
    }
    /* Strong incoming error cannot change source neutral classification. */
    uint8_t rgb[8 * 3];
    fs_err_t ec[10] = {0}, en[10] = {0};
    planes_t p = make_planes(8, 1);
    for (int x = 0; x < 8; x++) {
        rgb[x*3] = 120; rgb[x*3+1] = 100; rgb[x*3+2] = 100;
        ec[x+1].r = 1000; ec[x+1].g = -1000; ec[x+1].b = -1000;
    }
    fs_dither_row(rgb, ec, en, p.p[0], p.p[1], p.p[2], 0, 8, true, true, q);
    for (int x = 0; x < 8; x++) assert(pixel_color(&p, 8, x, 0) < 2);
    free_planes(&p);
    printf("PASS: ID%d mirrored 7/3/5/1 full gain, source chroma gate, exact endpoints\n", panel);
}

static uint8_t *border_and_color_image(int w, int h)
{
    uint8_t *rgb = mixed_image(w, h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t *p = rgb + ((size_t)y * w + x) * 3;
            int gray = 20 + x * 215 / (w - 1);
            switch (x % 4) {
            case 0: p[0] = 255; p[1] = p[2] = 0; break;
            case 2: p[0] = p[1] = 255; p[2] = 0; break;
            default: p[0] = gray + 10; p[1] = gray; p[2] = gray - 10; break;
            }
            if (x == 0 || y == 0 || x == w-1 || y == h-1) memset(p, 0, 3);
            else if (x == 1 || y == 1 || x == w-2 || y == h-2) memset(p, 255, 3);
        }
    return rgb;
}

static void test_borders_and_colors(void)
{
    enum { W = 256, H = 64 };
    uint8_t *rgb = border_and_color_image(W, H);
    for (int mode = 0; mode < 2; mode++) {
        planes_t p = quantize(rgb, W, H, mode);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const uint8_t *src = rgb + (y * W + x) * 3;
                int color = pixel_color(&p, W, x, y);
                if (image_quant_source_is_neutral(src[0], src[1], src[2], image_quant_profile_current())) {
                    assert(color < 2);
                    if (src[0] == 0) assert(color == 0);
                    if (src[0] == 255) assert(color == 1);
                } else if (src[1] == 0) assert(color != 3);
                else assert(color != 2);
            }
        free_planes(&p);
        for (int yellow = 0; yellow < 2; yellow++) {
            for (int i = 0; i < W * H; i++) {
                rgb[i*3] = 255; rgb[i*3+1] = yellow ? 255 : 0; rgb[i*3+2] = 0;
            }
            p = quantize(rgb, W, H, mode);
            unsigned dots = 0;
            for (size_t i = 0; i < p.bytes; i++) {
                dots += (unsigned)__builtin_popcount(p.p[yellow ? 2 : 1][i]);
                assert(p.p[yellow ? 1 : 2][i] == 0);
            }
            assert(dots >= W * H * 95 / 100);
            if (panel == 34) assert(dots == W * H);
            free_planes(&p);
        }
        free(rgb);
        rgb = border_and_color_image(W, H);
    }
    free(rgb);
    printf("PASS: ID%d neutral ramp next to red/yellow, sharp borders, saturated coverage\n", panel);
}

static planes_t read_raw(const char *path, int w, int h)
{
    FILE *f = fopen(path, "rb");
    assert(f);
    planes_t p = make_planes(w, h);
    bool present[] = {true, accent_red, accent_yellow, image_panel_is_e6_6c(), image_panel_is_e6_6c(), epd_panel_has_seven_color(panel)};
    for (int i = 0; i < 6; i++)
        if (present[i]) assert(fread(p.p[i], 1, p.bytes, f) == p.bytes);
    assert(fgetc(f) == EOF);
    assert(fclose(f) == 0);
    assert(remove(path) == 0);
    valid_planes(&p);
    return p;
}

static planes_t convert_png(const uint8_t *rgb, bool force_bayer, bool via_file, bool prequantized)
{
    size_t pixels = (size_t)width * height;
    uint8_t *rgba = malloc(pixels * 4);
    assert(rgba);
    for (size_t i = 0; i < pixels; i++) {
        memcpy(rgba + i*4, rgb + i*3, 3);
        rgba[i*4+3] = 255;
    }
    bool threshold_candidate = png_looks_bw_preprocessed(rgba, width, height);
    unsigned char *png = NULL;
    size_t len = 0;
    assert(lodepng_encode32(&png, &len, rgba, width, height) == 0);
    free(rgba);
    assert(len > 8 && !memcmp(png, "\x89PNG\r\n\x1a\n", 8));
    char out[128], in[128];
    snprintf(out, sizeof(out), "/tmp/msp-quant-%ld.raw", (long)getpid());
    snprintf(in, sizeof(in), "/tmp/msp-quant-%ld.png", (long)getpid());
    fail_size = force_bayer ? ((size_t)width + 2) * sizeof(fs_err_t) : 0;
    failed_allocs = fs_allocs = 0;
    log_len = 0; logs[0] = 0;
    esp_err_t result;
    if (via_file) {
        FILE *f = fopen(in, "wb");
        assert(f && fwrite(png, 1, len, f) == len);
        assert(fclose(f) == 0);
        result = image_convert_file_to_epd_raw(in, out);
        assert(remove(in) == 0);
    } else result = image_convert_png_to_epd_raw(png, len, out);
    assert(result == ESP_OK);
    if (prequantized) {
        assert(fs_allocs == 0 && failed_allocs == 0);
        assert(strstr(logs, "PNG prequantized framebuffer pack") || strstr(logs, "full_rgba=0"));
        assert(!strstr(logs, "simulated gray"));
    } else {
        assert(fs_allocs == 2);
        assert(failed_allocs == (force_bayer ? 2u : 0u));
        if (epd_panel_uses_el073tf1_encoding(panel))
            assert(strstr(logs, "E6 six-color F-S"));
        else if (!epd_panel_has_seven_color(panel))
            assert(strstr(logs, "simulated gray"));
        assert(!strstr(logs, "PNG BW threshold passthrough:"));
        if (threshold_candidate) assert(strstr(logs, "Converted PNG ->"));
        if (force_bayer) assert(strstr(logs, "F-S alloc failed, using Bayer"));
    }
    fail_size = 0;
    free(png);
    return read_raw(out, width, height);
}

static void test_encoded_png(void)
{
    width = panel == 34 ? 800 : 400;
    height = panel == 34 ? 480 : 300;
    uint8_t *rgb = border_and_color_image(width, height);
    for (int mode = 0; mode < 2; mode++) {
        planes_t expected = quantize(rgb, width, height, mode);
        planes_t actual = convert_png(rgb, mode, mode, false);
        same_planes(&actual, &expected);
        free_planes(&actual); free_planes(&expected);
    }
    /* A small tonal ramp on white satisfies the old threshold-only heuristic. */
    memset(rgb, 255, (size_t)width * height * 3);
    uint8_t *rgba = malloc((size_t)width * height * 4);
    assert(rgba);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            size_t i = (size_t)y * width + x;
            if (y >= 2 && y < 18) memset(rgb + i*3, x*255/(width-1), 3);
            memcpy(rgba + i*4, rgb + i*3, 3);
            rgba[i*4+3] = 255;
        }
    assert(png_looks_bw_preprocessed(rgba, width, height));
    free(rgba);
    for (int mode = 0; mode < 2; mode++) {
        planes_t expected = quantize(rgb, width, height, mode);
        planes_t actual = convert_png(rgb, mode, mode, false);
        same_planes(&actual, &expected);
        free_planes(&actual); free_planes(&expected);
    }
    /* Extremes previously accepted by the loose prequantized/threshold paths. */
    const uint8_t grays[] = { 1, 16, 36, 48, 64, 72, 104, 128, 183, 207, 235, 254 };
    for (size_t i = 0; i < sizeof(grays); i++) {
        memset(rgb, grays[i], (size_t)width * height * 3);
        for (int mode = 0; mode < 2; mode++) {
            planes_t expected = quantize(rgb, width, height, mode);
            planes_t actual = convert_png(rgb, mode, false, false);
            same_planes(&actual, &expected);
            free_planes(&actual); free_planes(&expected);
        }
    }
    const uint8_t palette[4][3] = { {0,0,0}, {255,255,255}, {255,0,0}, {255,255,0} };
    planes_t expected = make_planes(width, height);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            int color = ((x * 17 + y * 31) ^ (x >> 2)) & 3;
            memcpy(rgb + ((size_t)y * width + x)*3, palette[color], 3);
            size_t byte = (size_t)y * (width / 8) + (x >> 3);
            uint8_t bit = 0x80u >> (x & 7);
            if (!color) expected.p[0][byte] &= (uint8_t)~bit;
            if (color >= 2) expected.p[color-1][byte] |= bit;
        }
    for (int mode = 0; mode < 2; mode++) {
        planes_t actual = convert_png(rgb, mode, mode, true);
        same_planes(&actual, &expected);
        free_planes(&actual);
    }
    /* Browser ink tokens must remain exact even for dense color halftones. */
    const uint8_t web_palette[4][3] = { {0,0,0}, {255,255,255}, {192,57,43}, {210,165,24} };
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            int color = ((x * 17 + y * 31) ^ (x >> 2)) & 3;
            memcpy(rgb + ((size_t)y * width + x)*3, web_palette[color], 3);
        }
    for (int mode = 0; mode < 2; mode++) {
        planes_t actual = convert_png(rgb, mode, mode, true);
        same_planes(&actual, &expected);
        free_planes(&actual);
    }
    free_planes(&expected);
    free(rgb);
    printf("PASS: ID%d real encoded PNG memory/file paths, exact passthrough, threshold-eligible ramp, FS allocation fallback\n", panel);
}

static void put_le32(uint8_t *p, uint32_t value)
{ for (int i = 0; i < 4; i++) p[i] = (uint8_t)(value >> (i * 8)); }

static void test_bmp_and_jpeg_bands(void)
{
    width = 64; height = 67;
    uint8_t *rgb = border_and_color_image(width, height);
    /* A real bottom-up 24-bit BMP exercises the production decoder and packing. */
    size_t bmp_len = 54 + (size_t)width * height * 3;
    uint8_t *bmp = calloc(1, bmp_len);
    assert(bmp);
    bmp[0] = 'B'; bmp[1] = 'M';
    put_le32(bmp + 2, bmp_len); put_le32(bmp + 10, 54);
    put_le32(bmp + 14, 40); put_le32(bmp + 18, width); put_le32(bmp + 22, height);
    bmp[26] = 1; bmp[28] = 24;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            for (int c = 0; c < 3; c++)
                bmp[54 + ((size_t)(height - 1 - y) * width + x)*3+c] =
                    rgb[((size_t)y * width + x)*3 + 2-c];
    for (int mode = 0; mode < 2; mode++) {
        planes_t expected = quantize(rgb, width, height, mode);
        char path[128];
        snprintf(path, sizeof(path), "/tmp/msp-quant-bmp-%ld.raw", (long)getpid());
        fail_size = mode ? ((size_t)width + 2) * sizeof(fs_err_t) : 0;
        failed_allocs = 0;
        assert(image_convert_bmp_to_epd_raw(bmp, bmp_len, path) == ESP_OK);
        assert(failed_allocs == (mode ? 2u : 0u));
        fail_size = 0;
        planes_t actual = read_raw(path, width, height);
        same_planes(&actual, &expected);
        free_planes(&actual);

        actual = make_planes(width, height);
        jpeg_ctx_t ctx = {0};
        ctx.out = (epd_out_t){
            .black = actual.p[0], .red = actual.p[1], .yellow = actual.p[2],
            .blue = image_panel_is_e6_6c() ? actual.p[3] : NULL,
            .green = image_panel_is_e6_6c() ? actual.p[4] : NULL,
            .orange = epd_panel_has_seven_color(panel) ? actual.p[5] : NULL,
            .w = width, .h = height, .sw = width, .sh = height,
            .fit = {0, 0, width, height}, .band_w = width, .band_h = 16, .band_top = -1,
            .has_red = true, .has_yellow = true, .quant_profile = image_quant_profile_current(),
            .has_blue = image_panel_is_e6_6c(), .has_green = image_panel_is_e6_6c(),
            .band = malloc((size_t)width * 16 * 3), .rgb_row = malloc((size_t)width * 3),
            .ec = calloc((size_t)width + 2, sizeof(fs_err_t)),
            .en = calloc((size_t)width + 2, sizeof(fs_err_t))
        };
        assert(ctx.out.band && ctx.out.rgb_row && ctx.out.ec && ctx.out.en);
        memset(ctx.out.band, 255, (size_t)width * 16 * 3);
        JDEC jd = { .device = &ctx };
        /* Odd band height catches resetting serpentine direction at a band edge. */
        for (int top = 0; top < height; top += 15) {
            int rows = height - top < 15 ? height - top : 15;
            for (int left = 0; left < width; left += 16) {
                uint8_t block[16 * 16 * 3];
                for (int y = 0; y < rows; y++)
                    memcpy(block + y * 16 * 3, rgb + ((size_t)(top+y)*width+left)*3, 16*3);
                JRECT rect = { .left = left, .right = left+15, .top = top, .bottom = top+rows-1 };
                assert((mode ? jpeg_outfunc_bayer(&jd, block, &rect) :
                               jpeg_outfunc_fs(&jd, block, &rect)) == 1);
            }
        }
        if (!mode) fs_flush_band(&ctx.out);
        valid_planes(&actual);
        same_planes(&actual, &expected);
        free(ctx.out.band); free(ctx.out.rgb_row); free(ctx.out.ec); free(ctx.out.en);
        free_planes(&actual); free_planes(&expected);
    }
    free(bmp); free(rgb);
    printf("PASS: ID%d BMP decode/fallback and JPEG MCU callbacks across odd band boundaries\n", panel);
}

static void test_workspace_ink_passthrough(void)
{
    const struct { int id, w, h; bool red, yellow; } cases[] = {
        {47,128,250,false,false}, {19,152,522,true,false}, {20,792,272,true,false},
        {10,648,480,true,false}, {34,800,480,true,true}, {37,400,300,true,true},
        {44,960,672,true,true}, {43,792,528,true,true}, {49,480,720,true,true}, {17,128,296,true,false},
        {54,800,480,true,true},
        {55,800,480,true,true},
    };
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        panel = cases[i].id; width = cases[i].w; height = cases[i].h;
        accent_red = cases[i].red; accent_yellow = cases[i].yellow;
        bool e6 = image_panel_is_e6_6c();
        const uint8_t colors[][3] = {{0,0,0},{255,255,255},
            {e6?196:192,e6?36:57,e6?28:43},{e6?255:210,e6?232:165,e6?0:24},
            {20,80,185},{40,150,90}};
        int count = epd_panel_has_seven_color(panel) ? 7 : e6 ? 6 : accent_yellow ? 4 : accent_red ? 3 : 2;
        uint8_t *rgb = malloc((size_t)width*height*3); assert(rgb);
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
            memcpy(rgb + ((size_t)y*width+x)*3, epd_panel_has_seven_color(panel) ? ac073_rgb[(x+y)%count] : colors[(x+y)%count], 3);
        planes_t p = convert_png(rgb, false, true, true);
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            int source_y = panel == EPD_PANEL_HINK_SSD1619_29_BWR ? height-1-y : y;
            assert(pixel_color(&p,width,x,y) == (x+source_y)%count);
        }
        size_t pixels = (size_t)width * height;
        uint8_t *rgba = malloc(pixels * 4); assert(rgba);
        for (size_t j = 0; j < pixels; j++) { memcpy(rgba+j*4,rgb+j*3,3); rgba[j*4+3]=255; }
        unsigned char *png = NULL; size_t png_len = 0;
        assert(lodepng_encode32(&png,&png_len,rgba,width,height) == 0);
        fb_t *fb = NULL;
        assert(image_convert_to_epd_fb(png,png_len,&fb) == ESP_OK);
        const uint8_t *actual[] = {fb->black,fb->red,fb->yellow,fb->blue,fb->green,fb->orange};
        for (int j = 0; j < 6; j++) if (actual[j]) assert(memcmp(actual[j],p.p[j],p.bytes) == 0);
        fb_destroy(fb); free(png); free(rgba);
        free_planes(&p); free(rgb);
    }
    puts("PASS: workspace ink PNG passthrough, geometry, packing and existing orientation (including EL073TF1)");
}

static void test_message_yellow_passthrough(void)
{
    const struct { int id, w, h; } cases[] = {{34,800,480},{37,400,300},{43,792,528},{49,480,720},{44,960,672},
                                            {51,768,552},{52,768,552},{53,768,552}};
    const uint8_t yellow[] = {255,232,0};
    for (size_t n = 0; n < sizeof(cases)/sizeof(cases[0]); ++n) {
        panel = cases[n].id; width = cases[n].w; height = cases[n].h;
        accent_red = accent_yellow = true;
        uint8_t *rgb = malloc((size_t)width*height*3); assert(rgb);
        memset(rgb,255,(size_t)width*height*3);
        for (int y = 8; y < height-8; ++y) for (int x = 8; x < width-8; ++x)
            if (x%11 < 2 || y%17 < 2) memcpy(rgb + ((size_t)y*width+x)*3,yellow,3);
        planes_t p = convert_png(rgb,false,true,true);
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            bool stroke = x>=8 && x<width-8 && y>=8 && y<height-8 && (x%11<2 || y%17<2);
            assert(pixel_color(&p,width,x,y) == (stroke ? 3 : 1));
        }
        size_t pixels = (size_t)width*height;
        uint8_t *rgba = malloc(pixels*4); assert(rgba);
        for (size_t i = 0; i < pixels; ++i) { memcpy(rgba+i*4,rgb+i*3,3); rgba[i*4+3]=255; }
        unsigned char *png = NULL; size_t png_len = 0;
        assert(lodepng_encode32(&png,&png_len,rgba,width,height) == 0);
        fb_t *fb = NULL; assert(image_convert_to_epd_fb(png,png_len,&fb) == ESP_OK);
        assert(fb && fb->yellow && fb->width == width && fb->height == height);
        const uint8_t *actual[] = {fb->black,fb->red,fb->yellow,fb->blue,fb->green};
        for (int i = 0; i < 5; ++i) if (actual[i]) assert(memcmp(actual[i],p.p[i],p.bytes) == 0);
        fb_destroy(fb);

        char input_path[128];
        snprintf(input_path, sizeof(input_path), "/tmp/msp-fast-png-%ld.png", (long)getpid());
        FILE *file = fopen(input_path, "wb");
        assert(file && fwrite(png, 1, png_len, file) == png_len && fclose(file) == 0);
        fb = NULL;
        assert(image_convert_file_to_epd_fb(input_path, &fb) == ESP_OK);
        const uint8_t *file_planes[] = {fb->black,fb->red,fb->yellow,fb->blue,fb->green};
        for (int i = 0; i < 5; i++) if (file_planes[i])
            assert(memcmp(file_planes[i],p.p[i],p.bytes) == 0);
        fb_destroy(fb);

        width += 8;
        fail_size = png_len;
        failed_allocs = 0; log_len = 0; logs[0] = 0;
        fb = NULL;
        assert(image_convert_file_to_epd_fb(input_path, &fb) == ESP_ERR_NOT_SUPPORTED);
        assert(!fb && !failed_allocs && !strstr(logs, "PNG decoded for framebuffer"));
        width -= 8;
        fail_size = 0;

        png[29] ^= 1;
        file = fopen(input_path, "wb");
        assert(file && fwrite(png, 1, png_len, file) == png_len && fclose(file) == 0);
        assert(image_convert_file_to_epd_fb(input_path, &fb) == ESP_FAIL && !fb);
        assert(remove(input_path) == 0);
        free(png); free(rgba);
        free_planes(&p); free(rgb);
    }
    puts("PASS: native PNG file/RAM framebuffer matches raw ink planes; header mismatch skips decode; bad CRC fails");
}

static void test_server_calendar_pixels(void)
{
    const struct {int id,w,h;bool red,yellow;} cases[]={{47,128,250,false,false},{0,400,300,true,false},{53,768,552,true,true},{49,480,720,true,true}};
    const uint8_t palette[6][3]={{255,255,255},{0,0,0},{192,35,42},{242,197,35},{28,79,165},{34,120,65}};
    for(unsigned c=0;c<sizeof(cases)/sizeof(cases[0]);c++) {
        panel=cases[c].id;width=cases[c].w;height=cases[c].h;accent_red=cases[c].red;accent_yellow=cases[c].yellow;
        char path[512];snprintf(path,sizeof(path),"%s/server-%d.png",ALMANAC_FIXTURE_DIR,cases[c].id);
        FILE *f=fopen(path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long n=ftell(f);rewind(f);
        assert(n>0 && n<256*1024);uint8_t *png=malloc(n);assert(png&&fread(png,1,n,f)==(size_t)n);fclose(f);
        unsigned char *rgba=NULL;unsigned pw,ph;assert(!lodepng_decode32(&rgba,&pw,&ph,png,n));
        assert(pw==(unsigned)width&&ph==(unsigned)height);
        fb_t *fb=NULL;assert(image_convert_to_epd_fb(png,n,&fb)==ESP_OK && fb);
        uint8_t *planes[]={fb->black,fb->red,fb->yellow,fb->blue,fb->green};
        for(int y=0;y<height;y++)for(int x=0;x<width;x++) {
            const uint8_t *rgb=rgba+((size_t)y*width+x)*4;int color=-1;
            for(int k=0;k<6;k++)if(!memcmp(rgb,palette[k],3))color=k;
            assert(color>=0);size_t ix=(size_t)y*fb->row_bytes+x/8;uint8_t bit=0x80>>(x%8);
            assert(((planes[0][ix]&bit)!=0)==(color!=1));
            for(int k=1;k<5;k++)if(planes[k])assert(((planes[k][ix]&bit)!=0)==(color==k+1));
        }
        fb_destroy(fb);free(rgba);free(png);
    }
    puts("PASS: server-rendered calendar PNG maps pixel-for-pixel to BW/BWR/BWRY/E6 framebuffer inks");
}

static void test_el073_color_correction(epd_panel_t id)
{
    panel = id;
    width = 64; height = 48; accent_red = accent_yellow = true;
    const uint8_t palette[6][3] = {
        {0,0,0},{255,255,255},{196,36,28},{255,232,0},{20,80,185},{40,150,90}
    };
    uint8_t rgb[64*48*3];
    for (int y = 0; y < 48; y++) for (int x = 0; x < 64; x++) {
        uint8_t *p = rgb + (y*64+x)*3;
        if (y < 8) memset(p,x*255/63,3);
        else if (y < 16) memcpy(p,palette[x%6],3);
        else {p[0]=(x*17+y*11)%256;p[1]=(x*7+y*23)%256;p[2]=(x*31+y*3)%256;}
    }
    planes_t result = quantize(rgb,64,48,false);
    assert(fingerprint(&result) == UINT64_C(0xc79595740ed826a4));
    free_planes(&result);
    const uint8_t samples[][3] = {{34,134,150},{210,95,15},{238,209,169},{234,177,124},
                                 {16,16,16},{220,220,220},{240,240,240}};
    for (size_t n = 0; n < sizeof(samples)/sizeof(samples[0]); n++) {
        for (int i = 0; i < 64*48; i++) memcpy(rgb+i*3,samples[n],3);
        prequantized_color_t c;
        assert(!bw_or_color_quantized_pixel(samples[n][0],samples[n][1],samples[n][2],255,
                                            true,true,true,true,&c));
        planes_t expected = quantize(rgb,64,48,false);
        planes_t decoded = convert_png(rgb,false,true,false);
        same_planes(&expected,&decoded);
        unsigned counts[6] = {0};
        for (int y = 0; y < 48; y++) for (int x = 0; x < 64; x++)
            counts[pixel_color(&decoded,64,x,y)]++;
        if (n == 0) assert(counts[4] > 500 && counts[5] > 500);
        if (n == 1) assert(counts[2] > 500 && counts[3] > 500);
        if (n >= 4) assert(counts[0] > 0 && counts[1] > 0 && counts[0] + counts[1] == 64*48);
        free_planes(&expected); free_planes(&decoded);
    }
    for (int k = 0; k < 6; k++) {
        for (int i = 0; i < 64*48; i++) memcpy(rgb+i*3,palette[k],3);
        result = quantize(rgb,64,48,false);
        for (int y = 0; y < 48; y++) for (int x = 0; x < 64; x++) assert(pixel_color(&result,64,x,y) == k);
        free_planes(&result);
    }
    const uint8_t server[4][3] = {{192,35,42},{242,197,35},{28,79,165},{34,120,65}};
    for (int k = 0; k < 4; k++) {
        prequantized_color_t c;
        assert(bw_or_color_quantized_pixel(server[k][0],server[k][1],server[k][2],255,true,true,true,true,&c));
        assert(c == (prequantized_color_t)(PQ_RED + k));
    }
    puts("PASS: EL073TF1 matches JS pixels, cyan/orange PNGs mix inks, native/server inks stay lossless");
}

#include "jpeg_adapter_mock.inc"
#include "png_decoder_cases.inc"
#include "ac073_cases.inc"
#include "ed057tc1_cases.inc"

static void test_id26_native_photo(void)
{
    panel=EPD_PANEL_REF_UC8176_42_BW; width=400; height=300;accent_red=accent_yellow=false;
    unsigned char *rgba=malloc(400*300*4);assert(rgba);
    for(int binary=0;binary<2;++binary){
        for(int i=0;i<400*300;++i){
            unsigned k=(binary||i<400)?(i%2)*15:(unsigned)(i%16);
            memset(rgba+4*i,k*17,3);rgba[4*i+3]=255;
        }
        unsigned char *png=NULL;size_t bytes=0;
        assert(lodepng_encode32(&png,&bytes,rgba,400,300)==0);
        image_prepared_t prep={0};
        assert(image_prepare_memory(png,bytes,&prep)==ESP_OK && prep.fb);
        assert(!!prep.fb->photo_gray16==!binary);
        for(int i=0;i<400*300;++i){
            unsigned expected=rgba[4*i]/17;
            if(!binary)assert(((prep.fb->photo_gray16[i/2]>>((i%2)?0:4))&15)==expected);
            assert(((prep.fb->black[i/8]>>(7-i%8))&1)==(expected>=8));
        }
        image_prepared_release(&prep);free(png);
    }
    free(rgba);
}

static void verify_bwr_photo(const fb_t *fb)
{
    assert(fb && fb->photo_bwr && fb->photo_bwr_panel==(int)panel);
    for(int i=0;i<400*300;i++){
        int shade=(i%400)/50, code=shade|(i>=60000 && shade?8:0);
        assert(((fb->photo_bwr[i/2]>>(i%2?0:4))&15)==code);
    }
}

static void test_hink_workspace_photo(void)
{
    uint8_t marker[]={0,0,0,2,'m','s','P','G',2,2,0xd9,0x3a,0xb0,0x71};
    panel=EPD_PANEL_HINK_E0583A51_BW;width=648;height=480;accent_red=accent_yellow=false;
    size_t pixels=648*480;
    uint8_t *rgba=malloc(pixels*4);assert(rgba);
    for(int version=2;version<=3;version++)for(int sample=0;sample<3;sample++){
        if(version==3)memcpy(marker+9,(uint8_t[]){3,0xae,0x3d,0x80,0xe7},5);
        for(size_t i=0;i<pixels;i++){
            unsigned shade=sample==1 ? ((i%2)*15) : i%16;
            memset(rgba+i*4,shade*17,3);rgba[4*i+3]=255;
        }
        if(sample==2)rgba[4*(pixels-1)]=117;
        unsigned char *png=NULL;size_t len=0;
        assert(!lodepng_encode32(&png,&len,rgba,width,height) && len>33);
        uint8_t *tagged=malloc(len+sizeof marker);assert(tagged);
        memcpy(tagged,png,33);memcpy(tagged+33,marker,sizeof marker);memcpy(tagged+33+sizeof marker,png+33,len-33);
        fb_t *fb=NULL;
        esp_err_t err=image_convert_to_epd_fb(tagged,len+sizeof marker,&fb);
        if(sample==2)assert(err==ESP_ERR_INVALID_ARG && !fb);
        else{
            assert(err==ESP_OK && fb && fb->photo_gray16 && fb->gray61_photo_version==version);
            for(size_t i=0;i<pixels;i++){
                unsigned shade=rgba[4*i]/17;
                assert(((fb->photo_gray16[i/2]>>(i%2?0:4))&15)==shade);
                assert(((fb->black[i/8]>>(7-i%8))&1)==(shade>=8));
            }
            fb_destroy(fb);fb=NULL;
            assert(image_convert_to_epd_fb(png,len,&fb)==ESP_OK && !fb->gray61_photo_version && !fb->photo_gray16);
            fb_destroy(fb);
            if(sample==0){
                fb=NULL;fail_size=pixels/2;
                assert(image_convert_to_epd_fb(tagged,len+sizeof marker,&fb)==ESP_ERR_NO_MEM && !fb);
                fail_size=0;panel=EPD_PANEL_583_BWR;accent_red=true;
                assert(image_convert_to_epd_fb(tagged,len+sizeof marker,&fb)==ESP_OK && !fb->gray61_photo_version && !fb->photo_gray16);
                fb_destroy(fb);panel=EPD_PANEL_HINK_E0583A51_BW;accent_red=false;
            }
        }
        free(tagged);free(png);
    }
    free(rgba);
    const char *workspace_png=getenv("MSP_ID61_WORKSPACE_PNG"), *workspace_codes=getenv("MSP_ID61_WORKSPACE_CODES");
    if(workspace_png || workspace_codes){
        assert(workspace_png && workspace_codes);
        uint8_t *expected=malloc(pixels/2);assert(expected);
        FILE *file=fopen(workspace_codes,"rb");assert(file);
        assert(fread(expected,1,pixels/2,file)==pixels/2 && fgetc(file)==EOF && !fclose(file));
        fb_t *fb=NULL;assert(image_convert_file_to_epd_fb(workspace_png,&fb)==ESP_OK && fb && fb->gray61_photo_version);
        assert(!memcmp(fb->photo_gray16,expected,pixels/2));fb_destroy(fb);fb=NULL;
        file=fopen(workspace_png,"rb");assert(file && !fseek(file,0,SEEK_END));
        long length=ftell(file);assert(length>0);rewind(file);
        uint8_t *png=malloc((size_t)length);assert(png && fread(png,1,(size_t)length,file)==(size_t)length && !fclose(file));
        assert(image_convert_to_epd_fb(png,(size_t)length,&fb)==ESP_OK && fb && fb->gray61_photo_version);
        assert(!memcmp(fb->photo_gray16,expected,pixels/2));fb_destroy(fb);free(expected);free(png);
        puts("PASS browser upload PNG -> memory and file replay: all 311040 ID61 V2 photo codes");
    }
}

static void test_jd37_workspace_photo(void)
{
    static const uint8_t colors[][3] = {
#include "../../main/jd37_photo_palette.inc"
    };
    static const uint8_t marker[]={0,0,0,2,'m','s','P','G',3,1,0x59,0x28,0xd0,0x8a};
    width=400; height=300; panel=37; accent_red=true; accent_yellow=true; jd37_sample_verified=true;
    const size_t pixels=400*300;
    uint8_t *rgba=malloc(4*pixels); assert(rgba);
    for (size_t i=0;i<pixels;i++) {
        memcpy(rgba+4*i,colors[i%64],3);
        rgba[4*i+3]=255;
    }
    for (int variant=0;variant<3;variant++) {
        if (variant==1) rgba[3]=190;
        if (variant==2) {rgba[3]=255;rgba[0]=1;}
        uint8_t *png=NULL; size_t size=0;
        assert(!lodepng_encode32(&png,&size,rgba,width,height));
        uint8_t *tagged=malloc(size+sizeof marker); assert(tagged);
        memcpy(tagged,png,33);memcpy(tagged+33,marker,sizeof marker);
        memcpy(tagged+33+sizeof marker,png+33,size-33);
        const size_t length=size+sizeof marker;
        image_prepared_t prepared={0};
        if (variant) {
            assert(image_prepare_memory(tagged,length,&prepared)==ESP_ERR_INVALID_ARG && !prepared.fb);
        } else {
            char file[]="/tmp/msp-jd37-replay-XXXXXX"; int fd=mkstemp(file); assert(fd>=0);
            assert(write(fd,tagged,length)==(ssize_t)length && !close(fd));
            for (int file_replay=0;file_replay<=1;file_replay++) {
                esp_err_t err=file_replay ? image_prepare_file(file,&prepared) : image_prepare_memory(tagged,length,&prepared);
                assert(err==ESP_OK && prepared.fb && prepared.fb->jd37_tone16 && prepared.compat.compatible);
                for (size_t i=0;i<pixels;i++) assert(prepared.fb->jd37_tone16[i]==i%64);
                image_prepared_release(&prepared);
            }
            image_panel_compat_t info={0};
            assert(image_file_check_panel_compat(file,&info)==ESP_OK && info.known && info.compatible && info.requires_jd37_tone16);
            jd37_sample_verified=false;
            assert(image_prepare_file(file,&prepared)==ESP_ERR_NOT_SUPPORTED && !prepared.fb && prepared.compat.known && !prepared.compat.compatible);
            assert(image_file_check_panel_compat(file,&info)==ESP_OK && info.known && !info.compatible);
            jd37_sample_verified=true; panel=0;
            assert(image_prepare_memory(tagged,length,&prepared)==ESP_ERR_NOT_SUPPORTED && !prepared.fb && !prepared.compat.compatible);
            panel=37;
            assert(image_prepare_memory(png,size,&prepared)==ESP_OK && prepared.fb && !prepared.fb->jd37_tone16);
            image_prepared_release(&prepared); unlink(file);
            tagged[46]^=1;
            assert(image_prepare_memory(tagged,length,&prepared)!=ESP_OK && !prepared.fb);
        }
        free(tagged);free(png);
    }
    free(rgba);
    puts("PASS ID37 marked PNG: 64 exact tones in every memory/file pixel; old format and panel/revision guards");
}

static void test_bwr_workspace_photo(void)
{
    static const uint8_t marker[]={0,0,0,2,'m','s','P','G',1,2,0xf2,0x17,0xe3,0xb2};
    uint8_t *rgba=malloc(400*300*4);assert(rgba);
    const uint8_t red[]={192,57,43};
    width=400;height=300;accent_red=true;accent_yellow=false;
    for(int i=0;i<400*300;i++){
        int shade=(i%400)/50;
        for(int k=0;k<3;k++)rgba[4*i+k]=(255*(7-shade)+(i>=60000?red[k]:0)*shade+3)/7;
        rgba[4*i+3]=255;
    }
    for(int bad=0;bad<2;bad++){
        if(bad)rgba[0]=17; /* off-palette color in a marked frame */
        unsigned char *png=NULL;size_t len=0;
        assert(!lodepng_encode32(&png,&len,rgba,400,300) && len>33);
        uint8_t *tagged=malloc(len+sizeof marker);assert(tagged);
        memcpy(tagged,png,33);memcpy(tagged+33,marker,sizeof marker);memcpy(tagged+33+sizeof marker,png+33,len-33);
        for(int id=0;id<=36;id+=36){
            panel=(epd_panel_t)id;fb_t *fb=NULL;
            if(bad){assert(image_convert_to_epd_fb(tagged,len+sizeof marker,&fb)==ESP_ERR_INVALID_ARG && !fb);continue;}
            static const uint8_t marker_v1[]={0,0,0,2,'m','s','P','G',1,1,0x6b,0x1e,0xb2,0x08};
            memcpy(tagged+33,marker_v1,sizeof marker_v1);
            assert(image_convert_to_epd_fb(tagged,len+sizeof marker,&fb)==ESP_OK && fb->photo_bwr_version==1);
            verify_bwr_photo(fb);fb_destroy(fb);fb=NULL;
            memcpy(tagged+33,marker,sizeof marker);
            assert(image_convert_to_epd_fb(tagged,len+sizeof marker,&fb)==ESP_OK && fb->photo_bwr_version==2);
            verify_bwr_photo(fb);fb_destroy(fb);fb=NULL;
            assert(image_convert_to_epd_fb(png,len,&fb)==ESP_OK && fb && !fb->photo_bwr);fb_destroy(fb);
            const char *workspace_png=getenv("MSP_BWR_WORKSPACE_TEST_PNG");
            if(workspace_png){
                fb=NULL;assert(image_convert_file_to_epd_fb(workspace_png,&fb)==ESP_OK);verify_bwr_photo(fb);fb_destroy(fb);
            }
        }
        free(png);free(tagged);
    }
    free(rgba);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    test_legacy();
    test_id26_native_photo();
    test_hink_workspace_photo();
    test_bwr_workspace_photo();
    test_jd37_workspace_photo();
    test_ed057tc1_png();
    test_el073_color_correction(EPD_PANEL_EL073TF1_E6);
    test_ac073_color(EPD_PANEL_AC073TC1_7C);
    test_ac073_color(EPD_PANEL_AC057TC1_7C);
    test_e6_solid_colors();
    for (int id = 34; id <= 37; id += 3) {
        test_profile(id);
        test_gray_patches();
        test_diffusion_and_endpoints();
        test_borders_and_colors();
        test_encoded_png();
        test_bmp_and_jpeg_bands();
    }
    test_workspace_ink_passthrough();
    test_message_yellow_passthrough();
    test_server_calendar_pixels();
    for(int id=54;id<=55;++id) {
        test_png_decoder_cases(id);
        test_official_jpeg_adapter(id);
    }
    panel=55;test_bmp_and_jpeg_bands();
    test_png_decoder_cases(58);
    test_official_jpeg_adapter(58);
    panel=58;test_bmp_and_jpeg_bands();
    puts("All image quantization host tests passed.");
    return 0;
}
