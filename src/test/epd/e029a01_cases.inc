/* Oracle from the pinned OLD Waveshare 2in9 source and documented SSD1608
 * inclusive RAM addresses. Inspect actual SPI bytes, not the driver's LUT. */
static void e029a01_assert_frame(const uint8_t *actual, const uint8_t *expected)
{
    static const uint8_t lut[30] = {
        0x50,0xAA,0x55,0xAA,0x11,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0xFF,0xFF,0x1F,0,0,0,0,0,0,0
    };
    const uint8_t commands[] = {
        0x01,0x0C,0x2C,0x3A,0x3B,0x3C,0x11,0x32,
        0x44,0x45,0x4E,0x4F,0x24,0x22,0x20,0xFF,0x10
    };
    const uint8_t output[] = {0x27,0x01,0x00}, booster[] = {0xD7,0xD6,0x9D};
    const uint8_t xwindow[] = {0x00,0x0F}, ywindow[] = {0x00,0x00,0x27,0x01};
    assert(wire_length == 4736 && !memcmp(actual, expected, 4736));
    assert(data_bytes_by_cmd[0x24] == 4736 && !data_bytes_by_cmd[0x26]);
    assert(e029_lut_wire_bytes == 30 && !memcmp(e029_lut_wire, lut, 30));
    assert(data_bytes_by_cmd[0x32] == 30);
    assert(command_count == sizeof(commands) && !memcmp(command_trace, commands, sizeof(commands)));
    assert(first_data_count[0x01] == 3 && !memcmp(first_data_by_cmd[0x01], output, 3));
    assert(first_data_count[0x0C] == 3 && !memcmp(first_data_by_cmd[0x0C], booster, 3));
    assert(first_data_count[0x44] == 2 && !memcmp(first_data_by_cmd[0x44], xwindow, 2));
    assert(first_data_count[0x45] == 4 && !memcmp(first_data_by_cmd[0x45], ywindow, 4));
    assert(first_data_count[0x4E] == 1 && first_data_by_cmd[0x4E][0] == 0);
    assert(first_data_count[0x4F] == 2 && !first_data_by_cmd[0x4F][0] && !first_data_by_cmd[0x4F][1]);
    assert(first_data_by_cmd[0x2C][0] == 0xA8 && first_data_by_cmd[0x3A][0] == 0x1A);
    assert(first_data_by_cmd[0x3B][0] == 0x08 && first_data_by_cmd[0x3C][0] == 0x03);
    assert(first_data_by_cmd[0x11][0] == 0x03);
    assert(first_data_count[0x22] == 1 && first_data_by_cmd[0x22][0] == 0xC4);
    assert(first_data_count[0x10] == 1 && first_data_by_cmd[0x10][0] == 0x01);
    assert(reset_trace_count == 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 2);
    assert(command_time_us[0] - reset_times[2] * 1000 >= 200000);
    size_t activation = 0;
    while (activation < command_count && command_trace[activation] != 0xFF) activation++;
    assert(activation < command_count && refresh_idle_us - command_time_us[activation] >= 100000);
    assert(!s_panel_seq_done && !alloc_count && refreshes == 1);
}

static void test_e029a01_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_E029A01_BW;
    const size_t pb = 4736;
    uint8_t *bw = malloc(pb), *actual = malloc(pb);
    assert(bw && actual);
    for (unsigned y = 0; y < 296; ++y)
        for (unsigned xb = 0; xb < 16; ++xb)
            bw[(size_t)y * 16 + xb] = (uint8_t)(y * 19u + xb * 41u);
    bw[0] = 0x7F; bw[15] = 0xFE; bw[16] = 0x3F; bw[31] = 0xFC;
    bw[pb - 16] = 0x80; bw[pb - 1] = 0x01;
    fb_t fb = {.width = 128, .height = 296, .row_bytes = 16,
               .plane_bytes = 4736, .black = bw};

    reset_fake(panel);
    assert(epd_width() == 128 && epd_height() == 296 && epd_plane_bytes() == 4736);
    assert(!epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 0);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    assert(!epd_refresh_mode_supported(EPD_REFRESH_FAST) && !epd_refresh_mode_supported(EPD_REFRESH_PARTIAL));
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel, &profile));
    assert(profile.width == 128 && profile.height == 296);
    assert(!strcmp(profile.id, "mono-v1") && !strcmp(profile.color_type, "bw"));
    wire_capture = actual; wire_capacity = pb; refresh_duration_ms = 3000;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    e029a01_assert_frame(actual, bw);
    assert(complete_count == 1);
    const int transfers = spi_calls, gpio_transfers = gpio_calls, allocations_used = alloc_calls;

    /* A sleeping controller requires full init/LUT again, even for FAST. */
    const int before = resets;
    wire_length = 0; e029_lut_wire_bytes = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
    assert(resets > before && refreshes == 2 && complete_count == 2 && !s_panel_seq_done && !alloc_count);
    assert(wire_length == pb && !memcmp(actual, bw, pb) && e029_lut_wire_bytes == 30);

    const char *path = "epd-e029a01.raw";
    FILE *file = fopen(path, "wb"); assert(file);
    assert(fwrite(bw, 1, pb, file) == pb && !fclose(file));
    reset_fake(panel); wire_capture = actual; wire_capacity = pb;
    assert(epd_display_from_file_mode(path, EPD_REFRESH_PARTIAL) == ESP_OK);
    e029a01_assert_frame(actual, bw);
    assert(complete_count == 1);
    assert(!remove(path));

    for (unsigned black = 0; black <= 1; ++black) {
        const uint8_t value = black ? 0 : 0xFF;
        memset(bw, value, pb);
        reset_fake(panel); wire_capture = actual; wire_capacity = pb;
        assert(epd_display_from_buffer(&fb) == ESP_OK);
        e029a01_assert_frame(actual, bw);
        assert(complete_count == 1);
        reset_fake(panel); wire_capture = actual; wire_capacity = pb;
        assert(panel_fill_bw_red(value, (uint8_t)~value, (int)pb) == ESP_OK);
        e029a01_assert_frame(actual, bw);
        assert(!complete_count); /* Private fill has no public completion event. */
    }
    reset_fake(panel); wire_capture = actual; wire_capacity = pb;
    assert(epd_clear_screen() == ESP_OK);
    memset(bw, 0xFF, pb); e029a01_assert_frame(actual, bw);
    assert(!complete_count);

    /* Exercise the real record loader from a DIFFERENT startup panel. Test
     * both old keys and the current versioned record, including explicit
     * saved BUSY values. This does not establish physical BUSY polarity. */
    for (unsigned versioned = 0; versioned <= 1; ++versioned) {
        for (int idle = 0; idle <= 1; ++idle) {
            reset_fake(EPD_PANEL_HINK_E0154A05_BW);
            if (versioned) assert(epd_write_config_record(panel, idle, NULL) == ESP_OK);
            else { saved_panel = panel; saved_idle = idle; }
            const int writes = nvs_writes;
            epd_load_panel_from_nvs();
            assert(s_panel == panel && epd_width() == 128 && epd_height() == 296);
            assert(epd_busy_idle_level() == idle && nvs_writes == writes && !spi_calls && !gpio_calls);
            wire_capture = actual; wire_capacity = pb;
            assert(epd_display_from_buffer(&fb) == ESP_OK);
            e029a01_assert_frame(actual, bw);
            assert(complete_count == 1);
            const int wake_resets = resets;
            wire_length = 0; e029_lut_wire_bytes = 0;
            assert(epd_display_from_buffer(&fb) == ESP_OK);
            assert(resets > wake_resets && refreshes == 2 && complete_count == 2 && !s_panel_seq_done);
            assert(wire_length == pb && !memcmp(actual, bw, pb));
        }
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
        if (fault <= 3) assert(!spi_calls);
    }
    for (int fault = 1; fault <= allocations_used; ++fault) {
        reset_fake(panel); fail_alloc_at = fault;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
        assert(!alloc_count);
    }
    /* Retry on the SAME controller state after a command transfer failed.
     * Clearing only the injected transport error must trigger a fresh reset. */
    reset_fake(panel); fail_spi_at = 1;
    assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
    const int failed_resets = resets;
    fail_spi_at = 0; injected = calls_after_error = 0;
    wire_capture = actual; wire_capacity = pb;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    assert(resets > failed_resets && complete_count == 1 && refreshes == 1 && !s_panel_seq_done && !alloc_count);
    assert(wire_length == pb && !memcmp(actual, bw, pb) && e029_lut_wire_bytes == 30);
    reset_fake(panel); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!spi_calls && !data_bytes_by_cmd[0x24] && !alloc_count);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x10] && !alloc_count);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x10] && !alloc_count);
    reset_fake(panel); fb_t wrong = fb; wrong.width = 296; wrong.height = 128; wrong.row_bytes = 37;
    assert(epd_display_from_buffer(&wrong) == ESP_ERR_INVALID_SIZE);
    assert(!spi_calls && !gpio_calls && !alloc_count && !complete_count);
    reset_fake(panel); fb_t *cancelled = fb_create(); assert(cancelled);
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(cancelled, EPD_REFRESH_FULL, current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!spi_calls && !gpio_calls && !alloc_count && !mutex_depth && !complete_count);
    reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
    wire_capture = actual; wire_capacity = pb;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    e029a01_assert_frame(actual, bw);
    assert(complete_count == 1);
    assert(rtos_block_calls > 0 && max_rom_since_block_us <= 22000);
    free(actual); free(bw);
    puts("ID68 E029A01: exact old FPC family, native 128x296, actual 30-byte LUT, 4736-byte row-major 0x24 parity, full fallback, NVS boot/wake, retry, faults and 100Hz timing passed");
}
