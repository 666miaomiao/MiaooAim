/* User-supplied TOUCH_TEST full-display contract: two FF cleaning frames,
 * followed by native 4bpp white=3/black=1, with bidirectional DSP/FLG reads.
 * This verifies host protocol behavior, not the sample glass or its waveform. */
static void el057td1_expected(uint8_t *out, const uint8_t *bw)
{
    for (size_t pixel = 0; pixel < 600u * 448u; pixel += 2) {
        const uint8_t left = (bw[pixel / 8] & (0x80u >> (pixel % 8))) ? 3 : 1;
        const uint8_t right = (bw[(pixel + 1) / 8] & (0x80u >> ((pixel + 1) % 8))) ? 3 : 1;
        out[pixel / 2] = (uint8_t)((left << 4) | right);
    }
}

static unsigned el057td1_command_count(uint8_t command)
{
    unsigned count = 0;
    for (size_t i = 0; i < command_count; ++i) count += command_trace[i] == command;
    return count;
}

static void assert_el057td1_three_frames(const uint8_t *actual, const uint8_t *expected)
{
    const size_t frame_bytes = 134400;
    assert(wire_length == frame_bytes * 3);
    for (size_t i = 0; i < frame_bytes * 2; ++i) assert(actual[i] == 0xFF);
    assert(!memcmp(actual + frame_bytes * 2, expected, frame_bytes));
    assert(el057_frame_count == 3 && refreshes == 3);
    for (size_t i = 0; i < 3; ++i) {
        assert(el057_frame_sizes[i] == frame_bytes);
        assert(el057_frame_cdi[i] == (i ? 0x77 : 0x67));
        assert(el057_frame_pll[i] == 0x27);
    }
    assert(el057td1_command_count(0x10) == 3);
    assert(!el057td1_command_count(0x12)); /* DSP accepts/triggers; no duplicate DRF. */
    assert(!el057td1_command_count(0x02) && !el057td1_command_count(0x07));
    assert(el057_cs_level == 1 && !mutex_depth);
    assert(s_previous_bw_valid && s_previous_bw && s_previous_bw_bytes == 33600);
    assert(alloc_count == 1 && allocations[0].ptr == s_previous_bw && allocations[0].size == 33600);
}

static void test_el057td1_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_EL057TD1_BW;
    const size_t pb = 33600, frame_bytes = 134400, wire_bytes = frame_bytes * 3;
    uint8_t *bw = malloc(pb), *actual = malloc(wire_bytes), *expected = malloc(frame_bytes);
    assert(bw && actual && expected);
    for (size_t i = 0; i < pb; ++i) bw[i] = (uint8_t)(i * 37u + i / 75u);
    /* Direction, row stride, final pixel and adjacent source-byte boundaries. */
    bw[0] = 0x7F; bw[1] = 0x80; bw[74] = 0xFE;
    bw[75] = 0x3F; bw[149] = 0xFC; bw[pb - 1] = 0x01;
    el057td1_expected(expected, bw);
    assert(expected[0] == 0x13 && expected[4] == 0x31 && expected[299] == 0x31);
    assert(expected[300] == 0x11 && expected[frame_bytes - 1] == 0x13);
    fb_t fb = {.width=600, .height=448, .row_bytes=75, .plane_bytes=33600, .black=bw};
    reset_fake(panel);
    assert(epd_width() == 600 && epd_height() == 448 && epd_plane_bytes() == 33600);
    assert(!epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 1);
    assert(epd_refresh_capabilities() == (EPD_REFRESH_CAP_FULL | EPD_REFRESH_CAP_PARTIAL_BW));
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel, &profile));
    assert(!strcmp(profile.id, "mono-v1") && !strcmp(profile.color_type, "bw"));
    wire_capture = actual; wire_capacity = wire_bytes;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert_el057td1_three_frames(actual, expected);
    assert(complete_count == 1 && s_panel_seq_done && s_el057td1_powered && !memcmp(s_previous_bw, bw, pb));
    assert(el057_dsp_reads == 3 && el057_flg_reads == 3 && el057_rx_calls == 6);
    assert(device_config.spics_io_num == -1 && device_config.clock_speed_hz == 4000000);
    assert(device_config.flags == (SPI_DEVICE_3WIRE | SPI_DEVICE_HALFDUPLEX));
    assert(device_config.mode == 0 && s_spi_el057td1_transport);
    const uint8_t init_commands[] = {0x00,0x61,0x01,0x03,0x06,0x30,0x13,0x41,0x50,0x82,0x65,0x04};
    assert(command_count >= sizeof(init_commands));
    assert(!memcmp(command_trace, init_commands, sizeof(init_commands)));
    const uint8_t resolution[] = {0x02,0x58,0x01,0xC0}, power[] = {7,7,0x3F,0x3F}, booster[] = {0xC7,0xCC,0x28};
    assert(first_data_count[0x00] == 1 && first_data_by_cmd[0x00][0] == 0xCF);
    assert(first_data_count[0x61] == 4 && !memcmp(first_data_by_cmd[0x61], resolution, 4));
    assert(first_data_count[0x01] == 4 && !memcmp(first_data_by_cmd[0x01], power, 4));
    assert(first_data_count[0x06] == 3 && !memcmp(first_data_by_cmd[0x06], booster, 3));
    assert(first_data_by_cmd[0x03][0] == 0 && first_data_by_cmd[0x13][0] == 0);
    assert(first_data_by_cmd[0x41][0] == 0 && first_data_by_cmd[0x82][0] == 0x22 && first_data_by_cmd[0x65][0] == 0);
    assert(reset_trace_count >= 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 10 && reset_times[2] - reset_times[1] >= 20);
    const int transfers = spi_calls, first_resets = resets, first_gpio_calls = gpio_calls;
    const unsigned first_pon = el057td1_command_count(0x04);
    wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FULL) == ESP_OK);
    assert(wire_length == wire_bytes && !memcmp(actual + frame_bytes * 2, expected, frame_bytes));
    assert(resets == first_resets && el057td1_command_count(0x04) == first_pon);
    assert(s_panel_seq_done && s_el057td1_powered && complete_count == 2);
    assert(!el057td1_command_count(0x02) && !el057td1_command_count(0x07) && alloc_count == 1);

    for (int black = 0; black < 2; ++black) {
        memset(bw, black ? 0 : 0xFF, pb); el057td1_expected(expected, bw);
        reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
        assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
        assert_el057td1_three_frames(actual, expected);
        for (size_t i = frame_bytes * 2; i < wire_bytes; ++i) assert(actual[i] == (black ? 0x11 : 0x33));
        reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
        assert(panel_fill_bw_red(black ? 0 : 0xFF, 0xFF, (int)pb) == ESP_OK);
        assert_el057td1_three_frames(actual, expected);
    }

    for (size_t i = 0; i < pb; ++i) bw[i] = (uint8_t)(i * 29u + i / 75u);
    el057td1_expected(expected, bw);
    const char *path = "epd-el057td1.raw";
    FILE *file = fopen(path, "wb"); assert(file);
    assert(fwrite(bw, 1, pb, file) == pb && !fclose(file));
    reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
    assert(epd_display_from_file(path) == ESP_OK);
    assert_el057td1_three_frames(actual, expected);
    assert(complete_count == 1);
    reset_fake(panel); reject_psram = true; wire_capture = actual; wire_capacity = wire_bytes;
    assert(epd_display_from_file(path) == ESP_OK);
    assert_el057td1_three_frames(actual, expected);
    assert(!remove(path));

    /* A completed data transfer may start the waveform automatically. The
     * firmware must observe BUSY and read FLG without sending another DSP. */
    reset_fake(panel); el057_auto_start = true; wire_capture = actual; wire_capacity = wire_bytes;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    assert_el057td1_three_frames(actual, expected);
    assert(!el057_dsp_reads && !el057td1_command_count(0x11) && el057_flg_reads == 3);

    for (int fault = 1; fault <= transfers; ++fault) {
        reset_fake(panel); fail_spi_at = fault;
        assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
        assert(!alloc_count && el057_cs_level == 1 && !s_el057td1_powered);
        assert(!el057td1_command_count(0x02) && !el057td1_command_count(0x07));
    }
    const int gpio_faults[] = {1,3,7,first_gpio_calls / 2,first_gpio_calls};
    for (size_t i = 0; i < sizeof(gpio_faults)/sizeof(gpio_faults[0]); ++i) {
        reset_fake(panel); fail_gpio_at = gpio_faults[i];
        assert_failed(epd_display_from_buffer(&fb), GPIO_FAULT);
        assert(!alloc_count && el057_cs_level == 1);
    }
    reset_fake(panel); fail_alloc_at = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
    assert(!alloc_count && !el057_frame_count);
    reset_fake(panel); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!el057_frame_count && esp_timer_get_time() >= 15000000);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(refreshes == 1 && !el057_flg_reads && !alloc_count);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(refreshes == 1 && el057_frame_count == 1);
    reset_fake(panel); el057_dsp_value = 0;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_INVALID_RESPONSE);
    assert(el057_frame_count == 1 && !alloc_count);
    reset_fake(panel); el057_auto_start = true; el057_flg_value = 0x15;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_INVALID_RESPONSE);
    assert(!el057_dsp_reads && el057_frame_count == 1);
    for (int value = 0; value <= 1; ++value) {
        reset_fake(panel); el057_flg_value = value ? 0xFF : 0x00;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_INVALID_RESPONSE);
        assert(el057_frame_count == 1);
    }
    reset_fake(panel); el057_rx_disconnected = true;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_INVALID_RESPONSE);
    assert(el057_frame_count == 1 && !alloc_count);

    reset_fake(panel); fb_t wrong = fb; wrong.width = 640;
    assert(epd_display_from_buffer(&wrong) == ESP_ERR_INVALID_SIZE);
    assert(!spi_calls && !gpio_calls && !alloc_count);
    reset_fake(panel); fb_t *cancelled = fb_create(); assert(cancelled);
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(cancelled, EPD_REFRESH_FULL, current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!alloc_count && !mutex_depth && !spi_calls && !gpio_calls && !complete_count);
    reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    assert(resets && reset_times[1] - reset_times[0] >= 10 && reset_times[2] - reset_times[1] >= 20);
    assert(rtos_block_calls && max_rom_since_block_us <= 30000);

    /* Returning to a legacy panel must restore the original write-only bus. */
    assert(epd_set_panel(EPD_PANEL_42_BWR) == ESP_OK);
    assert(configure_spi_device() == ESP_OK && !s_spi_el057td1_transport);
    assert(device_config.spics_io_num == PIN_EPD_CS && device_config.flags == 0);
    assert(device_config.clock_speed_hz == EPD_SPI_HZ && !s_previous_bw && !alloc_count);
    free(expected); free(actual); free(bw);
    puts("ID62 EL057TD1: 600x448 3/1 pixels, three-frame cleaning, shared-SDA status/CS, auto/manual trigger, KeepOn, faults and 100Hz timing passed");
}
