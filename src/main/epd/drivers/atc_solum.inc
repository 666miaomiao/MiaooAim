/* Private EPD implementation: drivers/atc_solum. Single translation unit; preserve model-specific sequences. */
static esp_err_t atc_unissd_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t y = d->mirror_v ? 0u : (uint16_t)(d->h - 1u);
    EPD_TRY(epd_cmd(0x4E));
    EPD_TRY(epd_dat((uint8_t)(d->x_offset / 8u)));
    EPD_TRY(epd_cmd(0x4F));
    EPD_TRY(epd_dat((uint8_t)y));
    EPD_TRY(epd_dat((uint8_t)(y >> 8)));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t atc_unissd_97_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x4E));
    EPD_TRY(epd_dat(0xBF));
    EPD_TRY(epd_dat(0x03));
    EPD_TRY(epd_cmd(0x4F));
    EPD_TRY(epd_dat(0x00));
    EPD_TRY(epd_dat(0x00));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t refresh_atc_dualssd(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* ATC/Solum tag controller sequences, adapted from
 * atc1441/Tag_FW_nRF52811 tag_fw/src/epd_driver. The nRF project reads
 * tag metadata from UICR; this firmware exposes common tag types manually
 * and keeps the existing ESP-IDF SPI/BUSY/framebuffer layer.
 */

static esp_err_t atc_unissd_init(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint16_t y0 = 0;
    uint16_t y1 = (uint16_t)d->h;

    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_cmd(0x12));
    if (s_panel == EPD_PANEL_ATC_SSD1619_16_BWR ||
        s_panel == EPD_PANEL_ATC_SSD1619_22_BWR ||
        s_panel == EPD_PANEL_ATC_SSD1619_26_BWR ||
        s_panel == EPD_PANEL_ATC_PEGHOOK_13_BWR) {
        /* Preserve the nRF sample's complete 10ms reset interval even with
         * a coarse RTOS tick, then gate register writes on actual ready.
         * Other unissd IDs retain their existing trace. */
        delay_ms_minimum(10);
        EPD_TRY(epd_wait_ready("soft-reset", false));
    } else {
        delay_ms(10);
    }

    EPD_TRY(cmd3(0x01, (uint8_t)(d->h & 0xFF), (uint8_t)(d->h >> 8), 0x00));
    if (d->mirror_v) {
        EPD_TRY(cmd1(0x11, 0x03));
        EPD_TRY(cmd4(0x45, (uint8_t)y0, (uint8_t)(y0 >> 8), (uint8_t)y1, (uint8_t)(y1 >> 8)));
    } else {
        EPD_TRY(cmd1(0x11, 0x01));
        EPD_TRY(cmd4(0x45, (uint8_t)y1, (uint8_t)(y1 >> 8), (uint8_t)y0, (uint8_t)(y0 >> 8)));
    }
    EPD_TRY(cmd2(0x44, (uint8_t)(d->x_offset / 8u), (uint8_t)(((d->x_offset + d->w) / 8u) - 1u)));
    EPD_TRY(cmd1(0x3C, 0x05));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(cmd2(0x21, d->has_red ? 0x08 : 0x48, 0x00));
    EPD_TRY(atc_unissd_cursor_home());
    if (s_panel == EPD_PANEL_ATC_SSD1619_29_BWR)
        ESP_LOGI(TAG, "%s init OK", d->name);
    else
        ESP_LOGI(TAG, "%s init OK", d->name);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t atc_unissd_97_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd1(0x46, 0xF7));
    delay_ms(15);
    EPD_TRY(cmd1(0x47, 0xF7));
    delay_ms(15);
    EPD_TRY(cmd5(0x0C, 0xAE, 0xC7, 0xC3, 0xC0, 0x80));
    EPD_TRY(cmd3(0x01, 0x9F, 0x02, 0x00));
    EPD_TRY(cmd1(0x11, 0x02));
    EPD_TRY(cmd4(0x44, 0xBF, 0x03, 0x00, 0x00));
    EPD_TRY(cmd4(0x45, 0x00, 0x00, 0x9F, 0x02));
    EPD_TRY(cmd1(0x3C, 0x01));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(cmd1(0x22, 0xF7));
    EPD_TRY(cmd2(0x21, 0x08, 0x00));
    EPD_TRY(atc_unissd_97_cursor_home());
    ESP_LOGI(TAG, "ATC/Solum 9.7 SSD init OK");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t atc_ucvar29_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd1(0x4D, 0x55));
    EPD_TRY(cmd1(0xF3, 0x0A));
    EPD_TRY(cmd1(0x31, 0x00));
    EPD_TRY(cmd3(0x06, 0xE5, 0x35, 0x3C));
    EPD_TRY(cmd1(0x50, 0x57));
    EPD_TRY(cmd2(0x00, 0x07, 0x09));
    ESP_LOGI(TAG, "ATC/Solum UC8151 2.9 init OK");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/* ATC Tag_FW_nRF52811 6beb233e0167c1f008bc4b464f59064569a15117,
 * uc_variant_029.cpp: finish PON before DRF; POF and deep sleep follow DRF.
 * Keep this model-specific lifecycle out of shared UC81xx callbacks. */
static esp_err_t atc_ucvar29_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x04));
    delay_ms_minimum(20); /* PON BUSY assertion guard, not completion. */
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(epd_cmd(0x12));
    delay_ms_minimum(100); /* Do not read the old idle level after DRF. */
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(epd_cmd(0x02));
    delay_ms_minimum(20);
    EPD_TRY(epd_wait_ready("power-off", false));
    EPD_TRY(cmd1(0x07, 0xA5));
    delay_ms_minimum(201); /* Source epdEnterSleep(): 200ms + 1ms. */
    s_panel_seq_done = false;
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t atc_ucvar43_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd2(0xF8, 0x60, 0x05));
    EPD_TRY(cmd2(0xF8, 0xA1, 0x00));
    EPD_TRY(cmd2(0xF8, 0x73, 0x05));
    EPD_TRY(cmd2(0xF8, 0x7E, 0x31));
    EPD_TRY(cmd2(0xF8, 0xB8, 0x80));
    EPD_TRY(cmd2(0xF8, 0x92, 0x00));
    EPD_TRY(cmd2(0xF8, 0x87, 0x11));
    EPD_TRY(cmd2(0xF8, 0x88, 0x06));
    EPD_TRY(cmd2(0xF8, 0xA8, 0x30));
    EPD_TRY(cmd4(0x61, 0x00, 0x98, 0x02, 0x0A));
    EPD_TRY(cmd3(0x06, 0x57, 0x63, 0x3A));
    EPD_TRY(cmd1(0x50, 0x87));
    ESP_LOGI(TAG, "ATC/Solum UC 4.3 init OK");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t atc_dualssd_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(epd_cmd(0x12));
    delay_ms(10);
    EPD_TRY(cmd1(0x11, 0x02));
    EPD_TRY(cmd1(0x91, 0x03));
    EPD_TRY(cmd2(0x21, panel_desc()->has_red ? 0x08 : 0x48, 0x10));
    EPD_TRY(cmd2(0x44, 0x31, 0x00));
    EPD_TRY(cmd4(0x45, 0x00, 0x00, 0x0F, 0x01));
    EPD_TRY(cmd1(0x4E, 0x31));
    EPD_TRY(cmd2(0x4F, 0x00, 0x00));
    EPD_TRY(cmd2(0xC4, 0x00, 0x31));
    EPD_TRY(cmd4(0xC5, 0x00, 0x00, 0x0F, 0x01));
    EPD_TRY(cmd1(0xCE, 0x00));
    EPD_TRY(cmd2(0xCF, 0x0F, 0x01));
    EPD_TRY(cmd1(0x3C, 0x01));
    ESP_LOGI(TAG, "%s init OK", panel_desc()->name);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t atc_uc8159_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd2(0x00, 0xEF, 0x08));
    EPD_TRY(cmd4(0x01, 0x37, 0x00, 0x05, 0x05));
    EPD_TRY(cmd1(0x03, 0x00));
    EPD_TRY(cmd3(0x06, 0xC7, 0xCC, 0x1D));
    EPD_TRY(epd_wait_ready("init", false));
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(cmd1(0x13, 0x00));
    EPD_TRY(cmd1(0x30, 0x3C));
    EPD_TRY(cmd1(0x41, 0x00));
    EPD_TRY(cmd1(0x50, 0x77));
    EPD_TRY(cmd1(0x60, 0x22));
    EPD_TRY(cmd4(0x61, 0x02, 0x58, 0x01, 0xC0));
    EPD_TRY(cmd1(0x65, 0x00));
    EPD_TRY(cmd1(0x82, 0x1E));
    ESP_LOGW(TAG, "ATC/Solum UC8159 init uses fallback VCOM/PLL; source driver expects external EEPROM pins not present here");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t atc_uc8179_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd1(0x00, 0x0F));
    EPD_TRY(cmd2(0x50, 0x30, 0x07));
    EPD_TRY(cmd4(0x61, 0x03, 0x20, 0x01, 0xE0));
    ESP_LOGI(TAG, "ATC/Solum UC8179 7.4 init OK");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}
