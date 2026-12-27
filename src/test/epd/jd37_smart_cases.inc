/* Public clock tick and ordinary image paths on the same ID37 instance. */
static void j37_case_setup(bool enable)
{
    jd37_lab_setup();
    saved_panel = 37;
    saved_idle = 1;
    jd37_stock_band = 1;
    refresh_duration_ms = 1000;
    jd37_retry_probe();
    assert(epd_supports_jd37_tone16(37) && !epd_jd37_smart_enabled());
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    if (enable) assert(epd_set_jd37_smart(true) == ESP_OK && epd_jd37_smart_enabled());
}

static void j37_case_preferences(void)
{
    reset_fake(34);
    assert(epd_set_jd37_smart(true) == ESP_ERR_NOT_SUPPORTED && !nvs_writes);
    reset_fake(37);
    saved_panel = 37;
    saved_idle = 1;
    nvs_load_panel();
    assert(!epd_jd37_smart_enabled() && !nvs_writes);
    assert(epd_set_jd37_smart(true) == ESP_ERR_NOT_SUPPORTED && !nvs_writes); /* Unverified glass. */
    saved_jd37_smart = 2;
    nvs_load_panel();
    assert(!epd_jd37_smart_enabled()); /* Invalid preference is off. */

    j37_case_setup(false);
    s_epd_ready = false;
    assert(epd_set_jd37_smart(true) == ESP_ERR_NOT_SUPPORTED);
    s_epd_ready = true;
    s_busy_idle_level = 0;
    assert(epd_set_jd37_smart(true) == ESP_ERR_NOT_SUPPORTED);
    s_busy_idle_level = 1;
    saved_panel = 34;
    assert(epd_set_jd37_smart(true) == ESP_ERR_INVALID_STATE);
    saved_panel = 37;
    config_lock_error = ESP_FAIL;
    assert(epd_set_jd37_smart(true) == ESP_FAIL);
    config_lock_error = 0;
    nvs_error_read = ESP_FAIL;
    assert(epd_set_jd37_smart(true) == ESP_FAIL);
    nvs_error_read = 0;
    assert(!nvs_writes && !config_lock_depth && !epd_jd37_smart_enabled());
    atomic_store(&s_force_full_refresh_next, false);
    nvs_fail_write_at = 1;
    assert(epd_set_jd37_smart(true) == ESP_FAIL && !epd_jd37_smart_enabled());
    nvs_error_commit = ESP_FAIL;
    assert(epd_set_jd37_smart(true) == ESP_FAIL && !epd_jd37_smart_enabled());
    assert(saved_jd37_smart == -1 && !atomic_load(&s_force_full_refresh_next));
    nvs_error_commit = 0;
    assert(epd_set_jd37_smart(true) == ESP_OK && saved_jd37_smart == 1 && epd_jd37_smart_enabled());
    assert(atomic_exchange(&s_force_full_refresh_next, false));
    int writes = nvs_writes;
    assert(epd_set_jd37_smart(true) == ESP_OK && nvs_writes == writes);
    assert(!atomic_load(&s_force_full_refresh_next) && !saved_record_size);
    /* Both legacy panel keys and a modern config blob load the same separate preference. */
    atomic_store(&s_jd37_smart, false);
    nvs_load_panel();
    assert(epd_jd37_smart_enabled());
    saved_record = (epd_config_record_t){.version = 1, .panel = 37, .busy_idle = 1};
    saved_record_size = sizeof(saved_record);
    atomic_store(&s_jd37_smart, false);
    nvs_load_panel();
    assert(epd_jd37_smart_enabled());
    epd_config_record_t before = saved_record;
    nvs_error_commit = ESP_FAIL;
    assert(epd_set_jd37_smart(false) == ESP_FAIL && epd_jd37_smart_enabled() && saved_jd37_smart == 1);
    nvs_error_commit = 0;
    assert(epd_set_jd37_smart(false) == ESP_OK && !epd_jd37_smart_enabled() && saved_jd37_smart == 0);
    assert(atomic_load(&s_force_full_refresh_next) && !memcmp(&before, &saved_record, sizeof(before)));
    assert(saved_panel == 37 && saved_idle == 1 && !mutex_depth && !config_lock_depth);
}

/* Three planes in one owned allocation so the consuming API releases all
 * of them via the existing host framebuffer destructor. */
static fb_t *j37_case_frame(unsigned y, bool extra)
{
    fb_t *fb = fb_create();
    assert(fb);
    tracked_free(fb->black);
    fb->black = heap_caps_malloc(3u * fb->plane_bytes, MALLOC_CAP_8BIT);
    assert(fb->black);
    fb->red = fb->black + fb->plane_bytes;
    fb->yellow = fb->red + fb->plane_bytes;
    fb_clear(fb);
    fb->jd37_clock_x = 274;
    fb->jd37_clock_y = y;
    fb_fill_rect(fb, 24, 152, 20, 16, COLOR_RED);
    fb_fill_rect(fb, 370, 30, 12, 32, COLOR_YELLOW);
    fb_fill_rect(fb, 288, y + 2, 24, 6, COLOR_BLACK);
    if (extra) fb_fill_rect(fb, 274, y + 50, 7, 24, COLOR_BLACK);
    return fb;
}

static void j37_case_check_drf(int pass, unsigned pll, unsigned y)
{
    const uint8_t full[] = {0, 0, 1, 0x8f, 0, 0, 1, 0x2b, 1};
    const uint8_t digit[] = {1, 0x10, 1, 0x4b, 0, y ? y - 2 : 0, 0, y + 89, 1};
    assert(refreshes == pass + 1 && pass < JD37_TRACE_PASSES);
    assert(jd37_drf_pll[pass] == pll && jd37_drf_psr[pass] == (pll == 6 ? 0xa9 : 0x29));
    assert(jd37_drf_tune[pass] == (pll == 6));
    assert(!memcmp(jd37_drf_windows[pass], pll == 8 ? full : digit, 9));
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    assert(!mutex_depth && !config_lock_depth && !s_spi_jd37_read_transport);
}

static void j37_case_draw(fb_t *fb, epd_refresh_mode_t mode, unsigned pll)
{
    int pass = refreshes, writes = nvs_writes;
    unsigned y = fb->jd37_clock_y;
    size_t lut_bytes = data_bytes_by_cmd[0x20], bytes = data_bytes_by_cmd[0x10];
    assert(epd_display_fb_free_mode_epoch(fb, mode, current_epoch) == ESP_OK);
    j37_case_check_drf(pass, pll, y);
    assert(nvs_writes == writes && data_bytes_by_cmd[0x10] == bytes + 30000);
    assert(data_bytes_by_cmd[0x20] == lut_bytes + (pll == 6 ? 535 : 0));
}

static void j37_case_clock(unsigned y)
{
    j37_case_setup(true);
    uint8_t *wire = malloc(30000);
    assert(wire);
    j37_case_draw(j37_case_frame(y, false), EPD_REFRESH_FULL, 8);
    for (unsigned tick = 1; tick <= 8; ++tick) {
        bool extra = tick & 1;
        unsigned pll = tick == 8 ? 8 : extra ? 6 : 7;
        wire_capture = wire;
        wire_length = 0;
        wire_capacity = 30000;
        j37_case_draw(j37_case_frame(y, extra), EPD_REFRESH_CLOCK_TICK, pll);
        wire_capture = NULL;
        assert(wire_length == 30000);
        if (pll == 6) {
            for (unsigned row = 0; row < 300; ++row) {
                for (unsigned x = 0; x < 400; ++x) {
                    bool add = x >= 274 && x < 281 && row >= y + 50 && row < y + 74;
                    assert(jd37_card_pixel(wire, x, row) == add); /* Includes red/yellow holds. */
                }
            }
        } else {
            assert(jd37_card_pixel(wire, 274, y + 50) == 1 && jd37_card_pixel(wire, 288, y + 2) == 0);
            assert(jd37_card_pixel(wire, 24, 152) == 3 && jd37_card_pixel(wire, 370, 30) == 2);
        }
    }
    assert(jd37_dump_reads >= 8 && jd37_stock_reads == 7 && jd37_reg_lut_reads == 11);
    free(wire);
}

static void j37_case_images(void)
{
    const epd_refresh_mode_t modes[] = {EPD_REFRESH_FAST, EPD_REFRESH_PARTIAL};
    for (unsigned i = 0; i < 2; ++i) {
        for (unsigned file = 0; file < 2; ++file) {
            j37_case_setup(true);
            j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_FULL, 8);
            /* Identical to a valid clock tick except for the absent marker. */
            fb_t *image = j37_case_frame(43, true);
            image->jd37_clock_x = image->jd37_clock_y = 0;
            uint8_t *wire = wire_capture = malloc(30000);
            assert(wire);
            wire_capacity = 30000;
            if (file) {
                const char *path = "epd-jd37-smart-image.raw";
                FILE *f = fopen(path, "wbx");
                assert(f && fwrite(image->black, 1, 45000, f) == 45000 && !fclose(f));
                fb_destroy(image);
                esp_err_t result = epd_display_from_file_mode_epoch(path, modes[i], current_epoch);
                assert(!remove(path) && result == ESP_OK);
                j37_case_check_drf(1, 8, 43);
            } else j37_case_draw(image, modes[i], 8);
            wire_capture = NULL;
            assert(wire_length == 30000 && jd37_card_pixel(wire, 274, 93) == 0);
            assert(jd37_card_pixel(wire, 24, 152) == 3 && jd37_card_pixel(wire, 370, 30) == 2);
            free(wire);
            assert(!alloc_count && !jd37_reg_lut_reads && !data_bytes_by_cmd[0x20]);
            j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_CLOCK_TICK, 8);
        }
    }
    /* A native 16-tone photo keeps its original full-frame MTP pass
     * and ten register passes. It must not inherit the digit window. */
    j37_case_setup(true);
    j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_FULL, 8);
    assert(jd37_retry_show(true) == ESP_OK && refreshes == 12 && jd37_reg_lut_reads == 10);
    for (int pass = 1; pass < 12; ++pass)
        assert(!memcmp(jd37_drf_windows[pass], jd37_drf_windows[0], 9));
    assert(!alloc_count);
    j37_case_draw(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK, 8);
}

static void j37_case_ineligible(void)
{
    j37_case_setup(false);
    j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_FULL, 8);
    j37_case_draw(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK, 8);
    assert(!jd37_reg_lut_reads && !alloc_count);
    assert(epd_set_jd37_smart(true) == ESP_OK);
    j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_CLOCK_TICK, 8);
    j37_case_draw(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK, 6);
    assert(epd_set_jd37_smart(false) == ESP_OK);
    j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_CLOCK_TICK, 8);
    assert(!alloc_count);

    /* Even valid clock metadata cannot authorize a non-epoch request. */
    j37_case_setup(true);
    j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_FULL, 8);
    assert(epd_display_fb_free_mode(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK) == ESP_OK);
    j37_case_check_drf(1, 8, 43);
    assert(!alloc_count && !jd37_reg_lut_reads);
    j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_CLOCK_TICK, 8);
    epd_request_full_refresh_next();
    j37_case_draw(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK, 8);

    for (int variant = 0; variant < 7; ++variant) {
        j37_case_setup(true);
        fb_t *base = j37_case_frame(43, false);
        fb_t *tick = j37_case_frame(variant == 0 ? 18 : 43, true);
        switch (variant) {
        case 0: break; /* Different layout. */
        case 1: fb_pixel(tick, 29, 15, COLOR_BLACK); break; /* Battery. */
        case 2: fb_pixel(tick, 338, 94, COLOR_RED); break; /* Other content. */
        case 3: fb_pixel(tick, 300, 60, COLOR_YELLOW); break; /* New pigment in the window. */
        case 4: /* Even a static colored pixel in the padding disallows the window. */
            fb_pixel(base, 272, 41, COLOR_RED);
            fb_pixel(tick, 272, 41, COLOR_RED);
            break;
        case 5: fb_pixel(tick, 330, 64, COLOR_BLACK); break; /* In PTL but outside the 56px digit. */
        case 6: tick->jd37_clock_x = 0; break; /* Lost clock marker. */
        }
        j37_case_draw(base, EPD_REFRESH_FULL, 8);
        j37_case_draw(tick, EPD_REFRESH_CLOCK_TICK, 8);
        assert(!data_bytes_by_cmd[0x20]);
    }
}

static void j37_case_failures(void)
{
    /* Unknown stock data must select a full, dynamic factory refresh for
     * both add-only and erasing ticks. No command may load a foreign LUT. */
    for (int erase = 0; erase <= 1; ++erase) {
        j37_case_setup(true);
        j37_case_draw(j37_case_frame(18, erase), EPD_REFRESH_FULL, 8);
        jd37_bad_stock_crc_at = 1;
        j37_case_draw(j37_case_frame(18, !erase), EPD_REFRESH_CLOCK_TICK, 8);
        assert(jd37_stock_reads == 1 && !data_bytes_by_cmd[0x20]);
    }
    j37_case_setup(true);
    j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_FULL, 8);
    int before = spi_calls;
    assert(epd_display_fb_free_mode_epoch(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK,
                                         current_epoch + 1) == ESP_ERR_INVALID_STATE);
    assert(spi_calls == before && refreshes == 1);
    jd37_rx_fault = 1; /* A different REV on the next tick. */
    esp_err_t err = epd_display_fb_free_mode_epoch(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK, current_epoch);
    if (err == ESP_OK) j37_case_check_drf(1, 8, 43);
    else assert(err == ESP_ERR_NOT_SUPPORTED && refreshes == 1);
    assert(!data_bytes_by_cmd[0x20] && !jd37_stock_reads);

    for (unsigned fault = 0; fault < 3; ++fault) {
        j37_case_setup(true);
        j37_case_draw(j37_case_frame(43, false), EPD_REFRESH_FULL, 8);
        if (fault == 0) jd37_bad_lut_readback = true;
        if (fault == 1) missing_on_refresh = 2;
        if (fault == 2) stuck_on_refresh = 2;
        err = epd_display_fb_free_mode_epoch(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK, current_epoch);
        assert(err == (fault == 0 ? ESP_ERR_INVALID_RESPONSE : ESP_ERR_TIMEOUT));
        assert(refreshes == (fault == 0 ? 1 : 2));
        assert(command_trace[command_count-1] == (fault == 0 ? 0xa1 : 0x12));
        assert(!mutex_depth && !config_lock_depth && !s_spi_jd37_read_transport && !alloc_count);
        busy_mode = BUSY_AUTO;
        jd37_bad_lut_readback = false;
        missing_on_refresh = stuck_on_refresh = 0;
        j37_case_draw(j37_case_frame(43, true), EPD_REFRESH_CLOCK_TICK, 8);
    }
}

static void test_jd37_smart_clock(void)
{
    j37_case_preferences();
    j37_case_clock(43);
    j37_case_clock(18);
    j37_case_images();
    j37_case_ineligible();
    j37_case_failures();
    previous_bw_release();
    assert(!alloc_count && !mutex_depth && !config_lock_depth);
}
