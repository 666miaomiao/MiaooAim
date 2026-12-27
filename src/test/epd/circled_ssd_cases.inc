/* ID17/47/50 phase-aware regression. The mock distinguishes SWRESET,
 * temperature/OTP load and physical display activation. ID50 rejects a
 * display activation with no completed LUT load, so C7 alone cannot pass. */
static size_t circled_ssd_command_index(uint8_t command, unsigned ordinal)
{
    for (size_t i = 0; i < command_count; ++i) {
        if (command_trace[i] == command && ordinal-- == 0) return i;
    }
    assert(!"expected SSD phase command missing");
    return 0;
}

static void circled_ssd_assert_first_job(epd_panel_t panel, const uint8_t *wire,
                                         const uint8_t *black, const uint8_t *red)
{
    const bool hink29 = panel == EPD_PANEL_HINK_SSD1619_29_BWR;
    const bool opm = panel == EPD_PANEL_OPM026AH_SSD1680_266_BW;
    const size_t bytes = opm ? 5624 : hink29 ? 4736 : 4000;
    assert(circled_ssd_lut_loaded && circled_ssd_lut_loads == 1);
    assert(circled_ssd_displays == 1 && refreshes == 1 && complete_count == 1);
    assert(s_panel_seq_done && !alloc_count && !mutex_depth);
    assert(first_data_count[0x22] == 2);
    assert(first_data_by_cmd[0x22][0] == 0xB1);
    assert(first_data_by_cmd[0x22][1] == (opm ? 0xC7 : 0xCF));
    const size_t reset = circled_ssd_command_index(0x12, 0);
    const size_t next = circled_ssd_command_index(opm ? 0x01 : 0x74, 0);
    const size_t load = circled_ssd_command_index(0x20, 0);
    const size_t ram = circled_ssd_command_index(hink29 ? 0x26 : 0x24, 0);
    const size_t display = circled_ssd_command_index(0x20, 1);
    assert(reset < next && next < load && load < ram && ram < display);
    assert(command_time_us[next] - command_time_us[reset] >= 10000);
    assert(command_time_us[ram] - command_time_us[load] >= 20000);
    assert(first_data_by_cmd[0x11][0] == (opm ? 0x03 : 0x01));
    assert(first_data_by_cmd[0x44][0] == (opm ? 0 : 1));
    assert(first_data_by_cmd[0x44][1] == (opm ? 18 : 16));
    const unsigned last_row = opm || hink29 ? 295 : 249;
    const uint8_t ywindow[] = {
        opm ? 0 : (uint8_t)last_row, opm ? 0 : (uint8_t)(last_row >> 8),
        opm ? (uint8_t)last_row : 0, opm ? (uint8_t)(last_row >> 8) : 0
    };
    assert(!memcmp(first_data_by_cmd[0x45], ywindow, sizeof(ywindow)));
    assert(wire_length == bytes * (hink29 ? 2u : 1u));
    if (hink29) assert(!memcmp(wire, red, bytes));
    const uint8_t *wire_black = wire + (hink29 ? bytes : 0);
    for (size_t i = 0; i < bytes; ++i)
        assert(wire_black[i] == (opm ? black[i] : (uint8_t)~black[i]));
    assert(data_bytes_by_cmd[0x24] == bytes);
    assert(data_bytes_by_cmd[0x26] == (hink29 ? bytes : 0));
}

static void test_circled_ssd_phase_sequence(void)
{
    const epd_panel_t panels[] = {
        EPD_PANEL_HINK_SSD1619_29_BWR,
        EPD_PANEL_SSD16XX_213_BW,
        EPD_PANEL_OPM026AH_SSD1680_266_BW
    };
    for (size_t p = 0; p < sizeof(panels) / sizeof(panels[0]); ++p) {
        const epd_panel_t panel = panels[p];
        const bool hink29 = p == 0, opm = p == 2;
        const size_t bytes = opm ? 5624 : hink29 ? 4736 : 4000;
        uint8_t *bw = malloc(bytes), *red = malloc(bytes), *wire = malloc(bytes * 2);
        assert(bw && red && wire);
        for (size_t i = 0; i < bytes; ++i) {
            bw[i] = (uint8_t)(i * 29u + i / (opm ? 19u : 16u));
            red[i] = (uint8_t)(i * 13u + 17u);
        }
        bw[0] = 0x7F; bw[opm ? 18 : 15] = 0xFE; bw[bytes - 1] = 0x01;
        fb_t fb = {.width = opm ? 152 : 128, .height = hink29 || opm ? 296 : 250,
                   .row_bytes = opm ? 19 : 16, .plane_bytes = (int)bytes,
                   .black = bw, .red = hink29 ? red : NULL};
        reset_fake(panel);
        wire_capture = wire; wire_capacity = bytes * 2;
        refresh_duration_ms = hink29 ? 4000 : 2000;
        assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
        circled_ssd_assert_first_job(panel, wire, bw, red);
        if (hink29) assert(now_ms >= 4000 + HINK29_REFRESH_MS);
        const int transfers = spi_calls;
        const int allocs = alloc_calls;

        /* A second full picture can use the prepared LUT; a requested
         * reinitialization must load OTP again before its next display. */
        wire_length = 0;
        assert(epd_display_from_buffer(&fb) == ESP_OK);
        assert(circled_ssd_lut_loads == 1 && circled_ssd_displays == 2);
        assert(complete_count == 2 && !alloc_count);
        epd_request_full_refresh_next();
        wire_length = 0;
        assert(epd_display_from_buffer(&fb) == ESP_OK);
        assert(circled_ssd_lut_loads == 2 && circled_ssd_displays == 3);
        assert(complete_count == 3 && !alloc_count);

        /* Each phase can fail independently. Completion and image transfer
         * must not advance after reset/LUT failure, and the retry must reset
         * and load OTP again rather than reuse a failed initialized flag. */
        for (int phase = 1; phase <= 3; ++phase) {
            reset_fake(panel); circled_ssd_stuck_phase = phase;
            assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
            assert(!alloc_count);
            if (phase <= 2) assert(!data_bytes_by_cmd[0x24] && !data_bytes_by_cmd[0x26]);
            const int failed_resets = resets;
            const unsigned started = circled_ssd_displays;
            circled_ssd_stuck_phase = 0; busy_mode = BUSY_AUTO;
            assert(epd_display_from_buffer(&fb) == ESP_OK);
            assert(resets > failed_resets && circled_ssd_lut_loaded);
            assert(circled_ssd_lut_loads >= 1 && circled_ssd_displays == started + 1);
            assert(complete_count == 1 && !alloc_count);
        }
        const int faults[] = {1, 2, transfers / 2, transfers - 1, transfers};
        for (size_t f = 0; f < sizeof(faults) / sizeof(faults[0]); ++f) {
            reset_fake(panel); fail_spi_at = faults[f];
            assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
            assert(!alloc_count);
        }
        const int alloc_faults[] = {1, allocs / 2 ? allocs / 2 : 1, allocs};
        for (size_t a = 0; a < sizeof(alloc_faults) / sizeof(alloc_faults[0]); ++a) {
            reset_fake(panel); fail_alloc_at = alloc_faults[a];
            assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
            assert(!alloc_count);
        }
        reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
        wire_capture = wire; wire_capacity = bytes * 2;
        refresh_duration_ms = hink29 ? 4000 : 2000;
        assert(epd_display_from_buffer(&fb) == ESP_OK);
        circled_ssd_assert_first_job(panel, wire, bw, red);
        free(wire); free(red); free(bw);
    }

    /* Negative oracle witness: a C7 display without any completed OTP load
     * is rejected by the independent mock even if it could toggle BUSY. */
    reset_fake(EPD_PANEL_OPM026AH_SSD1680_266_BW);
    assert(!circled_ssd_lut_loaded && !circled_ssd_lut_loads);
    assert_failed(ssd1680_266_bw_refresh(), SPI_FAULT);
    assert(!circled_ssd_displays && !complete_count && !alloc_count);
    puts("SSD17/47/50: phase-separated reset/OTP/display, cold-load oracle, unchanged wire geometry/inversion, slow ID17 refresh, retry and faults passed");
}

static void test_circled_ssd_saved_busy(void)
{
    const epd_panel_t panels[] = {EPD_PANEL_SSD16XX_213_BW, EPD_PANEL_OPM026AH_SSD1680_266_BW};
    for (size_t p = 0; p < sizeof(panels) / sizeof(panels[0]); ++p) {
        const epd_panel_t panel = panels[p];
        const size_t bytes = p ? 5624 : 4000;
        uint8_t *bw = malloc(bytes); assert(bw);
        memset(bw, 0xA5, bytes);
        fb_t fb = {.width = p ? 152 : 128, .height = p ? 296 : 250,
                   .row_bytes = p ? 19 : 16, .plane_bytes = (int)bytes, .black = bw};
        for (unsigned versioned = 0; versioned <= 1; ++versioned) {
            for (int idle = 0; idle <= 1; ++idle) {
                reset_fake(EPD_PANEL_HINK_E0154A05_BW);
                if (versioned) assert(epd_write_config_record(panel, idle, NULL) == ESP_OK);
                else { saved_panel = panel; saved_idle = idle; }
                const int writes = nvs_writes;
                epd_load_panel_from_nvs();
                assert(s_panel == panel && epd_busy_idle_level() == idle);
                assert(nvs_writes == writes && !spi_calls && !gpio_calls);
                assert(epd_init() == ESP_OK);
                assert(epd_is_ready() && s_panel == panel && epd_busy_idle_level() == idle);
                assert(nvs_writes == writes && circled_ssd_lut_loaded && circled_ssd_lut_loads == 1);
                /* Preserve the existing startup behavior: ID50 may clear white;
                 * neither startup nor public rendering may rewrite saved BUSY. */
                const unsigned displays = circled_ssd_displays;
                assert(epd_display_from_buffer(&fb) == ESP_OK);
                assert(circled_ssd_displays == displays + 1 && complete_count == 1);
                assert(circled_ssd_lut_loads == 1 && !alloc_count && !mutex_depth);
                assert(epd_busy_idle_level() == idle && nvs_writes == writes);
            }
        }
        free(bw);
    }
    puts("SSD47/50: both explicit BUSY polarities survive legacy/versioned NVS load and real epd_init/frame without config rewrites");
}
