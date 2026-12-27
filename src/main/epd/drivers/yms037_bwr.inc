/* YMS240416-037BABMFGN-R: isolated UC8253 BWR reference candidate.
 * Derived from Adafruit_EPD, commit 84deca8416b2c9e31120a3c3c343cccb4daf92fd,
 * src/drivers/Adafruit_UC8253.cpp and ThinkInk_370_Tricolor_BABMFGNR.h.
 * Copyright (c) 2025 limor fried. MIT: docs/licenses/Adafruit-EPD-MIT.txt.
 * Adafruit's linked ZJY240416-037BABMFGN-R sheet confirms this suffix,
 * native 240x416, UC8253 and 24 pins. The user's YMS prefix/batch has NOT
 * been proven equivalent: see docs/yms037-bwr-bringup.md before hardware use.
 * Keep this full-only candidate separate from ID45 and ID65 monochrome.
 */
static esp_err_t yms037_bwr_init(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Adafruit hardwareReset(): high/low/high, each 10ms. */
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(10);
    EPD_TRY(epd_wait_ready("reset", false));

    EPD_TRY(epd_cmd(0x04));
    /* Avoid reading the old idle level before PON asserts BUSY. The source
     * then waits for ready and adds 50ms before its two-byte PSR write. */
    delay_ms_minimum(20);
    EPD_TRY(epd_wait_ready("power-on", false));
    delay_ms_minimum(50);
    EPD_TRY(cmd2(0x00, 0xCF, 0x8D)); /* KWR, OTP; pinned BABMFGNR source. */
    /* Explicit native RAM geometry, UC8253c_A0.6 p32. Adafruit's landscape
     * GFX framebuffer is column-oriented; our native rows are 30 bytes. */
    EPD_TRY(cmd3(0x61, 0xF0, 0x01, 0xA0));
    /* KWR DDX=01: BW=0/RED=0 black, BW=1/RED=0 white, RED=1 red.
     * Set the documented default explicitly rather than assume YMS OTP CDI. */
    EPD_TRY(cmd1(0x50, 0xD7));
    ESP_LOGW(TAG, "YMS037 BWR candidate: 240x416 UC8253 OTP from ZJY/Adafruit BABMFGNR; YMS batch and optical result unverified");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t yms037_bwr_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    delay_ms_minimum(100); /* Adafruit update() delay before BUSY polling. */
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(epd_cmd(0x02));
    delay_ms_minimum(20); /* POF assertion guard, not its completion wait. */
    EPD_TRY(epd_wait_ready("power-off", false));
    delay_ms_minimum(1000); /* Pinned source's post-POF settling interval. */
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "YMS037 BWR reference update accepted: 12480 bytes/plane, power off and sleep; optical verification pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}
