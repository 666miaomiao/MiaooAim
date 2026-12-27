/* E037A16 / UC8253C: full-only OTP bring-up candidate, native 240x416 BW.
 * Register facts: UltraChip UC8253c_A0.6 (2020-10-13), pp. 14-15,
 * 18-21, 29, 32 and 43. Panel identity: SEEKINK E037A16-A0, p. 6.
 * The photographed panel is HE037A16A1; no A1 vendor init was available.
 * Do not inherit GDEY037T03 fast/partial voltages or force temperature.
 * Geometry and scan direction require physical verification before release.
 */
static esp_err_t hink_e037a16_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(10); /* datasheet requires >1ms after RST_N rises */
    EPD_TRY(epd_wait_ready("reset", false));

    /* PSR has TWO parameters. REG=0 selects OTP, KW/R=1 selects BW.
     * Scan/booster/reset bits retain documented defaults; no guessed VCOM,
     * source/gate voltage, PLL, forced temperature or custom LUT writes.
     * TRES takes precedence over PSR RES bits: 240 sources x416 gates. */
    EPD_TRY(cmd2(0x00, 0x1F, 0x0D));
    EPD_TRY(cmd3(0x61, 0xF0, 0x01, 0xA0));
    /* UC8253c_A0.6 p29: KW DDX=11 ignores OLD RAM and selects crossing
     * waveforms from NEW alone: 0 -> LUTWK (white-to-black),
     * 1 -> LUTKW (black-to-white). DDX=01 would select LUTWW for a white
     * target with our dummy white OLD, although the physical pixel may be
     * black after a prior frame/reboot. Keep floating border and CDI=7.
     * The shared writer still initializes OLD RAM, but it is not consulted. */
    EPD_TRY(cmd1(0x50, 0xF7));
    EPD_TRY(epd_cmd(0x04));
    delay_ms_minimum(20);
    EPD_TRY(epd_wait_ready("power-on", false));
    ESP_LOGW(TAG, "E037A16 reference init: native 240x416 BW UC8253C OTP; A1 sequence and optical result unverified");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t hink_e037a16_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(epd_wait_ready("refresh", true));
    EPD_TRY(epd_cmd(0x02));
    delay_ms_minimum(20);
    EPD_TRY(epd_wait_ready("power-off", false));
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "E037A16 full update accepted: 12480 bytes/plane, power off and sleep; optical result requires verification");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}
