/* Private EPD implementation: diagnostics. Single translation unit; preserve model-specific sequences. */
bool epd_ac073_diagnostic_get(epd_ac073_diagnostic_t *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (!s_epd_mutex || xSemaphoreTake(s_epd_mutex, 0) != pdTRUE) return false;
    bool available = s_panel == EPD_PANEL_AC073TC1_7C &&
                     !s_ac073_diag_active && s_ac073_diag.sequence != 0;
    if (available) *out = s_ac073_diag;
    xSemaphoreGive(s_epd_mutex);
    return available;
}


/* Candidate 4bpp geometry, not a confirmed panel format. Distinct corners
 * identify orientation without relying on text rendering or image conversion. */
static inline void test_set_black(uint8_t *bw, uint8_t *red, int rb, int x, int y)
{
    if (x < 0 || y < 0 || x >= epd_width() || y >= epd_height())
        return;
    size_t off = (size_t)y * (size_t)rb + (size_t)(x >> 3);
    uint8_t bit = (uint8_t)(0x80u >> (x & 7));
    bw[off] &= (uint8_t)~bit;
    if (red)
        red[off] &= (uint8_t)~bit;
}


static inline void test_set_red(uint8_t *bw, uint8_t *red, int rb, int x, int y)
{
    if (!red || x < 0 || y < 0 || x >= epd_width() || y >= epd_height())
        return;
    size_t off = (size_t)y * (size_t)rb + (size_t)(x >> 3);
    uint8_t bit = (uint8_t)(0x80u >> (x & 7));
    bw[off] |= bit;
    red[off] |= bit;
}


static void test_fill_rect(uint8_t *bw, uint8_t *red, int rb, int x, int y,
                           int w, int h, bool color_red)
{
    for (int yy = y; yy < y + h; yy++) {
        for (int xx = x; xx < x + w; xx++) {
            if (color_red)
                test_set_red(bw, red, rb, xx, yy);
            else
                test_set_black(bw, red, rb, xx, yy);
        }
    }
}


static void test_rect(uint8_t *bw, uint8_t *red, int rb, int x, int y,
                      int w, int h, int t, bool color_red)
{
    test_fill_rect(bw, red, rb, x, y, w, t, color_red);
    test_fill_rect(bw, red, rb, x, y + h - t, w, t, color_red);
    test_fill_rect(bw, red, rb, x, y, t, h, color_red);
    test_fill_rect(bw, red, rb, x + w - t, y, t, h, color_red);
}


static void test_checker(uint8_t *bw, uint8_t *red, int rb, int x, int y,
                         int w, int h, int cell, bool color_red)
{
    for (int yy = 0; yy < h; yy++) {
        for (int xx = 0; xx < w; xx++) {
            if ((((xx / cell) + (yy / cell)) & 1) == 0) {
                if (color_red)
                    test_set_red(bw, red, rb, x + xx, y + yy);
                else
                    test_set_black(bw, red, rb, x + xx, y + yy);
            }
        }
    }
}


static void draw_jd79668_test_pattern(uint8_t *bw, uint8_t *red,
                                      uint8_t *yellow, int pb, int rb,
                                      int W, int H)
{
    fb_t fb = {
        .black = bw,
        .red = red,
        .yellow = yellow,
        .width = W,
        .height = H,
        .plane_bytes = pb,
        .row_bytes = rb,
    };

    fb_rect(&fb, 0, 0, W, H, COLOR_BLACK);
    fb_rect(&fb, 4, 4, W - 8, H - 8, COLOR_BLACK);
    ui_draw_fixed_text(&fb, 16, 12, "JD79668  BWRY  TEST",
                       COLOR_BLACK, 1);

    const int swatch_y = 38;
    const int swatch_h = 48;
    const int swatch_w = 82;
    const int gap = 10;
    const int start_x = (W - (swatch_w * 4 + gap * 3)) / 2;
    const fb_color_t colors[4] = {
        COLOR_BLACK, COLOR_WHITE, COLOR_RED, COLOR_YELLOW,
    };
    const char *labels[4] = { "BLACK", "WHITE", "RED", "YELLOW" };
    for (int i = 0; i < 4; i++) {
        int x = start_x + i * (swatch_w + gap);
        fb_fill_rect(&fb, x, swatch_y, swatch_w, swatch_h, colors[i]);
        fb_rect(&fb, x, swatch_y, swatch_w, swatch_h, COLOR_BLACK);
        fb_color_t text_color = (i == 0) ? COLOR_WHITE : COLOR_BLACK;
        int tw = ui_fixed_text_width(&fb, labels[i], 1);
        ui_draw_fixed_text(&fb, x + (swatch_w - tw) / 2,
                           swatch_y + 17, labels[i], text_color, 1);
    }

    ui_draw_fixed_text(&fb, 18, 101, "1/2/3PX LINES", COLOR_BLACK, 1);
    const fb_color_t line_colors[3] = {
        COLOR_BLACK, COLOR_RED, COLOR_YELLOW,
    };
    for (int c = 0; c < 3; c++) {
        int y = 124 + c * 21;
        for (int t = 1; t <= 3; t++)
            fb_fill_rect(&fb, 18, y + (t - 1) * 5, 158, t,
                         line_colors[c]);
    }

    ui_draw_fixed_text(&fb, 214, 101, "OVERWRITE", COLOR_BLACK, 1);
    fb_fill_rect(&fb, 214, 123, 150, 76, COLOR_RED);
    fb_fill_rect(&fb, 244, 139, 120, 60, COLOR_YELLOW);
    fb_fill_rect(&fb, 274, 155, 90, 44, COLOR_BLACK);
    fb_fill_rect(&fb, 304, 171, 60, 28, COLOR_WHITE);
    fb_rect(&fb, 214, 123, 150, 76, COLOR_BLACK);

    ui_draw_fixed_text(&fb, 18, 211, "TEXT", COLOR_BLACK, 1);
    ui_draw_fixed_text(&fb, 76, 211, "BLACK", COLOR_BLACK, 1);
    ui_draw_fixed_text(&fb, 151, 211, "RED", COLOR_RED, 1);
    ui_draw_fixed_text(&fb, 211, 211, "YELLOW", COLOR_YELLOW, 1);

    fb_fill_rect(&fb, 18, 239, 104, 27, COLOR_BLACK);
    fb_fill_rect(&fb, 148, 239, 104, 27, COLOR_RED);
    fb_fill_rect(&fb, 278, 239, 104, 27, COLOR_YELLOW);
    ui_draw_fixed_text(&fb, 18, H - 24,
                       "BLACK / WHITE / RED / YELLOW", COLOR_BLACK, 1);
}


static void draw_e6_test_pattern(uint8_t *bw, uint8_t *red, uint8_t *yellow,
                                 uint8_t *blue, uint8_t *green, uint8_t *orange, int pb,
                                 int rb, int W, int H)
{
    fb_t fb = {
        .black = bw,
        .red = red,
        .yellow = yellow,
        .blue = blue,
        .green = green,
        .orange = orange,
        .width = W,
        .height = H,
        .plane_bytes = pb,
        .row_bytes = rb,
    };
    fb_clear(&fb);
    const fb_color_t colors[7] = {
        COLOR_BLACK, COLOR_WHITE, COLOR_RED,
        COLOR_YELLOW, COLOR_BLUE, COLOR_GREEN, COLOR_ORANGE,
    };
    const int count = orange ? 7 : 6;
    const int band_h = H / count;
    for (int i = 0; i < count; i++) {
        const int y = i * band_h;
        const int h = i == count-1 ? H-y : band_h;
        fb_fill_rect(&fb, 0, y, W, h, colors[i]);
    }
    fb_rect(&fb, 0, 0, W, H, COLOR_BLACK);
    if (epd_panel_uses_el073tf1_encoding(s_panel) || orange) {
        ui_draw_fixed_text(&fb, 12, 12, orange
                           ? (s_panel == EPD_PANEL_AC057TC1_7C ? "TL  AC057TC1 7C" : "TL  AC073TC1 7C")
                           : "TL  EL073TF1 800x480", COLOR_WHITE, 2);
        ui_draw_fixed_text(&fb, W - 40, 12, "TR", COLOR_WHITE, 2);
        ui_draw_fixed_text(&fb, 12, H - 28, "BL", COLOR_BLACK, 2);
        ui_draw_fixed_text(&fb, W - 40, H - 28, "BR", COLOR_BLACK, 2);
    }
    if (orange) {
        const char *labels[] = {"BLACK 0x0", "WHITE 0x1", "RED 0x4", "YELLOW 0x5", "BLUE 0x3", "GREEN 0x2", "ORANGE 0x6"};
        for (int i = 0; i < 7; ++i)
            ui_draw_fixed_text(&fb, 12, i * band_h + (s_panel == EPD_PANEL_AC057TC1_7C && i == 6 ? 12 : 44), labels[i],
                               i == 0 || i == 4 ? COLOR_WHITE : COLOR_BLACK, 1);
        ui_draw_fixed_text(&fb, W - 270, band_h + 4, "PURPLE: R+B MIX", COLOR_BLACK, 1);
        for (int y = band_h + 26; y < band_h * 2 - 8; ++y)
            for (int x = W - 270; x < W - 30; ++x)
                fb_pixel(&fb, x, y, ((x + y) & 1) ? COLOR_RED : COLOR_BLUE);
    }
}


static void draw_ed057tc1_test_pattern(fb_t *chart)
{
    const int W = chart->width, H = chart->height;
    fb_fill_rect(chart, 8, 56, 194, H-104, COLOR_BLACK);
    fb_fill_rect(chart, 398, 56, 194, H-104, COLOR_YELLOW);
    fb_rect(chart, 8, 56, W-16, H-104, COLOR_BLACK);
    ui_draw_fixed_text(chart, 16, 16, "ED057TC1 BWY - EXPERIMENTAL", COLOR_BLACK, 1);
    ui_draw_fixed_text(chart, 24, 70, "BLACK 0", COLOR_WHITE, 1);
    ui_draw_fixed_text(chart, 224, 70, "WHITE 3", COLOR_BLACK, 1);
    ui_draw_fixed_text(chart, 424, 70, "YELLOW 4", COLOR_BLACK, 1);
    ui_draw_fixed_text(chart, 16, H-30, "600x448 / 134400 bytes / full only", COLOR_BLACK, 1);
}


static uint8_t *diagnostic_plane_alloc(size_t bytes, uint8_t fill, const char *name)
{
    /* All diagnostic planes are CPU input. Raw writers already use epd_bulk's
     * bounded DMA bounce; packed writers own a small DMA row. */
    uint8_t *plane = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!plane)
        plane = heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
    if (plane)
        memset(plane, fill, bytes);
    else
        ESP_LOGE(TAG, "diagnostic buffer alloc failed: panel=%d buffer=%s bytes=%u "
                 "psram_free/largest=%u/%u internal_free/largest=%u/%u dma_free/largest=%u/%u",
                 (int)s_panel, name, (unsigned)bytes,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    return plane;
}


static esp_err_t display_test_pattern_common(epd_ac073_diagnostic_t *out,
                                             const unsigned *epoch)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;
    uint8_t *buf = NULL;
    uint8_t *red = NULL;
    uint8_t *yellow = NULL;
    uint8_t *blue = NULL;
    uint8_t *green = NULL;
    uint8_t *orange = NULL;

    if (out) memset(out, 0, sizeof(*out));
    if (!s_epd_mutex || !s_epd_ready)
        return ESP_ERR_INVALID_STATE;

    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    epd_locked = true;
    if (epoch && !display_policy_epoch_is_current(*epoch)) {
        xSemaphoreGive(s_epd_mutex);
        return ESP_ERR_INVALID_STATE;
    }
    ac073_diag_begin();
    if (s_panel == EPD_PANEL_HUAWEI_398_A0_BWRY) {
        EPD_TRY(huawei_398_a0_full_ram_display(true));
        xSemaphoreGive(s_epd_mutex);
        epd_locked = false;
        ESP_LOGI(TAG, "A0 row-map diagnostic command complete; inspect panel");
        return ESP_OK;
    }

    int W = epd_width();
    int H = epd_height();
    int pb = epd_plane_bytes();
    int rb = W / 8;

    const bool packed = panel_is_e6_6c();
    if (!(buf = diagnostic_plane_alloc((size_t)pb, 0xFF, "pattern-black"))) goto no_mem;
    if (epd_has_red() && !(red = diagnostic_plane_alloc((size_t)pb, 0, "pattern-red"))) goto no_mem;
    if (epd_has_yellow() && !(yellow = diagnostic_plane_alloc((size_t)pb, 0, "pattern-yellow"))) goto no_mem;
    if (packed && !(blue = diagnostic_plane_alloc((size_t)pb, 0, "pattern-blue"))) goto no_mem;
    if (packed && !(green = diagnostic_plane_alloc((size_t)pb, 0, "pattern-green"))) goto no_mem;
    if (epd_panel_has_seven_color(s_panel) &&
        !(orange = diagnostic_plane_alloc((size_t)pb, 0, "pattern-orange"))) goto no_mem;
    unsigned plane_count = 1u + !!red + !!yellow + !!blue + !!green + !!orange;
    ESP_LOGI(TAG, "test pattern buffers: panel=%d planes=%u bytes=%u (PSRAM preferred, bounded DMA transfer)",
             (int)s_panel, plane_count, (unsigned)pb * plane_count);

    if (s_panel == EPD_PANEL_ED057TC1_BWY) {
        fb_t chart = {.width=W,.height=H,.row_bytes=rb,.plane_bytes=pb,.black=buf,.red=red,.yellow=yellow};
        draw_ed057tc1_test_pattern(&chart);
    } else if (panel_is_e6_6c()) {
        draw_e6_test_pattern(buf, red, yellow, blue, green, orange, pb, rb, W, H);
    } else if (s_panel == EPD_PANEL_REF_JD79668_42_BWRY) {
        draw_jd79668_test_pattern(buf, red, yellow, pb, rb, W, H);
    } else {
    int mid_x = W / 2, mid_y = H / 2;
    test_rect(buf, red, rb, 0, 0, W, H, 1, false);
    test_rect(buf, red, rb, 4, 4, W - 8, H - 8, 2, false);
    if (epd_has_red())
        test_rect(buf, red, rb, 10, 10, W - 20, H - 20, 1, true);

    int corner = W < 300 ? 44 : 58;
    test_checker(buf, red, rb, 14, 14, corner, corner, 2, false);
    test_checker(buf, red, rb, W - 14 - corner, 14, corner, corner, 4, false);
    test_checker(buf, red, rb, 14, H - 14 - corner, corner, corner, 6, false);
    test_checker(buf, red, rb, W - 14 - corner, H - 14 - corner, corner, corner, 8, false);

    for (int i = 0; i < 8; i++) {
        int x = 28 + i * 10;
        test_fill_rect(buf, red, rb, x, mid_y - 46, i + 1, 92, false);
    }
    for (int i = 0; i < 8; i++) {
        int y = mid_y + 8 + i * 8;
        test_fill_rect(buf, red, rb, 24, y, W / 2 - 48, i + 1, false);
    }

    test_rect(buf, red, rb, mid_x - 52, mid_y - 52, 104, 104, 1, false);
    test_rect(buf, red, rb, mid_x - 42, mid_y - 42, 84, 84, 2, false);
    test_fill_rect(buf, red, rb, mid_x - 28, mid_y - 28, 56, 56, false);
    test_checker(buf, red, rb, mid_x - 24, mid_y - 24, 48, 48, 4, false);

    if (epd_has_red()) {
        test_fill_rect(buf, red, rb, W - 96, mid_y - 46, 66, 28, true);
        test_rect(buf, red, rb, W - 96, mid_y - 8, 66, 54, 2, true);
        for (int i = 0; i < 5; i++)
            test_fill_rect(buf, red, rb, W - 92 + i * 12, mid_y + 58, i + 1, 48, true);
    }

    const char *label = "FPC-194 SSD1683 EDGE TEST";
    fb_t label_fb = {
        .black = buf,
        .red = red,
        .width = W,
        .height = H,
        .plane_bytes = pb,
        .row_bytes = rb,
    };
    int label_w = ui_fixed_text_width(&label_fb, label, 1);
    ui_draw_fixed_text(&label_fb, (W - label_w) / 2, H - 30, label,
                       COLOR_BLACK, 1);
    ui_draw_fixed_text(&label_fb, 18, mid_y - 66, "1-8px", COLOR_BLACK, 1);
    if (epd_has_red())
        ui_draw_fixed_text(&label_fb, W - 98, mid_y - 66, "RED",
                           COLOR_RED, 1);

    if (yellow) {
        for (int y = mid_y + 20; y < H - 20; y++) {
            for (int x = 20; x < mid_x - 20; x++) {
                size_t off = (size_t)y * rb + (size_t)(x >> 3);
                uint8_t bit = (uint8_t)(0x80u >> (x & 7));
                yellow[off] |= bit;
                buf[off] |= bit;
            }
        }
    }
    }

#if EPD_HAS_ROTATION_42
    if (epd_rotation() == 180) {
        rotate_plane_180(buf, pb, 1);
        rotate_plane_180(red, pb, 1);
        rotate_plane_180(yellow, pb, 1);
    }
#endif
    bool force_full = consume_force_full_refresh_request();
    if (force_full || s_uc8176_register_lut_active ||
        s_uc8179_register_lut_active)
        prepare_for_forced_full_refresh();
    if (s_panel == EPD_PANEL_REF_UC8176_42_BW)
        previous_bw_invalidate();
    EPD_TRY(panel_ensure_ready());

    if (s_panel == EPD_PANEL_ED057TC1_BWY) {
        EPD_TRY(panel_write_uc8159_interleaved(buf, yellow, 0xFF, 0));
        EPD_TRY(panel_desc()->refresh());
    } else if (epd_has_yellow() && panel_uses_bwry_2bpp()) {
        if (panel_desc()->data_mode == EPD_CMD_DATA_SSD2677_2BPP)
            EPD_TRY(panel_write_ssd2677_2bpp(buf, red, yellow, 0xFF, 0x00, 0x00));
        else
            EPD_TRY(panel_write_jd796xx_2bpp(buf, red, yellow, 0xFF, 0x00, 0x00));
        EPD_TRY(panel_desc()->refresh());
    } else if (panel_is_e6_6c()) {
        if (s_panel == EPD_PANEL_AC057TC1_7C)
            EPD_TRY(panel_write_ac057tc1(buf, red, yellow, blue, green, orange, 0xFF, 0));
        else if (s_panel == EPD_PANEL_AC073TC1_7C)
            EPD_TRY(panel_write_ac073tc1(buf, red, yellow, blue, green, orange, 0xFF, 0));
        else if (epd_panel_uses_el073tf1_encoding(s_panel))
            EPD_TRY(panel_write_el073tf1(buf, red, yellow, blue, green, 0xFF, 0));
        else if (panel_desc()->data_mode == EPD_CMD_DATA_E6_GDEH037E01_4BPP)
            EPD_TRY(panel_write_e6_gdeh037e01_4bpp(buf, red, yellow, blue, green,
                                                   0xFF, 0x00, 0x00, 0x00, 0x00));
        else
            EPD_TRY(panel_write_e6_37_6c(buf, red, yellow, blue, green,
                                 0xFF, 0x00, 0x00, 0x00, 0x00));
        EPD_TRY(panel_desc()->refresh());
    } else {
        EPD_TRY(panel_write_bw_red(buf, red, pb));
    }

    free(yellow);
    yellow = NULL;
    free(blue);
    blue = NULL;
    free(green);
    green = NULL;
    free(orange);
    orange = NULL;
    free(red);
    red = NULL;
    free(buf);
    buf = NULL;
    ac073_diag_finish(ESP_OK);
    if (out && s_panel == EPD_PANEL_AC073TC1_7C) *out = s_ac073_diag;
    xSemaphoreGive(s_epd_mutex);
    epd_locked = false;
    ESP_LOGI(TAG, "test pattern done");
    return ESP_OK;

no_mem:
    epd_err = ESP_ERR_NO_MEM;
epd_fail:
    free(buf);
    free(red);
    free(yellow);
    free(blue);
    free(green);
    free(orange);
    epd_failure(epd_err);
    if (epd_locked) {
        ac073_diag_finish(epd_err);
        if (out && s_panel == EPD_PANEL_AC073TC1_7C) *out = s_ac073_diag;
    }
    if (epd_locked) xSemaphoreGive(s_epd_mutex);
    return epd_err;
}


/* Four input codes, deliberately using the factory MTP waveform. Each pixel
 * within a stripe has exactly one code; there is no quantizer in this path. */
esp_err_t epd_jd37_code_bars(unsigned epoch)
{
    if (!s_epd_mutex || !s_epd_ready || !epoch) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    esp_err_t epd_err = ESP_OK;
    if (!panel_is_jd79668_42() || epd_width()!=400 || epd_height()!=300) {
        epd_err = ESP_ERR_NOT_SUPPORTED;
        goto done;
    }
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto done;
    }
    uint8_t row[100];
    for (unsigned code=0; code<4; ++code) memset(row+25*code, 0x55u*code, 25);
    s_panel_seq_done = false;
    EPD_TRY(panel_ensure_ready());
    EPD_TRY(ref_jd796xx_full_window());
    EPD_TRY(epd_cmd(0x10));
    for (int y=0; y<300; ++y) EPD_TRY(epd_bulk(row,sizeof(row)));
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }
    EPD_TRY(ref_jd796xx_refresh());
    goto done;
epd_fail:
    epd_failure(epd_err);
done:
    xSemaphoreGive(s_epd_mutex);
    return epd_err;
}

/* UC8176 register mode. Initial conditioning and B/W endpoints follow
 * Waveshare EPD_4in2.c, Init_4Gray (d6e11eaa, MIT, notice in epd_internal.h).
 * Each six-byte group is drive levels, four frame counts, then repetitions.
 * The trial redistributes one frame between like-polarity slots of each 0x99
 * finishing group. Total duration and totals per polarity match the reference.
 * Both middle levels were visually distinguishable on the tested WFH0420CZ35. */
static const uint8_t id26_gray_lut[5][42] = {
    {0x00,10,0,0,0,1,  0x60,20,20,0,0,1,  0x00,20,0,0,0,1,   0x00,19,10,1,0,1}, /* VCOM */
    {0x40,10,0,0,0,1,  0x90,20,20,0,0,1,  0x10,20,10,0,0,1,  0xA0,19,1,0,0,1},  /* WW */
    {0x40,10,0,0,0,1,  0x90,20,20,0,0,1,  0x00,20,10,0,0,1,  0x99,11,1,4,4,1},  /* BW */
    {0x40,10,0,0,0,1,  0x90,20,20,0,0,1,  0x00,20,10,0,0,1,  0x99,12,4,3,1,1},  /* WB */
    {0x80,10,0,0,0,1,  0x90,20,20,0,0,1,  0x20,20,10,0,0,1,  0x50,19,1,0,0,1},  /* BB */
};

typedef enum {
    ID26_FOUR_GRAY, ID26_WHITE_BASE, ID26_COARSE_PULSE, ID26_FINE_PULSE, ID26_SINGLE_PULSE
} id26_gray_pass_t;

/* Initial 100 Hz exposure sweep, in the direction white -> black. Invert the
 * measured four coarse-only anchors from the v1 mirrored ramp at 50 Hz. */
static const uint8_t id26_exposure_frames[16] = {
    0, 1, 3, 4, 6, 7, 9, 10, 11, 13, 14, 15, 17, 20, 22, 24
};

/* Only generated test bars need this mapping. Uploaded levels already
 * follow the physical pixel order, and the two-row 16-step ramp is symmetric. */
static bool inverted_gray_card(const uint8_t *frame)
{
#if EPD_HAS_ROTATION_42
    return !frame && epd_rotation() == 180;
#else
    (void)frame;
    return false;
#endif
}

static esp_err_t id26_send_gray_pass(uint8_t *row, const uint8_t *frame,
                                     unsigned epoch, id26_gray_pass_t pass, unsigned group,
                                     const uint8_t *exposures)
{
    enum { WIDTH = 400, HEIGHT = 300, ROW_BYTES = WIDTH / 8 };
    const bool inverted = inverted_gray_card(frame);
    esp_err_t epd_err = ESP_OK;
    for (int plane = 0; plane < 2; ++plane) {
        EPD_TRY(epd_cmd(plane == 0 ? 0x10 : 0x13));
        for (int y = 0; y < HEIGHT; ++y) {
            if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
            memset(row, pass == ID26_WHITE_BASE ? 0xFF : 0, ROW_BYTES);
            if (pass != ID26_WHITE_BASE) {
                for (int x = 0; x < WIDTH; ++x) {
                    unsigned code;
                    if (pass == ID26_FOUR_GRAY) {
                        code = frame ? (frame[y * (WIDTH / 4) + x / 4] >> (6 - 2 * (x % 4))) & 3u
                                     : (unsigned)(inverted ? WIDTH - 1 - x : x) / 100;
                    } else {
                        unsigned gray = frame ? (frame[y * (WIDTH / 2) + x / 2] >> ((x & 1) ? 0 : 4)) & 15u
                                              : (unsigned)(y < HEIGHT / 2 ? x : WIDTH - 1 - x) / 25;
                        if (pass == ID26_SINGLE_PULSE) {
                            unsigned darkness = 15 - gray;
                            unsigned first = 1 + 3 * group;
                            /* WW holds the previous shade in all other groups. */
                            code = darkness >= first && darkness < first + 3
                                       ? 2 - (darkness - first) : 3;
                        } else {
                            code = pass == ID26_COARSE_PULSE ? gray >> 2 : gray & 3u;
                        }
                    }
                    if (code & (2u >> plane)) row[x / 8] |= 0x80u >> (x % 8);
                }
            }
            EPD_TRY(epd_bulk(row, ROW_BYTES));
        }
    }
    for (unsigned bank = 0; bank < 6; ++bank) {
        size_t length = sizeof(id26_gray_lut[0]);
        if (pass == ID26_FOUR_GRAY || pass == ID26_WHITE_BASE) {
            memcpy(row, id26_gray_lut[bank == 5 ? 1 : bank], length);
        } else {
            /* Banks VCOM, WW, BW, WB, BB, border. Bits 01 drive toward black.
             * Darken for the first 0/1/2/3 time slots, followed by one
             * grounded frame. WW holds the pixel, BB gets the longest pulse. */
            static const uint8_t drive[] = {0x00, 0x00, 0x50, 0x40, 0x54, 0x00};
            memset(row, 0, length);
            row[0] = drive[bank];
            if (pass == ID26_SINGLE_PULSE) {
                row[1] = exposures[0];
                row[2] = exposures[1] - exposures[0];
                row[3] = exposures[2] - exposures[1];
            } else {
                row[1] = row[2] = row[3] = pass == ID26_COARSE_PULSE ? 4 : 1;
            }
            row[5] = 1;
            row[7] = row[11] = 1;
        }
        EPD_TRY(epd_cmd(0x20 + bank));
        EPD_TRY(epd_bulk(row, length));
    }
    if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("refresh", true));
    power_mgr_note_epd_refresh_complete();
epd_fail:
    return epd_err;
}

typedef enum { ID26_GRAY4, ID26_GRAY16_WEIGHTED, ID26_GRAY16_EXPOSURE, ID26_GRAY16_HIGHLIGHT } id26_gray_mode_t;

static esp_err_t id26_gray_draw_locked(const uint8_t *frame, size_t bytes, unsigned epoch,
                                       id26_gray_mode_t mode, bool clock_frame, epd_panel_t target)
{
    enum { WIDTH = 400, HEIGHT = 300, ROW_BYTES = WIDTH / 8 };
    size_t frame_bytes = mode == ID26_GRAY4 ? WIDTH * HEIGHT / 4 : WIDTH * HEIGHT / 2;
    if (bytes != (frame ? frame_bytes : 0)) return ESP_ERR_INVALID_SIZE;
    if (!s_epd_mutex || !s_epd_ready || !epoch) return ESP_ERR_INVALID_STATE;
    esp_err_t epd_err = ESP_OK;
    uint8_t *row = NULL;
    bool power_started = false;
    if (s_panel != target || (target != EPD_PANEL_REF_UC8176_42_BW && target != EPD_PANEL_REF_UC8176_42_BWR) ||
        epd_width() != WIDTH || epd_height() != HEIGHT) {
        epd_err = ESP_ERR_NOT_SUPPORTED;
        goto done;
    }
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto done;
    }
    row = heap_caps_malloc(ROW_BYTES, MALLOC_CAP_DMA);
    if (!row) { epd_err = ESP_ERR_NO_MEM; goto done; }
    prepare_for_forced_full_refresh();
    s_uc8176_register_lut_active = false;
    if (!clock_frame) epd_request_full_refresh_next();
    EPD_TRY(epd_hw_reset());
    if (target == EPD_PANEL_REF_UC8176_42_BW) {
        EPD_TRY(cmd5(0x01, 0x03, 0x00, 0x2B, 0x2B, 0x13));
        EPD_TRY(cmd3(0x06, 0x17, 0x17, 0x17));
    }
    power_started = true;
    EPD_TRY(epd_cmd(0x04));
    delay_ms_minimum(20);
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(cmd1(0x00, 0x3F));
    EPD_TRY(cmd1(0x30, 0x3C));
    EPD_TRY(ref_send_tres());
    if (target == EPD_PANEL_REF_UC8176_42_BW) EPD_TRY(cmd1(0x82, 0x12));
    EPD_TRY(cmd1(0x50, 0x97));
    if (mode == ID26_GRAY4) {
        EPD_TRY(id26_send_gray_pass(row, frame, epoch, ID26_FOUR_GRAY, 0, NULL));
    } else {
        EPD_TRY(id26_send_gray_pass(row, NULL, epoch, ID26_WHITE_BASE, 0, NULL));
        if (mode == ID26_GRAY16_EXPOSURE || mode == ID26_GRAY16_HIGHLIGHT) {
            /* R30h: M=7,N=2, nominal 100 Hz. The white base uses 0x3C/50 Hz. */
            EPD_TRY(cmd1(0x30, 0x3A));
            for (unsigned group = 0; group < 5; ++group) {
                const uint8_t *widths = &id26_exposure_frames[1 + 3 * group];
                /* On this glass one frame merged with white. Keep the other
                 * two cumulative durations and the total group length intact. */
                static const uint8_t highlights[] = {2, 3, 4};
                if (mode == ID26_GRAY16_HIGHLIGHT && group == 0) widths = highlights;
                EPD_TRY(id26_send_gray_pass(row, frame, epoch, ID26_SINGLE_PULSE, group, widths));
            }
        } else {
            EPD_TRY(id26_send_gray_pass(row, frame, epoch, ID26_COARSE_PULSE, 0, NULL));
            EPD_TRY(id26_send_gray_pass(row, frame, epoch, ID26_FINE_PULSE, 0, NULL));
        }
    }

epd_fail:
    if (power_started) {
        if (epd_err != ESP_OK && gpio_get_level(PIN_EPD_BUSY) != busy_idle_effective())
            (void)epd_hw_reset();
        esp_err_t off = epd_cmd(0x02);
        if (off == ESP_OK) {
            delay_ms_minimum(20);
            off = epd_wait_ready("poweroff", false);
        }
        if (off != ESP_OK) (void)epd_hw_reset();
        if (epd_err == ESP_OK) epd_err = off;
    }
    if (epd_err == ESP_OK && !display_policy_epoch_is_current(epoch)) epd_err = ESP_ERR_INVALID_STATE;
    epd_failure(epd_err);
done:
    free(row);
    return epd_err;
}

static esp_err_t id26_gray_trial(const uint8_t *frame,size_t bytes,unsigned epoch,id26_gray_mode_t mode)
{
    if (!s_epd_mutex || !s_epd_ready || !epoch) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    esp_err_t epd_err=id26_gray_draw_locked(frame,bytes,epoch,mode,false,EPD_PANEL_REF_UC8176_42_BW);
    xSemaphoreGive(s_epd_mutex);
    return epd_err;
}

static bool id26_binary_clock_window(const fb_t *fb, epd_dirty_rect_t *rect)
{
    if (!epd_find_dirty_rect(s_previous_bw, fb->black, rect)) return false;
    /* A changed gray value can have the same monochrome threshold. Check the
     * full frame outside the window, and both optical states inside it. */
    for (int y=0; y<fb->height; ++y) {
        for (int x=0; x<fb->width; x+=2) {
            size_t off=((size_t)y*fb->width+x)/2;
            uint8_t a=s_id26_clock_gray[off], b=fb->photo_gray16[off];
            if(y>=rect->y && y<rect->y+rect->h && x>=rect->x && x<rect->x+rect->w) {
                if ((a!=0 && a!=0x0f && a!=0xf0 && a!=0xff) ||
                    (b!=0 && b!=0x0f && b!=0xf0 && b!=0xff)) return false;
            } else if (a!=b) return false;
        }
    }
    return true;
}

static esp_err_t id26_clock_refresh(fb_t *fb, epd_refresh_mode_t mode, unsigned epoch)
{
    if (!s_epd_mutex || !s_epd_ready || !epoch) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    esp_err_t err=ESP_ERR_INVALID_STATE;
    if (s_panel!=EPD_PANEL_REF_UC8176_42_BW || !display_policy_epoch_is_current(epoch)) goto done;
    bool forced=consume_force_full_refresh_request();
    bool partial=!forced && mode==EPD_REFRESH_PARTIAL && epd_refresh_mode_supported(EPD_REFRESH_PARTIAL) &&
                 s_id26_clock_gray && previous_bw_matches_current_panel();
    if(partial && !memcmp(s_id26_clock_gray, fb->photo_gray16, 60000)) {err=ESP_OK;goto done;}
    epd_dirty_rect_t rect;
    partial=partial && s_experimental_refresh_count<UC8176_EXPERIMENTAL_REFRESH_LIMIT &&
            id26_binary_clock_window(fb,&rect);
    if(partial) {
        err=s_uc8176_register_lut_active?ESP_OK:panel_run_full_init();
        if(err==ESP_OK && display_policy_epoch_is_current(epoch))
            err=uc8176_refresh_region(s_previous_bw,fb->black,&rect);
        else if(err==ESP_OK)err=ESP_ERR_INVALID_STATE;
        if(err==ESP_OK) {
            ++s_experimental_refresh_count;
            power_mgr_note_epd_refresh_complete();
            ESP_LOGI(TAG,"ID26 clock BW partial %d,%d %dx%d count=%u",rect.x,rect.y,rect.w,rect.h,s_experimental_refresh_count);
        }
    } else {
        err=id26_gray_draw_locked(fb->photo_gray16,60000,epoch,ID26_GRAY16_HIGHLIGHT,true,EPD_PANEL_REF_UC8176_42_BW);
        if(err==ESP_OK)ESP_LOGI(TAG,"ID26 clock gray16 full");
    }
    if(err==ESP_OK && !display_policy_epoch_is_current(epoch))err=ESP_ERR_INVALID_STATE;
    if(err==ESP_OK && previous_bw_store(fb->black,fb->plane_bytes)) {
        s_id26_clock_gray=fb->photo_gray16;
        fb->photo_gray16=NULL;
    }
    /* Other pages must rebuild their own optical baseline. */
    s_panel_seq_done=false;
    epd_failure(err);
done:
    xSemaphoreGive(s_epd_mutex);
    return err;
}

esp_err_t epd_id26_gray_trial(const uint8_t *frame, size_t bytes, unsigned epoch)
{
    return id26_gray_trial(frame, bytes, epoch, ID26_GRAY4);
}

esp_err_t epd_id26_gray16_trial(const uint8_t *frame, size_t bytes, unsigned epoch)
{
    return id26_gray_trial(frame, bytes, epoch, ID26_GRAY16_WEIGHTED);
}

esp_err_t epd_id26_gray16_exposure_trial(const uint8_t *frame, size_t bytes, unsigned epoch)
{
    return id26_gray_trial(frame, bytes, epoch, ID26_GRAY16_EXPOSURE);
}

esp_err_t epd_id26_gray16_highlight_trial(const uint8_t *frame, size_t bytes, unsigned epoch)
{
    return id26_gray_trial(frame, bytes, epoch, ID26_GRAY16_HIGHLIGHT);
}

/* HINK-E0583A51 A0 (2023-08), command table pp.9-10 and KW DDX table
 * pp.24-25. With DDX=01 the (OLD,NEW) pairs 00/01/10/11 address
 * KK/KW/WK/WW respectively. Each intermediate pixel receives one pulse
 * from an OTP-established white base. The two endpoints retain OTP ink. */
enum { HINK_GRAY_MIDTONES=14 };
typedef enum { HINK_GRAY_ORIGINAL, HINK_GRAY_FINE, HINK_GRAY_GRAIN_CARD, HINK_GRAY_LIFT, HINK_GRAY_PORTRAIT } hink_gray_mode_t;
static esp_err_t hink_gray_pass(const uint8_t *frame, uint8_t *scratch, unsigned pass, unsigned epoch,
                                const uint8_t pulse_frames[HINK_GRAY_MIDTONES], hink_gray_mode_t mode)
{
    enum { W=648, H=480, ROW=W/8, CHUNK_ROWS=8 };
    esp_err_t epd_err=ESP_OK;
    const bool grain_card=mode==HINK_GRAY_GRAIN_CARD;
    const bool lift=mode==HINK_GRAY_LIFT || mode==HINK_GRAY_PORTRAIT;
    /* A/B uses the same eight input labels in both rows (black on left).
     * Black-to-white exposure times are trial values, not optical matches. */
    static const uint8_t chart_codes[]={0,3,5,8,9,10,12,15};
    /* Nearest reverse exposure to each measured V2 brightness, tested on
     * this A51 at 200 Hz. Adjacent inputs can intentionally share ink. */
    static const uint8_t portrait_map[]={0,2,2,3,4,4,5,6,6,7,7,8,9,10,14,15};
    uint8_t upper[16],lower[16];
    for (unsigned shade=0;shade<16;shade++) {
        unsigned target=mode==HINK_GRAY_PORTRAIT?portrait_map[shade]:shade;
        unsigned intensity=lift?target:15-target;
        if (!pass) upper[shade]=(lift?target==15:target!=0) ? 3 : 0;
        else if (grain_card) upper[shade]=shade==chart_codes[pass] ? 2 : 3;
        else if (intensity>0 && intensity<15 && (intensity-1)/3==pass-1)
            upper[shade]=2-(intensity-1)%3;
        else upper[shade]=3;
        if (grain_card)
            lower[shade]=!pass ? (shade==15 ? 3 : 0) : (shade==chart_codes[pass] ? 1 : 3);
    }
    if (pass) {
        /* Payload excludes the command byte. Only WW and border use 7 groups;
         * VCOM/KW/WK/KK use 10. Keep the panel's rail and VCOM settings. */
        static const uint8_t lengths[]={60,42,60,60,60,42};
        static const uint8_t drive[]={0,0,0x50,0x40,0x54,0};
        static const uint8_t compare_drive[]={0,0,0x20,0x40,0,0}; /* KW: reverse in B; WK: forward in A */
        unsigned a,b,c;
        if (grain_card) {
            unsigned target=chart_codes[pass];
            a=pulse_frames[14-target];
            b=pulse_frames[target-1];
            c=0;
        } else {
            unsigned first=(pass-1)*3;
            a=pulse_frames[first];
            b=pulse_frames[first+1]-a;
            c=first+2<HINK_GRAY_MIDTONES ? pulse_frames[first+2]-pulse_frames[first+1] : 0;
        }
        for (unsigned bank=0;bank<6;bank++) {
            memset(scratch,0,lengths[bank]);
            scratch[0]=grain_card?compare_drive[bank]:(lift?(drive[bank]<<1):drive[bank]);
            scratch[1]=a;scratch[2]=b;scratch[3]=c;
            scratch[4]=1;scratch[5]=1; /* end with a grounded slot */
            EPD_TRY(epd_cmd(0x20+bank));
            EPD_TRY(epd_bulk(scratch,lengths[bank]));
        }
    }
    for (unsigned plane=0;plane<2;plane++) {
        EPD_TRY(epd_cmd(plane ? 0x13 : 0x10));
        for (unsigned top=0;top<H;top+=CHUNK_ROWS) {
            if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
            memset(scratch,0,ROW*CHUNK_ROWS);
            for (unsigned line=0;line<CHUNK_ROWS;line++) {
                unsigned y=top+line;
                const uint8_t *pair=grain_card && y>=H/2 ? lower : upper;
                for (unsigned x=0;x<W;x++) {
                    unsigned shade=grain_card ? chart_codes[x*8/W]
                                         : frame ? (frame[y*(W/2)+x/2]>>(x%2?0:4))&15
                                         : (y<H/2 ? x : W-1-x)*16/W;
                    if (pair[shade]&(2u>>plane)) scratch[line*ROW+x/8]|=0x80u>>(x%8);
                }
            }
            EPD_TRY(epd_bulk(scratch,ROW*CHUNK_ROWS));
        }
    }
    if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("refresh",true));
epd_fail:
    return epd_err;
}

static esp_err_t hink_gray_trial(const uint8_t *frame,size_t bytes,unsigned epoch,hink_gray_mode_t mode)
{
    static const uint8_t original[HINK_GRAY_MIDTONES]={1,2,3,4,5,6,7,8,10,12,14,16,19,22};
    /* Invert the monotone portion of the photographed V1 ramps after
     * normalizing each to its own endpoints. R30h=0x0f gives a nominal
     * 5 ms step instead of 20 ms at the 50 Hz reset setting. */
    static const uint8_t fine[HINK_GRAY_MIDTONES]={2,4,5,6,7,8,9,10,12,13,15,17,20,24};
    static const uint8_t lift[HINK_GRAY_MIDTONES]={1,2,3,4,5,6,7,8,9,10,12,14,17,21};
    const uint8_t *frames=mode==HINK_GRAY_ORIGINAL?original:
        (mode==HINK_GRAY_LIFT||mode==HINK_GRAY_PORTRAIT)?lift:fine;
    if (bytes!=(frame?648u*480/2:0)) return ESP_ERR_INVALID_SIZE;
    if (!s_epd_ready || !s_epd_mutex || !epoch) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_epd_mutex,portMAX_DELAY);
    esp_err_t epd_err=ESP_ERR_NOT_SUPPORTED;
    uint8_t *scratch=NULL;
    if (s_panel!=EPD_PANEL_HINK_E0583A51_BW || epd_width()!=648 || epd_height()!=480) goto done;
    epd_err=ESP_ERR_INVALID_STATE;
    if (!display_policy_epoch_is_current(epoch)) goto done;
    scratch=heap_caps_malloc((648/8)*8,MALLOC_CAP_DMA);
    if (!scratch) {epd_err=ESP_ERR_NO_MEM;goto done;}
    prepare_for_forced_full_refresh();
    epd_request_full_refresh_next();
    if (frame && (mode == HINK_GRAY_FINE || mode == HINK_GRAY_PORTRAIT)) {
        /* The photo's first OTP pass contains image data, so it cannot erase
         * the previous image uniformly. Condition the glass before that pass,
         * including when a direct-display caller requested a fast refresh. */
        epd_err = condition_content_locked(EPD_REFRESH_FULL, &epoch);
        if (epd_err == ESP_ERR_INVALID_STATE && !display_policy_epoch_is_current(epoch))
            goto done;
        if (epd_err != ESP_OK) goto epd_fail;
    }
    EPD_TRY(panel_ensure_ready()); /* resets; powers on in OTP KW, NEW-only */
    bool grain_card=mode==HINK_GRAY_GRAIN_CARD;
    for (unsigned pass=0;pass<(grain_card?7u:6u);pass++) {
        if (!display_policy_epoch_is_current(epoch)) {epd_err=ESP_ERR_INVALID_STATE;break;}
        if (pass==1) {
            EPD_TRY(cmd1(0x00,0x3f));       /* KW, register LUT */
            if (mode!=HINK_GRAY_ORIGINAL) EPD_TRY(cmd1(0x30,0x0f));
            EPD_TRY(cmd2(0x50,0x21,0x07)); /* select waveforms with OLD + NEW */
        }
        epd_err=hink_gray_pass(frame,scratch,pass,epoch,frames,mode);
        if (epd_err==ESP_ERR_INVALID_STATE && !display_policy_epoch_is_current(epoch)) break;
        if (epd_err!=ESP_OK) goto epd_fail;
    }
    {
        esp_err_t off=hink_e0583a51_poweroff_sleep();
        if (off!=ESP_OK) {epd_err=off;goto epd_fail;}
    }
    if (!display_policy_epoch_is_current(epoch)) epd_err=ESP_ERR_INVALID_STATE;
    if (epd_err==ESP_OK) power_mgr_note_epd_refresh_complete();
    goto done;
epd_fail:
    /* A failed bus or BUSY wait cannot confirm a power-off command. Hold
     * hardware reset low; the next normal full init explicitly releases it. */
    (void)gpio_set_level(PIN_EPD_RST,0);
    epd_failure(epd_err);
done:
    free(scratch);
    xSemaphoreGive(s_epd_mutex);
    return epd_err;
}

esp_err_t epd_hink_gray16_trial(const uint8_t *frame,size_t bytes,unsigned epoch)
{
    return hink_gray_trial(frame,bytes,epoch,HINK_GRAY_ORIGINAL);
}

esp_err_t epd_hink_gray16_trial_v2(const uint8_t *frame,size_t bytes,unsigned epoch)
{
    return hink_gray_trial(frame,bytes,epoch,HINK_GRAY_FINE);
}

esp_err_t epd_hink_gray_grain_card(unsigned epoch)
{
    return hink_gray_trial(NULL,0,epoch,HINK_GRAY_GRAIN_CARD);
}

esp_err_t epd_hink_gray_lift_trial(const uint8_t *frame,size_t bytes,unsigned epoch)
{
    return hink_gray_trial(frame,bytes,epoch,HINK_GRAY_LIFT);
}

esp_err_t epd_hink_portrait_photo(const uint8_t *frame,size_t bytes,unsigned epoch)
{
    return hink_gray_trial(frame,bytes,epoch,HINK_GRAY_PORTRAIT);
}

/* The two halves run in opposite directions, matching the ID26 calibration card. */
static unsigned gray42_pixel(const uint8_t *frame, int x, int y)
{
    if (!frame) return (unsigned)(y < 150 ? x : 399 - x) / 25;
    uint8_t pair = frame[y * 200 + x / 2];
    return (pair >> ((x & 1) ? 0 : 4)) & 15;
}

/* Experimental optical transition test, JD79668AA section 8.2.11.
 * Pass 1 establishes B/B/W/W. Pass 2 requests B/W/B/W at a fixed frame rate.
 * Only the glass can show whether these histories produce neutral grays.
 * MTP supplies both complete waveforms; power settings are identical. */
static esp_err_t jd37_history_trial(const uint8_t *frame, size_t bytes, unsigned epoch,
                                    unsigned requested_hz, bool history16)
{
    if (requested_hz != 100 && requested_hz != 120) return ESP_ERR_INVALID_ARG;
    const uint8_t target_pll = requested_hz == 120 ? 0x07 : 0x06;
    const bool inverted = inverted_gray_card(frame);
    if (bytes != (frame ? (history16 ? 60000u : 30000u) : 0u)) return ESP_ERR_INVALID_SIZE;
    if (!s_epd_ready || !s_epd_mutex || !epoch) return ESP_ERR_INVALID_STATE;
    esp_err_t epd_err = ESP_OK;
    uint8_t *row = NULL;
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    if (!panel_is_jd79668_42() || epd_width()!=400 || epd_height()!=300) {
        epd_err=ESP_ERR_NOT_SUPPORTED;
        goto done;
    }
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err=ESP_ERR_INVALID_STATE;
        goto done;
    }
    row=heap_caps_malloc(100, MALLOC_CAP_DMA);
    if (!row) { epd_err=ESP_ERR_NO_MEM; goto done; }
    if (history16) {
        prepare_for_forced_full_refresh();
        epd_request_full_refresh_next();
    }
    s_panel_seq_done=false; /* Each pass powers off. Next ordinary frame must reinitialize. */
    const int passes = history16 ? 4 : 2;
    for (int pass=0;pass<passes;pass++) {
        if (!display_policy_epoch_is_current(epoch)) { epd_err=ESP_ERR_INVALID_STATE; goto epd_fail; }
        ESP_LOGI(TAG,"JD37 gray trial pass %d/%d",pass+1,passes);
        EPD_TRY(jd37_init_with_pll(pass == 0 ? 0x08 : target_pll));
        EPD_TRY(epd_cmd(0x10));
        for (int y=0;y<300;y++) {
            if (!display_policy_epoch_is_current(epoch)) break;
            for (int x=0;x<100;x++) {
                if (history16) {
                    uint8_t packed=0;
                    for (int k=0;k<4;k++)
                        packed=(packed<<2)|((gray42_pixel(frame,4*x+k,y)>>(3-pass))&1);
                    row[x]=packed;
                    continue;
                }
                uint8_t four=frame ? frame[y*100+x] : (uint8_t)(0x55*((inverted ? 99-x : x)/25));
                row[x]=pass==0 ? ((four>>1)&0x55) : (four&0x55);
            }
            EPD_TRY(epd_bulk(row,100));
        }
        bool current=display_policy_epoch_is_current(epoch);
        if (current) EPD_TRY(ref_jd796xx_refresh());
        EPD_TRY(cmd1(0x02,0x00));
        delay_ms_minimum(30);
        EPD_TRY(epd_wait_ready("power-off",false));
        if (!current || !display_policy_epoch_is_current(epoch)) {
            epd_err=ESP_ERR_INVALID_STATE;goto epd_fail;
        }
    }
    power_mgr_note_epd_refresh_complete();
    goto done;
epd_fail:
    epd_failure(epd_err);
done:
    free(row);
    xSemaphoreGive(s_epd_mutex);
    return epd_err;
}

esp_err_t epd_jd37_gray_trial(const uint8_t *frame, size_t bytes, unsigned epoch, unsigned requested_hz)
{
    return jd37_history_trial(frame,bytes,epoch,requested_hz,false);
}

/* Solomon Systech SSD1619A rev 0.10 fig 6-6, SSD1683 rev 1.0 fig 6-6
 * (three-color LUT addressing). Start from an OTP white refresh; only the
 * black source bank pulses, red RAM stays zero. Four bit planes accumulate
 * 1, 2, 4 and 8 nominal frames. This is an exposure trial, not calibrated
 * reflectance. Panel-specific gate, source and VCOM voltages stay in effect. */
static esp_err_t gray42_ssd_locked(epd_panel_t panel, const uint8_t *frame, unsigned epoch)
{
    bool ssd1683 = panel == EPD_PANEL_REF_SSD1683_42_BWR || panel == EPD_PANEL_REF_SSD1683_42_LEGACY ||
                   panel == EPD_PANEL_REF_SSD1683_42_BW || panel == EPD_PANEL_FPC194_SSD1683_42_BWR;
    esp_err_t epd_err = ESP_OK;
    uint8_t lut[227] = {0};
    uint8_t *row = heap_caps_malloc(50, MALLOC_CAP_DMA);
    if (!row) return ESP_ERR_NO_MEM;
    prepare_for_forced_full_refresh();
    epd_request_full_refresh_next();
    EPD_TRY(epd_clear_to_white_locked());
    /* ID36's factory refresh inverts red RAM. Restore direct addressing for
     * the custom LUT or an all-zero red plane can select LUT2/3 throughout. */
    if (panel==EPD_PANEL_REF_SSD1619_42_BWR) EPD_TRY(cmd2(0x21,0,0));
    for (unsigned bit=0;bit<4;bit++) {
        if (!display_policy_epoch_is_current(epoch)) { epd_err=ESP_ERR_INVALID_STATE; goto epd_fail; }
        unsigned duration=1u<<bit;
        if (ssd1683) {
            /* C, R, W, B each own 56 bytes. Run phase A once, with VSH1
             * only on B. SR=1 enables the AB pair. FR=2 as in 4in2 V2. */
            for (int bank=0;bank<4;bank++) {
                lut[56*bank]=1;
                lut[56*bank+1]=(bank==3 ? 0x40 : 0) | duration;
                lut[56*bank+5]=1;
            }
            lut[224]=2;
        } else {
            lut[0]=0x40;          /* LUT0 black, group 0, phase A = VSH1 */
            lut[35]=duration;     /* TP0A; on SSD1619A RP=0 runs once */
        }
        EPD_TRY(epd_cmd(0x32));
        EPD_TRY(epd_bulk(lut,ssd1683 ? 227 : 70));
        EPD_TRY(ssd1619_cursor_home());
        EPD_TRY(epd_cmd(0x26));
        EPD_TRY(epd_fill(0,15000));
        EPD_TRY(ssd1619_cursor_home());
        EPD_TRY(epd_cmd(0x24));
        for (int y=0;y<300;y++) {
            if (!display_policy_epoch_is_current(epoch)) { epd_err=ESP_ERR_INVALID_STATE; goto epd_fail; }
            memset(row,0xff,50);
            for (int x=0;x<400;x++)
                if ((15-gray42_pixel(frame,x,y)) & duration) row[x/8] &= ~(0x80u>>(x%8));
            EPD_TRY(epd_bulk(row,50));
        }
        if (!display_policy_epoch_is_current(epoch)) { epd_err=ESP_ERR_INVALID_STATE; goto epd_fail; }
        EPD_TRY(cmd1(0x22,0xC7)); /* clock + analog, custom LUT display, both off */
        EPD_TRY(epd_cmd(0x20));
        EPD_TRY(epd_wait_ready("refresh",true));
        power_mgr_note_epd_refresh_complete();
    }
epd_fail:
    free(row);
    s_panel_seq_done=false;
    return epd_failure(epd_err);
}

/* SSD1619A rev 0.10, table 6-4 and fig 6-6. The native OTP supplies solid
 * black, red and paper-white anchors. For intermediate shades, move toward
 * white with VSL. LUT0 holds, LUT1 lightens black, LUT2/3 lighten red.
 * Relative exposure is experimental; drive-rail settings remain panel-specific. */
typedef enum { GRAY42_MONO, BWR42_WEIGHTED, BWR42_SINGLE_PULSE } gray42_trial_kind_t;

static unsigned bwr42_ram_code(unsigned sample, int pass, gray42_trial_kind_t kind)
{
    unsigned shade=sample&7;
    bool red=(sample&8)!=0;
    if (pass==0) return shade==0 ? 1 : (red ? 3 : 0);
    if (kind==BWR42_SINGLE_PULSE) {
        /* Passes 1..6 each address one interior shade (6..1). */
        if (shade!=(unsigned)(7-pass)) return 0;
    } else if (shade==0 || !((7-shade)&(1u<<(pass-1)))) return 0;
    return red ? 2 : 1;
}

static esp_err_t bwr42_ssd1619_locked(epd_panel_t panel, const uint8_t *frame, unsigned epoch,
                                    gray42_trial_kind_t kind)
{
    uint8_t *row=heap_caps_malloc(50,MALLOC_CAP_DMA);
    if (!row) return ESP_ERR_NO_MEM;
    esp_err_t epd_err=ESP_OK;
    uint8_t lut[70]={0};
    lut[7]=0x80;              /* white bank: VSL in phase A */
    bool single=kind==BWR42_SINGLE_PULSE;
    const bool inverted=inverted_gray_card(frame);
    lut[14]=lut[21]=single ? 0x20 : 0xa0; /* V2 red uses only B, independently of black in A. */
    /* Dark -> light, candidate nominal frame counts. V1's dark grays merged,
     * the last gray-to-white gap was large, and split red pulses crossed the
     * middle shades on the supplied card. Endpoints retain their OTP base. */
    static const uint8_t black_frames[]={7,10,12,15,18,22};
    static const uint8_t red_frames[]  ={2, 4, 7,11,17,23};
    prepare_for_forced_full_refresh();
    epd_request_full_refresh_next();
    EPD_TRY(panel_ensure_ready());
    for (int pass=0;pass<(single?7:4);pass++) {
        if (!display_policy_epoch_is_current(epoch)) { epd_err=ESP_ERR_INVALID_STATE; goto epd_fail; }
        if (pass>0) {
            if (pass==1) EPD_TRY(cmd2(0x21,0,0));
            lut[35]=single ? black_frames[pass-1] : (uint8_t)(1u<<pass);
            lut[36]=single ? red_frames[pass-1] : lut[35];
            EPD_TRY(epd_cmd(0x32));
            EPD_TRY(epd_bulk(lut,sizeof lut));
        }
        uint8_t ram_by_sample[16];
        for (unsigned code=0;code<16;code++) ram_by_sample[code]=bwr42_ram_code(code,pass,kind);
        for (unsigned plane=0;plane<2;plane++) {
            EPD_TRY(ssd1619_cursor_home());
            EPD_TRY(epd_cmd(plane==0 ? 0x24 : 0x26));
            for (int y=0;y<300;y++) {
                if (!display_policy_epoch_is_current(epoch)) { epd_err=ESP_ERR_INVALID_STATE; goto epd_fail; }
                memset(row,0,50);
                for (int x=0;x<400;x++) {
                    unsigned sample=frame ? gray42_pixel(frame,x,y) : (unsigned)x/50 + (y<150 ? 0 : 8);
                    if (inverted) sample=15-sample;
                    if (ram_by_sample[sample]&(1u<<plane)) row[x/8]|=0x80u>>(x%8);
                }
                if (!pass && plane==1 && panel==EPD_PANEL_REF_SSD1619_42_BWR)
                    for (int i=0;i<50;i++) row[i]^=0xff; /* paired with factory 0x21=0x80 */
                EPD_TRY(epd_bulk(row,50));
            }
        }
        if (!display_policy_epoch_is_current(epoch)) { epd_err=ESP_ERR_INVALID_STATE; goto epd_fail; }
        if (pass==0) {
            EPD_TRY(panel_desc()->refresh());
        } else {
            EPD_TRY(cmd1(0x22,0xc7));
            EPD_TRY(epd_cmd(0x20));
            EPD_TRY(epd_wait_ready("refresh",true));
        }
        power_mgr_note_epd_refresh_complete();
    }
epd_fail:
    free(row);
    s_panel_seq_done=false;
    return epd_failure(epd_err);
}

static esp_err_t gray42_run_trial(epd_panel_t expected, const uint8_t *frame, size_t bytes, unsigned epoch,
                                 gray42_trial_kind_t kind)
{
    if (!epd_gray42_method(expected) || (kind!=GRAY42_MONO && !epd_supports_bwr42_trial(expected))) return ESP_ERR_NOT_SUPPORTED;
    if (bytes != (frame ? 60000u : 0u)) return ESP_ERR_INVALID_SIZE;
    if (!s_epd_ready || !s_epd_mutex || !epoch) return ESP_ERR_INVALID_STATE;
    if (expected == EPD_PANEL_REF_JD79668_42_BWRY) return jd37_history_trial(frame,bytes,epoch,100,true);
    xSemaphoreTake(s_epd_mutex,portMAX_DELAY);
    esp_err_t err=ESP_ERR_INVALID_STATE;
    if (s_panel==expected && epd_width()==400 && epd_height()==300 && display_policy_epoch_is_current(epoch)) {
        if (kind!=GRAY42_MONO)
            err=bwr42_ssd1619_locked(expected,frame,epoch,kind);
        else if (expected==EPD_PANEL_REF_UC8176_42_BW || expected==EPD_PANEL_REF_UC8176_42_BWR)
            err=id26_gray_draw_locked(frame,bytes,epoch,ID26_GRAY16_HIGHLIGHT,false,expected);
        else
            err=gray42_ssd_locked(expected,frame,epoch);
    }
    xSemaphoreGive(s_epd_mutex);
    return err;
}

esp_err_t epd_gray42_trial(epd_panel_t expected, const uint8_t *frame, size_t bytes, unsigned epoch)
{
    return gray42_run_trial(expected,frame,bytes,epoch,GRAY42_MONO);
}

esp_err_t epd_bwr42_trial(epd_panel_t expected, const uint8_t *frame, size_t bytes, unsigned epoch)
{
    return gray42_run_trial(expected,frame,bytes,epoch,BWR42_WEIGHTED);
}

esp_err_t epd_bwr42_trial_v2(epd_panel_t expected, const uint8_t *frame, size_t bytes, unsigned epoch)
{
    return gray42_run_trial(expected,frame,bytes,epoch,BWR42_SINGLE_PULSE);
}

/* Only used with the mutex held and the low-speed, single-SDA read device.
 * Four-wire section 7.2 permits CS high between command and parameters.
 * Receive-only transactions release MOSI; all data bytes share a single CS. */
static esp_err_t jd37_read_bytes(uint8_t command, uint8_t *dma, size_t count)
{
    if (!((command==0x70 && count==3) || (command==0x92 && count==4097) ||
          (command==0xa1 && count==EPD_JD37_REG_LUT_READ_BYTES)))
        return ESP_ERR_INVALID_ARG;
    esp_err_t err=gpio_set_level(PIN_EPD_DC,0);
    if (err!=ESP_OK) return err;
    spi_transaction_t tx={.flags=SPI_TRANS_USE_TXDATA,.length=8};
    tx.tx_data[0]=command;
    err=spi_device_transmit(s_spi,&tx);
    if (err!=ESP_OK) return err;
    err=gpio_set_level(PIN_EPD_DC,1);
    if (err!=ESP_OK) return err;
    esp_rom_delay_us(4);
    spi_transaction_t rx={.rxlength=count*8,.rx_buffer=dma};
    return spi_device_transmit(s_spi,&rx);
}

static esp_err_t jd37_read_capture(bool register_lut, uint8_t revision[3], uint8_t *bytes)
{
    if (!s_epd_mutex || !s_epd_ready) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_epd_mutex,portMAX_DELAY);
    esp_err_t err=ESP_ERR_NOT_SUPPORTED;
    uint8_t *dma=NULL;
    if (!panel_is_jd79668_42()) goto done;
    const size_t rx_size = register_lut ? EPD_JD37_REG_LUT_READ_BYTES : 4097;
    const size_t dummy_bytes = register_lut ? 0 : 1;
    const size_t test_size = register_lut ? rx_size : 0xf00;
    const unsigned attempts = register_lut ? 1 : 2;
    /* RX DMA may write the final word in full, including its padding. */
    dma=heap_caps_malloc((rx_size + 3u) & ~(size_t)3u,MALLOC_CAP_DMA);
    if (!dma) {err=ESP_ERR_NO_MEM;goto done;}
    s_panel_seq_done=false;
    err=epd_hw_reset();
    if (err==ESP_OK) err=epd_wait_ready(register_lut ? "reg-lut-read-reset" : "mtp-read-reset",false);
    if (err==ESP_OK) err=configure_spi_transport(true);
    if (err!=ESP_OK) goto restore;
    for (unsigned pass=0;pass<attempts;pass++){
        err=jd37_read_bytes(0x70,dma,3);
        if (err!=ESP_OK) break;
        /* v1.0.4 p44 has conflicting first-byte binary and hex columns. */
        const bool first_byte_known = dma[0]==6 || (!register_lut && dma[0]==3);
        if (!first_byte_known || dma[1]!=2 || dma[2]!=1 ||
            (pass && memcmp(dma,revision,3))) {
            ESP_LOGW(TAG,"JD37 SDA revision unconfirmed: %02x %02x %02x",
                     (unsigned)dma[0],(unsigned)dma[1],(unsigned)dma[2]);
            err=ESP_ERR_NOT_SUPPORTED;break;
        }
        memcpy(revision,dma,3);
        /* x4 R0xA1 starts from the temperature's table selected at reset.
         * Capture two 536-byte wraps and headroom for possible leading bytes. */
        err=jd37_read_bytes(register_lut ? 0xa1 : 0x92,dma,rx_size);
        if (err!=ESP_OK) break;
        const uint8_t *data=dma+dummy_bytes; /* Only R0x92 has a documented dummy byte. */
        size_t i=1;
        while(i<test_size && data[i]==data[0])i++;
        if(i==test_size || (pass && memcmp(bytes,data,rx_size-dummy_bytes))) {
            err=ESP_FAIL;break;
        }
        if (!pass) memcpy(bytes,data,rx_size-dummy_bytes);
    }
restore:
    {
        esp_err_t restored=configure_spi_device();
        if(err==ESP_OK)err=restored;
    }
    if(err!=ESP_OK)epd_failure(err);
done:
    free(dma);
    xSemaphoreGive(s_epd_mutex);
    return err;
}

esp_err_t epd_jd37_read_mtp(epd_jd37_mtp_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    return jd37_read_capture(false, out->revision, out->bytes);
}

esp_err_t epd_jd37_read_reg_lut(epd_jd37_reg_lut_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    return jd37_read_capture(true, out->revision, out->bytes);
}

#include "jd37_gray_candidate.inc"
#include "jd37_tone16_candidate.inc"
#ifdef MSP_ID37_USB_LUT_LAB
#include "jd37_tone8_candidate.inc"
#endif

enum {
    JD37_GRAY_LUT_BYTES = 535,
    JD37_GRAY_LUT_WRAP = 536,
    JD37_GRAY_LUT_HEADER = 7,
    JD37_GRAY_LUT_SCRATCH_BYTES = 4100,
    JD37_GRAY_LUT_EXPECTED_LIMIT_MS = 2000,
};
_Static_assert(sizeof(jd37_gray_lut) == JD37_GRAY_LUT_BYTES, "Wrong JD37 gray waveform length");

static void jd37_note_fingerprint_retry(void)
{
    if (atomic_load(&s_jd37_fingerprint) == JD37_FINGERPRINT_UNCHECKED)
        atomic_store(&s_jd37_fingerprint, JD37_FINGERPRINT_RETRY);
}

/* Only the same waveform region as the captured L04 sample is eligible.
 * A transport error leaves a prior match intact for upload/gallery, but each
 * native refresh must still pass a fresh check before writing the LUT. */
static esp_err_t jd37_gray_lut_check_panel(uint8_t *scratch)
{
    s_panel_seq_done = false;
    esp_err_t err = epd_hw_reset();
    if (err == ESP_OK) err = epd_wait_ready("gray-lut-reset", false);
    if (err == ESP_OK) err = configure_spi_transport(true);
    if (err == ESP_OK) err = jd37_read_bytes(0x70, scratch, 3);
    bool mismatch = err == ESP_OK && memcmp(scratch, "\x06\x02\x01", 3) != 0;
    if (err == ESP_OK && !mismatch) {
        err = jd37_read_bytes(0x92, scratch, 4097);
        mismatch = err == ESP_OK &&
                   esp_rom_crc32_le(0, scratch + 1, 0xF00) != 0xEF9D53A6u;
    }
    esp_err_t restored = configure_spi_device();
    if (mismatch) {
        atomic_store(&s_jd37_fingerprint, JD37_FINGERPRINT_MISMATCH);
        return ESP_ERR_NOT_SUPPORTED;
    }
    if (err == ESP_OK && restored == ESP_OK)
        atomic_store(&s_jd37_fingerprint, JD37_FINGERPRINT_MATCH);
    else
        jd37_note_fingerprint_retry();
    return err == ESP_OK ? restored : err;
}

static void jd37_probe_tone16_locked(void)
{
    uint8_t *scratch = heap_caps_malloc(JD37_GRAY_LUT_SCRATCH_BYTES, MALLOC_CAP_DMA);
    esp_err_t err = scratch ? jd37_gray_lut_check_panel(scratch) : ESP_ERR_NO_MEM;
    if (!scratch) jd37_note_fingerprint_retry();
    free(scratch);
    ESP_LOGI(TAG, "ID37 L04 photo fingerprint: %s", esp_err_to_name(err));
    (void)err;
}

static bool jd37_gray_lut_matches(const uint8_t *raw, const uint8_t *lut)
{
    /* On the measured L04, A1 emitted a zero dummy, all 535 R20 bytes
     * unchanged, then zero padding. Check the whole captured stream. */
    if (raw[0] == 0 && memcmp(raw + 1, lut, JD37_GRAY_LUT_BYTES) == 0) {
        size_t tail = 1 + JD37_GRAY_LUT_BYTES;
        while (tail < EPD_JD37_REG_LUT_READ_BYTES && raw[tail] == 0) ++tail;
        if (tail == EPD_JD37_REG_LUT_READ_BYTES) return true;
    }

    /* The x4 read stream may have up to two leading bytes. A real wrap must
     * repeat in the same capture. Accept exact waveform bytes, accounting for
     * the measured x4 skew where the preceding byte contains bit 0. The first
     * seven metadata bytes are unused by the waveform engine. */
    for (size_t start = 0; start + 2 * JD37_GRAY_LUT_WRAP <= EPD_JD37_REG_LUT_READ_BYTES; ++start) {
        const uint8_t *cycle = raw + start;
        if (memcmp(cycle, cycle + JD37_GRAY_LUT_WRAP, JD37_GRAY_LUT_WRAP) != 0)
            continue;
        for (size_t rotation = 0; rotation < JD37_GRAY_LUT_WRAP; ++rotation) {
            bool exact = true, repaired = true;
            for (size_t i = JD37_GRAY_LUT_HEADER; i < JD37_GRAY_LUT_BYTES && (exact || repaired); ++i) {
                size_t pos = (rotation + i) % JD37_GRAY_LUT_WRAP;
                uint8_t byte = cycle[pos];
                uint8_t prev = cycle[(pos + JD37_GRAY_LUT_WRAP - 1) % JD37_GRAY_LUT_WRAP];
                exact = exact && byte == lut[i];
                repaired = repaired && ((byte & 0xFE) | (prev & 1)) == lut[i];
            }
            if (exact || repaired) return true;
        }
    }
    return false;
}

static esp_err_t jd37_gray_lut_read_wire(uint8_t *scratch)
{
    esp_err_t err = configure_spi_transport(true);
    if (err == ESP_OK) err = jd37_read_bytes(0xA1, scratch, EPD_JD37_REG_LUT_READ_BYTES);
    esp_err_t restored = configure_spi_device();
    return err == ESP_OK ? restored : err;
}

static esp_err_t jd37_gray_lut_readback(uint8_t *scratch, const uint8_t *lut)
{
    esp_err_t err = jd37_gray_lut_read_wire(scratch);
    if (err != ESP_OK) return err;
    return jd37_gray_lut_matches(scratch, lut) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t jd37_gray_lut_write(uint8_t *scratch, const uint8_t *lut)
{
    esp_err_t err = epd_cmd(0x20);
    if (err != ESP_OK) return err;
    memcpy(scratch, lut, JD37_GRAY_LUT_BYTES);
    return epd_bulk(scratch, JD37_GRAY_LUT_BYTES);
}

static void jd37_gray_lut_row(uint8_t *row, const uint8_t *levels, unsigned y, int pass)
{
    /* White-based gray levels and factory black, then red- and yellow-based samples. */
    static const uint8_t stock_codes[EPD_JD37_IMAGE_MAX_CODE + 1]  = {1, 1, 1, 1, 0, 3, 3, 3, 3, 2, 2, 2, 2};
    static const uint8_t custom_codes[EPD_JD37_IMAGE_MAX_CODE + 1] = {0, 1, 2, 3, 0, 0, 1, 2, 3, 0, 1, 2, 3};
    bool custom = pass >= 0;
    const uint8_t *codes = custom ? custom_codes : stock_codes;
    if (levels) {
        for (unsigned x = 0; x < 400; x += 4) {
            uint8_t packed = 0;
            for (unsigned i = 0; i < 4; ++i)
                packed = (packed << 2) | codes[gray42_pixel(levels, x + i, y)];
            row[x / 4] = packed;
        }
    } else if (custom) {
        /* Code 0 preserves the black/white anchor strip. Below it, each
         * 100-pixel column is one uniform code from the white baseline. */
        for (unsigned code = 0; code < 4; ++code)
            memset(row + 25 * code, y < 40 ? 0 : 0x55u * code, 25);
    } else {
        memset(row, 0x55, 100);
        if (y < 40) memset(row, 0, 50);
    }
}

typedef void (*jd37_row_fn)(uint8_t *row, const uint8_t *levels, unsigned y, int pass);
typedef struct {
    const uint8_t (*tables)[JD37_GRAY_LUT_BYTES];
    unsigned passes;
    jd37_row_fn row;
} jd37_lut_plan_t;

static const jd37_lut_plan_t jd37_gray_plan = {
    .tables = &jd37_gray_lut, .passes = 1, .row = jd37_gray_lut_row,
};

#ifdef MSP_ID37_USB_LUT_LAB
static uint8_t jd37_tone8_drive_code(unsigned index, int pass)
{
    static const uint8_t base_codes[] = {1, 0, 3, 2}; /* white, black, red, yellow */
    const unsigned family = index / 8;
    const unsigned level = index % 8;
    if (pass < 0) return base_codes[family];
    if (!level) return 0;
    /* Each nonzero dose has one active table and slot. All other slots hold. */
    const unsigned target = level - 1 + (family == 1 || family == 2 ? 7 : 0);
    return (unsigned)pass == target / 3 ? (uint8_t)(1 + target % 3) : 0;
}

static void jd37_tone8_row(uint8_t *row, const uint8_t *indices, unsigned y, int pass)
{
    if (indices) {
        uint8_t codes[EPD_JD37_TONE8_MAX_CODE + 1];
        for (unsigned i = 0; i < sizeof(codes); ++i) codes[i] = jd37_tone8_drive_code(i, pass);
        const uint8_t *line = indices + 400 * y;
        for (unsigned x = 0; x < 400; x += 4) {
            row[x / 4] = (uint8_t)((codes[line[x]] << 6) | (codes[line[x + 1]] << 4) |
                                   (codes[line[x + 2]] << 2) | codes[line[x + 3]]);
        }
        return;
    }
    const unsigned upright_x = 299 - y;
    const unsigned level = upright_x * 8 / 300;
    /* Native x is upright y. Every band edge is four-pixel aligned. */
    for (unsigned x = 0; x < 400; x += 4) {
        unsigned index = 0;
        if (x < 32) {
            if (upright_x < 150) index = 8;
        } else if (x >= 36 && (x - 36) % 92 < 84) {
            index = 8 * ((x - 36) / 92) + level;
        }
        row[x / 4] = (uint8_t)(0x55u * jd37_tone8_drive_code(index, pass));
    }
}
_Static_assert(JD37_TONE8_PASSES == EPD_JD37_TONE8_PASSES, "Tone8 LUT count");
_Static_assert(sizeof(jd37_tone8_luts) == EPD_JD37_TONE8_PASSES * JD37_GRAY_LUT_BYTES, "Tone8 LUT size");
static const jd37_lut_plan_t jd37_tone8_plan = {
    .tables = jd37_tone8_luts, .passes = JD37_TONE8_PASSES, .row = jd37_tone8_row,
};
#endif

static uint8_t jd37_tone16_drive_code(unsigned index, int pass)
{
    static const uint8_t base[] = {1, 0, 3, 2}; /* W, K, R, Y */
    unsigned family = index >> 4;
    if (pass < 0) return base[family];
    unsigned route = jd37_tone16_routes[family == 1 || family == 2][index & 15];
    if (route && (route - 1) / 3 == (unsigned)pass) return (uint8_t)(1 + (route - 1) % 3);
    return 0;
}

#ifdef MSP_ID37_USB_LUT_LAB
/* Upright 300x400, x=6..293 spans sixteen 18-pixel columns. Each family
 * has matching ascending and descending strips to expose position bias. */
static uint8_t jd37_tone16_pixel(unsigned x, unsigned y, int pass)
{
    static const uint8_t hex_rows[16][5] = {
        {7,5,5,5,7}, {2,6,2,2,7}, {7,1,7,4,7}, {7,1,7,1,7},
        {5,5,7,1,1}, {7,4,7,1,7}, {7,4,7,5,7}, {7,1,1,1,1},
        {7,5,7,5,7}, {7,5,7,1,7}, {7,5,7,5,5}, {6,5,6,5,6},
        {7,4,4,4,7}, {6,5,5,5,6}, {7,4,6,4,7}, {7,4,6,4,4},
    };
    unsigned family = 0, level = 0;
    if (y < 12) {
        family = x / 75;
    } else if (x >= 6 && x < 294) {
        unsigned col = (x - 6) / 18;
        if (y >= 32 && y < 384) {
            unsigned local = (y - 32) % 88;
            if (local < 38 || (local >= 42 && local < 80)) {
                family = (y - 32) / 88;
                level = local < 38 ? col : 15 - col;
            }
        } else if ((y >= 16 && y < 26) || (y >= 386 && y < 396)) {
            unsigned glyph_x = (x - 6) % 18;
            if (glyph_x >= 6 && glyph_x < 12) {
                unsigned row = y < 32 ? (y - 16) / 2 : (y - 386) / 2;
                uint8_t bits = hex_rows[y < 32 ? col : 15 - col][row];
                family = (bits >> (2 - (glyph_x - 6) / 2)) & 1;
            }
        }
    }
    return jd37_tone16_drive_code(family * 16 + level, pass);
}

#endif
static void jd37_tone16_row(uint8_t *row, const uint8_t *indices, unsigned native_y, int pass)
{
#ifdef MSP_ID37_USB_LUT_LAB
    if (!indices) {
        unsigned upright_x = 299 - native_y;
        for (unsigned x = 0; x < 400; x += 4) {
            uint8_t packed = 0;
            for (unsigned n = 0; n < 4; ++n)
                packed = (uint8_t)((packed << 2) | jd37_tone16_pixel(upright_x, x + n, pass));
            row[x / 4] = packed;
        }
        return;
    }
#endif
    uint8_t codes[64];
    for (unsigned i = 0; i < sizeof(codes); ++i) codes[i] = jd37_tone16_drive_code(i, pass);
    const uint8_t *src = indices + 400 * native_y;
    for (unsigned x = 0; x < 400; x += 4)
        row[x/4] = (uint8_t)((codes[src[x]] << 6) | (codes[src[x+1]] << 4) |
                             (codes[src[x+2]] << 2) | codes[src[x+3]]);
}

_Static_assert(JD37_TONE16_PASSES == EPD_JD37_TONE16_PASSES, "Tone16 LUT count");
_Static_assert(sizeof(jd37_tone16_luts) == EPD_JD37_TONE16_PASSES * JD37_GRAY_LUT_BYTES, "Tone16 LUT size");
static const jd37_lut_plan_t jd37_tone16_plan = {
    .tables = jd37_tone16_luts, .passes = JD37_TONE16_PASSES, .row = jd37_tone16_row,
};

static esp_err_t jd37_gray_lut_send_frame(const jd37_lut_plan_t *plan, uint8_t *row,
                                           const uint8_t *levels, unsigned epoch, int pass)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x10));
    for (unsigned y = 0; y < 300; ++y) {
        if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
        plan->row(row, levels, y, pass);
        EPD_TRY(epd_bulk(row, 100));
    }
    return ESP_OK;
epd_fail:
    return epd_err;
}

/* Caller selects the DRF window. Keep short-pulse BUSY sampling shared. */
static esp_err_t jd37_short_refresh(uint32_t *elapsed_ms, bool *busy_timeout)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x12, 0x00));
    /* Check BUSY immediately for the nine-frame candidate. If it outlasts
     * the short limit, drain the ordinary bounded BUSY wait before POF. */
    const int64_t started = esp_timer_get_time();
    while (gpio_get_level(PIN_EPD_BUSY) == 1) {
        if (esp_timer_get_time() - started >= 800000) return ESP_ERR_TIMEOUT;
        delay_ms_minimum(10);
    }
    while (gpio_get_level(PIN_EPD_BUSY) == 0) {
        if (esp_timer_get_time() - started >= JD37_GRAY_LUT_EXPECTED_LIMIT_MS * 1000LL) {
            epd_err = epd_wait_ready("gray-lut-overrun", true);
            *busy_timeout = epd_err == ESP_ERR_TIMEOUT;
            break;
        }
        delay_ms_minimum(10);
    }
    *elapsed_ms = (uint32_t)((esp_timer_get_time() - started) / 1000);
    return epd_err;
epd_fail:
    return epd_err;
}

static esp_err_t jd37_gray_lut_refresh(uint32_t *elapsed_ms, bool *busy_timeout)
{
    esp_err_t err = ref_jd796xx_full_window();
    return err == ESP_OK ? jd37_short_refresh(elapsed_ms, busy_timeout) : err;
}

static esp_err_t jd37_gray_lut_power_off(void)
{
    esp_err_t err = cmd1(0x02, 0x00);
    if (err != ESP_OK) return err;
    delay_ms_minimum(30);
    return epd_wait_ready("power-off", false);
}

static bool jd37_gray_lut_panel_eligible(void)
{
    return panel_is_jd79668_42() && epd_width() == 400 && epd_height() == 300 &&
           busy_idle_effective() == 1;
}

#include "jd37_smart_clock.inc"
#ifdef MSP_ID37_REFRESH_LAB
#include "jd37_refresh_lab.inc"
#endif

static esp_err_t jd37_gray_lut_capture_stage(uint8_t *scratch, epd_jd37_lut_probe_stage_t *stage)
{
    esp_err_t err = jd37_gray_lut_read_wire(scratch);
    if (err != ESP_OK) return err;
    memcpy(stage->bytes, scratch, sizeof(stage->bytes));
    stage->captured = true;
    stage->body_matched = jd37_gray_lut_matches(scratch, jd37_gray_lut);
    return ESP_OK;
}

esp_err_t epd_jd37_gray_lut_probe(unsigned epoch, epd_jd37_lut_probe_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (!s_epd_ready || !s_epd_mutex || !epoch) return ESP_ERR_INVALID_STATE;

    esp_err_t epd_err = ESP_OK;
    bool power_requested = false;
    uint8_t *scratch = NULL;
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    if (!jd37_gray_lut_panel_eligible()) {
        epd_err = ESP_ERR_NOT_SUPPORTED;
        goto done;
    }
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto done;
    }
    scratch = heap_caps_malloc(JD37_GRAY_LUT_SCRATCH_BYTES, MALLOC_CAP_DMA);
    if (!scratch) {
        epd_err = ESP_ERR_NO_MEM;
        goto done;
    }
    prepare_for_forced_full_refresh();
    epd_request_full_refresh_next();
    EPD_TRY(jd37_gray_lut_check_panel(scratch));
    /* Keep the stock read independent of the RMTP/REV read sequence. */
    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_wait_ready("gray-lut-probe-stock", false));
    EPD_TRY(jd37_gray_lut_capture_stage(scratch, &out->stock));
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }

    EPD_TRY(jd37_configure_standby(JD37_GRAY_LUT_PLL, true));
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }
    EPD_TRY(jd37_gray_lut_write(scratch, jd37_gray_lut));
    EPD_TRY(jd37_gray_lut_capture_stage(scratch, &out->standby));
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }

    /* PON enables the rails at idle. No image or refresh command is sent. */
    power_requested = true;
    EPD_TRY(jd37_power_on());
    EPD_TRY(jd37_gray_lut_capture_stage(scratch, &out->powered));

epd_fail:
    if (power_requested) {
        esp_err_t cleanup = epd_wait_ready("gray-lut-probe-cleanup", false);
        if (cleanup == ESP_OK) cleanup = jd37_gray_lut_power_off();
        if (epd_err == ESP_OK) epd_err = cleanup;
    }
    {
        esp_err_t reset = epd_hw_reset();
        if (epd_err == ESP_OK) epd_err = reset;
    }
    epd_failure(epd_err);
done:
    free(scratch);
    xSemaphoreGive(s_epd_mutex);
    return epd_err;
}

static esp_err_t jd37_gray_lut_draw(const jd37_lut_plan_t *plan, const uint8_t *levels,
                                     unsigned epoch, epd_jd37_gray_lut_result_t *results)
{
    if (!results) return ESP_ERR_INVALID_ARG;
    memset(results, 0, plan->passes * sizeof(*results));
    if (!s_epd_ready || !s_epd_mutex || !epoch) return ESP_ERR_INVALID_STATE;

    esp_err_t epd_err = ESP_OK;
    uint8_t *scratch = NULL;
    bool needs_reset = false;
    bool refreshed = false;
    bool custom_power_requested = false;
    bool custom_busy_timeout = false;
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    if (!jd37_gray_lut_panel_eligible()) {
        epd_err = ESP_ERR_NOT_SUPPORTED;
        goto done;
    }
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto done;
    }
    scratch = heap_caps_malloc(JD37_GRAY_LUT_SCRATCH_BYTES, MALLOC_CAP_DMA);
    if (!scratch) {
        epd_err = ESP_ERR_NO_MEM;
        goto done;
    }
    prepare_for_forced_full_refresh();
    epd_request_full_refresh_next();
    EPD_TRY(jd37_gray_lut_check_panel(scratch));
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }

    needs_reset = true;
    EPD_TRY(jd37_init_with_pll(0x08));
    EPD_TRY(jd37_gray_lut_send_frame(plan, scratch, levels, epoch, -1));
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }
    EPD_TRY(ref_jd796xx_refresh());
    refreshed = true;
    EPD_TRY(jd37_gray_lut_power_off());
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }

    /* The 4.2-inch x4 reference sequence uploads R20 in standby before PON:
     * jonasniesner/epaper-lut-research docs/format-bwry.md, sections 8 and 10.
     * Confirm the waveform on the same controller before enabling its drive. */
    for (unsigned pass = 0; pass < plan->passes; ++pass) {
        epd_jd37_gray_lut_result_t *out = &results[pass];
        /* The seventh audited waveform header byte names the cadence for this
         * pass; R30 selects it on the controller before the R20 write. */
        EPD_TRY(jd37_configure_standby(plan->tables[pass][6], true));
        if (!display_policy_epoch_is_current(epoch)) {
            epd_err = ESP_ERR_INVALID_STATE;
            goto epd_fail;
        }
        out->write_attempted = true;
        EPD_TRY(jd37_gray_lut_write(scratch, plan->tables[pass]));
        EPD_TRY(jd37_gray_lut_readback(scratch, plan->tables[pass]));
        out->readback_matched = true;
        if (!display_policy_epoch_is_current(epoch)) {
            epd_err = ESP_ERR_INVALID_STATE;
            goto epd_fail;
        }
        custom_power_requested = true;
        EPD_TRY(jd37_power_on());
        EPD_TRY(jd37_gray_lut_send_frame(plan, scratch, levels, epoch, (int)pass));
        if (!display_policy_epoch_is_current(epoch)) {
            epd_err = ESP_ERR_INVALID_STATE;
            goto epd_fail;
        }
        EPD_TRY(jd37_gray_lut_refresh(&out->refresh_ms, &custom_busy_timeout));
        EPD_TRY(jd37_gray_lut_power_off());
        custom_power_requested = false;
        out->refresh_complete = true;
        if (out->refresh_ms >= JD37_GRAY_LUT_EXPECTED_LIMIT_MS) {
            epd_err = ESP_ERR_INVALID_RESPONSE;
            goto epd_fail;
        }
        if (!display_policy_epoch_is_current(epoch)) {
            epd_err = ESP_ERR_INVALID_STATE;
            goto epd_fail;
        }
    }
    EPD_TRY(epd_hw_reset());
    epd_err = display_policy_epoch_is_current(epoch) ? ESP_OK : ESP_ERR_INVALID_STATE;
    goto done;
epd_fail:
    if (custom_power_requested && !custom_busy_timeout) {
        esp_err_t idle = epd_wait_ready("gray-lut-cleanup", true);
        if (idle == ESP_OK) (void)jd37_gray_lut_power_off();
    }
    /* With a stuck BUSY, reset only after the normal BWRY wait expires. */
    if (needs_reset) (void)epd_hw_reset();
    epd_failure(epd_err);
done:
    if (refreshed) power_mgr_note_epd_refresh_complete();
    free(scratch);
    xSemaphoreGive(s_epd_mutex);
    return epd_err;
}

esp_err_t epd_jd37_gray_lut_trial(unsigned epoch, epd_jd37_gray_lut_result_t *out)
{
    return jd37_gray_lut_draw(&jd37_gray_plan, NULL, epoch, out);
}

static esp_err_t jd37_display_tone16_image(const uint8_t *indices, unsigned epoch)
{
    for (size_t i = 0; i < EPD_JD37_TONE16_IMAGE_BYTES; ++i)
        if (indices[i] >= 64) return ESP_ERR_INVALID_ARG;
    epd_jd37_gray_lut_result_t stages[EPD_JD37_TONE16_PASSES];
    esp_err_t err = jd37_gray_lut_draw(&jd37_tone16_plan, indices, epoch, stages);
    unsigned completed = 0;
    for (unsigned i = 0; i < EPD_JD37_TONE16_PASSES; ++i)
        if (stages[i].readback_matched && stages[i].refresh_complete) ++completed;
    ESP_LOGI(TAG, "ID37 L04 native photo: %u/%u LUTs verified and refreshed, result=%s",
             completed, EPD_JD37_TONE16_PASSES, esp_err_to_name(err));
    return err;
}

esp_err_t epd_jd37_gray_lut_image(const uint8_t *levels, size_t bytes, unsigned epoch,
                                  epd_jd37_gray_lut_result_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = (epd_jd37_gray_lut_result_t){0};
    if (!levels) return ESP_ERR_INVALID_ARG;
    if (bytes != EPD_JD37_GRAY_IMAGE_BYTES) return ESP_ERR_INVALID_SIZE;
    /* Reject malformed frames before even the stock reference pass can change the display. */
    for (size_t i = 0; i < bytes; ++i) {
        if ((levels[i] >> 4) > EPD_JD37_IMAGE_MAX_CODE || (levels[i] & 15) > EPD_JD37_IMAGE_MAX_CODE)
            return ESP_ERR_INVALID_ARG;
    }
    return jd37_gray_lut_draw(&jd37_gray_plan, levels, epoch, out);
}

#ifdef MSP_ID37_USB_LUT_LAB
esp_err_t epd_jd37_tone8_chart(unsigned epoch, epd_jd37_gray_lut_result_t results[EPD_JD37_TONE8_PASSES])
{
    return jd37_gray_lut_draw(&jd37_tone8_plan, NULL, epoch, results);
}

esp_err_t epd_jd37_tone16_chart(unsigned epoch, epd_jd37_gray_lut_result_t results[EPD_JD37_TONE16_PASSES])
{
    return jd37_gray_lut_draw(&jd37_tone16_plan, NULL, epoch, results);
}

esp_err_t epd_jd37_tone8_image(const uint8_t *indices, size_t bytes, unsigned epoch,
                               epd_jd37_gray_lut_result_t results[EPD_JD37_TONE8_PASSES])
{
    if (!results) return ESP_ERR_INVALID_ARG;
    memset(results, 0, EPD_JD37_TONE8_PASSES * sizeof(*results));
    if (!indices) return ESP_ERR_INVALID_ARG;
    if (bytes != EPD_JD37_TONE8_IMAGE_BYTES) return ESP_ERR_INVALID_SIZE;
    for (size_t i = 0; i < bytes; ++i)
        if (indices[i] > EPD_JD37_TONE8_MAX_CODE) return ESP_ERR_INVALID_ARG;
    return jd37_gray_lut_draw(&jd37_tone8_plan, indices, epoch, results);
}
#endif

esp_err_t epd_display_test_pattern(void)
{
    return display_test_pattern_common(NULL, NULL);
}


esp_err_t epd_display_test_pattern_diagnostic_epoch(epd_ac073_diagnostic_t *out,
                                                    unsigned epoch)
{
    return display_test_pattern_common(out, &epoch);
}


static void draw_bw_refresh_test_pattern(uint8_t *bw,
                                         epd_refresh_mode_t mode,
                                         int target_x, int target_y,
                                         int target_w, int target_h,
                                         const char *title)
{
    const int W = epd_width();
    const int H = epd_height();
    const int pb = epd_plane_bytes();
    const int rb = W / 8;
    memset(bw, 0xFF, (size_t)pb);

    fb_t fb = {
        .black = bw,
        .width = W,
        .height = H,
        .plane_bytes = pb,
        .row_bytes = rb,
    };
    fb_rect(&fb, 0, 0, W, H, COLOR_BLACK);
    fb_rect(&fb, 5, 5, W - 10, H - 10, COLOR_BLACK);
    ui_draw_fixed_text(&fb, 20, 16, title, COLOR_BLACK, 1);

    if (mode == EPD_REFRESH_FULL) {
        test_checker(bw, NULL, rb, 24, 52, 112, 80, 8, false);
        test_checker(bw, NULL, rb, W - 136, 52, 112, 80, 16, false);
        fb_fill_rect(&fb, target_x, target_y, target_w, target_h, COLOR_BLACK);
        int tw = ui_fixed_text_width(&fb, "BASELINE FULL", 1);
        ui_draw_fixed_text(&fb, target_x + (target_w - tw) / 2,
                           target_y + target_h / 2 - 6,
                           "BASELINE FULL", COLOR_WHITE, 1);
        ui_draw_fixed_text(&fb, 20, H - 30,
                           "NEXT: WATCH FLASH AREA AND TIME", COLOR_BLACK, 1);
        return;
    }

    if (mode == EPD_REFRESH_FAST) {
        fb_fill_rect(&fb, 18, 50, W - 36, 54, COLOR_BLACK);
        int tw = ui_fixed_text_width(&fb, "FULL WINDOW CANDIDATE", 1);
        ui_draw_fixed_text(&fb, (W - tw) / 2, 70,
                           "FULL WINDOW CANDIDATE", COLOR_WHITE, 1);
        test_checker(bw, NULL, rb, 28, 126, W - 56, 170, 20, false);
        fb_fill_rect(&fb, 70, 174, W - 140, 74, COLOR_WHITE);
        fb_rect(&fb, 70, 174, W - 140, 74, COLOR_BLACK);
        tw = ui_fixed_text_width(&fb, "FAST? COMPARE ELAPSED TIME", 1);
        ui_draw_fixed_text(&fb, (W - tw) / 2, 204,
                           "FAST? COMPARE ELAPSED TIME", COLOR_BLACK, 1);
        return;
    }

    test_checker(bw, NULL, rb, target_x, target_y,
                 target_w, target_h, 16, false);
    fb_fill_rect(&fb, target_x + 42, target_y + 46,
                 target_w - 84, 52, COLOR_WHITE);
    fb_rect(&fb, target_x + 42, target_y + 46,
            target_w - 84, 52, COLOR_BLACK);
    int tw = ui_fixed_text_width(&fb, "PARTIAL WINDOW", 1);
    ui_draw_fixed_text(&fb, target_x + (target_w - tw) / 2,
                       target_y + 66, "PARTIAL WINDOW", COLOR_BLACK, 1);
}


static esp_err_t uc8159_write_test_region(const uint8_t *bw,
                                           int x, int y, int w, int h)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;

    const int W = epd_width();
    const int H = epd_height();
    if (!bw || x < 0 || y < 0 || w <= 0 || h <= 0 ||
        x + w > W || y + h > H || (x & 7) != 0 || (w & 7) != 0)
        return epd_failure(ESP_ERR_INVALID_ARG);

    const int panel_rb = W / 8;
    const int region_rb = w / 8;
    line = heap_caps_malloc((size_t)region_rb * 4u, MALLOC_CAP_DMA);
    if (!line)
        return epd_failure(ESP_ERR_NO_MEM);

    EPD_TRY(epd_cmd(0x10));
    esp_err_t err = ESP_OK;
    for (int row = 0; row < h; row++) {
        size_t src = (size_t)(y + row) * (size_t)panel_rb + (size_t)(x / 8);
        for (int col = 0; col < region_rb; col++)
            uc8159_interleave_color(line + (size_t)col * 4u,
                                    bw[src + (size_t)col], 0x00);
        EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
        EPD_TRY(err = spi_tx(line, (size_t)region_rb * 4u));
        if (err != ESP_OK)
            break;
    }
    EPD_TRY(epd_cmd(0x11));
    free(line);
    line = NULL;
    return epd_failure(err);

epd_fail:
    free(line);
    return epd_failure(epd_err);
}


static esp_err_t uc8159_refresh_test_window(const uint8_t *bw,
                                             int x, int y, int w, int h,
                                             uint8_t scan_control,
                                             bool sleep_after,
                                             uint32_t *elapsed_ms,
                                             bool *busy_ok)
{
    esp_err_t epd_err = ESP_OK;
    int64_t started = esp_timer_get_time();

    EPD_TRY(epd_cmd(0x04));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-on", false));

    EPD_TRY(epd_cmd(0x91));
    EPD_TRY(ref_uc81xx_set_window_scan(x, y, w, h, scan_control));
    EPD_TRY(uc8159_write_test_region(bw, x, y, w, h));
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(epd_cmd(0x92));

    EPD_TRY(epd_cmd(0x02));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("poweroff", true));
    if (sleep_after) {
        EPD_TRY(cmd1(0x07, 0xA5));
        delay_ms(100);
    } else {
        delay_ms(200);
    }

epd_fail:
    if (elapsed_ms)
        *elapsed_ms = (uint32_t)((esp_timer_get_time() - started) / 1000LL);
    if (busy_ok)
        *busy_ok = epd_err == ESP_OK;
    return epd_failure(epd_err);
}


esp_err_t epd_uc8159_refresh_test(epd_refresh_mode_t candidate,
                                  epd_uc8159_test_result_t *result)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;
    uint8_t *baseline = NULL;
    uint8_t *changed = NULL;

    if (!result || (candidate != EPD_REFRESH_FAST &&
                    candidate != EPD_REFRESH_PARTIAL))
        return ESP_ERR_INVALID_ARG;
    if (!s_epd_mutex || !s_epd_ready)
        return ESP_ERR_INVALID_STATE;
    if (s_panel != EPD_PANEL_REF_UC8159_75_LOW_BW)
        return ESP_ERR_NOT_SUPPORTED;
    if (busy_idle_effective() != 0) {
        ESP_LOGE(TAG, "UC8159 refresh experiment requires tested BUSY idle-low (busy_idle=0)");
        return ESP_ERR_INVALID_STATE;
    }
    if (!uc8159_bw_render_regression_check()) {
        ESP_LOGE(TAG, "UC8159 BW-only white-text render regression check failed");
        return ESP_FAIL;
    }

    memset(result, 0, sizeof(*result));
    result->x = candidate == EPD_REFRESH_PARTIAL ? 160 : 0;
    result->y = candidate == EPD_REFRESH_PARTIAL ? 120 : 0;
    result->w = candidate == EPD_REFRESH_PARTIAL ? 320 : epd_width();
    result->h = candidate == EPD_REFRESH_PARTIAL ? 144 : epd_height();

    const int pb = epd_plane_bytes();
    baseline = diagnostic_plane_alloc((size_t)pb, 0xFF, "refresh-baseline");
    changed = baseline ? diagnostic_plane_alloc((size_t)pb, 0xFF, "refresh-changed") : NULL;
    if (!baseline || !changed) {
        free(baseline);
        baseline = NULL;
        free(changed);
        changed = NULL;
        return ESP_ERR_NO_MEM;
    }

    draw_bw_refresh_test_pattern(baseline, EPD_REFRESH_FULL,
                                 result->x, result->y,
                                 result->w, result->h,
                                 "UC8159 640x384 REFRESH TEST");
    draw_bw_refresh_test_pattern(changed, candidate,
                                 result->x, result->y,
                                 result->w, result->h,
                                 "UC8159 640x384 REFRESH TEST");

    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    epd_locked = true;
    previous_bw_invalidate();
    EPD_TRY(panel_run_full_init());

    ESP_LOGW(TAG,
             "UC8159 refresh experiment start: candidate=%s baseline=full candidate_rect=%d,%d %dx%d; no dedicated fast/partial LUT loaded",
             epd_refresh_mode_name(candidate), result->x, result->y,
             result->w, result->h);
    esp_err_t err;
    EPD_TRY(err = uc8159_refresh_test_window(
        baseline, 0, 0, epd_width(), epd_height(), 0x00, false,
        &result->baseline_ms, &result->baseline_busy_ok));
    if (err == ESP_OK) {
        delay_ms(1200);
        EPD_TRY(err = uc8159_refresh_test_window(
            changed, result->x, result->y, result->w, result->h, 0x01, true,
            &result->candidate_ms, &result->candidate_busy_ok));
    } else {
        EPD_TRY(cmd1(0x07, 0xA5));
    }

    s_panel_seq_done = false;
    previous_bw_invalidate();
    if (err == ESP_OK)
        power_mgr_note_epd_refresh_complete();
    xSemaphoreGive(s_epd_mutex);
    epd_locked = false;

    free(changed);
    changed = NULL;
    free(baseline);
    baseline = NULL;
    ESP_LOGW(TAG,
             "UC8159 refresh experiment done: candidate=%s baseline=%lu ms busy=%d candidate=%lu ms busy=%d err=%s",
             epd_refresh_mode_name(candidate),
             (unsigned long)result->baseline_ms,
             result->baseline_busy_ok ? 1 : 0,
             (unsigned long)result->candidate_ms,
             result->candidate_busy_ok ? 1 : 0,
             esp_err_to_name(err));
    return err;

epd_fail:
    free(baseline);
    free(changed);
    epd_failure(epd_err);
    if (epd_locked) xSemaphoreGive(s_epd_mutex);
    return epd_err;
}


esp_err_t epd_gd7965_75_refresh_test(epd_refresh_mode_t candidate,
                                     epd_gd7965_75_test_result_t *result)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;
    uint8_t *baseline = NULL;
    uint8_t *changed = NULL;

    if (!result || (candidate != EPD_REFRESH_FAST &&
                    candidate != EPD_REFRESH_PARTIAL))
        return ESP_ERR_INVALID_ARG;
    if (!s_epd_mutex || !s_epd_ready)
        return ESP_ERR_INVALID_STATE;
    if (!panel_is_gd7965_uc8179_75_bw())
        return ESP_ERR_NOT_SUPPORTED;
    if (busy_idle_effective() != 1) {
        ESP_LOGE(TAG, "GD7965/UC8179 7.5 BW refresh experiment requires busy_idle=1");
        return ESP_ERR_INVALID_STATE;
    }

    memset(result, 0, sizeof(*result));
    result->x = candidate == EPD_REFRESH_PARTIAL ? 200 : 0;
    result->y = candidate == EPD_REFRESH_PARTIAL ? 150 : 0;
    result->w = candidate == EPD_REFRESH_PARTIAL ? 400 : epd_width();
    result->h = candidate == EPD_REFRESH_PARTIAL ? 180 : epd_height();

    const int pb = epd_plane_bytes();
    baseline = diagnostic_plane_alloc((size_t)pb, 0xFF, "refresh-baseline");
    changed = baseline ? diagnostic_plane_alloc((size_t)pb, 0xFF, "refresh-changed") : NULL;
    if (!baseline || !changed) {
        free(baseline);
        baseline = NULL;
        free(changed);
        changed = NULL;
        return ESP_ERR_NO_MEM;
    }

    draw_bw_refresh_test_pattern(baseline, EPD_REFRESH_FULL,
                                 result->x, result->y,
                                 result->w, result->h,
                                 "GD7965 UC8179 800x480 TEST");
    draw_bw_refresh_test_pattern(changed, candidate,
                                 result->x, result->y,
                                 result->w, result->h,
                                 "GD7965 UC8179 800x480 TEST");

    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    epd_locked = true;
    previous_bw_invalidate();
    EPD_TRY(panel_run_full_init());

    ESP_LOGW(TAG,
             "GD7965/UC8179 7.5 BW refresh experiment start: candidate=%s baseline=OTP-full candidate_rect=%d,%d %dx%d; partial LUT=GxEPD2 GDEW075T7",
             epd_refresh_mode_name(candidate), result->x, result->y,
             result->w, result->h);
    int64_t baseline_started = esp_timer_get_time();
    EPD_TRY(panel_write_bw_red_data(baseline, NULL, pb));
    EPD_TRY(panel_desc()->refresh());
    result->baseline_ms =
        (uint32_t)((esp_timer_get_time() - baseline_started) / 1000LL);
    result->baseline_busy_ok = true;

    delay_ms(1200);
    esp_err_t err;
    EPD_TRY(err = gd7965_uc8179_75_refresh_candidate(
        changed, result->x, result->y, result->w, result->h,
        &result->candidate_ms, &result->candidate_busy_ok));

    s_panel_seq_done = false;
    previous_bw_invalidate();
    if (err == ESP_OK)
        power_mgr_note_epd_refresh_complete();
    xSemaphoreGive(s_epd_mutex);
    epd_locked = false;

    free(changed);
    changed = NULL;
    free(baseline);
    baseline = NULL;
    ESP_LOGW(TAG,
             "GD7965/UC8179 7.5 BW refresh experiment done: candidate=%s baseline=%lu ms busy=%d candidate=%lu ms busy=%d err=%s",
             epd_refresh_mode_name(candidate),
             (unsigned long)result->baseline_ms,
             result->baseline_busy_ok ? 1 : 0,
             (unsigned long)result->candidate_ms,
             result->candidate_busy_ok ? 1 : 0,
             esp_err_to_name(err));
    return err;

epd_fail:
    free(baseline);
    free(changed);
    epd_failure(epd_err);
    if (epd_locked) xSemaphoreGive(s_epd_mutex);
    return epd_err;
}


static void ssd16xx_213_prepare_refresh_test_patterns(
    uint8_t *baseline, uint8_t *changed, epd_refresh_mode_t candidate,
    int target_x, int target_y, int target_w, int target_h)
{
    const int rb = SSD16XX_213_RAM_W / 8;
    const int pb = rb * SSD16XX_213_H;
    memset(baseline, 0xFF, (size_t)pb);

    fb_t fb = {
        .black = baseline,
        .width = SSD16XX_213_RAM_W,
        .height = SSD16XX_213_H,
        .plane_bytes = pb,
        .row_bytes = rb,
    };
    fb_rect(&fb, 0, 0, SSD16XX_213_ACTIVE_W, SSD16XX_213_H, COLOR_BLACK);
    for (int y = 18; y < 62; y += 8)
        fb_hline(&fb, 8, y, SSD16XX_213_ACTIVE_W - 16, COLOR_BLACK);
    fb_fill_rect(&fb, target_x, target_y, target_w, target_h, COLOR_BLACK);
    fb_rect(&fb, target_x - 3, target_y - 3,
            target_w + 6, target_h + 6, COLOR_BLACK);

    memcpy(changed, baseline, (size_t)pb);
    if (candidate == EPD_REFRESH_FAST) {
        memset(changed, 0xFF, (size_t)pb);
        fb_t changed_fb = fb;
        changed_fb.black = changed;
        fb_rect(&changed_fb, 0, 0, SSD16XX_213_ACTIVE_W, SSD16XX_213_H,
                COLOR_BLACK);
        test_checker(changed, NULL, rb, 8, 8,
                     SSD16XX_213_ACTIVE_W - 16, SSD16XX_213_H - 16,
                     8, false);
    } else {
        test_checker(changed, NULL, rb, target_x, target_y,
                     target_w, target_h, 8, false);
        fb_t changed_fb = fb;
        changed_fb.black = changed;
        fb_rect(&changed_fb, target_x - 3, target_y - 3,
                target_w + 6, target_h + 6, COLOR_BLACK);
    }
}


static esp_err_t ssd16xx_213_set_test_window(int x, int y, int w, int h)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint8_t x0 = (uint8_t)((d->x_offset + x) / 8);
    uint8_t x1 = (uint8_t)((d->x_offset + x + w - 1) / 8);
    uint16_t y_start = (uint16_t)(SSD16XX_213_H - 1 - y);
    uint16_t y_end = (uint16_t)(SSD16XX_213_H - y - h);

    EPD_TRY(cmd1(0x11, 0x01));
    EPD_TRY(cmd2(0x44, x0, x1));
    EPD_TRY(cmd4(0x45, (uint8_t)y_start, (uint8_t)(y_start >> 8),
         (uint8_t)y_end, (uint8_t)(y_end >> 8)));
    EPD_TRY(cmd1(0x4E, x0));
    EPD_TRY(cmd2(0x4F, (uint8_t)y_start, (uint8_t)(y_start >> 8)));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ssd16xx_213_write_test_region(const uint8_t *bw,
                                            int x, int y, int w, int h)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;

    if (!bw || x < 0 || y < 0 || w <= 0 || h <= 0 ||
        x + w > SSD16XX_213_RAM_W || y + h > SSD16XX_213_H ||
        (x & 7) != 0 || (w & 7) != 0)
        return epd_failure(ESP_ERR_INVALID_ARG);

    const int panel_rb = SSD16XX_213_RAM_W / 8;
    const int region_rb = w / 8;
    line = heap_caps_malloc((size_t)region_rb, MALLOC_CAP_DMA);
    if (!line)
        return epd_failure(ESP_ERR_NO_MEM);

    EPD_TRY(ssd16xx_213_set_test_window(x, y, w, h));
    EPD_TRY(epd_cmd(0x24));
    esp_err_t err = ESP_OK;
    for (int row = 0; row < h; row++) {
        size_t src = (size_t)(y + row) * (size_t)panel_rb +
                     (size_t)(x / 8);
        for (int col = 0; col < region_rb; col++)
            line[col] = (uint8_t)~bw[src + (size_t)col];
        EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
        EPD_TRY(err = spi_tx(line, (size_t)region_rb));
        if (err != ESP_OK)
            break;
    }
    free(line);
    line = NULL;
    return epd_failure(err);

epd_fail:
    free(line);
    return epd_failure(epd_err);
}


static esp_err_t ssd16xx_213_refresh_test_candidate(
    const uint8_t *bw, epd_refresh_mode_t candidate,
    int x, int y, int w, int h, uint32_t *elapsed_ms, bool *busy_ok)
{
    esp_err_t epd_err = ESP_OK;
    int64_t started = esp_timer_get_time();

    if (candidate == EPD_REFRESH_FAST) {
        EPD_TRY(cmd2(0x1A, 0x64, 0x00));
        EPD_TRY(cmd1(0x22, 0x91));
        EPD_TRY(epd_cmd(0x20));
        EPD_TRY(epd_wait_ready("init", false));
    } else {
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
        delay_ms(1);
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
        delay_ms(2);
        EPD_TRY(cmd1(0x3C, 0x80));
        EPD_TRY(cmd3(0x01, 0xF9, 0x00, 0x00));
    }

    EPD_TRY(ssd16xx_213_write_test_region(bw, x, y, w, h));
    EPD_TRY(cmd1(0x22, candidate == EPD_REFRESH_FAST ? 0xC7 : 0xFF));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_wait_ready("refresh", true));

    EPD_TRY(cmd1(0x10, 0x01));
    delay_ms(100);
epd_fail:
    if (elapsed_ms)
        *elapsed_ms = (uint32_t)((esp_timer_get_time() - started) / 1000LL);
    if (busy_ok)
        *busy_ok = epd_err == ESP_OK;
    return epd_failure(epd_err);
}


esp_err_t epd_ssd16xx_213_refresh_test(epd_refresh_mode_t candidate,
                                   epd_ssd16xx_213_test_result_t *result)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;
    uint8_t *baseline = NULL;
    uint8_t *changed = NULL;

    if (!result || (candidate != EPD_REFRESH_FAST &&
                    candidate != EPD_REFRESH_PARTIAL))
        return ESP_ERR_INVALID_ARG;
    if (!s_epd_mutex || !s_epd_ready)
        return ESP_ERR_INVALID_STATE;
    if (!panel_is_ssd16xx_213_bw())
        return ESP_ERR_NOT_SUPPORTED;
    if (busy_idle_effective() != 0) {
        ESP_LOGE(TAG, "SSD16xx 2.13 128x250 refresh experiment requires busy_idle=0");
        return ESP_ERR_INVALID_STATE;
    }

    memset(result, 0, sizeof(*result));
    result->x = candidate == EPD_REFRESH_PARTIAL ? 32 : 0;
    result->y = candidate == EPD_REFRESH_PARTIAL ? 85 : 0;
    result->w = candidate == EPD_REFRESH_PARTIAL ? 64 : SSD16XX_213_RAM_W;
    result->h = candidate == EPD_REFRESH_PARTIAL ? 80 : SSD16XX_213_H;

    const int pb = epd_plane_bytes();
    baseline = diagnostic_plane_alloc((size_t)pb, 0xFF, "refresh-baseline");
    changed = baseline ? diagnostic_plane_alloc((size_t)pb, 0xFF, "refresh-changed") : NULL;
    if (!baseline || !changed) {
        free(baseline);
        baseline = NULL;
        free(changed);
        changed = NULL;
        return ESP_ERR_NO_MEM;
    }
    ssd16xx_213_prepare_refresh_test_patterns(
        baseline, changed, candidate,
        candidate == EPD_REFRESH_PARTIAL ? result->x : 32,
        candidate == EPD_REFRESH_PARTIAL ? result->y : 85,
        64, 80);

    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    epd_locked = true;
    previous_bw_invalidate();
    EPD_TRY(panel_run_full_init());

    ESP_LOGW(TAG,
             "SSD16xx 2.13 128x250 refresh experiment start: candidate=%s baseline=full candidate_rect=%d,%d %dx%d",
             epd_refresh_mode_name(candidate), result->x, result->y,
             result->w, result->h);
    int64_t baseline_started = esp_timer_get_time();
    EPD_TRY(panel_write_bw_red_data(baseline, NULL, pb));
    EPD_TRY(panel_desc()->refresh());
    result->baseline_ms =
        (uint32_t)((esp_timer_get_time() - baseline_started) / 1000LL);
    result->baseline_busy_ok = true;

    delay_ms(1200);
    esp_err_t err;
    EPD_TRY(err = ssd16xx_213_refresh_test_candidate(
        changed, candidate, result->x, result->y, result->w, result->h,
        &result->candidate_ms, &result->candidate_busy_ok));

    s_panel_seq_done = false;
    previous_bw_invalidate();
    if (err == ESP_OK)
        power_mgr_note_epd_refresh_complete();
    xSemaphoreGive(s_epd_mutex);
    epd_locked = false;

    free(changed);
    changed = NULL;
    free(baseline);
    baseline = NULL;
    ESP_LOGW(TAG,
             "SSD16xx 2.13 128x250 refresh experiment done: candidate=%s baseline=%lu ms busy=%d candidate=%lu ms busy=%d err=%s",
             epd_refresh_mode_name(candidate),
             (unsigned long)result->baseline_ms,
             result->baseline_busy_ok ? 1 : 0,
             (unsigned long)result->candidate_ms,
             result->candidate_busy_ok ? 1 : 0,
             esp_err_to_name(err));
    return err;

epd_fail:
    free(baseline);
    free(changed);
    epd_failure(epd_err);
    if (epd_locked) xSemaphoreGive(s_epd_mutex);
    return epd_err;
}


static void repair_fill_pattern(uint8_t *bw, uint8_t *red, uint8_t *yellow,
                                int variant, bool color_pattern)
{
    const int W = epd_width();
    const int H = epd_height();
    const int rb = W / 8;
    const int pb = epd_plane_bytes();
    memset(bw, 0xFF, (size_t)pb);
    if (red)
        memset(red, 0x00, (size_t)pb);
    if (yellow)
        memset(yellow, 0x00, (size_t)pb);

    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            bool active;
            switch (variant & 3) {
            case 0: active = (((x >> 3) + (y >> 3)) & 1) == 0; break; /* 8x8 checker */
            case 1: active = (((x >> 3) + (y >> 3)) & 1) != 0; break;
            case 2: active = ((x >> 2) & 1) == 0; break;              /* vertical stripes */
            default: active = ((y >> 2) & 1) == 0; break;             /* horizontal stripes */
            }
            if (!active)
                continue;
            size_t off = (size_t)y * (size_t)rb + (size_t)(x >> 3);
            uint8_t bit = (uint8_t)(0x80u >> (x & 7));
            if (color_pattern && red && epd_has_red() && ((variant + x / 16 + y / 16) & 1)) {
                red[off] |= bit;
                bw[off] |= bit;
            } else if (color_pattern && yellow && epd_has_yellow()) {
                yellow[off] |= bit;
                bw[off] |= bit;
            } else {
                bw[off] &= (uint8_t)~bit;
                if (red)
                    red[off] &= (uint8_t)~bit;
                if (yellow)
                    yellow[off] &= (uint8_t)~bit;
            }
        }
    }
}


static esp_err_t repair_display_pattern(const uint8_t *bw, const uint8_t *red,
                                   const uint8_t *yellow)
{
    esp_err_t epd_err = ESP_OK;
    if (s_panel == EPD_PANEL_ED057TC1_BWY) {
        EPD_TRY(panel_ensure_ready());
        EPD_TRY(panel_write_uc8159_interleaved(bw, yellow, 0xFF, 0));
        EPD_TRY(panel_desc()->refresh());
    } else if (epd_has_yellow() && panel_uses_bwry_2bpp()) {
        if (panel_desc()->data_mode == EPD_CMD_DATA_SSD2677_2BPP)
            EPD_TRY(panel_write_ssd2677_2bpp(bw, red, yellow, 0xFF, 0x00, 0x00));
        else
            EPD_TRY(panel_write_jd796xx_2bpp(bw, red, yellow, 0xFF, 0x00, 0x00));
        EPD_TRY(panel_desc()->refresh());
    } else if (panel_is_e6_6c()) {
        if (s_panel == EPD_PANEL_AC057TC1_7C)
            EPD_TRY(panel_write_ac057tc1(bw, red, yellow, NULL, NULL, NULL, 0xFF, 0));
        else if (s_panel == EPD_PANEL_AC073TC1_7C)
            EPD_TRY(panel_write_ac073tc1(bw, red, yellow, NULL, NULL, NULL, 0xFF, 0));
        else if (epd_panel_uses_el073tf1_encoding(s_panel))
            EPD_TRY(panel_write_el073tf1(bw, red, yellow, NULL, NULL, 0xFF, 0));
        else if (panel_desc()->data_mode == EPD_CMD_DATA_E6_GDEH037E01_4BPP)
            EPD_TRY(panel_write_e6_gdeh037e01_4bpp(bw, red, yellow, NULL, NULL,
                                                   0xFF, 0x00, 0x00, 0x00, 0x00));
        else
            EPD_TRY(panel_write_e6_37_6c(bw, red, yellow, NULL, NULL,
                                 0xFF, 0x00, 0x00, 0x00, 0x00));
        EPD_TRY(panel_desc()->refresh());
    } else {
        EPD_TRY(panel_write_bw_red(bw, red, epd_plane_bytes()));
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


esp_err_t epd_repair_ghosting(int cycles, int pattern)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;
    uint8_t *bw = NULL;
    uint8_t *red = NULL;
    uint8_t *yellow = NULL;

    if (!s_epd_mutex || !s_epd_ready)
        return ESP_ERR_INVALID_STATE;
    if (cycles < 1)
        cycles = 1;
    if (cycles > EPD_REPAIR_MAX_CYCLES)
        cycles = EPD_REPAIR_MAX_CYCLES;
    if (pattern < 0 || pattern > 2)
        pattern = 0;

    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    epd_locked = true;

    int pb = epd_plane_bytes();
    bw = NULL;
    red = NULL;
    yellow = NULL;
    if (pattern != 0) {
        if (!(bw = diagnostic_plane_alloc((size_t)pb, 0xFF, "repair-black"))) { epd_err = ESP_ERR_NO_MEM; goto epd_fail; }
        if (epd_has_red() && !(red = diagnostic_plane_alloc((size_t)pb, 0, "repair-red"))) { epd_err = ESP_ERR_NO_MEM; goto epd_fail; }
        if (epd_has_yellow() && !(yellow = diagnostic_plane_alloc((size_t)pb, 0, "repair-yellow"))) { epd_err = ESP_ERR_NO_MEM; goto epd_fail; }
    }

    ESP_LOGI(TAG, "ghost repair start: cycles=%d, pattern=%d, panel=%s",
             cycles, pattern, panel_desc()->name);
    bool force_full = consume_force_full_refresh_request();
    if (force_full || s_uc8176_register_lut_active ||
        s_uc8179_register_lut_active)
        prepare_for_forced_full_refresh();
    if (s_panel == EPD_PANEL_REF_UC8176_42_BW)
        previous_bw_invalidate();
    EPD_TRY(panel_ensure_ready());

    for (int i = 0; i < cycles; i++) {
        if (pattern == 0 || pattern == 2) {
            ESP_LOGI(TAG, "ghost repair cycle %d/%d: white", i + 1, cycles);
            EPD_TRY(panel_fill_bw_red(0xFF, 0x00, pb));
            delay_ms(300);

            ESP_LOGI(TAG, "ghost repair cycle %d/%d: black", i + 1, cycles);
            EPD_TRY(panel_fill_bw_red(0x00, 0x00, pb));
            delay_ms(300);

            if (epd_has_red() || epd_has_yellow()) {
                ESP_LOGI(TAG, "ghost repair cycle %d/%d: color", i + 1, cycles);
                EPD_TRY(panel_fill_bw_red(0xFF, 0xFF, pb));
                delay_ms(300);
            }
        }

        if (pattern == 1 || pattern == 2) {
            ESP_LOGI(TAG, "ghost repair cycle %d/%d: checker A", i + 1, cycles);
            repair_fill_pattern(bw, red, yellow, i * 2, false);
            EPD_TRY(repair_display_pattern(bw, red, yellow));
            delay_ms(300);

            ESP_LOGI(TAG, "ghost repair cycle %d/%d: checker B", i + 1, cycles);
            repair_fill_pattern(bw, red, yellow, i * 2 + 1, epd_has_red() || epd_has_yellow());
            EPD_TRY(repair_display_pattern(bw, red, yellow));
            delay_ms(300);
        }
    }

    ESP_LOGI(TAG, "ghost repair finish: white");
    EPD_TRY(panel_fill_bw_red(0xFF, 0x00, pb));

    free(yellow);
    yellow = NULL;
    free(red);
    red = NULL;
    free(bw);
    bw = NULL;
    xSemaphoreGive(s_epd_mutex);
    epd_locked = false;
    ESP_LOGI(TAG, "ghost repair done");
    return ESP_OK;

epd_fail:
    free(bw);
    free(red);
    free(yellow);
    epd_failure(epd_err);
    if (epd_locked) xSemaphoreGive(s_epd_mutex);
    return epd_err;
}
