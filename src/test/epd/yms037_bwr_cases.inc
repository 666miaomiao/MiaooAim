/* Independent UC8253 KWR data-polarity oracle. The photographed YMS panel
 * still requires electrical and optical confirmation; this models commands. */
enum { YMS037_WHITE, YMS037_BLACK, YMS037_RED };

static unsigned yms037_ink_for_bits(uint8_t cdi, unsigned bw, unsigned red)
{
    /* UC8253c_A0.6 p29: columns {RED,BW}=00,01,10,11; rows DDX=00..11. */
    static const uint8_t truth[4][4] = {
        {YMS037_WHITE, YMS037_BLACK, YMS037_RED, YMS037_RED},
        {YMS037_BLACK, YMS037_WHITE, YMS037_RED, YMS037_RED},
        {YMS037_RED, YMS037_RED, YMS037_WHITE, YMS037_BLACK},
        {YMS037_RED, YMS037_RED, YMS037_BLACK, YMS037_WHITE},
    };
    return truth[(cdi >> 4) & 3][((red & 1) << 1) | (bw & 1)];
}

static void yms037_assert_encoding(const uint8_t *actual,
                                   const uint8_t *expected, size_t pixels)
{
    assert(first_data_count[0x00] == 2);
    assert(!(first_data_by_cmd[0x00][0] & 0x10)); /* KWR, not monochrome KW. */
    assert(!(first_data_by_cmd[0x00][0] & 0x20)); /* Factory OTP, not host LUT. */
    assert(first_data_count[0x50] == 1);
    const uint8_t cdi = first_data_by_cmd[0x50][0];
    assert(yms037_ink_for_bits(cdi, 1, 0) == YMS037_WHITE);
    assert(yms037_ink_for_bits(cdi, 0, 0) == YMS037_BLACK);
    assert(yms037_ink_for_bits(cdi, 1, 1) == YMS037_RED);
    assert(yms037_ink_for_bits(cdi, 0, 1) == YMS037_RED); /* Red takes priority. */
    assert((cdi & 0xCF) == 0xC7); /* Floating border, original interval. */
    assert(wire_length == pixels / 4);
    for (size_t i = 0; i < pixels; ++i) {
        const unsigned shift = 7 - (unsigned)(i % 8);
        unsigned bw = (actual[i / 8] >> shift) & 1;
        unsigned red = (actual[pixels / 8 + i / 8] >> shift) & 1;
        assert(yms037_ink_for_bits(cdi, bw, red) == expected[i]);
    }
}

static int64_t yms037_command_time(uint8_t command)
{
    for (size_t i = 0; i < command_count; ++i)
        if (command_trace[i] == command) return command_time_us[i];
    assert(!"expected YMS037 command missing");
    return -1;
}

static void yms037_assert_lifecycle(void)
{
    const uint8_t expected[] = {0x04,0x00,0x61,0x50,0x10,0x13,0x12,0x02,0x07};
    size_t next = 0, probes = 0;
    for (size_t i = 0; i < command_count; ++i) {
        if (command_trace[i] == 0x71) { probes++; continue; }
        assert(next < sizeof(expected) && command_trace[i] == expected[next++]);
    }
    assert(next == sizeof(expected) && probes);
    const uint8_t psr[] = {0xCF,0x8D}, tres[] = {0xF0,0x01,0xA0};
    assert(!memcmp(first_data_by_cmd[0x00], psr, 2));
    assert(first_data_count[0x61] == 3 && !memcmp(first_data_by_cmd[0x61], tres, 3));
    assert(first_data_count[0x07] == 1 && first_data_by_cmd[0x07][0] == 0xA5);
    assert(data_bytes_by_cmd[0x10] == 12480 && data_bytes_by_cmd[0x13] == 12480);
    assert(!data_bytes_by_cmd[0x24] && !data_bytes_by_cmd[0x26]);
    assert(!first_data_count[0x01] && !first_data_count[0x06] && !first_data_count[0x30]);
    assert(!first_data_count[0x82] && !first_data_count[0xE0] && !first_data_count[0xE5]);
    for (unsigned command = 0x20; command <= 0x25; ++command)
        assert(!data_bytes_by_cmd[command]); /* No borrowed monochrome LUT. */
    assert(reset_trace_count == 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 10 && reset_times[2] - reset_times[1] >= 10);
    assert(command_time_us[0] - reset_times[2] * 1000 >= 10000);
    assert(power_on_idle_us >= 0 && refresh_idle_us >= 0 && power_off_idle_us >= 0);
    assert(yms037_command_time(0x00) - power_on_idle_us >= 50000);
    assert(refresh_idle_us - yms037_command_time(0x12) >= 100000);
    assert(yms037_command_time(0x07) - power_off_idle_us >= 1000000);
    assert(!s_panel_seq_done && !alloc_count);
}

static void test_yms037_bwr_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_YMS037_BWR_REFERENCE;
    const size_t pb = 12480, pixels = 240 * 416;
    uint8_t *bw = malloc(pb), *red = malloc(pb), *actual = malloc(pb * 2);
    uint8_t *expected = malloc(pixels);
    assert(bw && red && actual && expected);
    memset(bw, 0xFF, pb); memset(red, 0, pb);
    for (unsigned y = 0; y < 416; ++y) for (unsigned x = 0; x < 240; ++x) {
        const unsigned ink = (x / 11 + y * 7 + (x == 239 ? 1 : 0)) % 3;
        const size_t at = (size_t)y * 30 + x / 8;
        const uint8_t mask = (uint8_t)(0x80u >> (x & 7));
        expected[(size_t)y * 240 + x] = (uint8_t)ink;
        if (ink == YMS037_BLACK) bw[at] &= (uint8_t)~mask;
        if (ink == YMS037_RED) red[at] |= mask;
    }
    /* Explicit first/last pixels and first/last row boundaries. */
    bw[0] = 0x7F; red[0] = 0x20;
    for (unsigned x = 0; x < 8; ++x)
        expected[x] = x == 0 ? YMS037_BLACK : x == 2 ? YMS037_RED : YMS037_WHITE;
    bw[pb - 1] = 0xFE; red[pb - 1] = 0x80;
    for (unsigned x = 0; x < 8; ++x)
        expected[pixels - 8 + x] = x == 0 ? YMS037_RED : x == 7 ? YMS037_BLACK : YMS037_WHITE;
    fb_t fb = {.width = 240, .height = 416, .row_bytes = 30,
               .plane_bytes = 12480, .black = bw, .red = red};
    reset_fake(panel);
    assert(epd_width() == 240 && epd_height() == 416 && epd_plane_bytes() == 12480);
    assert(epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    assert(!epd_refresh_mode_supported(EPD_REFRESH_FAST) && !epd_refresh_mode_supported(EPD_REFRESH_PARTIAL));
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel, &profile));
    assert(profile.width == 240 && profile.height == 416);
    assert(!strcmp(profile.id, "coverage-three-v1") && !strcmp(profile.color_type, "bwr"));
    /* Record initialization boundary separately, so fault tests can exercise
     * all control transfers without quadratic replay of 24,960 SPI bytes. */
    assert(panel_ensure_ready() == ESP_OK && !alloc_count);
    const int init_transfers = spi_calls;
    reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
    refresh_duration_ms = 22000; /* ZJY sheet typical BWR waveform, not BW speed. */
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    yms037_assert_encoding(actual, expected, pixels);
    yms037_assert_lifecycle();
    assert(complete_count == 1 && refreshes == 1);
    const int transfers = spi_calls, gpio_transfers = gpio_calls, allocations_used = alloc_calls;
    assert(transfers > init_transfers + (int)pb * 2 + 2);
    const int before = resets;
    wire_length = 0;
    /* Inspect the next job's register writes while retaining driver sleep
     * state. Do not mistake accumulated mock bytes for one PSR payload. */
    memset(first_data_count, 0, sizeof(first_data_count));
    memset(first_data_by_cmd, 0, sizeof(first_data_by_cmd));
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
    assert(resets > before && refreshes == 2 && complete_count == 2);
    yms037_assert_encoding(actual, expected, pixels);

    const char *path = "epd-yms037-bwr.raw";
    FILE *file = fopen(path, "wb"); assert(file);
    assert(fwrite(bw, 1, pb, file) == pb && fwrite(red, 1, pb, file) == pb && !fclose(file));
    reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
    assert(epd_display_from_file_mode(path, EPD_REFRESH_FAST) == ESP_OK);
    yms037_assert_encoding(actual, expected, pixels);
    yms037_assert_lifecycle();
    assert(complete_count == 1 && refreshes == 1 && !remove(path));

    /* Three physical inks through memory and constant fill, including erasing
     * a red picture to white after sleep. No monochrome OLD/NEW assumption. */
    for (unsigned ink = YMS037_WHITE; ink <= YMS037_RED; ++ink) {
        const uint8_t black_fill = ink == YMS037_BLACK ? 0 : 0xFF;
        const uint8_t red_fill = ink == YMS037_RED ? 0xFF : 0;
        memset(bw, black_fill, pb); memset(red, red_fill, pb); memset(expected, (int)ink, pixels);
        reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
        assert(epd_display_from_buffer(&fb) == ESP_OK);
        yms037_assert_encoding(actual, expected, pixels); yms037_assert_lifecycle();
        reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
        assert(panel_fill_bw_red(black_fill, red_fill, (int)pb) == ESP_OK);
        yms037_assert_encoding(actual, expected, pixels); yms037_assert_lifecycle();
    }
    reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
    assert(epd_clear_screen() == ESP_OK);
    memset(expected, YMS037_WHITE, pixels);
    yms037_assert_encoding(actual, expected, pixels); yms037_assert_lifecycle();

    /* All non-repeated control transfers, then representative first/middle/
     * last byte faults in each identically handled stream. */
    for (int fault = 1; fault <= transfers; ++fault) {
        const int plane1_first = init_transfers + 2;
        const int plane1_last = init_transfers + 1 + (int)pb;
        const int plane2_first = init_transfers + 3 + (int)pb;
        const int plane2_last = init_transfers + 2 + (int)pb * 2;
        const bool stream = (fault >= plane1_first && fault <= plane1_last) ||
                            (fault >= plane2_first && fault <= plane2_last);
        if (stream && fault != plane1_first && fault != plane1_first + (int)pb / 2 && fault != plane1_last &&
            fault != plane2_first && fault != plane2_first + (int)pb / 2 && fault != plane2_last) continue;
        reset_fake(panel); refresh_duration_ms = 22000; fail_spi_at = fault;
        assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
        assert(!alloc_count);
    }
    for (int fault = 1; fault <= gpio_transfers; ++fault) {
        reset_fake(panel); refresh_duration_ms = 22000; fail_gpio_at = fault;
        assert_failed(epd_display_from_buffer(&fb), GPIO_FAULT);
        assert(!alloc_count);
    }
    for (int fault = 1; fault <= allocations_used; ++fault) {
        reset_fake(panel); refresh_duration_ms = 22000; fail_alloc_at = fault;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
        assert(!alloc_count);
    }
    reset_fake(panel); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!data_bytes_by_cmd[0x10] && !data_bytes_by_cmd[0x13] && !first_data_count[0x07]);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07] && !alloc_count);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07] && !alloc_count);
    reset_fake(panel); stuck_on_poweroff = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07] && !alloc_count);
    reset_fake(panel); fb_t wrong = fb; wrong.width = 416; wrong.height = 240; wrong.row_bytes = 52;
    assert(epd_display_from_buffer(&wrong) == ESP_ERR_INVALID_SIZE);
    assert(!gpio_calls && !spi_calls && !complete_count && !alloc_count);
    reset_fake(panel); fb_t *cancelled = fb_create(); assert(cancelled);
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(cancelled, EPD_REFRESH_FULL, current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!gpio_calls && !spi_calls && !complete_count && !alloc_count && !mutex_depth);
    for (int idle = 0; idle <= 1; ++idle) {
        reset_fake(panel); saved_panel = panel; saved_idle = idle;
        epd_load_panel_from_nvs();
        assert(s_panel == panel && epd_busy_idle_level() == idle && !nvs_writes);
    }
    reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
    wire_capture = actual; wire_capacity = pb * 2;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    yms037_assert_lifecycle();
    /* At 100 Hz the three 10ms RST phases are each one tick and the
     * minimum-delay helper can spin for 30ms total before the first sleep.
     * Longer 50/100/1000ms waits must still yield via vTaskDelay. */
    assert(rtos_block_calls > 0 && max_rom_since_block_us <= 30000);

    /* Persist a change from a different active panel, then use real init.
     * No startup clearing refresh: the first requested frame does the job. */
    reset_fake(EPD_PANEL_42_BWR);
    assert(epd_stage_panel_config_with_driver(panel, 1, NULL) == ESP_OK);
    assert(s_panel == EPD_PANEL_42_BWR && saved_record.panel == panel);
    /* Simulate a real reboot: the saved NVS record survives, the old SPI
     * device does not. reset_fake's placeholder handle has no bus config. */
    s_spi = NULL;
    s_spi_bus_initialized = false;
    s_epd_ready = false;
    assert(epd_init() == ESP_OK && epd_is_ready() && s_panel == panel);
    assert(s_panel_seq_done && !refreshes && !complete_count);
    memset(bw, 0xFF, pb); memset(red, 0, pb); memset(expected, YMS037_WHITE, pixels);
    wire_capture = actual; wire_capacity = pb * 2;
    int initialized_resets = resets;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    assert(resets == initialized_resets && refreshes == 1 && complete_count == 1);
    yms037_assert_encoding(actual, expected, pixels);
    assert(!s_panel_seq_done && !alloc_count && !mutex_depth);
    wire_length = 0;
    memset(first_data_count, 0, sizeof(first_data_count));
    memset(first_data_by_cmd, 0, sizeof(first_data_by_cmd));
    memset(red, 0xFF, pb); memset(expected, YMS037_RED, pixels);
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    assert(resets > initialized_resets && refreshes == 2 && complete_count == 2);
    yms037_assert_encoding(actual, expected, pixels);
    assert(!s_panel_seq_done && !alloc_count && !mutex_depth);
    free(expected); free(actual); free(red); free(bw);
    puts("ID67 YMS037 BWR candidate: native 240x416, independent KWR ink oracle, memory/file/fill parity, reference timing, full fallback, byte-stream/control faults and BUSY errors passed");
}
