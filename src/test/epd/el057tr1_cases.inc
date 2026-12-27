static void el057tr1_expected(uint8_t *dst, const uint8_t *bw, const uint8_t *red)
{
    for (int y = 0; y < 448; ++y) for (int x = 0; x < 600; x += 2) {
        uint8_t byte = 0;
        for (int k = 0; k < 2; ++k) {
            int pixel = x + k, off = y * 75 + pixel / 8;
            uint8_t bit = 0x80u >> (pixel % 8);
            uint8_t ink = red && (red[off] & bit) ? 4 : (bw[off] & bit) ? 3 : 0;
            byte = (uint8_t)((byte << 4) | ink);
        }
        dst[y * 300 + x / 2] = byte;
    }
}

static void test_el057tr1_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_EL057TR1_BWR;
    const size_t pb = 33600, bytes = 134400;
    uint8_t *bw = malloc(pb), *red = calloc(pb, 1);
    uint8_t *expected = malloc(bytes), *actual = malloc(bytes);
    assert(bw && red && expected && actual);
    memset(bw, 0xFF, pb);
    bw[0] = 0x7E; red[0] = 0x40; red[74] = 0x01;
    bw[75] = 0x7F; bw[pb - 1] = 0xFE;
    fb_t fb = {.width=600,.height=448,.row_bytes=75,.plane_bytes=33600,.black=bw,.red=red};
    el057tr1_expected(expected, bw, red);
    assert(expected[0] == 0x04 && expected[299] == 0x34 && expected[300] == 0x03 && expected[bytes-1] == 0x30);

    reset_fake(panel);
    assert(epd_width() == 600 && epd_height() == 448 && epd_plane_bytes() == 33600);
    assert(epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    epd_image_profile_t p;
    assert(epd_panel_image_profile(panel, &p) && !strcmp(p.id, "coverage-three-v1") && !strcmp(p.color_type, "bwr"));
    wire_capture = actual; wire_capacity = bytes;
    refresh_duration_ms = 35000;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    assert(complete_count == 1 && !s_panel_seq_done && !alloc_count && now_ms >= 35000 && now_ms < 50000);
    assert(wire_length == bytes && !memcmp(actual, expected, bytes));
    const uint8_t commands[] = {0x01,0x00,0x06,0x30,0x41,0x50,0x60,0x61,0x82,0xE5,0x04,0x10,0x11,0x12,0x02,0x07};
    assert(command_count == sizeof(commands) && !memcmp(command_trace, commands, sizeof(commands)));
    const uint8_t resolution[] = {0x02,0x58,0x01,0xC0}, booster[] = {0xC7,0xCC,0x28};
    assert(!memcmp(first_data_by_cmd[0x61],resolution,sizeof(resolution)));
    assert(!memcmp(first_data_by_cmd[0x06],booster,sizeof(booster)));
    assert(first_data_count[0x01] == 2 && first_data_by_cmd[0x01][0] == 0x37);
    assert(first_data_count[0x00] == 2 && first_data_by_cmd[0x00][0] == 0xCF && first_data_by_cmd[0x00][1] == 0x08);
    assert(first_data_by_cmd[0x30][0] == 0x3C && first_data_by_cmd[0x50][0] == 0x77);
    assert(first_data_by_cmd[0x82][0] == 0x28 && first_data_by_cmd[0xE5][0] == 0x03);
    assert(first_data_count[0x12] == 0 && first_data_by_cmd[0x07][0] == 0xA5);
    const int transfers = spi_calls, before = resets;
    wire_length = 0;
    assert(epd_display_from_buffer(&fb) == ESP_OK && resets > before && !s_panel_seq_done);
    assert(wire_length == bytes && !memcmp(actual,expected,bytes) && !alloc_count);

    const char *path = "epd-el057tr1-frame.raw";
    FILE *file = fopen(path,"wb"); assert(file);
    assert(fwrite(bw,1,pb,file) == pb && fwrite(red,1,pb,file) == pb && !fclose(file));
    reset_fake(panel); wire_capture = actual; wire_capacity = bytes;
    assert(epd_display_from_file(path) == ESP_OK && wire_length == bytes && !memcmp(actual,expected,bytes) && !alloc_count);
    file = fopen(path,"wb"); assert(file);
    assert(fwrite(bw,1,pb,file) == pb && !fclose(file));
    reset_fake(panel); wire_capture = actual; wire_capacity = bytes;
    el057tr1_expected(expected,bw,NULL);
    assert(epd_display_from_file(path) == ESP_OK && wire_length == bytes && !memcmp(actual,expected,bytes) && !alloc_count);
    assert(!remove(path));

    const int faults[] = {1,2,transfers/2,transfers-2,transfers};
    for (size_t i = 0; i < sizeof(faults)/sizeof(faults[0]); ++i) {
        reset_fake(panel); fail_spi_at = faults[i];
        assert_failed(epd_display_from_buffer(&fb),SPI_FAULT);
        assert(!alloc_count);
    }
    reset_fake(panel); fail_gpio_at = 1;
    assert_failed(epd_display_from_buffer(&fb),GPIO_FAULT);
    reset_fake(panel); fail_alloc_at = 1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_NO_MEM);
    assert(!alloc_count);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(now_ms >= 90000 && !first_data_count[0x07] && !alloc_count);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07] && !alloc_count);
    reset_fake(panel); stuck_on_poweroff = 1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07] && !alloc_count);
    reset_fake(panel); fb_t *cancelled = fb_create(); assert(cancelled);
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(cancelled,EPD_REFRESH_FULL,current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!spi_calls && !gpio_calls && !alloc_count && !mutex_depth && !complete_count);
    reset_fake(panel); saved_panel = panel; saved_idle = 0;
    epd_load_panel_from_nvs();
    assert(epd_get_panel() == panel && epd_busy_idle_level() == 0 && !nvs_writes);
    free(actual); free(expected); free(red); free(bw);
    puts("ID56: reference frame, raw-file parity, sleep/reinit, 35s refresh, BUSY/SPI/allocation/epoch failure checks passed");
}
