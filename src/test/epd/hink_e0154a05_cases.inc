/* Independent register/byte oracle from pinned Waveshare EPD_1in54.c.
 * A 200-pixel line has 25 bytes; asymmetric row edges catch transpose,
 * byte/polarity mistakes and the old sample's width-as-inclusive-end issue. */
static void test_hink_e0154a05_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_HINK_E0154A05_BW;
    const size_t pb = 5000;
    uint8_t *bw = malloc(pb), *actual = malloc(pb);
    assert(bw && actual);
    for (size_t i = 0; i < pb; ++i)
        bw[i] = (uint8_t)(i * 29u + i / 25u);
    bw[0] = 0x7F; bw[1] = 0x80; bw[24] = 0xFE;
    bw[25] = 0x3F; bw[49] = 0xFC; bw[pb - 1] = 0x01;
    fb_t fb = {.width = 200, .height = 200, .row_bytes = 25,
               .plane_bytes = 5000, .black = bw};
    const uint8_t expected_lut[30] = {
        0x02,0x02,0x01,0x11,0x12,0x12,0x22,0x22,
        0x66,0x69,0x69,0x59,0x58,0x99,0x99,0x88,
        0,0,0,0,0xF8,0xB4,0x13,0x51,0x35,0x51,0x51,0x19,0x01,0
    };
    const uint8_t commands[] = {
        0x01,0x0C,0x2C,0x3A,0x3B,0x11,0x32,
        0x44,0x45,0x4E,0x4F,0x24,0x22,0x20,0xFF,0x10
    };
    const uint8_t mux[] = {0xC7,0x00,0x00};
    const uint8_t booster[] = {0xD7,0xD6,0x9D};
    const uint8_t xarea[] = {0x00,0x18};
    const uint8_t yarea[] = {0x00,0x00,0xC7,0x00};

    reset_fake(panel);
    assert(epd_width() == 200 && epd_height() == 200 && epd_plane_bytes() == 5000);
    assert(!epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 0);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    assert(!epd_refresh_mode_supported(EPD_REFRESH_PARTIAL));
    assert(!epd_refresh_mode_supported(EPD_REFRESH_FAST));
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel, &profile));
    assert(!strcmp(profile.id, "mono-v1") && !strcmp(profile.color_type, "bw"));
    wire_capture = actual; wire_capacity = pb;
    refresh_duration_ms = 2500;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(wire_length == pb && !memcmp(actual, bw, pb));
    assert(data_bytes_by_cmd[0x24] == pb && !data_bytes_by_cmd[0x26]);
    assert(data_bytes_by_cmd[0x32] == 30 && hink_lut_wire_bytes == 30);
    assert(!memcmp(hink_lut_wire, expected_lut, 30));
    assert(command_count == sizeof(commands) && !memcmp(command_trace, commands, sizeof(commands)));
    assert(first_data_count[0x01] == 3 && !memcmp(first_data_by_cmd[0x01], mux, 3));
    assert(first_data_count[0x0C] == 3 && !memcmp(first_data_by_cmd[0x0C], booster, 3));
    assert(first_data_by_cmd[0x2C][0] == 0xA8 && first_data_by_cmd[0x3A][0] == 0x1A);
    assert(first_data_by_cmd[0x3B][0] == 8 && first_data_by_cmd[0x11][0] == 3);
    assert(first_data_count[0x44] == 2 && !memcmp(first_data_by_cmd[0x44], xarea, 2));
    assert(first_data_count[0x45] == 4 && !memcmp(first_data_by_cmd[0x45], yarea, 4));
    assert(first_data_count[0x4E] == 1 && !first_data_by_cmd[0x4E][0]);
    assert(first_data_count[0x4F] == 2 && !first_data_by_cmd[0x4F][0] && !first_data_by_cmd[0x4F][1]);
    assert(first_data_count[0x22] == 1 && first_data_by_cmd[0x22][0] == 0xC4);
    assert(first_data_count[0x10] == 1 && first_data_by_cmd[0x10][0] == 1);
    assert(complete_count == 1 && refreshes == 1 && !alloc_count && !s_panel_seq_done);
    assert(now_ms >= 2500);
    assert(reset_trace_count == 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 2);
    assert(command_time_us[0] - reset_times[2] * 1000 >= 200000);
    const int transfers = spi_calls, allocations_used = alloc_calls, before = resets;
    const int gpio_transfers = gpio_calls;
    wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
    assert(resets > before && refreshes == 2 && complete_count == 2 && !s_panel_seq_done);
    assert(wire_length == pb && !memcmp(actual, bw, pb) && !alloc_count);

    for (int black = 0; black <= 1; ++black) {
        const uint8_t value = black ? 0x00 : 0xFF;
        memset(bw, value, pb);
        reset_fake(panel); wire_capture = actual; wire_capacity = pb;
        assert(epd_display_from_buffer(&fb) == ESP_OK && wire_length == pb);
        for (size_t i = 0; i < pb; ++i) assert(actual[i] == value);
        assert(data_bytes_by_cmd[0x24] == pb && !data_bytes_by_cmd[0x26] && !alloc_count);
        reset_fake(panel); wire_capture = actual; wire_capacity = pb;
        assert(panel_ensure_ready() == ESP_OK);
        assert(panel_fill_bw_red(value, (uint8_t)~value, (int)pb) == ESP_OK);
        assert(wire_length == pb && refreshes == 1 && !s_panel_seq_done && !alloc_count);
        for (size_t i = 0; i < pb; ++i) assert(actual[i] == value);
        assert(data_bytes_by_cmd[0x24] == pb && !data_bytes_by_cmd[0x26]);
    }
    reset_fake(panel); wire_capture = actual; wire_capacity = pb;
    assert(epd_clear_screen() == ESP_OK && wire_length == pb);
    for (size_t i = 0; i < pb; ++i) assert(actual[i] == 0xFF);
    assert(refreshes == 1 && !alloc_count && !s_panel_seq_done);

    for (size_t i = 0; i < pb; ++i) bw[i] = (uint8_t)(i * 17u + i / 25u);
    const char *path = "epd-hink-e0154a05.raw";
    FILE *file = fopen(path, "wb"); assert(file);
    assert(fwrite(bw, 1, pb, file) == pb && !fclose(file));
    reset_fake(panel); wire_capture = actual; wire_capacity = pb;
    assert(epd_display_from_file_mode(path, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(wire_length == pb && !memcmp(actual, bw, pb) && !alloc_count);
    assert(data_bytes_by_cmd[0x24] == pb && !data_bytes_by_cmd[0x26]);
    assert(refreshes == 1 && complete_count == 1 && !s_panel_seq_done);
    assert(!remove(path));

    /* Exercise every init/LUT/RAM/refresh/sleep transfer, including the final
     * sleep acknowledgement. Failure must never publish display completion. */
    for (int fault = 1; fault <= transfers; ++fault) {
        reset_fake(panel); fail_spi_at = fault;
        assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
        assert(!alloc_count);
    }
    for (int fault = 1; fault <= gpio_transfers; ++fault) {
        reset_fake(panel); fail_gpio_at = fault;
        assert_failed(epd_display_from_buffer(&fb), GPIO_FAULT);
        assert(!alloc_count);
        if (fault <= 3) assert(!spi_calls);
    }
    for (int fault = 1; fault <= allocations_used; ++fault) {
        reset_fake(panel); fail_alloc_at = fault;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
        assert(!alloc_count);
    }
    reset_fake(panel); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!spi_calls && !data_bytes_by_cmd[0x24]);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(now_ms >= EPD_BUSY_UPDATE_TIMEOUT_MS && !first_data_count[0x10] && !alloc_count);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x10] && !alloc_count);

    reset_fake(panel); fb_t wrong = fb; wrong.width = 192;
    assert(epd_display_from_buffer(&wrong) == ESP_ERR_INVALID_SIZE);
    assert(!gpio_calls && !spi_calls && !alloc_count && !complete_count);
    reset_fake(panel); fb_t *cancelled = fb_create(); assert(cancelled);
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(cancelled, EPD_REFRESH_FULL, current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!alloc_count && !mutex_depth && !spi_calls && !gpio_calls && !complete_count);
    for (int idle = 0; idle <= 1; ++idle) {
        reset_fake(panel); saved_panel = panel; saved_idle = idle;
        epd_load_panel_from_nvs();
        assert(s_panel == panel && epd_busy_idle_level() == idle && !nvs_writes);
    }
    reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
    assert(epd_display_from_buffer(&fb) == ESP_OK && !alloc_count);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 2);
    assert(command_time_us[0] - reset_times[2] * 1000 >= 200000);
    assert(rtos_block_calls > 0 && max_rom_since_block_us <= 22000);

    free(actual); free(bw);
    puts("ID66 HINK-E0154A05: 200x200 full LUT, inclusive window, 5000-byte 0x24-only memory/file/fill parity, endpoints, fallback, sleep/wake, faults and saved BUSY passed");
}
