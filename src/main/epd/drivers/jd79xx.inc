/* Private EPD implementation: drivers/jd79xx. Single translation unit; preserve model-specific sequences. */
static esp_err_t ref_ssd2677_97_full_window(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(cmd4(0x61, (uint8_t)(d->w >> 8), (uint8_t)d->w,
         (uint8_t)(d->h >> 8), (uint8_t)d->h));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd2677_97_cursor_home(void)
{
    return ESP_OK;
}


static esp_err_t ref_jd796xx_full_window(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t x0 = 0;
    uint16_t x1 = (uint16_t)(d->w - 1);
    uint16_t y0 = 0;
    uint16_t y1 = (uint16_t)(s_panel == EPD_PANEL_HUAWEI_398_A0_BWRY ? 599 : d->h - 1);

    EPD_TRY(epd_cmd(0x83));
    EPD_TRY(epd_dat((uint8_t)(x0 >> 8)));
    EPD_TRY(epd_dat((uint8_t)x0));
    EPD_TRY(epd_dat((uint8_t)(x1 >> 8)));
    EPD_TRY(epd_dat((uint8_t)x1));
    EPD_TRY(epd_dat((uint8_t)(y0 >> 8)));
    EPD_TRY(epd_dat((uint8_t)y0));
    EPD_TRY(epd_dat((uint8_t)(y1 >> 8)));
    EPD_TRY(epd_dat((uint8_t)y1));
    EPD_TRY(epd_dat(0x01));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_jd796xx_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_jd796xx_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_jd796xx_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_jd796xx_full_window());
    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_dat(0x00));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t huawei_398_a1_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_jd796xx_full_window());
    EPD_TRY(cmd1(0x12, 0x00));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(500);
    EPD_TRY(cmd1(0x02, 0x00));
    delay_ms(30);
    EPD_TRY(epd_wait_ready("power-off", false));
    s_panel_seq_done = false;
    return ESP_OK;

epd_fail:
    s_panel_seq_done = false;
    return epd_failure(epd_err);
}


static int huawei_398_a0_source_row(int ram_row)
{
    /* Photo registration: 276 visible rows per 300-row bank, with 24 unused at each end. */
    if (ram_row < 0 || ram_row >= 600)
        return -1;
    int bank_row = ram_row % 300;
    if (bank_row >= 276)
        return -1;
    return ram_row >= 300 ? bank_row : 551 - bank_row;
}


static uint8_t huawei_398_a0_reverse_pixels(uint8_t packed)
{
    return (uint8_t)(((packed & 0x03u) << 6) | ((packed & 0x0Cu) << 2) |
                     ((packed & 0x30u) >> 2) | ((packed & 0xC0u) >> 6));
}


static void huawei_398_a0_mirror_row(uint8_t *line, size_t bytes)
{
    for (size_t i = 0; i < bytes / 2u; i++) {
        uint8_t left = line[i];
        uint8_t right = line[bytes - 1u - i];
        line[i] = huawei_398_a0_reverse_pixels(right);
        line[bytes - 1u - i] = huawei_398_a0_reverse_pixels(left);
    }
    if (bytes & 1u)
        line[bytes / 2u] = huawei_398_a0_reverse_pixels(line[bytes / 2u]);
}


static esp_err_t ref_ssd2677_97_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();

    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(100);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(10);
    ESP_LOGI(TAG, "SSD2677 9.7: BUSY gpio after reset = %d (idle expect %d)",
             (int)gpio_get_level(PIN_EPD_BUSY), busy_idle_effective());
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(cmd2(0x00, 0x2F, 0x29));

    EPD_TRY(epd_cmd(0x01));
    EPD_TRY(epd_dat(0x07));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x20));
    EPD_TRY(epd_dat(0x1E));
    EPD_TRY(epd_dat(0x78));
    EPD_TRY(epd_dat(0x20));

    EPD_TRY(cmd3(0x03, 0x00, 0x00, 0x00));
    EPD_TRY(cmd4(0x06, 0x0F, 0x8B, 0x9C, 0xC1));
    EPD_TRY(cmd1(0x30, 0x08));
    EPD_TRY(cmd1(0x41, 0x00));
    EPD_TRY(cmd1(0x50, 0x37));
    EPD_TRY(cmd2(0x60, 0x04, 0x02));
    EPD_TRY(ref_ssd2677_97_full_window());
    EPD_TRY(cmd4(0x65, 0x00, 0x00, 0x00, 0x00));
    EPD_TRY(cmd1(0xE7, 0x16));
    EPD_TRY(cmd1(0xE3, 0x65));
    EPD_TRY(cmd1(0xE0, 0x00));

    EPD_TRY(epd_cmd(0x62));
    EPD_TRY(epd_dat(0x77));
    EPD_TRY(epd_dat(0x77));
    EPD_TRY(epd_dat(0x77));
    EPD_TRY(epd_dat(0x5C));
    EPD_TRY(epd_dat(0x9F));
    EPD_TRY(epd_dat(0x8C));
    EPD_TRY(epd_dat(0x77));
    EPD_TRY(epd_dat(0x63));

    EPD_TRY(cmd1(0xE9, 0x01));
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(epd_wait_ready("power-on", false));

    ESP_LOGI(TAG, "%s init OK (%dx%d BWRY 2bpp, reference sequence)",
             d->name, d->w, d->h);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_jd79665_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(epd_hw_reset());
    delay_ms(50);

    EPD_TRY(cmd1(0x4D, 0x78));
    EPD_TRY(cmd2(0x00, 0x2F, 0x29));
    EPD_TRY(cmd4(0x06, 0x0F, 0x8B, 0x93, 0xA1));
    EPD_TRY(cmd1(0x41, 0x00));
    EPD_TRY(cmd1(0x50, 0x37));
    EPD_TRY(cmd2(0x60, 0x02, 0x02));
    EPD_TRY(ref_send_tres());
    EPD_TRY(epd_cmd(0x62));
    EPD_TRY(epd_dat(0x98)); EPD_TRY(epd_dat(0x98)); EPD_TRY(epd_dat(0x98)); EPD_TRY(epd_dat(0x75));
    EPD_TRY(epd_dat(0xCA)); EPD_TRY(epd_dat(0xB2)); EPD_TRY(epd_dat(0x98)); EPD_TRY(epd_dat(0x7E));
    EPD_TRY(cmd4(0x65, 0x00, 0x00, 0x00, 0x00));
    EPD_TRY(cmd1(0xE7, 0x1C));
    EPD_TRY(cmd1(0xE3, 0x00));
    EPD_TRY(cmd1(0xE9, 0x01));
    EPD_TRY(cmd1(0x30, 0x08));
    EPD_TRY(ref_jd796xx_full_window());
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(epd_wait_ready("power-on", false));
    ESP_LOGI(TAG, "%s init OK (JD79665 reference %dx%d BWRY 2bpp)", d->name, d->w, d->h);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t huawei_398_a0_init(void)
{
    ESP_LOGW(TAG, "Huawei A0: A1-202511 init with bank-mapped full-RAM image; physical image unverified");
    return huawei_398_a1_init_common(true);
}


static esp_err_t huawei_398_a1_init_common(bool a11_geometry)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();

    /* A1 sequence; A0 temporarily uses the same 768x600 geometry. */
    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_wait_ready("init", false));
    delay_ms(30);
    EPD_TRY(epd_cmd(0xAA));
    EPD_TRY(epd_dat(0x49)); EPD_TRY(epd_dat(0x55)); EPD_TRY(epd_dat(0x20));
    EPD_TRY(epd_dat(0x08)); EPD_TRY(epd_dat(0x09)); EPD_TRY(epd_dat(0x18));
    EPD_TRY(cmd1(0x01, 0x3F));
    EPD_TRY(cmd2(0x00, 0x4B, 0x69));
    EPD_TRY(cmd4(0x05, 0x40, 0x1F, 0x1F, 0x2C));
    EPD_TRY(cmd4(0x08, 0x6F, 0x1F, 0x1F, 0x22));
    EPD_TRY(cmd4(0x06, 0x6F, 0x1F, 0x14, 0x14));
    EPD_TRY(cmd4(0x03, 0x00, 0x54, 0x00, 0x44));
    EPD_TRY(cmd2(0x60, 0x02, 0x00));
    EPD_TRY(cmd1(0x30, 0x08));
    EPD_TRY(cmd1(0x50, 0x3F));
    if (a11_geometry)
        EPD_TRY(cmd4(0x61, 0x03, 0x00, 0x02, 0x58)); /* 768x600 RAM */
    else
        EPD_TRY(ref_send_tres());
    EPD_TRY(cmd4(0x65, 0x10, 0x00, 0x20, 0x00));
    EPD_TRY(cmd1(0xE3, 0x2F));
    EPD_TRY(cmd1(0x84, 0x01));
    EPD_TRY(ref_jd796xx_full_window());
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(epd_wait_ready("power-on", false));
    ESP_LOGI(TAG, "%s init OK (logical 768x552 BWRY 2bpp, RAM=%dx%d)",
             d->name, 768, a11_geometry ? 600 : 552);
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t huawei_398_a1_init(void)
{
    return huawei_398_a1_init_common(false);
}


static esp_err_t huawei_398_a11_init(void)
{
    return huawei_398_a1_init_common(true);
}


static esp_err_t jd37_configure_standby(uint8_t pll, bool register_lut)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    ESP_LOGI(TAG, "JD79668 4.2: BUSY gpio after reset = %d (idle expect %d)",
             (int)gpio_get_level(PIN_EPD_BUSY), busy_idle_effective());
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(cmd1(0x4D, 0x78));
    /* Keep the factory panel options, including FOPT. Bit 7 selects R20. */
    EPD_TRY(cmd2(0x00, 0x0F, register_lut ? 0xA9 : 0x29));
    EPD_TRY(epd_cmd(0x06));
    EPD_TRY(epd_dat(0x0D)); EPD_TRY(epd_dat(0x12)); EPD_TRY(epd_dat(0x24)); EPD_TRY(epd_dat(0x25));
    EPD_TRY(epd_dat(0x12)); EPD_TRY(epd_dat(0x29)); EPD_TRY(epd_dat(0x10));
    EPD_TRY(cmd1(0x30, pll));
    EPD_TRY(cmd1(0x50, 0x37));
    EPD_TRY(ref_send_tres());
    EPD_TRY(cmd1(0xAE, 0xCF));
    EPD_TRY(cmd1(0xB0, 0x13));
    EPD_TRY(cmd1(0xBD, 0x07));
    EPD_TRY(cmd1(0xBE, 0xFE));
    EPD_TRY(cmd1(0xE9, 0x01));
    EPD_TRY(ref_jd796xx_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t jd37_power_on(void)
{
    esp_err_t err = epd_cmd(0x04);
    return err == ESP_OK ? epd_wait_ready("power-on", false) : err;
}


static esp_err_t jd37_init_with_pll(uint8_t pll)
{
    esp_err_t err = jd37_configure_standby(pll, false);
    if (err == ESP_OK)
        err = jd37_power_on();
    if (err == ESP_OK)
        ESP_LOGI(TAG, "%s init OK (JD79668 BWRY 2bpp)", panel_desc()->name);
    return err;
}


static esp_err_t ref_jd79668_init(void)
{
    return jd37_init_with_pll(0x08);
}


static esp_err_t ref_ssd2677_97_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_dat(0x00));

    TickType_t t0 = xTaskGetTickCount();
    EPD_TRY(epd_wait_ready("refresh", true));
    bool busy_ok = true;
    uint32_t elapsed_ms = pdTICKS_TO_MS(xTaskGetTickCount() - t0);

    if (!busy_ok) {
        ESP_LOGW(TAG, "SSD2677 9.7: refresh BUSY invalid after %u ms, used fallback wait",
                 (unsigned)elapsed_ms);
    } else if (elapsed_ms < 250) {
        ESP_LOGW(TAG, "SSD2677 9.7: refresh BUSY only %u ms, using fixed %d ms wait",
                 (unsigned)elapsed_ms, EPD_BUSY_FALLBACK_REFRESH_MS);
        delay_ms(EPD_BUSY_FALLBACK_REFRESH_MS);
    } else {
        delay_ms(500);
    }
    EPD_TRY(ref_ssd2677_97_sleep());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd2677_97_sleep(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x02));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_wait_ready("poweroff", false));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t huawei_398_a0_full_ram_window(void)
{
    return ref_jd796xx_full_window();
}


static void huawei_398_a0_map_row(uint8_t *line, int y)
{
    int band = y / 100;
    int within = y % 100;
    memset(line, 0x55, 768 / 4);
    if (within < 3)
        memset(line, 0x00, 768 / 4);
    if (within >= 12 && within < 32)
        memset(line, 0x00, (size_t)(band + 1) * 96u / 4u);
    if (within >= 48 && within < 65)
        memset(line + 172, 0xFF, 20);
    if (within >= 75 && within < 92)
        memset(line + 172, 0xAA, 20);
}


static esp_err_t huawei_398_a0_full_ram_display(bool row_map)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;
    const size_t row_bytes = 768 / 4;

    if (busy_idle_effective() != 1)
        return ESP_ERR_INVALID_STATE;
    EPD_TRY(panel_ensure_ready());
    line = heap_caps_malloc(row_bytes, MALLOC_CAP_DMA);
    if (!line)
        return ESP_ERR_NO_MEM;

    EPD_TRY(huawei_398_a0_full_ram_window());
    EPD_TRY(epd_cmd(0x10));
    for (int y = 0; y < 600; y++) {
        if (row_map)
            huawei_398_a0_map_row(line, y);
        else
            memset(line, 0x55, row_bytes);
        EPD_TRY(epd_bulk(line, row_bytes));
    }
    EPD_TRY(huawei_398_a0_full_ram_window());
    ESP_LOGW(TAG, "A0 full-RAM %s diagnostic: 768x600, 115200 bytes, window Y=0..599",
             row_map ? "row-map" : "white");
    EPD_TRY(cmd1(0x12, 0x00));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(500);
    EPD_TRY(cmd1(0x02, 0x00));
    delay_ms(30);
    EPD_TRY(epd_wait_ready("power-off", false));
    s_panel_seq_done = false;
    free(line);
    return ESP_OK;

epd_fail:
    free(line);
    return epd_err;
}
