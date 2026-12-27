/* Private EPD implementation: drivers/acep7. Single translation unit; preserve model-specific sequences. */
static void ac073_diag_begin(void)
{
    if (s_panel != EPD_PANEL_AC073TC1_7C) return;
    uint32_t sequence = s_ac073_diag.sequence + 1;
    memset(&s_ac073_diag, 0, sizeof(s_ac073_diag));
    s_ac073_diag.sequence = sequence ? sequence : 1;
    s_ac073_diag.result = ESP_ERR_INVALID_STATE;
    s_ac073_diag_start_us = esp_timer_get_time();
    s_ac073_diag_active = true;
}


static void ac073_diag_finish(esp_err_t result)
{
    if (s_panel != EPD_PANEL_AC073TC1_7C || !s_ac073_diag_active) return;
    s_ac073_diag.result = result;
    s_ac073_diag.total_us = (uint64_t)(esp_timer_get_time() - s_ac073_diag_start_us);
    s_ac073_diag_active = false;
    ESP_LOGI(TAG, "AC073 frame: driver=%s experimental=%d seq=%u bytes=%u crc32=%08x complete=%d result=%s",
             epd_ac073_driver_id(), epd_ac073_driver_experimental(),
             (unsigned)s_ac073_diag.sequence, (unsigned)s_ac073_diag.frame_bytes,
             (unsigned)s_ac073_diag.frame_crc32, s_ac073_diag.frame_complete,
             esp_err_to_name(result));
    ESP_LOGI(TAG, "AC073 inks: black=%u white=%u green=%u blue=%u red=%u yellow=%u orange=%u",
             (unsigned)s_ac073_diag.ink_pixels[0], (unsigned)s_ac073_diag.ink_pixels[1],
             (unsigned)s_ac073_diag.ink_pixels[2], (unsigned)s_ac073_diag.ink_pixels[3],
             (unsigned)s_ac073_diag.ink_pixels[4], (unsigned)s_ac073_diag.ink_pixels[5],
             (unsigned)s_ac073_diag.ink_pixels[6]);
    ESP_LOGI(TAG, "AC073 timing us: init=%llu pack=%llu spi=%llu power_on=%llu refresh=%llu power_off=%llu total=%llu",
             (unsigned long long)s_ac073_diag.init_us, (unsigned long long)s_ac073_diag.pack_us,
             (unsigned long long)s_ac073_diag.spi_us, (unsigned long long)s_ac073_diag.power_on_us,
             (unsigned long long)s_ac073_diag.refresh_us, (unsigned long long)s_ac073_diag.power_off_us,
             (unsigned long long)s_ac073_diag.total_us);
}


static esp_err_t ac073_power_step(uint8_t cmd, bool data_zero, const char *stage,
                                  int timeout_ms, uint64_t *duration_us)
{
    int64_t start = esp_timer_get_time();
    esp_err_t err = data_zero ? cmd1(cmd, 0) : epd_cmd(cmd);
    if (err == ESP_OK) err = el073tf1_wait_ready(stage, true, timeout_ms);
    if (err == ESP_OK && atomic_load(&s_ac073_driver) == AC073_QC)
        ac073_delay_ms(1); /* QC Busy_chkstatus post-ready settling. */
    *duration_us = (uint64_t)(esp_timer_get_time() - start);
    return err;
}


static esp_err_t ac073tc1_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(ac073_power_step(0x04, false, "power-on", 5000, &s_ac073_diag.power_on_us));
    /* Both pinned references use 0x12/00; the PDF's 01 is not auto-tried. */
    EPD_TRY(ac073_power_step(0x12, true, "refresh", 120000, &s_ac073_diag.refresh_us));
    EPD_TRY(ac073_power_step(0x02, true, "power-off", 5000, &s_ac073_diag.power_off_us));
    if (atomic_load(&s_ac073_driver) == AC073_QC)
        ac073_delay_ms(50); /* QC EPD_73_Display_PIC: power off, settle, then sleep. */
    /* Project power policy: sleep only after confirmed power-off, also on Inky. */
    EPD_TRY(cmd1(0x07, 0xA5));
    s_panel_seq_done = false;
epd_fail:
    ac073_diag_finish(epd_err);
    return epd_failure(epd_err);
}


static esp_err_t ac073tc1_init(void)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start = esp_timer_get_time();
    /* Reference fingerprints and adapter differences: docs/p730010-bringup.md.
     * The QC option uses independently transcribed register facts, not vendor
     * source/arrays or its fixture-only current-measurement program. */
    static const struct { uint8_t cmd, len, data[6]; } setup[] = {
        {0xAA,6,{0x49,0x55,0x20,0x08,0x09,0x18}},
        {0x01,6,{0x3F,0x00,0x32,0x2A,0x0E,0x2A}},
        {0x00,2,{0x5F,0x69}}, {0x03,4,{0x00,0x54,0x00,0x44}},
        {0x05,4,{0x40,0x1F,0x1F,0x2C}},
        {0x06,4,{0x6F,0x1F,0x1F,0x22}},
        {0x08,4,{0x6F,0x1F,0x1F,0x22}}, {0x13,2,{0x00,0x04}},
        {0x30,1,{0x3C}}, {0x41,1,{0}}, {0x50,1,{0x3F}},
        {0x60,2,{0x02,0}}, {0x61,4,{0x03,0x20,0x01,0xE0}},
        {0x82,1,{0x1E}}, {0x84,1,{0}}, {0x86,1,{0}},
        {0xE3,1,{0x2F}}, {0xE0,1,{0}}, {0xE6,1,{0}},
    };
    static const struct { uint8_t booster[4], pll, cdi; } variants[] = {
        [AC073_WAVESHARE] = {{0x6F,0x1F,0x1F,0x22},0x3C,0x3F},
        [AC073_QC] = {{0x6F,0x1F,0x16,0x25},0x08,0x3F},
        [AC073_INKY] = {{0x6F,0x1F,0x16,0x25},0x02,0x37},
    };
    const int driver = atomic_load(&s_ac073_driver);
    if (driver == AC073_QC) {
        ESP_LOGW(TAG, "P730010 QC reference adapter: physical color validation pending");
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 1)); ac073_delay_ms(30);
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 0)); ac073_delay_ms(30);
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 1)); ac073_delay_ms(30);
        EPD_TRY(el073tf1_wait_ready("reset", false, 5000)); ac073_delay_ms(1);
    } else if (driver == AC073_INKY) {
        ESP_LOGW(TAG, "AC073 experimental adapter: P730010 compatibility unverified; no automatic fallback");
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 0)); ac073_delay_ms(100);
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 1)); ac073_delay_ms(100);
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 0)); ac073_delay_ms(100);
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
        /* Inky waits up to 1 s here; retain deterministic reset settling. */
        ac073_delay_ms(1000);
        EPD_TRY(el073tf1_wait_ready("reset", false, 5000));
    } else {
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 1)); ac073_delay_ms(20);
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 0)); ac073_delay_ms(5);
        EPD_TRY(gpio_set_level(PIN_EPD_RST, 1)); ac073_delay_ms(20);
        EPD_TRY(el073tf1_wait_ready("reset", false, 5000)); ac073_delay_ms(30);
    }
    for (size_t i=0;i<sizeof(setup)/sizeof(setup[0]);++i) {
        const uint8_t *data = setup[i].data;
        if (setup[i].cmd == 0x06) data = variants[driver].booster;
        else if (setup[i].cmd == 0x30) data = &variants[driver].pll;
        else if (setup[i].cmd == 0x50) data = &variants[driver].cdi;
        EPD_TRY(epd_cmd(setup[i].cmd));
        EPD_TRY(epd_bulk(data, setup[i].len));
    }
    ESP_LOGI(TAG, "AC073TC1 init OK: driver=%s experimental=%d spi_hz=%u transport=%s (800x480 native 7-color)",
             epd_ac073_driver_id(), epd_ac073_driver_experimental(),
             epd_ac073_spi_hz(), epd_ac073_transport_id());
epd_fail:
    if (s_ac073_diag_active) s_ac073_diag.init_us += (uint64_t)(esp_timer_get_time() - start);
    if (epd_err != ESP_OK) ac073_diag_finish(epd_err);
    return epd_failure(epd_err);
}


static esp_err_t ac057tc1_wait_level(const char *stage, int ready_level,
                                    bool require_busy, uint32_t timeout_ms)
{
    const int64_t start = esp_timer_get_time();
    /* Blocking for >=1 tick lets the watched IDLE task run. A minimum-duration
     * ROM delay (or taskYIELD alone) does not release CPU time to lower priorities. */
    TickType_t poll_ticks = pdMS_TO_TICKS(10);
    if (!poll_ticks) poll_ticks = 1;
    s_last_wait_saw_busy_phase = false;
    if (require_busy) {
        while (gpio_get_level(PIN_EPD_BUSY) == ready_level) {
            if (esp_timer_get_time() - start >= 800000) goto timed_out;
            vTaskDelay(poll_ticks);
        }
    }
    const int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    while (gpio_get_level(PIN_EPD_BUSY) != ready_level) {
        s_last_wait_saw_busy_phase = true;
        if (esp_timer_get_time() >= deadline) goto timed_out;
        vTaskDelay(poll_ticks);
    }
    ESP_LOGI(TAG, "AC057TC1 BUSY stage=%s ready=%d phase=%d duration=%lld ms result=ESP_OK",
             stage, ready_level, s_last_wait_saw_busy_phase,
             (long long)((esp_timer_get_time() - start) / 1000));
    return ESP_OK;
timed_out:
    ESP_LOGE(TAG, "AC057TC1 BUSY stage=%s ready=%d GPIO%d=%d timeout",
             stage, ready_level, PIN_EPD_BUSY, gpio_get_level(PIN_EPD_BUSY));
    return epd_failure(ESP_ERR_TIMEOUT);
}


static bool ac057tc1_observe_power_off(uint32_t settle_ms)
{
    const int64_t start = esp_timer_get_time();
    const int64_t deadline = start + (int64_t)settle_ms * 1000;
    int64_t first_high_ms = -1;
    TickType_t poll_ticks = pdMS_TO_TICKS(10);
    if (!poll_ticks) poll_ticks = 1;
    int level;
    do {
        level = gpio_get_level(PIN_EPD_BUSY);
        if (level == 1 && first_high_ms < 0)
            first_high_ms = (esp_timer_get_time() - start) / 1000;
        if (esp_timer_get_time() >= deadline) break;
        vTaskDelay(poll_ticks);
    } while (true);
    /* Observe during the reference's existing settle window. The final E Ink
     * figure shows LOW->HIGH, whereas the vendor code waits only for LOW. Do
     * not turn this unresolved difference into a new mandatory panel setting. */
    ESP_LOGI(TAG, "AC057TC1 POF observe: window_ms=%u high_seen=%d first_high_ms=%lld final_level=%d",
             (unsigned)settle_ms, first_high_ms >= 0, (long long)first_high_ms, level);
    if (first_high_ms < 0 || level != 1)
        ESP_LOGW(TAG, "AC057TC1 POF HIGH completion unconfirmed; retaining reference settle/sleep sequence");
    return first_high_ms >= 0 && level == 1;
}


static esp_err_t ac057tc1_init(void)
{
    esp_err_t epd_err = ESP_OK;
    /* Waveshare EPD_5in65f.c @ 2613454540e5ee9b7e96d0f74030881a38cd322a.
     * See docs/ac057tc1-bringup.md and docs/licenses/Waveshare-5in65f-MIT.txt.
     * Do not substitute the ED057TC1 B/W/Y or AC073TC1 initialization. */
    static const struct { uint8_t cmd, len, data[4]; } setup[] = {
        {0x00,2,{0xEF,0x08}}, {0x01,4,{0x37,0x00,0x23,0x23}},
        {0x03,1,{0x00}}, {0x06,3,{0xC7,0xC7,0x1D}}, {0x30,1,{0x39}},
        {0x41,1,{0x00}}, {0x50,1,{0x37}}, {0x60,1,{0x22}},
        {0x61,4,{0x02,0x58,0x01,0xC0}}, {0xE3,1,{0xAA}},
    };
    /* Complete register sequence from Zephyr display_ac057tc1.c at
     * 8a0f56842e4d987141f24d88e49065a1595fa912 (Apache-2.0). Keep the known
     * reset, transport, pixel and refresh paths unchanged for this A/B test. */
    static const struct { uint8_t cmd, len, data[4]; } zephyr_setup[] = {
        {0x00,2,{0xEF,0x08}}, {0x01,4,{0x37,0x00,0x05,0x05}},
        {0x03,1,{0x00}}, {0x06,3,{0xC7,0xC7,0x1D}},
        {0x41,1,{0x00}}, {0x50,1,{0x37}}, {0x60,1,{0x20}},
        {0x61,4,{0x02,0x58,0x01,0xC0}}, {0xE3,1,{0xAA}},
    };
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1)); delay_ms_minimum(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0)); delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1)); delay_ms_minimum(200);
    EPD_TRY(ac057tc1_wait_level("reset", 1, false, 5000));
    const bool candidate = atomic_load(&s_ac057_driver) == AC057_ZEPHYR_INIT;
    if (candidate) {
        for (size_t i=0; i<sizeof(zephyr_setup)/sizeof(zephyr_setup[0]); ++i) {
            EPD_TRY(epd_cmd(zephyr_setup[i].cmd));
            EPD_TRY(epd_bulk(zephyr_setup[i].data, zephyr_setup[i].len));
        }
    } else {
        for (size_t i=0; i<sizeof(setup)/sizeof(setup[0]); ++i) {
            EPD_TRY(epd_cmd(setup[i].cmd));
            EPD_TRY(epd_bulk(setup[i].data, setup[i].len));
        }
    }
    delay_ms_minimum(100);
    EPD_TRY(cmd1(0x50, 0x37));
    ESP_LOGI(TAG, "AC057TC1 init OK: driver=%s experimental=%d 600x448 seven-color spi_hz=2000000; busy_poll=rtos power-off wait=0 pof_observe_ms=300; optical validation pending",
             epd_ac057_driver_id(), candidate);
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t ac057tc1_refresh(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(ac057tc1_wait_level("power-on", 1, true, 5000));
    EPD_TRY(epd_cmd(0x12));
    EPD_TRY(ac057tc1_wait_level("refresh", 1, true, 120000));
    EPD_TRY(epd_cmd(0x02));
    /* This panel's reference waits for LOW after POF, unlike ID55/56/57. */
    EPD_TRY(ac057tc1_wait_level("power-off", 0, false, 5000));
    (void)ac057tc1_observe_power_off(300);
    EPD_TRY(cmd1(0x07, 0xA5));
    delay_ms_minimum(100);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    s_panel_seq_done = false;
    ESP_LOGI(TAG, "AC057TC1 reference sequence finished: POF LOW seen, settle and sleep sent; optical result pending");
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}
