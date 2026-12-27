/* Native800x480 Miaoyue wire oracle. Gate-scan byte stays02; the host sends
 * row479 first, and preserves the 100 source bytes inside every row. */
static void miaoyue_expected_plane(uint8_t *out, const uint8_t *target)
{
    for (int y = 0; y < 480; ++y)
        for (int x = 0; x < 100; ++x)
            out[(size_t)y * 100 + x] = target[(size_t)(479 - y) * 100 + x];
}

static unsigned miaoyue_command_count(uint8_t command)
{
    unsigned count = 0;
    for (size_t i = 0; i < command_count; ++i) count += command_trace[i] == command;
    return count;
}

static void miaoyue_assert_update(const uint8_t *wire, const uint8_t *expected,
                                  size_t first_plane, int before_refresh, bool full)
{
    const unsigned banks = full ? 4 : 3;
    const unsigned pre_banks = full ? 2 : 1;
    const uint8_t commands_full[] = {0x24,0x26,0x24,0x26};
    const uint8_t commands_fast[] = {0x24,0x24,0x26};
    assert(wire_length == (size_t)banks * 48000 && miaoyue_plane_count == first_plane + banks);
    for (unsigned n = 0; n < banks; ++n) {
        assert(!memcmp(wire + (size_t)n * 48000, expected, 48000));
        assert(miaoyue_plane_sizes[first_plane + n] == 48000);
        assert(miaoyue_plane_commands[first_plane + n] == (full ? commands_full[n] : commands_fast[n]));
        assert(miaoyue_plane_refreshes[first_plane + n] == before_refresh + (n >= pre_banks));
    }
    assert(miaoyue_activation_count == (size_t)before_refresh + 1);
    assert(miaoyue_activation_controls[before_refresh] == (full ? 0xF7 : 0xFF));
    assert(miaoyue_activation_planes[before_refresh] == first_plane + pre_banks);
    assert(refreshes == before_refresh + 1 && s_miaoyue_ssd1677_baseline_valid);
    assert(s_panel_seq_done && !s_previous_bw && !alloc_count && !mutex_depth);
    assert(miaoyue_cs_level == 1 && !miaoyue_plane_pending && peak_dma_bytes <= 1000);
}

static void test_miaoyue_ssd1677_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_MIAOYUE_GDEY0426T82_BW;
    const size_t pb = 48000, capacity = pb * 4;
    uint8_t *target = malloc(pb), *expected = malloc(pb), *wire = malloc(capacity);
    assert(target && expected && wire);
    for (size_t i = 0; i < pb; ++i) target[i] = (uint8_t)(i * 37u + i / 100u);
    target[0] = 0x7F; target[99] = 0xFE;
    target[100] = 0x80; target[199] = 0x01;
    target[pb - 100] = 0x3F; target[pb - 1] = 0xFC;
    miaoyue_expected_plane(expected, target);
    assert(expected[0] == 0x3F && expected[99] == 0xFC &&
           expected[pb - 100] == 0x7F && expected[pb - 1] == 0xFE);
    fb_t fb = {.width=800,.height=480,.row_bytes=100,.plane_bytes=48000,.black=target};

    reset_fake(panel);
    assert(epd_width() == 800 && epd_height() == 480 && epd_plane_bytes() == 48000);
    assert(!epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 0);
    assert(epd_refresh_capabilities() == (EPD_REFRESH_CAP_FULL | EPD_REFRESH_CAP_FAST_BW | EPD_REFRESH_CAP_PARTIAL_BW));
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel, &profile) && !strcmp(profile.id,"mono-v1") && !strcmp(profile.color_type,"bw"));
    wire_capture = wire; wire_capacity = capacity;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    miaoyue_assert_update(wire, expected, 0, 0, true);
    assert(complete_count == 1 && miaoyue_command_count(0x20) == 1);
    assert(device_config.clock_speed_hz == 2000000 && device_config.spics_io_num == -1 && !device_config.flags);
    assert(device_config.mode == 0 && s_spi_miaoyue_transport && !s_spi_el057td1_transport);
    const uint8_t boost[] = {0xAE,0xC7,0xC3,0xC0,0x80};
    const uint8_t scan[] = {0xDF,0x01,0x02};
    const uint8_t xrange[] = {0,0,0x1F,3}, yrange[] = {0,0,0xDF,1};
    assert(first_data_by_cmd[0x18][0] == 0x80);
    assert(!memcmp(first_data_by_cmd[0x0C], boost, sizeof(boost)));
    assert(!memcmp(first_data_by_cmd[0x01], scan, sizeof(scan)));
    assert(first_data_by_cmd[0x11][0] == 0x03);
    assert(!memcmp(first_data_by_cmd[0x44], xrange, sizeof(xrange)));
    assert(!memcmp(first_data_by_cmd[0x45], yrange, sizeof(yrange)));
    assert(first_data_by_cmd[0x4E][0] == 0 && first_data_by_cmd[0x4E][1] == 0);
    assert(first_data_by_cmd[0x4F][0] == 0 && first_data_by_cmd[0x4F][1] == 0);
    assert(first_data_by_cmd[0x3C][0] == 0x01 && first_data_by_cmd[0x22][0] == 0xF7);
    assert(!miaoyue_command_count(0x32) && !miaoyue_command_count(0x46) &&
           !miaoyue_command_count(0x47) && !miaoyue_command_count(0x1A));
    assert(!miaoyue_command_count(0x10)); /* Do not deep-sleep between ordinary pages. */
    assert(reset_trace_count >= 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 10 && reset_times[2] - reset_times[1] >= 10);
    const int full_transfers = spi_calls, full_gpio = gpio_calls, allocation_attempts = alloc_calls;
    const int post_sync_fault = miaoyue_plane_first_spi[2];

    /* Caller-selected Fast/Partial both map to the source FF waveform. There
     * is no injected every-N-page policy in the adapter. */
    for (int page = 0; page < 12; ++page) {
        target[(size_t)page * 100 + 7] ^= (uint8_t)(0x80u >> (page % 8));
        miaoyue_expected_plane(expected, target);
        const int before = refreshes, old_resets = resets;
        const unsigned old_swreset = miaoyue_command_count(0x12);
        const size_t planes = miaoyue_plane_count;
        wire_length = 0;
        assert(epd_display_from_buffer_mode(&fb, page & 1 ? EPD_REFRESH_PARTIAL : EPD_REFRESH_FAST) == ESP_OK);
        miaoyue_assert_update(wire, expected, planes, before, false);
        assert(resets == old_resets + 1 && miaoyue_command_count(0x12) == old_swreset);
        assert(complete_count == before + 1);
    }
    const int before_full = refreshes; const size_t planes_full = miaoyue_plane_count;
    wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FULL) == ESP_OK);
    miaoyue_assert_update(wire, expected, planes_full, before_full, true);

    for (int black = 0; black < 2; ++black) {
        const uint8_t value = black ? 0 : 0xFF;
        memset(target, value, pb); memset(expected, value, pb);
        reset_fake(panel); wire_capture = wire; wire_capacity = capacity;
        assert(panel_fill_bw_red(value, (uint8_t)~value, (int)pb) == ESP_OK);
        miaoyue_assert_update(wire, expected, 0, 0, true);
    }
    for (size_t i = 0; i < pb; ++i) target[i] = (uint8_t)(i * 19u + i / 100u);
    miaoyue_expected_plane(expected, target);
    const char *path = "epd-miaoyue-ssd1677.raw";
    FILE *file = fopen(path,"wb"); assert(file);
    assert(fwrite(target,1,pb,file)==pb && !fclose(file));
    reset_fake(panel); wire_capture = wire; wire_capacity = capacity;
    assert(epd_display_from_file(path) == ESP_OK);
    miaoyue_assert_update(wire, expected, 0, 0, true);
    assert(complete_count == 1);
    reset_fake(panel); reject_psram = true; wire_capture = wire; wire_capacity = capacity;
    assert(epd_display_from_file(path) == ESP_OK);
    miaoyue_assert_update(wire, expected, 0, 0, true);
    assert(!remove(path));

    for (int fault = 1; fault <= full_transfers; ++fault) {
        reset_fake(panel); fail_spi_at = fault;
        assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
        assert(!s_miaoyue_ssd1677_baseline_valid && !alloc_count && miaoyue_cs_level == 1);
        assert(miaoyue_safe_cs_cleanup <= 1);
    }
    for (int fault = 1; fault <= full_gpio; ++fault) {
        reset_fake(panel); fail_gpio_at = fault;
        assert_failed(epd_display_from_buffer(&fb), GPIO_FAULT);
        assert(!s_miaoyue_ssd1677_baseline_valid && !alloc_count && miaoyue_cs_level == 1);
    }
    for (int fault = 1; fault <= allocation_attempts; ++fault) {
        reset_fake(panel); fail_alloc_at = fault;
        assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
        assert(!s_miaoyue_ssd1677_baseline_valid && !alloc_count && !refreshes);
    }
    /* If the glass changed but the controller's old-frame reseed fails, do
     * not report completion or use that uncertain baseline for another FF. */
    reset_fake(panel); fail_spi_at = post_sync_fault;
    assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
    assert(refreshes == 1 && !s_miaoyue_ssd1677_baseline_valid);
    fail_spi_at = 0; injected = calls_after_error = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
    assert(miaoyue_activation_controls[miaoyue_activation_count - 1] == 0xF7 && s_miaoyue_ssd1677_baseline_valid);

    reset_fake(panel); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!data_bytes_by_cmd[0x24] && !data_bytes_by_cmd[0x26] && !alloc_count);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(esp_timer_get_time() >= 30000000 && miaoyue_plane_count == 2 && !s_miaoyue_ssd1677_baseline_valid);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(miaoyue_plane_count == 2 && !s_miaoyue_ssd1677_baseline_valid);

    reset_fake(panel); assert(epd_display_from_buffer(&fb) == ESP_OK);
    const int full_before_fast = spi_calls;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
    const int fast_transfers = spi_calls - full_before_fast;
    for (int fault = 1; fault <= fast_transfers; ++fault) {
        reset_fake(panel); assert(epd_display_from_buffer(&fb) == ESP_OK);
        complete_count = 0; fail_spi_at = spi_calls + fault;
        assert_failed(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST), SPI_FAULT);
        assert(!s_miaoyue_ssd1677_baseline_valid && !alloc_count && miaoyue_cs_level == 1);
    }

    reset_fake(panel); assert(epd_display_from_buffer(&fb) == ESP_OK);
    s_miaoyue_ssd1677_baseline_valid = false;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(miaoyue_activation_controls[miaoyue_activation_count - 1] == 0xF7);
    s_panel_seq_done = false;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
    assert(miaoyue_activation_controls[miaoyue_activation_count - 1] == 0xF7);

    reset_fake(panel); fb_t wrong = fb; wrong.height = 448;
    assert(epd_display_from_buffer(&wrong) == ESP_ERR_INVALID_SIZE);
    assert(!spi_calls && !gpio_calls && !complete_count && !alloc_count);
    reset_fake(panel); fb_t *cancelled=fb_create(); assert(cancelled);
    change_epoch_on_take=true;
    assert(epd_display_fb_free_mode_epoch(cancelled,EPD_REFRESH_FULL,current_epoch)==ESP_ERR_INVALID_STATE);
    assert(!spi_calls && !gpio_calls && !complete_count && !alloc_count && !mutex_depth);

    reset_fake(EPD_PANEL_42_BWR);
    assert(epd_stage_panel_config_with_driver(panel,0,NULL)==ESP_OK);
    assert(s_panel==EPD_PANEL_42_BWR && saved_record.panel==panel && !spi_calls && !gpio_calls);
    epd_load_panel_from_nvs();assert(s_panel==panel && epd_busy_idle_level()==0);
    assert(epd_init()==ESP_OK && !refreshes && !s_miaoyue_ssd1677_baseline_valid);
    reset_fake(panel); fake_tick_ms=10;partial_tick_wakeup=true;
    assert(epd_display_from_buffer(&fb)==ESP_OK && !alloc_count);
    assert(reset_times[1]-reset_times[0]>=10 && reset_times[2]-reset_times[1]>=10);
    /* At100Hz each exact10ms minimum may finish against the microsecond
     * clock. Cold begin plus the first full preparation has eight such waits;
     * subsequent BUSY polling must still yield rather than spin indefinitely. */
    assert(rtos_block_calls && max_rom_since_block_us<=80000);
    /* Switching transports back restores hardware CS and does not inherit
     * native row inversion, Miaoyue FAST capability, or a Miaoyue old frame.
     * ID8 has its own independently implemented window PARTIAL capability. */
    assert(epd_set_panel(EPD_PANEL_WS_426_BW)==ESP_OK && !s_miaoyue_ssd1677_baseline_valid);
    assert(configure_spi_device()==ESP_OK && !s_spi_miaoyue_transport && device_config.spics_io_num==PIN_EPD_CS);
    assert(epd_refresh_capabilities()==(EPD_REFRESH_CAP_FULL|EPD_REFRESH_CAP_PARTIAL_BW));
    free(wire);free(expected);free(target);
    puts("ID64 Miaoyue SSD1677: row479->0, full F7/differential FF, continuous CS, controller baseline reseed, no host shadow, file/fill, faults and caller-controlled modes passed");
}

static void test_miaoyue_ssd1677_sleep(void)
{
    const epd_panel_t panel = EPD_PANEL_MIAOYUE_GDEY0426T82_BW;
    const epd_panel_t unaffected[] = {EPD_PANEL_42_BWR, EPD_PANEL_WS_426_BW,
                                    EPD_PANEL_EL057TD1_BW, EPD_PANEL_FPC_C001_75_BWR};
    for (size_t i = 0; i < sizeof(unaffected)/sizeof(unaffected[0]); ++i) {
        reset_fake(unaffected[i]);
        assert(epd_prepare_sleep() == ESP_OK);
        assert(!spi_calls && !gpio_calls && !alloc_count && !mutex_depth && !complete_count);
    }
    uint8_t *target = malloc(48000); assert(target); memset(target,0xA5,48000);
    fb_t fb = {.width=800,.height=480,.row_bytes=100,.plane_bytes=48000,.black=target};
    reset_fake(panel); s_epd_ready = false;
    assert(epd_prepare_sleep() == ESP_ERR_INVALID_STATE);
    assert(!spi_calls && !gpio_calls && !alloc_count && !mutex_depth);
    s_epd_ready = true; mutex_depth = 1;
    assert(epd_prepare_sleep() == ESP_ERR_INVALID_STATE);
    assert(mutex_depth == 1 && !spi_calls && !gpio_calls);
    mutex_depth = 0;
    assert(epd_prepare_sleep() == ESP_ERR_INVALID_STATE); /* Controller not initialized. */
    assert(!spi_calls && !gpio_calls && !alloc_count && !mutex_depth);

    reset_fake(panel);
    assert(epd_display_from_buffer(&fb) == ESP_OK && s_miaoyue_ssd1677_baseline_valid);
    const int before_spi = spi_calls, before_gpio = gpio_calls, before_alloc = alloc_calls;
    const int before_complete = complete_count, before_refresh = refreshes;
    const unsigned before_activate = miaoyue_command_count(0x20);
    const int64_t before_time = esp_timer_get_time();
    assert(epd_prepare_sleep() == ESP_OK);
    assert(miaoyue_command_count(0x10) == 1 && data_bytes_by_cmd[0x10] == 1 && first_data_by_cmd[0x10][0] == 1);
    assert(esp_timer_get_time() - before_time >= 100000);
    assert(miaoyue_command_count(0x20) == before_activate && refreshes == before_refresh);
    assert(complete_count == before_complete && alloc_calls == before_alloc && !alloc_count);
    assert(!s_panel_seq_done && !s_miaoyue_ssd1677_baseline_valid && atomic_load(&s_force_full_refresh_next));
    assert(!mutex_depth && miaoyue_cs_level == 1);
    const int sleep_spi = spi_calls - before_spi, sleep_gpio = gpio_calls - before_gpio;
    assert(sleep_spi == 2);
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_FAST) == ESP_OK);
    assert(miaoyue_activation_controls[miaoyue_activation_count - 1] == 0xF7);
    assert(s_miaoyue_ssd1677_baseline_valid && refreshes == before_refresh + 1);

    for (int fault = 1; fault <= sleep_spi; ++fault) {
        reset_fake(panel); assert(epd_display_from_buffer(&fb) == ESP_OK);
        complete_count = 0; fail_spi_at = spi_calls + fault;
        assert_failed(epd_prepare_sleep(),SPI_FAULT);
        assert(!s_miaoyue_ssd1677_baseline_valid && !alloc_count && miaoyue_cs_level == 1);
        assert(miaoyue_safe_cs_cleanup <= 1);
    }
    for (int fault = 1; fault <= sleep_gpio; ++fault) {
        reset_fake(panel); assert(epd_display_from_buffer(&fb) == ESP_OK);
        complete_count = 0; fail_gpio_at = gpio_calls + fault;
        assert_failed(epd_prepare_sleep(),GPIO_FAULT);
        assert(!s_miaoyue_ssd1677_baseline_valid && !alloc_count && miaoyue_cs_level == 1);
    }
    reset_fake(panel); assert(epd_display_from_buffer(&fb) == ESP_OK);
    const int stuck_spi = spi_calls; const int64_t stuck_start = esp_timer_get_time();
    complete_count = 0; busy_mode = BUSY_STUCK;
    assert_failed(epd_prepare_sleep(),ESP_ERR_TIMEOUT);
    assert(spi_calls == stuck_spi && !miaoyue_command_count(0x10));
    assert(esp_timer_get_time() - stuck_start >= 30000000);
    assert(!s_miaoyue_ssd1677_baseline_valid && !alloc_count);

    reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    const int64_t tick_start = esp_timer_get_time();
    assert(epd_prepare_sleep() == ESP_OK && esp_timer_get_time() - tick_start >= 100000);
    assert(!s_panel_seq_done && !s_miaoyue_ssd1677_baseline_valid && !alloc_count && !mutex_depth);
    free(target);
    puts("ID64 Miaoyue SSD1677: sleep10=01, minimum100ms, nextFAST->F7, no other-panel effects, guards and fault cleanup passed");
}
