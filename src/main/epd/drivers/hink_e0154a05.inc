/* HINK-E0154A05 / SSD1608 (IL3829), 200x200 BW.
 * Waveshare EPD_1in54.c, commit d28b3c4cfc78eef1c6cd6e6e3013654e449d2864.
 * Full-refresh sequence and LUT only; do not use the newer SSD1681 V2 driver.
 * License: docs/licenses/Waveshare-1in54-MIT.txt.
 * Native row-major 1bpp: 0=black, 1=white; RAM 0x24 contains 5000 bytes.
 */
static const uint8_t hink_e0154a05_full_lut[30] = {
    0x02, 0x02, 0x01, 0x11, 0x12, 0x12, 0x22, 0x22,
    0x66, 0x69, 0x69, 0x59, 0x58, 0x99, 0x99, 0x88,
    0x00, 0x00, 0x00, 0x00, 0xF8, 0xB4, 0x13, 0x51,
    0x35, 0x51, 0x51, 0x19, 0x01, 0x00
};

static esp_err_t hink_e0154a05_cursor_home(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Inclusive endpoints: the vendor sample passes width/height, although
     * SET_RAM_X/Y_ADDRESS_START_END_POSITION use the last active pixel.
     * 200 pixels occupy byte addresses 0..24 and rows 0..199. */
    EPD_TRY(cmd2(0x44, 0x00, 0x18));
    EPD_TRY(cmd4(0x45, 0x00, 0x00, 0xC7, 0x00));
    EPD_TRY(cmd1(0x4E, 0x00));
    EPD_TRY(cmd2(0x4F, 0x00, 0x00));
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t hink_e0154a05_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(200);
    EPD_TRY(epd_wait_ready("init", false));

    EPD_TRY(cmd3(0x01, 0xC7, 0x00, 0x00));
    EPD_TRY(cmd3(0x0C, 0xD7, 0xD6, 0x9D));
    EPD_TRY(cmd1(0x2C, 0xA8));
    EPD_TRY(cmd1(0x3A, 0x1A));
    EPD_TRY(cmd1(0x3B, 0x08));
    EPD_TRY(cmd1(0x11, 0x03));
    EPD_TRY(epd_cmd(0x32));
    EPD_TRY(epd_bulk(hink_e0154a05_full_lut, sizeof(hink_e0154a05_full_lut)));
    ESP_LOGI(TAG, "HINK-E0154A05 init: 200x200 BW SSD1608/IL3829, full LUT, BUSY idle=0; optical validation pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t hink_e0154a05_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x22, 0xC4));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_cmd(0xFF));
    EPD_TRY(epd_wait_ready("refresh", true));
    /* The reference sleep command follows confirmed refresh completion.
     * Reset and reload the full LUT before the next write, including after
     * sleep/wake. Never sleep after an incomplete SPI or BUSY transaction. */
    EPD_TRY(cmd1(0x10, 0x01));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "HINK-E0154A05 full update accepted: 5000 bytes, sleep entered; optical validation pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}
