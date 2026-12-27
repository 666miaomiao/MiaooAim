/* FPC-C001 BWR candidate: transport and software checks only. The flex marking
 * does not establish the user's exact panel identity or optical compatibility.
 * The pinned Waveshare normal-update contract uses white=BW1/R0, black=0/0,
 * red=1/1 and no partial/fast waveform. */
static unsigned fpc_c001_pattern_ink(int x, int y)
{
    if (x == 799 || (y == 479 && x >= 400)) return 2; /* Red right/bottom edge. */
    if (x == 0 || (y == 0 && x < 400) || x == (y * 7) % 799) return 1;
    return x < 266 ? 0 : x < 533 ? 1 : 2; /* Split inside bytes, not on boundaries. */
}

static void fpc_c001_assert_planes(const uint8_t *wire, const uint8_t *bw,
                                  const uint8_t *red)
{
    assert(wire_length == 96000 && data_bytes_by_cmd[0x10] == 48000 &&
           data_bytes_by_cmd[0x13] == 48000);
    assert(!memcmp(wire, bw, 48000));
    if (red) assert(!memcmp(wire + 48000, red, 48000));
    else for (size_t i = 48000; i < 96000; ++i) assert(wire[i] == 0);
}

static void test_fpc_c001_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_FPC_C001_75_BWR;
    const size_t pb = 48000, wire_bytes = 96000;
    uint8_t *bw = malloc(pb), *red = malloc(pb), *actual = malloc(wire_bytes);
    assert(bw && red && actual);
    memset(bw, 0xFF, pb); memset(red, 0, pb);
    for (int y = 0; y < 480; ++y) for (int x = 0; x < 800; ++x) {
        const size_t off = (size_t)y * 100 + x / 8;
        const uint8_t mask = (uint8_t)(0x80u >> (x % 8));
        const unsigned ink = fpc_c001_pattern_ink(x, y);
        if (ink == 1) bw[off] &= (uint8_t)~mask;
        if (ink == 2) red[off] |= mask;
    }
    fb_t fb = {.width=800,.height=480,.row_bytes=100,.plane_bytes=48000,
               .black=bw,.red=red};
    reset_fake(panel);
    assert(epd_width() == 800 && epd_height() == 480 && epd_plane_bytes() == 48000);
    assert(epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    assert(!epd_refresh_mode_supported(EPD_REFRESH_FAST) && !epd_refresh_mode_supported(EPD_REFRESH_PARTIAL));
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel, &profile));
    assert(!strcmp(profile.id, "coverage-three-v1") && !strcmp(profile.color_type, "bwr"));
    wire_capture = actual; wire_capacity = wire_bytes;
    refresh_duration_ms = 45000; /* Do not inherit 12s or ID29's 35s timeout. */
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    fpc_c001_assert_planes(actual, bw, red);
    for (int y = 0; y < 480; ++y) for (int x = 0; x < 800; ++x) {
        const size_t off = (size_t)y * 100 + x / 8;
        const uint8_t mask = (uint8_t)(0x80u >> (x % 8));
        const unsigned ink = (actual[pb + off] & mask) ? 2 :
                             (actual[off] & mask) ? 0 : 1;
        assert(ink == fpc_c001_pattern_ink(x, y));
    }
    assert(complete_count == 1 && refreshes == 1 && !s_panel_seq_done && !alloc_count);
    assert(now_ms >= 45000);
    const uint8_t commands[] = {0x01,0x06,0x04,0x00,0x61,0x15,0x50,0x60,
                                0x10,0x13,0x12,0x02,0x07};
    assert(command_count == sizeof(commands) && !memcmp(command_trace, commands, sizeof(commands)));
    const uint8_t power[] = {7,7,0x3F,0x3F}, boost[] = {0x17,0x17,0x28,0x17};
    const uint8_t resolution[] = {3,0x20,1,0xE0};
    assert(first_data_count[0x01] == 4 && !memcmp(first_data_by_cmd[0x01], power, 4));
    assert(first_data_count[0x06] == 4 && !memcmp(first_data_by_cmd[0x06], boost, 4));
    assert(first_data_count[0x00] == 1 && first_data_by_cmd[0x00][0] == 0x0F);
    assert(first_data_count[0x61] == 4 && !memcmp(first_data_by_cmd[0x61], resolution, 4));
    assert(first_data_by_cmd[0x15][0] == 0 && first_data_by_cmd[0x60][0] == 0x22);
    assert(first_data_count[0x50] == 2 && first_data_by_cmd[0x50][0] == 0x11 && first_data_by_cmd[0x50][1] == 7);
    assert(first_data_count[0x07] == 1 && first_data_by_cmd[0x07][0] == 0xA5);
    assert(reset_trace_count >= 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 5);
    const int transfers = spi_calls, gpio_transfers = gpio_calls, allocation_attempts = alloc_calls;
    const int first_resets = resets;
    wire_length = 0;
    assert(epd_display_from_buffer(&fb) == ESP_OK && resets > first_resets);
    assert(wire_length == wire_bytes && !memcmp(actual, bw, pb) && !memcmp(actual + pb, red, pb));
    assert(!s_panel_seq_done && complete_count == 2 && !alloc_count);

    /* Reference clear encodings plus R priority when both planes contain ink. */
    const uint8_t black_values[] = {0xFF,0x00,0xFF,0x00};
    const uint8_t red_values[] = {0x00,0x00,0xFF,0xFF};
    for (int ink = 0; ink < 4; ++ink) {
        memset(bw, black_values[ink], pb); memset(red, red_values[ink], pb);
        reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
        assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
        fpc_c001_assert_planes(actual, bw, red);
        assert(refreshes == 1 && !s_panel_seq_done && !alloc_count);
        reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
        assert(panel_fill_bw_red(black_values[ink], red_values[ink], (int)pb) == ESP_OK);
        fpc_c001_assert_planes(actual, bw, red);
        assert(refreshes == 1 && !s_panel_seq_done && !alloc_count);
    }
    for (size_t i = 0; i < pb; ++i) { bw[i]=(uint8_t)(i*37u+i/100u);red[i]=(uint8_t)(i*13u+7u); }
    fb.red = NULL;
    reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    fpc_c001_assert_planes(actual, bw, NULL);
    fb.red = red;

    const char *path = "epd-fpc-c001.raw";
    for (int color = 0; color < 2; ++color) {
        FILE *file = fopen(path, "wb"); assert(file);
        assert(fwrite(bw, 1, pb, file) == pb);
        if (color) assert(fwrite(red, 1, pb, file) == pb);
        assert(!fclose(file));
        reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
        assert(epd_display_from_file(path) == ESP_OK);
        fpc_c001_assert_planes(actual, bw, color ? red : NULL);
        assert(complete_count == 1 && !s_panel_seq_done && !alloc_count);
    }
    assert(!remove(path));

    for (int fault = 1; fault <= transfers; ++fault) {
        reset_fake(panel); fail_spi_at = fault;
        assert_failed(epd_display_from_buffer(&fb), SPI_FAULT); assert(!alloc_count);
    }
    for (int fault = 1; fault <= gpio_transfers; ++fault) {
        reset_fake(panel); fail_gpio_at = fault;
        assert_failed(epd_display_from_buffer(&fb), GPIO_FAULT); assert(!alloc_count);
    }
    for (int fault = 1; fault <= allocation_attempts; ++fault) {
        reset_fake(panel); fail_alloc_at = fault;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM); assert(!alloc_count);
    }
    reset_fake(panel); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!data_bytes_by_cmd[0x10] && !data_bytes_by_cmd[0x13]);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(now_ms >= 120000 && !first_data_count[0x07] && !alloc_count);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07]);
    reset_fake(panel); stuck_on_poweroff = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07]);

    reset_fake(panel); fb_t wrong = fb; wrong.width = 648;
    assert(epd_display_from_buffer(&wrong) == ESP_ERR_INVALID_SIZE);
    assert(!spi_calls && !gpio_calls && !complete_count && !alloc_count);
    reset_fake(panel); fb_t *cancelled = fb_create(); assert(cancelled);
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(cancelled, EPD_REFRESH_FULL, current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!spi_calls && !gpio_calls && !complete_count && !alloc_count && !mutex_depth);

    reset_fake(EPD_PANEL_42_BWR);
    assert(epd_stage_panel_config_with_driver(panel, 1, NULL) == ESP_OK);
    assert(s_panel == EPD_PANEL_42_BWR && saved_record.panel == panel && !spi_calls && !gpio_calls);
    epd_load_panel_from_nvs();
    assert(s_panel == panel && epd_busy_idle_level() == 1);
    assert(epd_init() == ESP_OK && !refreshes && !data_bytes_by_cmd[0x10]);
    for (int idle = 0; idle <= 1; ++idle) {
        reset_fake(panel); saved_panel = panel; saved_idle = idle;
        epd_load_panel_from_nvs();
        assert(s_panel == panel && epd_busy_idle_level() == idle && !nvs_writes);
    }
    reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
    assert(epd_display_from_buffer(&fb) == ESP_OK && !alloc_count);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 5);
    assert(rtos_block_calls && max_rom_since_block_us <= 25000);
    free(actual); free(red); free(bw);
    puts("ID63 FPC-C001 candidate: BWR planes/polarity, endpoints, memory/file/fill, normal-only sequence, wake/reset, all SPI/GPIO/OOM and BUSY faults passed; physical identity unverified");
}
