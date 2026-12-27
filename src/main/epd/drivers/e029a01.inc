/* E029A01-FPCA-V2.0 / E029A01-FPC-A1, SSD1608 (IL3820), 128x296 BW.
 * Waveshare EPD_2in9.c, commit d28b3c4cfc78eef1c6cd6e6e3013654e449d2864.
 * Waveshare team, MIT: docs/licenses/Waveshare-2in9-MIT.txt.
 * FPC "V2.0" is not the newer EPD_2in9_V2 / SSD1680 panel generation.
 * Isolated full-refresh bring-up: use this panel's LUT, not ID66's 1.54 LUT.
 */
static const uint8_t e029a01_full_lut[30] = {
    0x50, 0xAA, 0x55, 0xAA, 0x11, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0xFF, 0xFF, 0x1F, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static esp_err_t e029a01_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Endpoints are inclusive: 16 bytes per row, rows 0..295. The vendor
     * sample passes width/height and resets each row; our bounded window
     * permits one contiguous 4736-byte frame without the extra addresses. */
    EPD_TRY(cmd2(0x44, 0x00, 0x0F));
    EPD_TRY(cmd4(0x45, 0x00, 0x00, 0x27, 0x01));
    EPD_TRY(cmd1(0x4E, 0x00));
    EPD_TRY(cmd2(0x4F, 0x00, 0x00));
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t e029a01_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(cmd3(0x01, 0x27, 0x01, 0x00));
    EPD_TRY(cmd3(0x0C, 0xD7, 0xD6, 0x9D));
    EPD_TRY(cmd1(0x2C, 0xA8));
    EPD_TRY(cmd1(0x3A, 0x1A));
    EPD_TRY(cmd1(0x3B, 0x08));
    EPD_TRY(cmd1(0x3C, 0x03));
    EPD_TRY(cmd1(0x11, 0x03));
    EPD_TRY(epd_cmd(0x32));
    EPD_TRY(epd_bulk(e029a01_full_lut, sizeof(e029a01_full_lut)));
    ESP_LOGI(TAG, "E029A01 init: native 128x296 BW SSD1608/IL3820, old 2in9 full LUT; optical verification pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t e029a01_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x22, 0xC4));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_cmd(0xFF));
    delay_ms_minimum(100); /* Pinned EPD_2in9_ReadBusy initial delay. */
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(cmd1(0x10, 0x01));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "E029A01 full update accepted: 4736 bytes, sleep entered; optical verification pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}
