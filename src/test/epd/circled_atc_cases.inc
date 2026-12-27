/* ATC's drawing source uses 1=ink for each independent mask. The small
 * unissd tags send that mask directly; uc_variant_029 inverts its BW mask.
 * These oracles decode captured SPI into ink, independently of MSP helpers. */
enum { CIRCLED_ATC_WHITE, CIRCLED_ATC_BLACK, CIRCLED_ATC_RED };

static bool circled_atc_is_uc(epd_panel_t panel)
{
    return panel == EPD_PANEL_ATC_UC8151_29_BWR;
}

static unsigned circled_atc_ink(epd_panel_t panel, unsigned bw, unsigned red)
{
    static const uint8_t ssd_ink[4] = {CIRCLED_ATC_WHITE,CIRCLED_ATC_BLACK,CIRCLED_ATC_RED,CIRCLED_ATC_RED};
    static const uint8_t uc_ink[4] = {CIRCLED_ATC_BLACK,CIRCLED_ATC_WHITE,CIRCLED_ATC_RED,CIRCLED_ATC_RED};
    return (circled_atc_is_uc(panel) ? uc_ink : ssd_ink)[((red & 1) << 1) | (bw & 1)];
}

static int circled_atc_find_command(uint8_t command)
{
    for (size_t i = 0; i < command_count; ++i)
        if (command_trace[i] == command) return (int)i;
    return -1;
}

static void circled_atc_assert_pixels(epd_panel_t panel, const uint8_t *actual,
                                     const uint8_t *expected, size_t pixels)
{
    const size_t pb = pixels / 8;
    assert(wire_length == pb * 2);
    const uint8_t bw_command = circled_atc_is_uc(panel) ? 0x10 : 0x24;
    const uint8_t red_command = circled_atc_is_uc(panel) ? 0x13 : 0x26;
    assert(data_bytes_by_cmd[bw_command] == pb && data_bytes_by_cmd[red_command] == pb);
    for (size_t i = 0; i < pixels; ++i) {
        unsigned shift = 7 - (unsigned)(i & 7);
        unsigned bw = (actual[i / 8] >> shift) & 1;
        unsigned red = (actual[pb + i / 8] >> shift) & 1;
        assert(circled_atc_ink(panel, bw, red) == expected[i]);
    }
}

static void circled_atc_assert_lifecycle(epd_panel_t panel)
{
    if (circled_atc_is_uc(panel)) {
        const uint8_t commands[] = {0x4D,0xF3,0x31,0x06,0x50,0x00,0x10,0x13,0x04,0x12,0x02,0x07};
        assert(command_count == sizeof(commands) && !memcmp(command_trace, commands, sizeof(commands)));
        assert(first_data_count[0x00] == 3 && first_data_by_cmd[0x00][0] == 0x07 &&
               first_data_by_cmd[0x00][1] == 0x09 && first_data_by_cmd[0x00][2] == 0x00);
        assert(first_data_by_cmd[0x50][0] == 0x57);
        assert(first_data_count[0x07] == 1 && first_data_by_cmd[0x07][0] == 0xA5);
        const int pon = circled_atc_find_command(0x04), drf = circled_atc_find_command(0x12);
        const int pof = circled_atc_find_command(0x02), sleep = circled_atc_find_command(0x07);
        assert(pon >= 0 && drf > pon && pof > drf && sleep > pof);
        assert(power_on_idle_us >= 0 && refresh_idle_us >= 0 && power_off_idle_us >= 0);
        assert(command_time_us[drf] >= power_on_idle_us);
        assert(refresh_idle_us - command_time_us[drf] >= 100000);
        assert(command_time_us[pof] >= refresh_idle_us && command_time_us[sleep] >= power_off_idle_us);
        assert(esp_timer_get_time() - command_time_us[sleep] >= 201000);
        assert(!s_panel_seq_done);
    } else {
        assert(first_data_count[0x21] == 2 && first_data_by_cmd[0x21][0] == 0x08 && first_data_by_cmd[0x21][1] == 0);
        const int reset = circled_atc_find_command(0x12), output = circled_atc_find_command(0x01);
        assert(reset >= 0 && output > reset);
        /* The fake controller holds SWRESET BUSY for 30ms. Checking just a
         * fixed delay would miss writes made before the ready transition. */
        assert(command_time_us[output] - command_time_us[reset] >= 30000);
        assert(circled_atc_find_command(0x07) < 0 && circled_atc_find_command(0x10) < 0);
        assert(s_panel_seq_done); /* F7 powers down analog; register state stays valid. */
    }
    assert(!alloc_count && refreshes == 1);
}

static void test_circled_atc_fixes(void)
{
    const epd_panel_t panels[] = {EPD_PANEL_ATC_SSD1619_16_BWR,EPD_PANEL_ATC_SSD1619_22_BWR,
        EPD_PANEL_ATC_SSD1619_26_BWR,EPD_PANEL_ATC_PEGHOOK_13_BWR,EPD_PANEL_ATC_UC8151_29_BWR};
    const int widths[] = {200,160,184,144,168}, heights[] = {200,296,360,200,384};
    for (unsigned which = 0; which < sizeof(panels) / sizeof(panels[0]); ++which) {
        const epd_panel_t panel = panels[which];
        const bool uc = circled_atc_is_uc(panel);
        const int width = widths[which], height = heights[which], rb = width / 8;
        const size_t pb = (size_t)rb * height, pixels = pb * 8;
        uint8_t *bw = malloc(pb), *red = malloc(pb), *actual = malloc(pb * 2), *expected = malloc(pixels);
        assert(bw && red && actual && expected);
        memset(bw, 0xFF, pb); memset(red, 0, pb);
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            const unsigned ink = ((unsigned)x / 7 + (unsigned)y * 5 + (x == width - 1 ? 1u : 0u)) % 3;
            const size_t at = (size_t)y * rb + (unsigned)x / 8;
            const uint8_t mask = (uint8_t)(0x80u >> (x & 7));
            expected[(size_t)y * width + x] = (uint8_t)ink;
            if (ink == CIRCLED_ATC_BLACK) bw[at] &= (uint8_t)~mask;
            if (ink == CIRCLED_ATC_RED) red[at] |= mask;
        }
        /* All four corners, both ends of two consecutive rows, and all
         * remaining asymmetric bytes must survive without row/bit reversal. */
        bw[0] = 0x7F; red[0] = 0x20;
        for (unsigned x = 0; x < 8; ++x)
            expected[x] = x == 0 ? CIRCLED_ATC_BLACK : x == 2 ? CIRCLED_ATC_RED : CIRCLED_ATC_WHITE;
        bw[pb - 1] = 0xFE; red[pb - 1] = 0x80;
        for (unsigned x = 0; x < 8; ++x)
            expected[pixels - 8 + x] = x == 0 ? CIRCLED_ATC_RED : x == 7 ? CIRCLED_ATC_BLACK : CIRCLED_ATC_WHITE;
        fb_t fb = {.width = width, .height = height, .row_bytes = rb,
                   .plane_bytes = (int)pb, .black = bw, .red = red};
        reset_fake(panel);
        assert(epd_width() == width && epd_height() == height && epd_has_red() && !epd_has_yellow());
        assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
        wire_capture = actual; wire_capacity = pb * 2;
        refresh_duration_ms = uc ? 4000 : 15000;
        assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
        circled_atc_assert_pixels(panel, actual, expected, pixels);
        circled_atc_assert_lifecycle(panel);
        assert(complete_count == 1 && refresh_idle_us >= refresh_duration_ms * 1000LL);
        const int transfers = spi_calls, gpio_transfers = gpio_calls, allocations_used = alloc_calls;

        const char *path = "epd-circled-atc.raw";
        FILE *file = fopen(path, "wb"); assert(file);
        assert(fwrite(bw, 1, pb, file) == pb && fwrite(red, 1, pb, file) == pb && !fclose(file));
        reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
        assert(epd_display_from_file_mode(path, EPD_REFRESH_FAST) == ESP_OK);
        circled_atc_assert_pixels(panel, actual, expected, pixels);
        circled_atc_assert_lifecycle(panel);
        assert(complete_count == 1 && !remove(path));

        for (unsigned ink = CIRCLED_ATC_WHITE; ink <= CIRCLED_ATC_RED; ++ink) {
            const uint8_t bw_fill = ink == CIRCLED_ATC_BLACK ? 0 : 0xFF;
            const uint8_t red_fill = ink == CIRCLED_ATC_RED ? 0xFF : 0;
            memset(bw, bw_fill, pb); memset(red, red_fill, pb); memset(expected, (int)ink, pixels);
            reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
            assert(epd_display_from_buffer(&fb) == ESP_OK);
            circled_atc_assert_pixels(panel, actual, expected, pixels); circled_atc_assert_lifecycle(panel);
            reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
            assert(panel_fill_bw_red(bw_fill, red_fill, (int)pb) == ESP_OK);
            circled_atc_assert_pixels(panel, actual, expected, pixels); circled_atc_assert_lifecycle(panel);
        }
        for (int fault = 1; fault <= transfers; ++fault) {
            reset_fake(panel); fail_spi_at = fault;
            assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
            assert(!alloc_count);
        }
        for (int fault = 1; fault <= gpio_transfers; ++fault) {
            reset_fake(panel); fail_gpio_at = fault;
            assert_failed(epd_display_from_buffer(&fb), GPIO_FAULT);
            assert(!alloc_count);
        }
        for (int fault = 1; fault <= allocations_used; ++fault) {
            reset_fake(panel); fail_alloc_at = fault;
            assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
            assert(!alloc_count);
        }
        if (uc) {
            reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
            assert(epd_display_from_buffer(&fb) == ESP_OK && !s_panel_seq_done);
            const int wake_resets = resets;
            wire_length = 0;
            assert(epd_display_from_buffer(&fb) == ESP_OK);
            assert(resets > wake_resets && refreshes == 2 && complete_count == 2 && !alloc_count && !s_panel_seq_done);
            assert(wire_length == pb * 2 && !memcmp(actual, bw, pb) && !memcmp(actual + pb, red, pb));
            reset_fake(panel); busy_mode = BUSY_STUCK;
            assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT); /* PON never ready. */
            assert(circled_atc_find_command(0x12) < 0 && circled_atc_find_command(0x07) < 0);
            reset_fake(panel); stuck_on_poweroff = 1;
            assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
            assert(circled_atc_find_command(0x02) >= 0 && circled_atc_find_command(0x07) < 0);
        } else {
            reset_fake(panel); stuck_on_swreset = true;
            assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
            assert(circled_atc_find_command(0x12) >= 0 && circled_atc_find_command(0x01) < 0);
            assert(!data_bytes_by_cmd[0x24] && !data_bytes_by_cmd[0x26]);
        }
        reset_fake(panel); missing_on_refresh = 1;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
        if (uc) assert(circled_atc_find_command(0x02) < 0 && circled_atc_find_command(0x07) < 0);
        reset_fake(panel); stuck_on_refresh = 1;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
        if (uc) assert(circled_atc_find_command(0x02) < 0 && circled_atc_find_command(0x07) < 0);
        reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
        wire_capture = actual; wire_capacity = pb * 2;
        assert(epd_display_from_buffer(&fb) == ESP_OK);
        circled_atc_assert_pixels(panel, actual, expected, pixels); circled_atc_assert_lifecycle(panel);
        free(expected); free(actual); free(red); free(bw);
    }
    puts("Circled ATC IDs14/15/16/25 + UC ID18: independent ink masks, asymmetric memory/file/fill, 15s/4s BUSY, guarded SWRESET, complete UC power/sleep/wake, faults and coarse ticks passed");
}
