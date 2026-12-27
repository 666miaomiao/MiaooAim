/* Private EPD implementation: drivers/ssd16xx. Single translation unit; preserve model-specific sequences. */
static esp_err_t ws_426_bw_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd2(0x4E, 0x00, 0x00));
    EPD_TRY(cmd2(0x4F, 0x00, 0x00));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t hink_ssd1619_29_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t y = (uint16_t)(HINK29_LOGICAL_H - 1u);
    EPD_TRY(epd_cmd(0x4E));
    EPD_TRY(epd_dat((uint8_t)(d->x_offset / 8u)));
    EPD_TRY(epd_cmd(0x4F));
    EPD_TRY(epd_dat((uint8_t)y));
    EPD_TRY(epd_dat((uint8_t)(y >> 8)));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1667_102_full_window(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t x0 = 0;
    uint16_t x1 = (uint16_t)(d->w - 1);
    uint16_t y0 = 0;
    uint16_t y1 = (uint16_t)(d->h - 1);

    EPD_TRY(cmd1(0x11, 0x03));
    EPD_TRY(cmd4(0x44, (uint8_t)(x0 & 0xFF), (uint8_t)(x0 >> 8),
         (uint8_t)(x1 & 0xFF), (uint8_t)(x1 >> 8)));
    EPD_TRY(cmd4(0x45, (uint8_t)(y0 & 0xFF), (uint8_t)(y0 >> 8),
         (uint8_t)(y1 & 0xFF), (uint8_t)(y1 >> 8)));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1667_102_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x4E));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_cmd(0x4F));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x00));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1619_full_window(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t x0 = 0;
    uint16_t x1 = (uint16_t)(d->w - 1);
    uint16_t y0 = 0;
    uint16_t y1 = (uint16_t)(d->h - 1);

    EPD_TRY(cmd1(0x11, 0x03));
    EPD_TRY(cmd2(0x44, (uint8_t)(x0 / 8u), (uint8_t)(x1 / 8u)));
    EPD_TRY(cmd4(0x45, (uint8_t)y0, (uint8_t)(y0 >> 8),
         (uint8_t)y1, (uint8_t)(y1 >> 8)));
    EPD_TRY(cmd1(0x4E, (uint8_t)(x0 / 8u)));
    EPD_TRY(cmd2(0x4F, (uint8_t)y0, (uint8_t)(y0 >> 8)));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1683_set_window(int x, int y, int w, int h)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    int x0 = x & ~0x07;
    int x1 = (x + w - 1) | 0x07;
    int y0 = y;
    int y1 = y + h - 1;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= d->w) x1 = d->w - 1;
    if (y1 >= d->h) y1 = d->h - 1;

    EPD_TRY(cmd1(0x11, 0x03));
    EPD_TRY(cmd2(0x44, (uint8_t)(x0 / 8), (uint8_t)(x1 / 8)));
    EPD_TRY(cmd4(0x45, (uint8_t)y0, (uint8_t)(y0 >> 8),
         (uint8_t)y1, (uint8_t)(y1 >> 8)));
    EPD_TRY(cmd1(0x4E, (uint8_t)(x0 / 8)));
    EPD_TRY(cmd2(0x4F, (uint8_t)y0, (uint8_t)(y0 >> 8)));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1683_full_window(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(ref_ssd1683_set_window(0, 0, d->w, d->h));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1683_apply_full_refresh_config(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t y1 = (uint16_t)(d->h - 1);

    EPD_TRY(cmd3(0x01, (uint8_t)(y1 & 0xFF), (uint8_t)(y1 >> 8), 0x00));
    EPD_TRY(cmd1(0x3C, 0x05));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(ref_ssd1683_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1677_full_window(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t x0 = 0;
    uint16_t x1 = (uint16_t)(d->w - 1);
    uint16_t y0 = 0;
    uint16_t y1 = (uint16_t)(d->h - 1);

    EPD_TRY(cmd1(0x11, 0x03));
    EPD_TRY(cmd4(0x44, (uint8_t)x0, (uint8_t)(x0 >> 8),
         (uint8_t)x1, (uint8_t)(x1 >> 8)));
    EPD_TRY(cmd4(0x45, (uint8_t)y0, (uint8_t)(y0 >> 8),
         (uint8_t)y1, (uint8_t)(y1 >> 8)));
    EPD_TRY(cmd2(0x4E, (uint8_t)x0, (uint8_t)(x0 >> 8)));
    EPD_TRY(cmd2(0x4F, (uint8_t)y0, (uint8_t)(y0 >> 8)));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1619_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_ssd1619_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1683_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_ssd1683_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t fpc194_ssd1683_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_ssd1683_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1677_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_ssd1677_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t hink_ssd1619_29_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x22, 0xCF));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_wait_ready("refresh", true));
    /* Preserve the panel's conservative settle interval after verified BUSY. */
    delay_ms(HINK29_REFRESH_MS);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ssd16xx_213_bw_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x22, 0xCF));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ssd1680_266_bw_refresh(void)
{
    esp_err_t epd_err = ESP_OK;

    /* The OPM026AH requires the SSD1680 normal full-update option explicitly;
     * reset-default 0x20 and the DEPG0266BN F8/F4 pair did not assert BUSY. */
    ESP_LOGI(TAG, "OPM026AH SSD1680: drive prepared OTP waveform with 0x22=C7, 0x20");
    EPD_TRY(cmd1(0x22, 0xC7));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd16xx_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd2(0x21, panel_desc()->has_red ? 0x80 : 0x40, 0x00));
    EPD_TRY(cmd1(0x22, 0xF7));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_wait_ready("refresh", true));
    if (s_panel == EPD_PANEL_REF_SSD1619_42_BW || s_panel == EPD_PANEL_REF_SSD1619_42_BWR)
        EPD_TRY(ref_ssd1619_full_window());
    else
        EPD_TRY(ref_ssd1677_full_window());
    EPD_TRY(cmd1(0x22, 0x83));
    EPD_TRY(epd_cmd(0x20));
    delay_ms(200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1683_update_once(uint8_t ctrl2, const char *label)
{
    esp_err_t epd_err = ESP_OK;
    ESP_LOGI(TAG, "SSD1683 %s start: ctrl2=0x%02X", label, ctrl2);
    EPD_TRY(epd_cmd(0x22));
    EPD_TRY(epd_dat(ctrl2));
    delay_ms(2);
    EPD_TRY(epd_cmd(0x20));

    TickType_t t0 = xTaskGetTickCount();
    EPD_TRY(epd_wait_ready("refresh", true));
    bool busy_ok = true;
    uint32_t elapsed_ms = pdTICKS_TO_MS(xTaskGetTickCount() - t0);

    if (!busy_ok) {
        ESP_LOGW(TAG, "SSD1683 %s BUSY invalid after %u ms, using fixed wait fallback",
                 label, (unsigned)elapsed_ms);
    } else if (elapsed_ms < 100) {
        ESP_LOGW(TAG, "SSD1683 %s BUSY only %u ms, waiting 2s safety",
                 label, (unsigned)elapsed_ms);
        delay_ms(2000);
    } else {
        delay_ms(200);
    }
    ESP_LOGI(TAG, "SSD1683 %s done in %u ms", label, (unsigned)elapsed_ms);
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1683_update(uint8_t ctrl2, const char *label)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_ssd1683_apply_full_refresh_config());
    { EPD_TRY(ref_ssd1683_update_once(ctrl2, label)); return ESP_OK; };

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1683_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    if (!panel_desc()->has_red) {
        EPD_TRY(cmd2(0x21, 0x40, 0x00));
        EPD_TRY(ref_ssd1683_update(0xF7, "BW full refresh"));
        EPD_TRY(ref_ssd1683_full_window());
        EPD_TRY(cmd1(0x22, 0x83));
        EPD_TRY(epd_cmd(0x20));
        delay_ms(200);
        return ESP_OK;
    }
    EPD_TRY(ref_ssd1683_update(0xF7, "full refresh"));
    EPD_TRY(ref_ssd1683_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t fpc194_ssd1683_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ref_ssd1683_full_window());
    EPD_TRY(ref_ssd1683_update_once(0xF7, "FPC-194 full refresh"));
    EPD_TRY(ref_ssd1683_full_window());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t hink_ssd1619_write_plane(uint8_t cmd, const uint8_t *data,
                                     uint8_t fill, bool invert, int pb)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    int rb = d->w / 8;
    if ((d->w & 7) != 0 ||
        !panel_uses_hink_ssd1619_wire_format() ||
        rb <= 0 || rb > 64 || pb != rb * d->h) {
        ESP_LOGE(TAG, "HINK-compatible plane geometry invalid: rb=%d pb=%d panel=%dx%d",
                 rb, pb, d->w, d->h);
        return epd_failure(ESP_ERR_INVALID_SIZE);
    }

    uint8_t line[64];
    EPD_TRY(epd_cmd(cmd));
    for (int y = 0; y < d->h; y++) {
        const size_t row = (size_t)y * (size_t)rb;
        for (int x = 0; x < rb; x++) {
            uint8_t v = data ? data[row + (size_t)x] : fill;
            if (invert)
                v = (uint8_t)~v;
            line[x] = v;
        }
        EPD_TRY(epd_bulk(line, (size_t)rb));
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t hink_ssd1619_file_plane(uint8_t cmd, FILE *f, int pb, bool has_data,
                                         bool invert, uint8_t fill)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *plane = NULL;

    plane = NULL;
    if (has_data) {
        plane = heap_caps_malloc((size_t)pb, MALLOC_CAP_8BIT);
        if (!plane) {
            ESP_LOGE(TAG, "HINK file plane malloc failed: %d", pb);
            return epd_failure(ESP_ERR_NO_MEM);
        }
        if (fread(plane, 1, (size_t)pb, f) != (size_t)pb) {
            free(plane);
            plane = NULL;
            ESP_LOGE(TAG, "HINK file plane short read");
            return epd_failure(ESP_ERR_INVALID_SIZE);
        }
    }
    EPD_TRY(hink_ssd1619_write_plane(cmd, plane, fill, invert, pb));
    free(plane);
    plane = NULL;
    return ESP_OK;

epd_fail:
    free(plane);
    return epd_failure(epd_err);
}


static esp_err_t ssd16xx_213_bw_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t y = (uint16_t)(SSD16XX_213_H - 1u);
    EPD_TRY(epd_cmd(0x4E));
    EPD_TRY(epd_dat((uint8_t)(d->x_offset / 8u)));
    EPD_TRY(epd_cmd(0x4F));
    EPD_TRY(epd_dat((uint8_t)y));
    EPD_TRY(epd_dat((uint8_t)(y >> 8)));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ssd1680_266_bw_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x4E, 0x00));
    EPD_TRY(cmd2(0x4F, 0x00, 0x00));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t hink_ssd1619_29_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t y0 = 0;
    uint16_t y1 = (uint16_t)(HINK29_LOGICAL_H - 1u);
    uint8_t x0 = (uint8_t)(d->x_offset / 8u);
    uint8_t x1 = (uint8_t)(((d->x_offset + HINK29_LOGICAL_W) / 8u) - 1u);

    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_cmd(0x12));
    delay_ms_minimum(10);
    EPD_TRY(epd_wait_ready("reset", false));

    EPD_TRY(cmd1(0x74, 0x54));
    EPD_TRY(cmd1(0x7E, 0x3B));
    EPD_TRY(cmd2(0x2B, 0x04, 0x63));
    EPD_TRY(cmd4(0x0C, 0x8F, 0x8F, 0x8F, 0x3F));
    EPD_TRY(cmd3(0x01, (uint8_t)(y1 & 0xFF), (uint8_t)(y1 >> 8), 0x00));
    EPD_TRY(cmd1(0x11, 0x01));
    EPD_TRY(cmd2(0x44, x0, x1));
    EPD_TRY(cmd4(0x45, (uint8_t)y1, (uint8_t)(y1 >> 8),
         (uint8_t)y0, (uint8_t)(y0 >> 8)));
    EPD_TRY(cmd1(0x3C, 0x01));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(cmd2(0x21, 0x08, 0x00));
    EPD_TRY(cmd1(0x22, 0xB1));
    EPD_TRY(epd_cmd(0x20));
    delay_ms_minimum(20); /* Guard the LUT-load BUSY assertion. */
    EPD_TRY(epd_wait_ready("lut-load", false));
    EPD_TRY(hink_ssd1619_29_cursor_home());
    ESP_LOGI(TAG, "%s init OK (%dx%d, x window=%u..%u)",
             panel_desc()->name, HINK29_LOGICAL_W, HINK29_LOGICAL_H,
             (unsigned)x0, (unsigned)x1);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ssd16xx_213_bw_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t y0 = 0;
    uint16_t y1 = (uint16_t)(SSD16XX_213_H - 1u);
    uint8_t x0 = (uint8_t)(d->x_offset / 8u);
    uint8_t x1 = (uint8_t)(((d->x_offset + SSD16XX_213_RAM_W) / 8u) - 1u);

    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_cmd(0x12));
    delay_ms_minimum(10);
    EPD_TRY(epd_wait_ready("reset", false));

    /* Preserve the HINK/SSD16xx sequence already proven to update this panel. */
    EPD_TRY(cmd1(0x74, 0x54));
    EPD_TRY(cmd1(0x7E, 0x3B));
    EPD_TRY(cmd2(0x2B, 0x04, 0x63));
    EPD_TRY(cmd4(0x0C, 0x8F, 0x8F, 0x8F, 0x3F));
    EPD_TRY(cmd3(0x01, (uint8_t)(y1 & 0xFF), (uint8_t)(y1 >> 8), 0x00));
    EPD_TRY(cmd1(0x11, 0x01));
    EPD_TRY(cmd2(0x44, x0, x1));
    EPD_TRY(cmd4(0x45, (uint8_t)y1, (uint8_t)(y1 >> 8),
         (uint8_t)y0, (uint8_t)(y0 >> 8)));
    EPD_TRY(cmd1(0x3C, 0x01));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(cmd2(0x21, 0x08, 0x00));
    EPD_TRY(cmd1(0x22, 0xB1));
    EPD_TRY(epd_cmd(0x20));
    delay_ms_minimum(20); /* Guard the LUT-load BUSY assertion. */
    EPD_TRY(epd_wait_ready("lut-load", false));
    EPD_TRY(ssd16xx_213_bw_cursor_home());
    ESP_LOGI(TAG,
             "%s init OK (RAM=%dx%d active=%dx%d x window=%u..%u)",
             d->name, SSD16XX_213_RAM_W, SSD16XX_213_H,
             SSD16XX_213_ACTIVE_W, SSD16XX_213_H,
             (unsigned)x0, (unsigned)x1);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ssd1680_266_bw_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    const uint16_t y1 = SSD1680_266_H - 1u;
    const uint8_t x1 = (uint8_t)((SSD1680_266_W - 1u) / 8u);

    EPD_TRY(epd_hw_reset());
    ESP_LOGI(TAG, "%s reset complete: BUSY GPIO%d=%d (idle expect %d); send SWRESET",
             d->name, PIN_EPD_BUSY, (int)gpio_get_level(PIN_EPD_BUSY),
             busy_idle_effective());
    /* Some SSD1680 modules hold BUSY high after hardware reset until SWRESET. */
    EPD_TRY(epd_cmd(0x12));
    delay_ms_minimum(10);
    EPD_TRY(epd_wait_ready("reset", false));

    EPD_TRY(cmd3(0x01, (uint8_t)y1, (uint8_t)(y1 >> 8), 0x00));
    EPD_TRY(cmd1(0x11, 0x03));
    EPD_TRY(cmd1(0x3C, 0x05));
    EPD_TRY(cmd2(0x21, 0x00, 0x80));
    EPD_TRY(cmd1(0x18, 0x80));
    /* SSD1680 Rev0.14 pp.26/39: C7 only drives the display. Load the
     * temperature-selected OTP waveform separately before any image data.
     * Reaching BUSY during C7 is not evidence that a LUT was initialized. */
    EPD_TRY(cmd1(0x22, 0xB1));
    EPD_TRY(epd_cmd(0x20));
    delay_ms_minimum(20);
    EPD_TRY(epd_wait_ready("lut-load", false));
    EPD_TRY(cmd2(0x44, 0x00, x1));
    EPD_TRY(cmd4(0x45, 0x00, 0x00, (uint8_t)y1, (uint8_t)(y1 >> 8)));
    EPD_TRY(ssd1680_266_bw_cursor_home());

    ESP_LOGI(TAG, "%s init OK (%dx%d, x window=0..%u, y window=0..%u)",
             d->name, d->w, d->h, (unsigned)x1, (unsigned)y1);
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1667_102_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t y1 = (uint16_t)(d->h - 1);

    EPD_TRY(epd_hw_reset());
    ESP_LOGI(TAG, "SSD1667 10.2: BUSY gpio after reset = %d (idle expect %d)",
             (int)gpio_get_level(PIN_EPD_BUSY), busy_idle_effective());
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(cmd1(0x46, 0xF7));
    delay_ms(15);
    EPD_TRY(cmd1(0x47, 0xF7));
    delay_ms(15);

    EPD_TRY(cmd1(0x74, 0x54));
    EPD_TRY(cmd1(0x7E, 0x3B));
    EPD_TRY(cmd5(0x0C, 0xAE, 0xC7, 0xC3, 0xC0, 0x80));
    EPD_TRY(cmd3(0x01, (uint8_t)(y1 & 0xFF), (uint8_t)(y1 >> 8), 0x00));
    EPD_TRY(ref_ssd1667_102_full_window());
    EPD_TRY(cmd1(0x3C, 0x05));
    EPD_TRY(cmd1(0x2C, 0x55));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(cmd2(0x21, 0x08, 0x00));
    EPD_TRY(ref_ssd1667_102_cursor_home());

    ESP_LOGI(TAG, "%s init OK (%dx%d)", d->name, d->w, d->h);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/*
 * P426010-MF1-B / Waveshare 4.26inch e-Paper, 800x480 BW.
 * Source sequence: waveshareteam/e-Paper EPD_4in26.c (full refresh).
 */
static esp_err_t ws_426_bw_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();

    EPD_TRY(epd_hw_reset());
    delay_ms(100);
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(cmd5(0x0C, 0xAE, 0xC7, 0xC3, 0xC0, 0x80));
    EPD_TRY(cmd3(0x01, 0xDF, 0x01, 0x02));
    EPD_TRY(cmd1(0x3C, 0x01));
    EPD_TRY(cmd1(0x11, 0x01));

    EPD_TRY(cmd4(0x44, 0x00, 0x00, 0x1F, 0x03));
    EPD_TRY(cmd4(0x45, 0xDF, 0x01, 0x00, 0x00));
    EPD_TRY(ws_426_bw_cursor_home());

    ESP_LOGI(TAG, "%s init OK (%dx%d BW, full refresh)",
             d->name, d->w, d->h);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1619_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("init", false));
    EPD_TRY(cmd1(0x3C, 0x01));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(ref_ssd1619_full_window());
    ESP_LOGI(TAG, "%s init OK", d->name);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1683_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(epd_hw_reset_waveshare_v2());
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(cmd1(0x74, 0x54));
    EPD_TRY(cmd1(0x7E, 0x3B));
    EPD_TRY(cmd1(0x2C, 0x55));
    EPD_TRY(cmd1(0x03, 0x15));
    EPD_TRY(cmd3(0x04, 0x41, 0xA8, 0x32));
    EPD_TRY(cmd1(0x3A, 0x2C));
    EPD_TRY(cmd1(0x3B, 0x0B));
    EPD_TRY(ref_ssd1683_apply_full_refresh_config());
    EPD_TRY(epd_wait_ready("init", false));
    ESP_LOGI(TAG, "%s init OK", d->name);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t fpc194_ssd1683_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(epd_hw_reset_waveshare_v2());
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(epd_cmd(0x12));
    delay_ms(10);

    EPD_TRY(ref_ssd1683_apply_full_refresh_config());
    EPD_TRY(epd_wait_ready("init", false));
    ESP_LOGI(TAG, "%s init OK (OTP waveform reference)", d->name);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* MIT Waveshare EPD_7in5b_HD.c, pinned 04d4621789dd6832222e1c7be8f04f93f51df331.
 * MUX/Y geometry in that sample says 0x02AF despite a 528-row header. Use
 * height-1 (0x020F) and the existing normal row-major entry mode, cross-checked
 * with GxEPD2's HINK-E075A07-A0/GDEH075Z90 mapping. No imported register LUT.
 * Reference and differences: docs/hink-e075a07-bringup.md. */
static esp_err_t hink_e075a07_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(epd_cmd(0x12));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("reset", false));
    delay_ms_minimum(200);
    EPD_TRY(cmd1(0x46, 0xF7));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("ram-black-init", false));
    delay_ms_minimum(200);
    EPD_TRY(cmd1(0x47, 0xF7));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("ram-red-init", false));
    delay_ms_minimum(200);
    EPD_TRY(cmd5(0x0C, 0xAE, 0xC7, 0xC3, 0xC0, 0x40));
    EPD_TRY(cmd3(0x01, 0x0F, 0x02, 0x00));
    EPD_TRY(ref_ssd1677_full_window());
    EPD_TRY(cmd1(0x3C, 0x01));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(cmd1(0x22, 0xB1));
    EPD_TRY(epd_cmd(0x20));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("waveform-load", false));
    delay_ms_minimum(200);
    ESP_LOGI(TAG, "HINK-E075A07-A0 init: driver=hink-e075a07-ssd1677-v1 880x528 BWR, BUSY idle=0, black 0=ink/red 1=ink; optical validation pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t hink_e075a07_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x22, 0xC7));
    EPD_TRY(epd_cmd(0x20));
    delay_ms_minimum(200);
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms_minimum(200);
    /* C7 completes the reference full power sequence before deep sleep. */
    EPD_TRY(cmd1(0x10, 0x01));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "HINK-E075A07-A0 reference full sequence complete: 2x58080 bytes, 880x528, sleep entered; optical validation pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ref_ssd1677_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("init", false));
    EPD_TRY(cmd1(0x3C, 0x01));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(ref_ssd1677_full_window());
    ESP_LOGI(TAG, "%s init OK", d->name);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* ═══════════════════════════════════════════════════════════════════
 * SSD1619 — 4.2" 400×300
 * ═══════════════════════════════════════════════════════════════════ */

static esp_err_t ssd1619_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x4E));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_cmd(0x4F));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x00));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ssd1619_init_sequence(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    ESP_LOGI(TAG, "SSD1619: BUSY gpio after reset = %d (idle expect %d)",
             (int)gpio_get_level(PIN_EPD_BUSY), busy_idle_effective());
    if (busy_idle_effective() == 1 && gpio_get_level(PIN_EPD_BUSY) == 0)
        ESP_LOGW(TAG, "BUSY low while idle=1 — set NVS epd/busy_idle=0 or use default for 4.2\".");
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(epd_cmd(0x74));
    EPD_TRY(epd_dat(0x54));
    EPD_TRY(epd_cmd(0x7E));
    EPD_TRY(epd_dat(0x3B));

    EPD_TRY(epd_cmd(0x01));
    EPD_TRY(epd_dat(0x2B));
    EPD_TRY(epd_dat(0x01));
    EPD_TRY(epd_dat(0x00));

    EPD_TRY(epd_cmd(0x11));
    EPD_TRY(epd_dat(0x03));

    EPD_TRY(epd_cmd(0x44));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x31));

    EPD_TRY(epd_cmd(0x45));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x2B));
    EPD_TRY(epd_dat(0x01));

    /* BorderWaveform：Waveshare EPD_4in2b_V2_Init_new 用 0x05，减轻屏体边缘红框；0x03 易偏红 */
    EPD_TRY(epd_cmd(0x3C));
    EPD_TRY(epd_dat(0x05));
    EPD_TRY(epd_cmd(0x2C));
    EPD_TRY(epd_dat(0x55));

    EPD_TRY(epd_cmd(0x03));
    EPD_TRY(epd_dat(0x15));
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(epd_dat(0x41));
    EPD_TRY(epd_dat(0xA8));
    EPD_TRY(epd_dat(0x32));

    EPD_TRY(epd_cmd(0x3A));
    EPD_TRY(epd_dat(0x2C));
    EPD_TRY(epd_cmd(0x3B));
    EPD_TRY(epd_dat(0x0B));

    EPD_TRY(ssd1619_cursor_home());

    ESP_LOGI(TAG, "SSD1619 init OK");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ssd1619_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    /* 每帧刷新前再写边框，避免部分序列下边缘仍按红边驱动 */
    EPD_TRY(epd_cmd(0x3C));
    EPD_TRY(epd_dat(0x05));

    /* Waveshare DisplayFrame(new): 0x22 0xF7 再 0x20；与 epd4in2b_V2 一致 */
    EPD_TRY(epd_cmd(0x22));
    EPD_TRY(epd_dat(0xF7));
    delay_ms(2);
    EPD_TRY(epd_cmd(0x20));

    TickType_t t0 = xTaskGetTickCount();
    EPD_TRY(epd_wait_ready("refresh", true));
    bool busy_ok = true;
    uint32_t elapsed_ms = pdTICKS_TO_MS(xTaskGetTickCount() - t0);

    /* BUSY 未接或恒为高时：wait_ready 几毫秒内就“就绪”，全刷实际未完成，屏不更新 */
    if (!busy_ok) {
        ESP_LOGW(TAG, "SSD1619: refresh BUSY invalid after %u ms, used fallback wait",
                 (unsigned)elapsed_ms);
    } else if (elapsed_ms < 250) {
        ESP_LOGW(TAG, "SSD1619: refresh BUSY only %u ms — likely BUSY floating/wrong. "
                      "Using fixed %d ms full-refresh wait (check GPIO%d BUSY).",
                 (unsigned)elapsed_ms, EPD_BUSY_FALLBACK_REFRESH_MS, PIN_EPD_BUSY);
        delay_ms(EPD_BUSY_FALLBACK_REFRESH_MS);
    } else {
        delay_ms(500);
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* ═══════════════════════════════════════════════════════════════════
 * UC8179 — 5.83" 648×480 BWR（参考 Waveshare 5.83 BWR）
 * ═══════════════════════════════════════════════════════════════════ */

static esp_err_t ref_ssd1667_102_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x3C));
    EPD_TRY(epd_dat(0x05));

    EPD_TRY(epd_cmd(0x22));
    EPD_TRY(epd_dat(0xF7));
    delay_ms(2);
    EPD_TRY(epd_cmd(0x20));

    TickType_t t0 = xTaskGetTickCount();
    EPD_TRY(epd_wait_ready("refresh", true));
    bool busy_ok = true;
    uint32_t elapsed_ms = pdTICKS_TO_MS(xTaskGetTickCount() - t0);

    if (!busy_ok) {
        ESP_LOGW(TAG, "SSD1667 10.2: refresh BUSY invalid after %u ms, used fallback wait",
                 (unsigned)elapsed_ms);
    } else if (elapsed_ms < 250) {
        ESP_LOGW(TAG, "SSD1667 10.2: refresh BUSY only %u ms, using fixed %d ms wait",
                 (unsigned)elapsed_ms, EPD_BUSY_FALLBACK_REFRESH_MS);
        delay_ms(EPD_BUSY_FALLBACK_REFRESH_MS);
    } else {
        delay_ms(500);
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}
