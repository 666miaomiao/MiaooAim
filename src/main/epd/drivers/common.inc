/* Private EPD implementation: drivers/common. Single translation unit; preserve model-specific sequences. */
static esp_err_t cursor_none(void)
{


    return ESP_OK;
}


static esp_err_t refresh_22_f7_20(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(cmd1(0x22, 0xF7));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(panel_is_atc_29_flexible() ? EPD_ATC29_SAFE_REFRESH_MS : 200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t refresh_12(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t refresh_power_on_12(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x04));
    delay_ms(20);
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(epd_cmd(0x12));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms(panel_is_atc_29_flexible() ? EPD_ATC29_SAFE_REFRESH_MS : 200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ws_583_bwr_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_hw_reset());
    EPD_TRY(cmd4(0x01, 0x07, 0x07, 0x3F, 0x3F));
    EPD_TRY(epd_cmd(0x04));
    delay_ms(100);
    EPD_TRY(epd_wait_ready("power-on", false));
    EPD_TRY(cmd1(0x00, 0x0F));
    EPD_TRY(cmd4(0x61, 0x02, 0x88, 0x01, 0xE0));
    EPD_TRY(cmd1(0x15, 0x00));
    EPD_TRY(cmd2(0x50, 0x11, 0x07));
    EPD_TRY(cmd1(0x60, 0x22));
    ESP_LOGI(TAG, "Waveshare 5.83 BWR B V2 init OK");

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}
