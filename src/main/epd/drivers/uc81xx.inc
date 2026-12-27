/* Private EPD implementation: drivers/uc81xx. Single translation unit; preserve model-specific sequences. */
static esp_err_t ref_uc81xx_set_window_scan(int x, int y, int w, int h,
                                      uint8_t scan_control)
{
    esp_err_t epd_err = ESP_OK;
    int xe = (x + w - 1) | 0x07;
    int ye = y + h - 1;
    x &= ~0x07;

    EPD_TRY(epd_cmd(0x90));
    EPD_TRY(epd_dat((uint8_t)(x >> 8)));
    EPD_TRY(epd_dat((uint8_t)x));
    EPD_TRY(epd_dat((uint8_t)(xe >> 8)));
    EPD_TRY(epd_dat((uint8_t)xe));
    EPD_TRY(epd_dat((uint8_t)(y >> 8)));
    EPD_TRY(epd_dat((uint8_t)y));
    EPD_TRY(epd_dat((uint8_t)(ye >> 8)));
    EPD_TRY(epd_dat((uint8_t)ye));
    EPD_TRY(epd_dat(scan_control));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_uc81xx_set_window(int x, int y, int w, int h)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_uc81xx_set_window_scan(x, y, w, h, 0x00));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_uc81xx_full_window(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(ref_uc81xx_set_window(0, 0, d->w, d->h));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_uc81xx_cursor_home(void)
{
    return ESP_OK;
}


static esp_err_t ref_uc81xx_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x04));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(epd_cmd(0x91));
    EPD_TRY(ref_uc81xx_full_window());
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(epd_cmd(0x92));
    EPD_TRY(epd_cmd(0x02));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("poweroff", true));

    if (panel_is_ref_uc42_bwr()) {
        /* The tested UC 4.2 BWR panel retained 15-20V after refresh when only
         * Power Off was sent. Deep sleep forces the booster/VCOM section off;
         * the next display must reset and initialize the controller again. */
        EPD_TRY(cmd1(0x07, 0xA5));
        delay_ms(100);
        s_panel_seq_done = false;
        ESP_LOGI(TAG, "UC 4.2 BWR power down: power_off=ready, deep sleep entered");
    } else {
        delay_ms(200);
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_uc8179_75_bwr_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x00, 0x0F));
    EPD_TRY(cmd2(0x50, 0x13, 0x07));
    EPD_TRY(cmd1(0xE0, 0x00)); /* Use the controller's internal temperature sensor. */
    EPD_TRY(cmd1(0x41, 0x00));

    EPD_TRY(epd_cmd(0x04));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-on", false));

    TickType_t t0 = xTaskGetTickCount();
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    bool refresh_ok = true;
    uint32_t elapsed_ms = pdTICKS_TO_MS(xTaskGetTickCount() - t0);

    EPD_TRY(epd_cmd(0x02));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("poweroff", false));
    bool power_off_ok = true;
    ESP_LOGI(TAG,
             "GDEY075Z08 UC8179 full refresh: %lu ms, refresh=%s, power-off=%s",
             (unsigned long)elapsed_ms,
             refresh_ok ? "ready" : "fallback",
             power_off_ok ? "ready" : "fallback");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}
static esp_err_t uc8179_75_load_bw_partial_lut(void)
{
    esp_err_t epd_err = ESP_OK;
    if (s_uc8179_register_lut_active)
        return ESP_OK;

    EPD_TRY(cmd1(0x00, 0x1F));
    EPD_TRY(cmd1(0x00, 0x3F));
    EPD_TRY(cmd1(0x82, 0x30));
    EPD_TRY(cmd2(0x50, 0xA0, 0x07));
    EPD_TRY(epd_cmd(0x20)); EPD_TRY(epd_bulk(s_uc8179_75_lut_neutral, sizeof(s_uc8179_75_lut_neutral)));
    EPD_TRY(epd_cmd(0x21)); EPD_TRY(epd_bulk(s_uc8179_75_lut_neutral, sizeof(s_uc8179_75_lut_neutral)));
    EPD_TRY(epd_cmd(0x22)); EPD_TRY(epd_bulk(s_uc8179_75_lut_bw, sizeof(s_uc8179_75_lut_bw)));
    EPD_TRY(epd_cmd(0x23)); EPD_TRY(epd_bulk(s_uc8179_75_lut_wb, sizeof(s_uc8179_75_lut_wb)));
    EPD_TRY(epd_cmd(0x24)); EPD_TRY(epd_bulk(s_uc8179_75_lut_neutral, sizeof(s_uc8179_75_lut_neutral)));
    EPD_TRY(epd_cmd(0x25)); EPD_TRY(epd_bulk(s_uc8179_75_lut_bd, sizeof(s_uc8179_75_lut_bd)));
    s_uc8179_register_lut_active = true;
    ESP_LOGI(TAG, "GDEY075Z08 UC8179 BW partial LUT loaded (0x20..0x25)");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}
static esp_err_t uc8176_load_stable_register_lut(void)
{
    esp_err_t epd_err = ESP_OK;
    if (s_uc8176_register_lut_active)
        return ESP_OK;

    EPD_TRY(cmd4(0x01, 0x03, 0x00, 0x2B, 0x2B));
    EPD_TRY(cmd3(0x06, 0x17, 0x17, 0x17));
    EPD_TRY(cmd1(0x00, 0x3F));
    EPD_TRY(cmd1(0x30, 0x3C));
    EPD_TRY(ref_send_tres());
    EPD_TRY(cmd1(0x82, 0x12));
    EPD_TRY(cmd1(0x50, 0x97));

    EPD_TRY(epd_cmd(0x20)); EPD_TRY(epd_bulk(s_uc8176_lut_vcom, sizeof(s_uc8176_lut_vcom)));
    EPD_TRY(epd_cmd(0x21)); EPD_TRY(epd_bulk(s_uc8176_lut_ww, sizeof(s_uc8176_lut_ww)));
    EPD_TRY(epd_cmd(0x22)); EPD_TRY(epd_bulk(s_uc8176_lut_bw, sizeof(s_uc8176_lut_bw)));
    EPD_TRY(epd_cmd(0x23)); EPD_TRY(epd_bulk(s_uc8176_lut_wb, sizeof(s_uc8176_lut_wb)));
    EPD_TRY(epd_cmd(0x24)); EPD_TRY(epd_bulk(s_uc8176_lut_bb, sizeof(s_uc8176_lut_bb)));
    s_uc8176_register_lut_active = true;
    ESP_LOGI(TAG, "UC8176 experimental GDEW042T2 register LUT loaded");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t uc81xx_write_region(uint8_t command, const uint8_t *data,
                                     const epd_dirty_rect_t *rect)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *row = NULL;

    const int rb = epd_width() / 8;
    const int row_bytes = rect->w / 8;
    const int x_byte = rect->x / 8;

    EPD_TRY(epd_cmd(0x91));
    EPD_TRY(ref_uc81xx_set_window_scan(rect->x, rect->y, rect->w, rect->h, 0x01));
    EPD_TRY(epd_cmd(command));

    if (rect->x == 0 && rect->w == epd_width()) {
        EPD_TRY(epd_bulk(data + (size_t)rect->y * (size_t)rb,
                 (size_t)rect->h * (size_t)rb));
        EPD_TRY(epd_cmd(0x92));
        return ESP_OK;
    }

    row = heap_caps_malloc((size_t)row_bytes, MALLOC_CAP_DMA);
    if (!row) {
        return epd_failure(ESP_ERR_NO_MEM);
    }

    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    esp_err_t err = ESP_OK;
    for (int y = 0; y < rect->h; y++) {
        size_t offset = (size_t)(rect->y + y) * (size_t)rb + (size_t)x_byte;
        memcpy(row, data + offset, (size_t)row_bytes);
        EPD_TRY(err = spi_tx(row, (size_t)row_bytes));
        if (err != ESP_OK)
            break;
    }
    free(row);
    row = NULL;
    EPD_TRY(epd_cmd(0x92));
    return epd_failure(err);

epd_fail:
    free(row);
    return epd_failure(epd_err);
}


static esp_err_t uc8176_refresh_region(const uint8_t *old_data,
                                       const uint8_t *new_data,
                                       const epd_dirty_rect_t *rect)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start_us = esp_timer_get_time();
    EPD_TRY(uc8176_load_stable_register_lut());

    EPD_TRY(epd_cmd(0x04));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-on", false));

    esp_err_t err;

    EPD_TRY(err = uc81xx_write_region(0x10, old_data, rect));
    if (err == ESP_OK)
        EPD_TRY(err = uc81xx_write_region(0x13, new_data, rect));

    bool update_ready = false;
    if (err == ESP_OK) {
        EPD_TRY(epd_cmd(0x91));
        EPD_TRY(ref_uc81xx_set_window_scan(rect->x, rect->y, rect->w, rect->h, 0x01));
        EPD_TRY(epd_cmd(0x12));
        delay_ms(100);
        EPD_TRY(epd_wait_ready("refresh", true));
    update_ready = true;
        EPD_TRY(epd_cmd(0x92));
    }

    EPD_TRY(epd_cmd(0x02));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("poweroff", true));
    bool power_off_ready = true;
    delay_ms(100);
    ESP_LOGI(TAG,
             "UC8176 experimental refresh done: update_ready=%d power_off=%s elapsed=%lld ms",
             update_ready ? 1 : 0, power_off_ready ? "ready" : "fallback",
             (long long)((esp_timer_get_time() - start_us) / 1000LL));
    return epd_failure(err);

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t uc8176_display_experimental(const uint8_t *new_data,
                                              epd_refresh_mode_t mode,
                                              bool *did_refresh)
{
    esp_err_t epd_err = ESP_OK;
    epd_dirty_rect_t dirty;
    *did_refresh = false;
    if (!epd_find_dirty_rect(s_previous_bw, new_data, &dirty)) {
        ESP_LOGI(TAG, "UC8176 refresh requested=%s actual=skip dirty=none count=%u/%u",
                 epd_refresh_mode_name(mode), s_experimental_refresh_count,
                 UC8176_EXPERIMENTAL_REFRESH_LIMIT);
        return ESP_OK;
    }

    epd_dirty_rect_t update = dirty;
    if (mode == EPD_REFRESH_FAST) {
        update.x = 0;
        update.y = 0;
        update.w = epd_width();
        update.h = epd_height();
    }

    ESP_LOGI(TAG,
             "UC8176 refresh requested=%s actual=%s dirty=%d,%d %dx%d update=%d,%d %dx%d count=%u/%u",
             epd_refresh_mode_name(mode), epd_refresh_mode_name(mode),
             dirty.x, dirty.y, dirty.w, dirty.h,
             update.x, update.y, update.w, update.h,
             s_experimental_refresh_count + 1,
             UC8176_EXPERIMENTAL_REFRESH_LIMIT);

    esp_err_t err;

    EPD_TRY(err = uc8176_refresh_region(s_previous_bw, new_data, &update));
    if (err != ESP_OK) {
        previous_bw_invalidate();
        return epd_failure(err);
    }

    if (previous_bw_store(new_data, epd_plane_bytes()))
        s_experimental_refresh_count++;
    else
        previous_bw_invalidate();
    *did_refresh = true;
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t uc8179_75_write_bw_region(uint8_t command,
                                           const uint8_t *data,
                                           const epd_dirty_rect_t *rect)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *row = NULL;

    const int rb = epd_width() / 8;
    const int row_bytes = rect->w / 8;
    const int x_byte = rect->x / 8;

    EPD_TRY(epd_cmd(0x91));
    EPD_TRY(ref_uc81xx_set_window_scan(rect->x, rect->y, rect->w, rect->h, 0x00));
    EPD_TRY(epd_cmd(command));

    if (rect->x == 0 && rect->w == epd_width()) {
        EPD_TRY(epd_bulk(data + (size_t)rect->y * (size_t)rb,
                 (size_t)rect->h * (size_t)rb));
        EPD_TRY(epd_cmd(0x92));
        return ESP_OK;
    }

    row = heap_caps_malloc((size_t)row_bytes, MALLOC_CAP_DMA);
    if (!row) {
        return epd_failure(ESP_ERR_NO_MEM);
    }

    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    esp_err_t err = ESP_OK;
    for (int y = 0; y < rect->h; y++) {
        size_t offset = (size_t)(rect->y + y) * (size_t)rb + (size_t)x_byte;
        memcpy(row, data + offset, (size_t)row_bytes);
        EPD_TRY(err = spi_tx(row, (size_t)row_bytes));
        if (err != ESP_OK)
            break;
    }
    free(row);
    row = NULL;
    EPD_TRY(epd_cmd(0x92));
    return epd_failure(err);

epd_fail:
    free(row);
    return epd_failure(epd_err);
}


static esp_err_t uc8179_75_refresh_bw_region(const uint8_t *old_data,
                                             const uint8_t *new_data,
                                             const epd_dirty_rect_t *rect)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start_us = esp_timer_get_time();
    esp_err_t err;
    EPD_TRY(err = uc8179_75_write_bw_region(0x13, old_data, rect));
    if (err == ESP_OK)
        EPD_TRY(err = uc8179_75_write_bw_region(0x10, new_data, rect));
    if (err != ESP_OK)
        return epd_failure(err);

    EPD_TRY(uc8179_75_load_bw_partial_lut());
    EPD_TRY(epd_cmd(0x04));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-on", false));

    EPD_TRY(epd_cmd(0x91));
    EPD_TRY(ref_uc81xx_set_window_scan(rect->x, rect->y, rect->w, rect->h, 0x00));
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    bool update_ready = true;
    EPD_TRY(epd_cmd(0x92));

    EPD_TRY(epd_cmd(0x02));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("poweroff", false));
    bool power_off_ready = true;
    ESP_LOGI(TAG,
             "GDEY075Z08 UC8179 BW partial done: window=%d,%d %dx%d update=%s power-off=%s elapsed=%lld ms",
             rect->x, rect->y, rect->w, rect->h,
             update_ready ? "ready" : "fallback",
             power_off_ready ? "ready" : "fallback",
             (long long)((esp_timer_get_time() - start_us) / 1000LL));
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t uc8179_75_display_partial(const uint8_t *new_data,
                                           bool *did_refresh)
{
    esp_err_t epd_err = ESP_OK;
    epd_dirty_rect_t dirty;
    *did_refresh = false;
    if (!epd_find_dirty_rect(s_previous_bw, new_data, &dirty)) {
        ESP_LOGI(TAG, "GDEY075Z08 UC8179 partial skipped: dirty=none count=%u/%u",
                 s_uc8179_partial_refresh_count,
                 UC8179_75_PARTIAL_REFRESH_LIMIT);
        return ESP_OK;
    }

    ESP_LOGI(TAG,
             "GDEY075Z08 UC8179 partial: dirty=%d,%d %dx%d count=%u/%u",
             dirty.x, dirty.y, dirty.w, dirty.h,
             s_uc8179_partial_refresh_count + 1,
             UC8179_75_PARTIAL_REFRESH_LIMIT);
    esp_err_t err;
    EPD_TRY(err = uc8179_75_refresh_bw_region(s_previous_bw, new_data, &dirty));
    if (err != ESP_OK) {
        previous_bw_invalidate();
        return epd_failure(err);
    }

    if (previous_bw_store(new_data, epd_plane_bytes())) {
        s_uc8179_partial_refresh_count++;
    } else {
        previous_bw_invalidate();
    }
    *did_refresh = true;
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t uc8253_init_mode(epd_refresh_mode_t mode)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(10);

    /* UC8253 flags PON and POF on BUSY_N. Observe assertion before
     * treating a high level as completion. */
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(epd_wait_ready_stage("power-on", false, true));

    if (mode == EPD_REFRESH_FAST) {
        EPD_TRY(cmd1(0xE0, 0x02));
        EPD_TRY(cmd1(0xE5, 0x5F));
    } else if (mode == EPD_REFRESH_PARTIAL) {
        EPD_TRY(cmd1(0xE0, 0x02));
        EPD_TRY(cmd1(0xE5, 0x6E));
        EPD_TRY(cmd1(0x50, 0xD7));
    } else {
        EPD_TRY(cmd1(0x50, 0x97));
    }

    ESP_LOGI(TAG, "GDEY037T03 UC8253 init OK (%s, 416x240 BW)",
             epd_refresh_mode_name(mode));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t uc8253_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(uc8253_init_mode(EPD_REFRESH_FULL));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t el057tr1_init(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Register facts from pinned GxEPD2_583c, not a verified EL057TR1 waveform.
     * Keep this candidate isolated; provenance and unresolved EEPROM/VCOM
     * assumptions are recorded in docs/el057tr1-display-bringup.md. */
    static const struct { uint8_t cmd, len, data[4]; } setup[] = {
        {0x01, 2, {0x37, 0x00}}, {0x00, 2, {0xCF, 0x08}},
        {0x06, 3, {0xC7, 0xCC, 0x28}}, {0x30, 1, {0x3C}},
        {0x41, 1, {0x00}}, {0x50, 1, {0x77}}, {0x60, 1, {0x22}},
        {0x61, 4, {0x02, 0x58, 0x01, 0xC0}},
        {0x82, 1, {0x28}}, {0xE5, 1, {0x03}},
    };
    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_wait_ready("reset", false));
    for (size_t i = 0; i < sizeof(setup) / sizeof(setup[0]); ++i) {
        EPD_TRY(epd_cmd(setup[i].cmd));
        EPD_TRY(epd_bulk(setup[i].data, setup[i].len));
    }
    EPD_TRY(epd_cmd(0x04));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("power-on", false));
    ESP_LOGW(TAG, "EL057TR1 init: driver=el057tr1-bwr-reference-v1 600x448 BWR; controller/EEPROM/VCOM compatibility unverified");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t el057tr1_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(epd_cmd(0x02));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("power-off", false));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "EL057TR1 reference refresh complete: 600x448 4bpp (134400 bytes), power off and sleep");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ed057tc1_wait_settled(const char *stage, bool after_update)
{
    esp_err_t err = epd_wait_ready(stage, after_update);
    if (err != ESP_OK) return err;
    /* Good Display download 766: lcd_chkstatus() waits 200ms AFTER BUSY idle.
     * A delay before polling cannot substitute for this post-ready interval. */
    delay_ms_minimum(200);
    ESP_LOGI(TAG, "ED057TC1 stage=%s idle_settle_ms=200", stage);
    return ESP_OK;
}


static esp_err_t ed057tc1_init(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Protocol facts from Good Display download 766, GDEW0583C64 Arduino OTP.
     * Not an ED057TC1 identity/calibration claim; see the bring-up record.
     * 0x82/0x28 is the reference value, NOT derived from the -2.95 sticker. */
    static const struct { uint8_t cmd, len, data[4]; } setup[] = {
        {0x01,2,{0x37,0x00}}, {0x00,2,{0xCF,0x08}}, {0x30,1,{0x3A}},
        {0x82,1,{0x28}}, {0x06,3,{0xC7,0xCC,0x15}}, {0x50,1,{0x77}},
        {0x60,1,{0x22}}, {0x65,1,{0x00}}, {0x61,4,{0x02,0x58,0x01,0xC0}},
        {0xE5,1,{0x03}},
    };
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0)); delay_ms_minimum(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1)); delay_ms_minimum(10);
    EPD_TRY(epd_wait_ready("reset", false));
    for (size_t i = 0; i < sizeof(setup)/sizeof(setup[0]); ++i) {
        EPD_TRY(epd_cmd(setup[i].cmd));
        EPD_TRY(epd_bulk(setup[i].data, setup[i].len));
    }
    EPD_TRY(epd_cmd(0x04)); delay_ms_minimum(100);
    EPD_TRY(ed057tc1_wait_settled("power-on", false));
    ESP_LOGW(TAG, "ED057TC1 init: driver=ed057tc1-bwy-timing-v3 experimental=1 600x448; data_stop=0x11 reset_min_ms=10 idle_settle_ms=200; controller/pinout/waveform/VCOM unverified, reference VCOM register=0x28");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ed057tc1_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12)); delay_ms_minimum(100);
    EPD_TRY(ed057tc1_wait_settled("refresh", true));
    EPD_TRY(epd_cmd(0x02)); delay_ms_minimum(100);
    EPD_TRY(ed057tc1_wait_settled("power-off", false));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "ED057TC1 reference refresh complete: 134400 bytes 4bpp, black=0 white=3 yellow=4; power off, optical result pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_uc81xx_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd1(0x00, d->has_red ? 0x0F : 0x1F));
    EPD_TRY(cmd1(0x50, d->has_red ? 0x77 : 0x97));
    EPD_TRY(ref_send_tres());
    EPD_TRY(ref_uc81xx_full_window());
    ESP_LOGI(TAG, "%s init OK", d->name);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* GDEW075T7/GD7965-compatible 800x480 BW OTP full-refresh setup.
 * HT075A04 uses this as an isolated controller candidate pending real-panel proof. */
static esp_err_t gd7965_uc8179_75_bw_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd4(0x01, 0x07, 0x07, 0x3F, 0x3F));
    EPD_TRY(cmd1(0x00, 0x1F)); /* BW waveform from controller OTP. */
    EPD_TRY(ref_send_tres());
    EPD_TRY(cmd1(0x15, 0x00));
    EPD_TRY(cmd2(0x50, 0x29, 0x07)); /* Copy new image to previous image after update. */
    EPD_TRY(cmd1(0x60, 0x22));
    EPD_TRY(ref_uc81xx_full_window());
    ESP_LOGI(TAG, "GD7965/UC8179 7.5 BW candidate init OK (800x480, OTP full refresh)");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* Good Display GDEY075Z08, 800x480 BWR, UC8179 full-refresh setup. */
static esp_err_t ref_uc8179_75_bwr_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd4(0x01, 0x07, 0x07, 0x3F, 0x3F));
    EPD_TRY(cmd4(0x06, 0x17, 0x17, 0x28, 0x17));
    EPD_TRY(cmd1(0x00, 0x0F));
    EPD_TRY(ref_send_tres());
    EPD_TRY(cmd1(0x15, 0x00));
    EPD_TRY(cmd2(0x50, 0x13, 0x07));
    EPD_TRY(cmd1(0x60, 0x22));
    EPD_TRY(ref_uc81xx_full_window());
    ESP_LOGI(TAG, "GDEY075Z08 7.5 HD BWR UC8179 init OK (800x480, full refresh)");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* Waveshare EPD_7in5.c, commit 04d4621789dd6832222e1c7be8f04f93f51df331.
 * GxEPD2 maps WF0583CZ09 + GDEW075T8 to this older 640x384 family.
 * The photographed WF0750T8DCZ0900E4 is a candidate, not a confirmed alias.
 * Keep this separate from ID46's field-specific idle-low configuration.
 * Reference/permission notice: docs/licenses/Waveshare-7in5-MIT.txt. */
static esp_err_t visionpeak_wf0750t8_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(epd_wait_ready("reset", false));
    EPD_TRY(cmd2(0x01, 0x37, 0x00));
    EPD_TRY(cmd2(0x00, 0xCF, 0x08));
    EPD_TRY(cmd3(0x06, 0xC7, 0xCC, 0x28));
    EPD_TRY(epd_cmd(0x04));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(cmd1(0x30, 0x3C));
    EPD_TRY(cmd1(0x41, 0x00));
    EPD_TRY(cmd1(0x50, 0x77));
    EPD_TRY(cmd1(0x60, 0x22));
    EPD_TRY(cmd4(0x61, 0x02, 0x80, 0x01, 0x80));
    EPD_TRY(cmd1(0x82, 0x1E));
    EPD_TRY(cmd1(0xE5, 0x03));
    ESP_LOGW(TAG, "WF0750T8 init: driver=wf0750t8-waveshare-v1 640x384 BW, BUSY idle=1, native black=0 white=3; model/waveform compatibility pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


/* Same pinned source tree, EPD_7in5bc.c: use its complete color setup, not
 * the BW voltage/PLL/booster combination. No controller LUT is synthesized. */
static esp_err_t visionpeak_wf0750_bwr_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(epd_wait_ready("reset", false));
    EPD_TRY(cmd2(0x01, 0x37, 0x00));
    EPD_TRY(cmd2(0x00, 0xCF, 0x08));
    EPD_TRY(cmd1(0x30, 0x3A));
    EPD_TRY(cmd1(0x82, 0x28));
    EPD_TRY(cmd3(0x06, 0xC7, 0xCC, 0x15));
    EPD_TRY(cmd1(0x50, 0x77));
    EPD_TRY(cmd1(0x60, 0x22));
    EPD_TRY(cmd1(0x65, 0x00));
    EPD_TRY(cmd4(0x61, 0x02, 0x80, 0x01, 0x80));
    EPD_TRY(cmd1(0xE5, 0x03));
    ESP_LOGW(TAG, "WF0750 BWR init: driver=wf0750-bwr-waveshare-v1 640x384, BUSY idle=1, native black=0 white=3 red=4; color/waveform validation pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t visionpeak_wf0750t8_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    if (s_panel == EPD_PANEL_VISIONPEAK_WF0750_BWR) {
        /* The color reference powers on after RAM has been written. */
        EPD_TRY(epd_cmd(0x04));
        delay_ms(20);
        EPD_TRY(epd_wait_ready("power-on", false));
    }
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(epd_cmd(0x02));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-off", true));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "%s reference sequence complete: 640x384 4bpp (122880 bytes), power off and sleep; optical validation pending",
             s_panel == EPD_PANEL_VISIONPEAK_WF0750_BWR ? "WF0750 BWR" : "WF0750T8");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_uc8159_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd2(0x01, 0x37, 0x00));
    EPD_TRY(cmd2(0x00, 0xCF, 0x08));
    EPD_TRY(cmd1(0x30, 0x3A));
    EPD_TRY(cmd1(0x82, 0x28));
    EPD_TRY(cmd3(0x06, 0xC7, 0xCC, 0x15));
    EPD_TRY(cmd1(0x50, 0x77));
    EPD_TRY(cmd1(0x60, 0x22));
    EPD_TRY(cmd1(0x65, 0x00));
    EPD_TRY(cmd1(0xE5, 0x03));
    EPD_TRY(ref_send_tres());
    EPD_TRY(ref_uc81xx_full_window());
    ESP_LOGI(TAG, "%s init OK", d->name);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t uc8253_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    delay_ms(1);
    EPD_TRY(epd_wait_ready("refresh", true));

    EPD_TRY(epd_cmd(0x02));
    EPD_TRY(epd_wait_ready_stage("poweroff", true, true));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* FPC-C001 7.5 BWR candidate: user confirmed 7.5 inch/three-color, but the
 * flex marking alone is shared with BW models. Full-update reference only:
 * Waveshare EPD_7in5b_V2.c, d28b3c4cfc78eef1c6cd6e6e3013654e449d2864.
 * License/provenance: docs/licenses/Waveshare-7in5b-V2-MIT.txt and
 * docs/fpc-c001-bwr-bringup.md. Keep separate from ID29's partial LUT path. */
static esp_err_t fpc_c001_75_bwr_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(5);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(epd_wait_ready("init", false));
    EPD_TRY(cmd4(0x01, 0x07, 0x07, 0x3F, 0x3F));
    EPD_TRY(cmd4(0x06, 0x17, 0x17, 0x28, 0x17));
    EPD_TRY(epd_cmd(0x04));
    delay_ms_minimum(100);
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(cmd1(0x00, 0x0F));
    EPD_TRY(cmd4(0x61, 0x03, 0x20, 0x01, 0xE0));
    EPD_TRY(cmd1(0x15, 0x00));
    /* DDX=01 matches our black plane (0=black) and red plane (1=red).
     * Do not invert project red bytes because the vendor inverts ITS input. */
    EPD_TRY(cmd2(0x50, 0x11, 0x07));
    EPD_TRY(cmd1(0x60, 0x22));
    ESP_LOGI(TAG, "FPC-C001 BWR candidate init OK: driver=fpc-c001-bwr-full-v1 800x480 full-only");
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t fpc_c001_75_bwr_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    delay_ms_minimum(10);
    EPD_TRY(epd_wait_ready("refresh", true));
    /* UC8179 POF releases the drive rails. Avoid the reference's one-byte
     * 0x50 sleep write; the same register is two bytes during initialization. */
    EPD_TRY(epd_cmd(0x02));
    delay_ms_minimum(100);
    EPD_TRY(epd_wait_ready("poweroff", false));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}

/* HINK-E0583A51 648x480 BW reference adapter. The model datasheet specifies
 * UC8179, KW/OTP mode and active-low BUSY. No A51 vendor demo is available;
 * the minimal full-update sequence follows Waveshare EPD_5in83_V2 at
 * d28b3c4cfc78eef1c6cd6e6e3013654e449d2864, with explicit native resolution.
 * Keep the panel's OTP voltage/LUT/temperature defaults; do not borrow the
 * BWR adapter's power settings or a different panel's fast/partial waveform.
 * Provenance and remaining hardware gates: docs/hink-e0583a51-bringup.md.
 * Reference license: docs/licenses/Waveshare-5in83-V2-MIT.txt. */
static esp_err_t hink_e0583a51_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(epd_wait_ready("init", false));
    EPD_TRY(cmd1(0x00, 0x1F)); /* KW mode, LUT from OTP. */
    EPD_TRY(cmd4(0x61, 0x02, 0x88, 0x01, 0xE0)); /* 648x480. */
    /* A51 datasheet pp24-25: DDX=11 drives NEW pixels without OLD comparison.
     * Both RAM banks contain the target frame for each reset/full update.
     * DDX=01 would therefore select only unchanged KK/WW waveforms, allowing
     * BUSY to complete without repainting the old physical image. Preserve
     * 0=black/1=white, border selection and CDI; do not alter analog settings. */
    EPD_TRY(cmd2(0x50, 0x23, 0x07));
    EPD_TRY(epd_cmd(0x04));
    delay_ms_minimum(100);
    EPD_TRY(epd_wait_ready("power-on", false));
    ESP_LOGI(TAG, "HINK-E0583A51 reference init OK (648x480 BW, OTP full refresh, NEW-only DDX=3)");
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t hink_e0583a51_poweroff_sleep(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Datasheet POF floats source/gate/border/VCOM. Avoid the reference's
     * one-byte 0x50 sleep write: this controller defines a two-byte register. */
    EPD_TRY(epd_cmd(0x02));
    delay_ms_minimum(100);
    EPD_TRY(epd_wait_ready("poweroff", false));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false; /* Deep sleep requires reset before next frame. */
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t hink_e0583a51_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    delay_ms_minimum(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    return hink_e0583a51_poweroff_sleep();
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t uc8179_init_sequence(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(epd_cmd(0x01));
    EPD_TRY(epd_dat(0x07));
    EPD_TRY(epd_dat(0x07));
    EPD_TRY(epd_dat(0x3F));
    EPD_TRY(epd_dat(0x3F));

    EPD_TRY(epd_cmd(0x04));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("power-on", false));

    EPD_TRY(epd_cmd(0x00));
    EPD_TRY(epd_dat(0x0F));

    EPD_TRY(epd_cmd(0x61));
    EPD_TRY(epd_dat(0x02));
    EPD_TRY(epd_dat(0x88));
    EPD_TRY(epd_dat(0x01));
    EPD_TRY(epd_dat(0xE0));

    EPD_TRY(epd_cmd(0x15));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_cmd(0x50));
    EPD_TRY(epd_dat(0x11));
    EPD_TRY(epd_dat(0x07));
    EPD_TRY(epd_cmd(0x60));
    EPD_TRY(epd_dat(0x22));

    ESP_LOGI(TAG, "UC8179 init OK (BWR)");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t uc8179_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    delay_ms(200);
    EPD_TRY(epd_wait_ready("refresh", true));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static bool uc8159_bw_render_regression_check(void)
{
    enum { TEST_W = 96, TEST_H = 32, TEST_RB = TEST_W / 8 };
    uint8_t bw[TEST_RB * TEST_H];
    memset(bw, 0x00, sizeof(bw));

    fb_t fb = {
        .black = bw,
        .width = TEST_W,
        .height = TEST_H,
        .plane_bytes = (int)sizeof(bw),
        .row_bytes = TEST_RB,
    };
    ui_draw_fixed_text(&fb, 4, 8, "WHITE", COLOR_WHITE, 1);
    for (size_t i = 0; i < sizeof(bw); i++) {
        if (bw[i] != 0x00)
            return true;
    }
    return false;
}


static esp_err_t gd7965_uc8179_75_load_partial_lut(void)
{
    esp_err_t epd_err = ESP_OK;
    /* GxEPD2 GDEW075T7 balanced-charge partial waveform, padded to 42 bytes. */
    static const uint8_t lut_prefix[6][6] = {
        { 0x00, 30, 5, 30, 5, 1 },
        { 0x00, 30, 5, 30, 5, 1 },
        { 0x5A, 30, 5, 30, 5, 1 },
        { 0x84, 30, 5, 30, 5, 1 },
        { 0x00, 30, 5, 30, 5, 1 },
        { 0x00, 30, 5, 30, 5, 1 },
    };

    for (uint8_t bank = 0; bank < 6; bank++) {
        EPD_TRY(epd_cmd((uint8_t)(0x20 + bank)));
        EPD_TRY(epd_bulk(lut_prefix[bank], sizeof(lut_prefix[bank])));
        EPD_TRY(epd_fill(0x00, 42u - sizeof(lut_prefix[bank])));
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t gd7965_uc8179_75_partial_init(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Preserve controller RAM copied by the baseline full refresh. */
    EPD_TRY(cmd4(0x01, 0x07, 0x07, 0x3F, 0x3F));
    EPD_TRY(cmd1(0x00, 0x1F));
    EPD_TRY(ref_send_tres());
    EPD_TRY(cmd1(0x15, 0x00));
    EPD_TRY(cmd2(0x50, 0x29, 0x07));
    EPD_TRY(cmd1(0x60, 0x22));

    EPD_TRY(cmd1(0x00, 0x3F)); /* Use waveform registers instead of OTP. */
    EPD_TRY(cmd1(0x82, 0x26));
    EPD_TRY(cmd2(0x50, 0x39, 0x07));
    EPD_TRY(gd7965_uc8179_75_load_partial_lut());
    ESP_LOGW(TAG, "GD7965/UC8179 7.5 BW candidate partial LUT loaded; HT075A04 compatibility is unverified");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t gd7965_uc8179_75_refresh_candidate(
    const uint8_t *bw, int x, int y, int w, int h,
    uint32_t *elapsed_ms, bool *busy_ok)
{
    esp_err_t epd_err = ESP_OK;
    epd_dirty_rect_t rect = { .x = x, .y = y, .w = w, .h = h };
    int64_t started = esp_timer_get_time();

    EPD_TRY(gd7965_uc8179_75_partial_init());
    EPD_TRY(epd_cmd(0x04));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(uc81xx_write_region(0x13, bw, &rect));
    EPD_TRY(epd_cmd(0x91));
    EPD_TRY(ref_uc81xx_set_window_scan(x, y, w, h, 0x01));
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(epd_cmd(0x92));

    EPD_TRY(epd_cmd(0x02));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("poweroff", true));
    EPD_TRY(cmd1(0x07, 0xA5));
    delay_ms(100);

epd_fail:
    if (elapsed_ms)
        *elapsed_ms = (uint32_t)((esp_timer_get_time() - started) / 1000LL);
    if (busy_ok)
        *busy_ok = epd_err == ESP_OK;
    return epd_failure(epd_err);
}
