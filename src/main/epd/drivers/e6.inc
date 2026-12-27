/* Private EPD implementation: drivers/e6. Single translation unit; preserve model-specific sequences. */
static void e6_37_log_elapsed(const char *stage, int64_t start_us)
{
    ESP_LOGI(TAG, "E6 3.7: %s done in %lld ms",
             stage ? stage : "?", (long long)((esp_timer_get_time() - start_us) / 1000LL));
}


static esp_err_t e6_37_wait_ready(const char *stage)
{
    const int idle = busy_idle_effective();
    int elapsed = 0;
    int64_t start_us = esp_timer_get_time();
    bool refresh = strcmp(stage, "refresh") == 0;
    s_last_wait_saw_busy_phase = false;

    while (refresh && gpio_get_level(PIN_EPD_BUSY) == idle && elapsed < 800) {
        delay_ms(10);
        elapsed += 10;
    }
    bool missing_phase = refresh && gpio_get_level(PIN_EPD_BUSY) == idle;
    elapsed = 0;

    while (gpio_get_level(PIN_EPD_BUSY) != idle && elapsed < EPD_E6_BUSY_TIMEOUT_MS) {
        s_last_wait_saw_busy_phase = true;
        delay_ms(10);
        elapsed += 10;
    }

    esp_err_t err = missing_phase || gpio_get_level(PIN_EPD_BUSY) != idle
                        ? ESP_ERR_TIMEOUT : ESP_OK;
    ESP_LOGI(TAG, "BUSY panel=%s stage=%s GPIO%d=%d idle=%d phase=%d duration=%lld ms result=%s",
             panel_desc()->name, stage ? stage : "?", PIN_EPD_BUSY,
             gpio_get_level(PIN_EPD_BUSY), idle, s_last_wait_saw_busy_phase,
             (long long)((esp_timer_get_time() - start_us) / 1000), esp_err_to_name(err));
    return epd_failure(err);
}


static esp_err_t e6_37_hw_reset(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(20);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms(100);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(100);
    EPD_TRY(e6_37_wait_ready("reset"));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t e6_37_set_temperature_waveform(uint8_t value)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start_us = esp_timer_get_time();
    ESP_LOGI(TAG, "E6 3.7: set temperature waveform %u begin", (unsigned)value);
    EPD_TRY(cmd1(0xE0, 0x02));
    EPD_TRY(cmd1(0xE6, value));
    EPD_TRY(e6_37_wait_ready("temperature waveform"));
    e6_37_log_elapsed("set temperature waveform", start_us);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t e6_37_refresh_once(const char *stage)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start_us = esp_timer_get_time();
    ESP_LOGI(TAG, "E6 3.7: %s refresh begin", stage ? stage : "?");
    EPD_TRY(cmd1(0x17, 0xA5));
    EPD_TRY(e6_37_wait_ready("refresh"));
    ESP_LOGI(TAG, "E6 3.7: %s refresh done in %lld ms",
             stage ? stage : "?",
             (long long)((esp_timer_get_time() - start_us) / 1000LL));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t e6_37_sleep(void)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start_us = esp_timer_get_time();
    ESP_LOGI(TAG, "E6 3.7: sleep begin");
    EPD_TRY(e6_37_wait_ready("sleep"));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;
    e6_37_log_elapsed("sleep", start_us);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static uint8_t e6_37_pixel_code(uint8_t bw, uint8_t red, uint8_t yellow,
                                uint8_t blue, uint8_t green, int bit)
{
    if (!plane_bit_set(bw, bit))
        return 0; /* black */
    if (plane_bit_set(yellow, bit))
        return 2; /* yellow */
    if (plane_bit_set(red, bit))
        return 3; /* red */
    if (plane_bit_set(blue, bit))
        return 5; /* logical blue: physical E6 code pair that renders blue */
    if (plane_bit_set(green, bit))
        return 4; /* logical green: physical E6 code pair that renders green */
    return 1;     /* white */
}


static esp_err_t e6_37_write_pass_from_planes(const uint8_t *bw, const uint8_t *red,
                                         const uint8_t *yellow,
                                         const uint8_t *blue,
                                         const uint8_t *green,
                                         uint8_t bw_fill, uint8_t red_fill,
                                         uint8_t yellow_fill,
                                         uint8_t blue_fill,
                                         uint8_t green_fill,
                                         const uint8_t color_map[16],
                                         const char *stage)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;

    int rb = epd_width() / 8;
    int H = epd_height();
    int64_t start_us = esp_timer_get_time();
    line = heap_caps_malloc((size_t)rb * 2u, MALLOC_CAP_DMA);
    if (!line) {
        ESP_LOGE(TAG, "E6 3.7 line DMA malloc failed");
        return epd_failure(ESP_ERR_NO_MEM);
    }

    ESP_LOGI(TAG, "E6 3.7: %s data write begin (%dx%d, rb=%d)",
             stage ? stage : "?", epd_width(), H, rb);
    EPD_TRY(epd_cmd(0x10));
    for (int y = 0; y < H; y++) {
        const size_t row = (size_t)y * (size_t)rb;
        for (int x = 0; x < rb; x++) {
            uint8_t b = plane_byte_or_fill(bw, row + (size_t)x, bw_fill);
            uint8_t r = plane_byte_or_fill(red, row + (size_t)x, red_fill);
            uint8_t yel = plane_byte_or_fill(yellow, row + (size_t)x, yellow_fill);
            uint8_t blu = plane_byte_or_fill(blue, row + (size_t)x, blue_fill);
            uint8_t grn = plane_byte_or_fill(green, row + (size_t)x, green_fill);
            line[(size_t)x * 2u] = e6_37_pack4(b, r, yel, blu, grn, 0, color_map);
            line[(size_t)x * 2u + 1u] = e6_37_pack4(b, r, yel, blu, grn, 4, color_map);
        }
        EPD_TRY(epd_bulk(line, (size_t)rb * 2u));
        if (((y + 1) % (H / 4 ? H / 4 : 1)) == 0 || y + 1 == H) {
            ESP_LOGI(TAG, "E6 3.7: %s data row %d/%d after %lld ms",
                     stage ? stage : "?", y + 1, H,
                     (long long)((esp_timer_get_time() - start_us) / 1000LL));
        }
    }

    free(line);
    line = NULL;
    ESP_LOGI(TAG, "E6 3.7: %s data write done in %lld ms",
             stage ? stage : "?",
             (long long)((esp_timer_get_time() - start_us) / 1000LL));

    return ESP_OK;

epd_fail:
    free(line);
    return epd_failure(epd_err);
}
static uint8_t e6_gdeh037e01_pixel_code(uint8_t bw, uint8_t red,
                                        uint8_t yellow, uint8_t blue,
                                        uint8_t green, int bit)
{
    if (!plane_bit_set(bw, bit))
        return 0x0; /* black */
    if (plane_bit_set(yellow, bit))
        return 0x2;
    if (plane_bit_set(red, bit))
        return 0x3;
    if (plane_bit_set(blue, bit))
        return 0x5;
    if (plane_bit_set(green, bit))
        return 0x6;
    return 0x1;     /* white */
}


static uint8_t e6_gdeh037e01_pixel_code_at(const uint8_t *bw,
                                           const uint8_t *red,
                                           const uint8_t *yellow,
                                           const uint8_t *blue,
                                           const uint8_t *green,
                                           int rb, int x, int y,
                                           uint8_t bw_fill, uint8_t red_fill,
                                           uint8_t yellow_fill, uint8_t blue_fill,
                                           uint8_t green_fill)
{
    if (x < 0 || y < 0 || x >= 480 || y >= 720)
        return 0x1;
    const size_t off = (size_t)y * (size_t)rb + (size_t)(x >> 3);
    const int bit = x & 7;
    return e6_gdeh037e01_pixel_code(
        plane_byte_or_fill(bw, off, bw_fill),
        plane_byte_or_fill(red, off, red_fill),
        plane_byte_or_fill(yellow, off, yellow_fill),
        plane_byte_or_fill(blue, off, blue_fill),
        plane_byte_or_fill(green, off, green_fill), bit);
}


static esp_err_t e6_gdeh037e01_refresh_sequence(void)
{
    esp_err_t epd_err = ESP_OK;

    ESP_LOGI(TAG, "GDEH037E01: power on begin");
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(e6_37_wait_ready("power-on"));
    delay_ms(10);

    ESP_LOGI(TAG, "GDEH037E01: refresh begin");
    EPD_TRY(cmd1(0x12, 0x00));
    EPD_TRY(e6_37_wait_ready("refresh"));

    ESP_LOGI(TAG, "GDEH037E01: power off begin");
    EPD_TRY(cmd1(0x02, 0x00));
    EPD_TRY(e6_37_wait_ready("poweroff"));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* EL073TF1 / ED2208-GCA. Keep this path separate from IST7601's transposed
 * geometry and the older compact, two-pass E6 protocol. References and the
 * tentative-spec/driver refresh-byte difference are in docs/el073tf1-bringup.md. */
static const char *el073tf1_log_name(void)
{
    return s_panel == EPD_PANEL_AC073TC1_7C ? "AC073TC1" : "EL073TF1";
}


static esp_err_t el073tf1_wait_ready(const char *stage, bool require_busy, int timeout_ms)
{
    const int64_t start = esp_timer_get_time();
    int elapsed = 0;
    s_last_wait_saw_busy_phase = false;
    if (require_busy) {
        while (gpio_get_level(PIN_EPD_BUSY) == 1 && elapsed < 800) {
            delay_ms(10);
            elapsed += 10;
        }
        if (gpio_get_level(PIN_EPD_BUSY) == 1)
            goto timed_out;
    }
    elapsed = 0;
    while (gpio_get_level(PIN_EPD_BUSY) == 0) {
        s_last_wait_saw_busy_phase = true;
        if (elapsed >= timeout_ms)
            goto timed_out;
        delay_ms(10);
        elapsed += 10;
    }
    ESP_LOGI(TAG, "%s BUSY stage=%s phase=%d duration=%lld ms result=ESP_OK",
             el073tf1_log_name(), stage, s_last_wait_saw_busy_phase,
             (long long)((esp_timer_get_time() - start) / 1000));
    return ESP_OK;
timed_out:
    ESP_LOGE(TAG, "%s BUSY stage=%s GPIO%d=%d phase=%d timeout",
             el073tf1_log_name(), stage, PIN_EPD_BUSY, gpio_get_level(PIN_EPD_BUSY), s_last_wait_saw_busy_phase);
    return epd_failure(ESP_ERR_TIMEOUT);
}


static esp_err_t el073tf1_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x12, 0x00));
    EPD_TRY(el073tf1_wait_ready("refresh", true, 120000));
    EPD_TRY(cmd1(0x02, 0x00));
    EPD_TRY(el073tf1_wait_ready("power-off", true, 5000));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t e6_37_write_pass_from_file(FILE *f, int pb, bool has_red_file,
                                            bool has_yellow_file,
                                            bool has_blue_file,
                                            bool has_green_file,
                                            const uint8_t color_map[16],
                                            const char *stage)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *bw = NULL;
    uint8_t *red = NULL;
    uint8_t *yellow = NULL;
    uint8_t *blue = NULL;
    uint8_t *green = NULL;
    uint8_t *out = NULL;

    int rb = epd_width() / 8;
    int H = epd_height();
    int64_t start_us = esp_timer_get_time();
    bw = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    red = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    yellow = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    blue = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    green = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    out = heap_caps_malloc((size_t)rb * 2u, MALLOC_CAP_DMA);
    if (!bw || !red || !yellow || !blue || !green || !out) {
        free(bw);
        bw = NULL;
        free(red);
        red = NULL;
        free(yellow);
        yellow = NULL;
        free(blue);
        blue = NULL;
        free(green);
        green = NULL;
        free(out);
        out = NULL;
        return epd_failure(ESP_ERR_NO_MEM);
    }

    long red_base = has_red_file ? (long)pb : -1;
    long yellow_base = has_yellow_file ? (long)pb * 2L : -1;
    long blue_base = has_blue_file ? (long)pb * 3L : -1;
    long green_base = has_green_file ? (long)pb * 4L : -1;
    ESP_LOGI(TAG, "E6 3.7: %s file data write begin (%dx%d, rb=%d, planes R/Y/B/G=%d/%d/%d/%d)",
             stage ? stage : "?", epd_width(), H, rb,
             has_red_file ? 1 : 0, has_yellow_file ? 1 : 0,
             has_blue_file ? 1 : 0, has_green_file ? 1 : 0);
    EPD_TRY(epd_cmd(0x10));
    esp_err_t ret = ESP_OK;
    for (int y = 0; y < H; y++) {
        EPD_TRY(ret = file_read_row(f, 0, y, rb, bw, 0xFF));
        if (ret != ESP_OK)
            break;
        EPD_TRY(ret = file_read_row(f, red_base, y, rb, red, 0x00));
        if (ret != ESP_OK)
            break;
        EPD_TRY(ret = file_read_row(f, yellow_base, y, rb, yellow, 0x00));
        if (ret != ESP_OK)
            break;
        EPD_TRY(ret = file_read_row(f, blue_base, y, rb, blue, 0x00));
        if (ret != ESP_OK)
            break;
        EPD_TRY(ret = file_read_row(f, green_base, y, rb, green, 0x00));
        if (ret != ESP_OK)
            break;
        for (int x = 0; x < rb; x++) {
            out[(size_t)x * 2u] = e6_37_pack4(bw[x], red[x], yellow[x],
                                              blue[x], green[x], 0, color_map);
            out[(size_t)x * 2u + 1u] = e6_37_pack4(bw[x], red[x], yellow[x],
                                                   blue[x], green[x], 4, color_map);
        }
        EPD_TRY(epd_bulk(out, (size_t)rb * 2u));
        if (((y + 1) % (H / 4 ? H / 4 : 1)) == 0 || y + 1 == H) {
            ESP_LOGI(TAG, "E6 3.7: %s file data row %d/%d after %lld ms",
                     stage ? stage : "?", y + 1, H,
                     (long long)((esp_timer_get_time() - start_us) / 1000LL));
        }
    }

    free(bw);
    bw = NULL;
    free(red);
    red = NULL;
    free(yellow);
    yellow = NULL;
    free(blue);
    blue = NULL;
    free(green);
    green = NULL;
    free(out);
    out = NULL;
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "E6 3.7: %s file data write done in %lld ms",
                 stage ? stage : "?",
                 (long long)((esp_timer_get_time() - start_us) / 1000LL));
    } else {
        ESP_LOGW(TAG, "E6 3.7: %s file data write failed after %lld ms: %s",
                 stage ? stage : "?",
                 (long long)((esp_timer_get_time() - start_us) / 1000LL),
                 esp_err_to_name(ret));
    }
    return epd_failure(ret);

epd_fail:
    free(bw);
    free(red);
    free(yellow);
    free(blue);
    free(green);
    free(out);
    return epd_failure(epd_err);
}


static esp_err_t e6_37_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();

    EPD_TRY(e6_37_hw_reset());

    EPD_TRY(cmd2(0x00, 0x27, 0x29));
    EPD_TRY(cmd2(0x01, 0x07, 0x00));
    EPD_TRY(cmd3(0x03, 0x10, 0x54, 0x44));
    EPD_TRY(cmd4(0x06, 0x25, 0x25, 0x3C, 0x17));

    EPD_TRY(cmd1(0x30, 0x08));
    EPD_TRY(e6_37_wait_ready("pll"));

    EPD_TRY(cmd1(0x41, 0x00));
    EPD_TRY(cmd1(0x50, 0x37));
    EPD_TRY(cmd2(0x62, 0x02, 0x02));

    EPD_TRY(epd_cmd(0x83));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x03));
    EPD_TRY(epd_dat(0x17));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x48));
    EPD_TRY(epd_dat(0x02));
    EPD_TRY(epd_dat(0x57));
    EPD_TRY(epd_dat(0x01));
    EPD_TRY(e6_37_wait_ready("window"));

    EPD_TRY(cmd1(0xE7, 0x1C));
    EPD_TRY(cmd1(0xE3, 0x22));
    EPD_TRY(cmd1(0xE9, 0x01));
    EPD_TRY(cmd1(0xE1, 0x02));

    ESP_LOGI(TAG, "%s init OK (%dx%d)", d->name, d->w, d->h);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t el073tf1_init(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Register values cross-checked against Zephyr's ED2208-GCA driver.
     * PON is deferred until frame storage is ready, so boot does not leave
     * panel drive voltages on while unrelated startup tasks run. */
    static const struct { uint8_t cmd, len, data[6]; } setup[] = {
        {0xAA, 6, {0x49, 0x55, 0x20, 0x08, 0x09, 0x18}},
        {0x01, 6, {0x3F, 0x00, 0x32, 0x2A, 0x0E, 0x2A}},
        {0x00, 2, {0x5F, 0x69}},
        {0x03, 4, {0x00, 0x54, 0x00, 0x44}},
        {0x05, 4, {0x40, 0x1F, 0x1F, 0x2C}},
        {0x06, 4, {0x6F, 0x1F, 0x16, 0x25}},
        {0x08, 4, {0x6F, 0x1F, 0x1F, 0x22}},
        {0x13, 2, {0x00, 0x04}},
        {0x30, 1, {0x02}}, {0x41, 1, {0x00}}, {0x50, 1, {0x3F}},
        {0x60, 2, {0x02, 0x00}}, {0x61, 4, {0x03, 0x20, 0x01, 0xE0}},
        {0x82, 1, {0x1E}}, {0x84, 1, {0x01}}, {0x86, 1, {0x00}},
        {0xE3, 1, {0x2F}}, {0xE0, 1, {0x00}}, {0xE6, 1, {0x00}},
    };
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(20);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms(20);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(20);
    EPD_TRY(el073tf1_wait_ready("reset", false, 5000));
    for (size_t i = 0; i < sizeof(setup) / sizeof(setup[0]); i++) {
        EPD_TRY(epd_cmd(setup[i].cmd));
        EPD_TRY(epd_bulk(setup[i].data, setup[i].len));
    }
    ESP_LOGI(TAG, "%s init OK (800x480, six-color encoding, full-only; color validation pending)",
             el073tf1_log_name());
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t e6_gdeh037e01_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();

    /* Good Display's IST7601 reference starts with the reset sequence and
     * the base 0xE9/0x01 command; no 792x528 tuning registers are reused. */
    EPD_TRY(e6_37_hw_reset());
    EPD_TRY(cmd1(0xE9, 0x01));
    ESP_LOGI(TAG, "%s init OK (%dx%d, IST7601 4bpp)", d->name, d->w, d->h);
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t e6_37_refresh(void)
{

    /* E6 3.7 performs two complete data+refresh passes inside the writer. */

    return ESP_OK;
}


static esp_err_t e6_gdeh037e01_refresh(void)
{
    /* The IST7601 480x720 writer performs power-on, refresh, power-off and
     * sleep after sending its single 4bpp frame. */
    return ESP_OK;
}
