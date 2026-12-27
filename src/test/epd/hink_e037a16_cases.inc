/* Controller-level oracle for native UC8253C geometry. This is not a claim
 * that the photographed A1 panel's OTP/scan direction has been validated. */
enum { HINK65_LUT_WW, HINK65_LUT_WK, HINK65_LUT_KW, HINK65_LUT_KK };

/* Independent truth table from UC8253c_A0.6 p29, KW mode. Columns are
 * {NEW, OLD} = 00, 01, 10, 11; rows are DDX=00,01,10,11. */
static unsigned hink65_lut_for_bits(uint8_t cdi, unsigned next, unsigned old)
{
    static const uint8_t truth[4][4] = {
        {HINK65_LUT_WW, HINK65_LUT_KW, HINK65_LUT_WK, HINK65_LUT_KK},
        {HINK65_LUT_KK, HINK65_LUT_WK, HINK65_LUT_KW, HINK65_LUT_WW},
        {HINK65_LUT_KW, HINK65_LUT_KW, HINK65_LUT_WK, HINK65_LUT_WK},
        {HINK65_LUT_WK, HINK65_LUT_WK, HINK65_LUT_KW, HINK65_LUT_KW},
    };
    return truth[(cdi >> 4) & 3][((next & 1) << 1) | (old & 1)];
}

static void hink65_assert_new_only_cdi(void)
{
    assert(first_data_by_cmd[0x00][0] & 0x10); /* KW, not KWR */
    const uint8_t sent_cdi = first_data_by_cmd[0x50][0];
    assert(first_data_count[0x50] == 1);
    assert((sent_cdi & 0xCF) == 0xC7); /* Floating border and interval retained. */
    for (unsigned old = 0; old <= 1; ++old) {
        assert(hink65_lut_for_bits(sent_cdi, 0, old) == HINK65_LUT_WK);
        assert(hink65_lut_for_bits(sent_cdi, 1, old) == HINK65_LUT_KW);
    }
    /* Regression witnesses: the previous D7 would not pass this oracle. */
    assert(hink65_lut_for_bits(0xD7, 1, 1) == HINK65_LUT_WW);
    assert(hink65_lut_for_bits(0xD7, 0, 0) == HINK65_LUT_KK);
}

static void test_hink_e037a16_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_HINK_E037A16_BW;
    const size_t pb = 12480;
    uint8_t *bw = malloc(pb), *actual = malloc(pb * 2);
    assert(bw && actual);
    for (size_t y = 0; y < 416; ++y)
        for (size_t x = 0; x < 30; ++x)
            bw[y * 30 + x] = (uint8_t)(y * 13u + x * 37u);
    bw[0] = 0x7F; bw[29] = 0xFE; bw[30] = 0x3F; bw[pb - 1] = 0x01;
    fb_t fb = {.width = 240, .height = 416, .row_bytes = 30,
               .plane_bytes = 12480, .black = bw};
    const uint8_t commands[] = {0x00,0x61,0x50,0x04,0x10,0x13,0x12,0x02,0x07};
    const uint8_t psr[] = {0x1F,0x0D}, tres[] = {0xF0,0x01,0xA0};
    reset_fake(panel);
    assert(epd_width() == 240 && epd_height() == 416 && epd_plane_bytes() == 12480);
    assert(!epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    assert(!epd_refresh_mode_supported(EPD_REFRESH_PARTIAL));
    assert(!epd_refresh_mode_supported(EPD_REFRESH_FAST));
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel, &profile));
    assert(profile.width == 240 && profile.height == 416);
    assert(!strcmp(profile.id, "mono-v1") && !strcmp(profile.color_type, "bw"));
    wire_capture = actual; wire_capacity = pb * 2;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(wire_length == pb * 2);
    for (size_t i = 0; i < pb; ++i) assert(actual[i] == 0xFF);
    assert(!memcmp(actual + pb, bw, pb));
    assert(data_bytes_by_cmd[0x10] == pb && data_bytes_by_cmd[0x13] == pb);
    assert(!data_bytes_by_cmd[0x24] && !data_bytes_by_cmd[0x26]);
    assert(command_count == sizeof(commands) && !memcmp(command_trace, commands, sizeof(commands)));
    assert(first_data_count[0x00] == 2 && !memcmp(first_data_by_cmd[0x00], psr, 2));
    assert(first_data_count[0x61] == 3 && !memcmp(first_data_by_cmd[0x61], tres, 3));
    hink65_assert_new_only_cdi();
    assert(first_data_count[0x07] == 1 && first_data_by_cmd[0x07][0] == 0xA5);
    assert(complete_count == 1 && refreshes == 1 && !alloc_count && !s_panel_seq_done);
    assert(reset_trace_count == 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 10 && reset_times[2] - reset_times[1] >= 10);
    /* Prohibit guessed power/VCOM/temperature/LUT writes for this candidate. */
    assert(!first_data_count[0x01] && !first_data_count[0x06] && !first_data_count[0x30]);
    assert(!first_data_count[0x82] && !first_data_count[0xE0] && !first_data_count[0xE5]);
    assert(command_time_us[0] - reset_times[2] * 1000 >= 10000);
    const int transfers = spi_calls, allocations_used = alloc_calls, before = resets;
    const int gpio_transfers = gpio_calls;
    wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
    assert(wire_length == pb * 2 && !memcmp(actual + pb, bw, pb));
    assert(resets > before && refreshes == 2 && complete_count == 2 && !s_panel_seq_done && !alloc_count);

    const char *path = "epd-hink-e037a16.raw";
    FILE *file = fopen(path, "wb"); assert(file);
    assert(fwrite(bw, 1, pb, file) == pb && !fclose(file));
    reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
    assert(epd_display_from_file_mode(path, EPD_REFRESH_PARTIAL) == ESP_OK);
    hink65_assert_new_only_cdi();
    assert(wire_length == pb * 2 && !memcmp(actual + pb, bw, pb));
    for (size_t i = 0; i < pb; ++i) assert(actual[i] == 0xFF);
    assert(!alloc_count && !s_panel_seq_done && complete_count == 1);
    assert(!remove(path));

    for (unsigned black = 0; black <= 1; ++black) {
        const uint8_t value = black ? 0x00 : 0xFF;
        memset(bw, value, pb);
        reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
        assert(epd_display_from_buffer(&fb) == ESP_OK && wire_length == pb * 2);
        for (size_t i = 0; i < pb; ++i) assert(actual[i] == 0xFF && actual[pb+i] == value);
        reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
        assert(panel_fill_bw_red(value, (uint8_t)~value, (int)pb) == ESP_OK);
        hink65_assert_new_only_cdi();
        assert(wire_length == pb * 2 && refreshes == 1 && !alloc_count);
        for (size_t i = 0; i < pb; ++i) assert(actual[i] == 0xFF && actual[pb+i] == value);
    }
    reset_fake(panel); wire_capture = actual; wire_capacity = pb * 2;
    assert(epd_clear_screen() == ESP_OK && wire_length == pb * 2);
    hink65_assert_new_only_cdi();
    for (size_t i = 0; i < pb * 2; ++i) assert(actual[i] == 0xFF);
    assert(!alloc_count && refreshes == 1 && !s_panel_seq_done);

    for (int fault = 1; fault <= transfers; ++fault) {
        reset_fake(panel); fail_spi_at = fault;
        assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
        assert(!alloc_count);
    }
    for (int fault = 1; fault <= allocations_used; ++fault) {
        reset_fake(panel); fail_alloc_at = fault;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
        assert(!alloc_count);
    }
    for (int fault = 1; fault <= gpio_transfers; ++fault) {
        reset_fake(panel); fail_gpio_at = fault;
        assert_failed(epd_display_from_buffer(&fb), GPIO_FAULT);
        assert(!alloc_count);
        if (fault <= 3) assert(!spi_calls);
    }
    reset_fake(panel); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!spi_calls && !alloc_count);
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
    assert(reset_times[1] - reset_times[0] >= 10 && reset_times[2] - reset_times[1] >= 10);
    assert(command_time_us[0] - reset_times[2] * 1000 >= 10000);
    free(actual); free(bw);
    puts("ID65 E037A16 reference: native 240x416 BW, OTP full-only NEW-driven LUT independent of OLD, 12480-byte memory/file/fill parity, endpoints, fallback, sleep/wake, faults and saved BUSY passed");
}
