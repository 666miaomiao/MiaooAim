/* Differential payload oracle: independent pixel transition truth table.
 * An unchanged pixel emits hold=0, white->black emits 1, black->white emits F.
 * These are the accepted sample codes; software tests do not measure residual ghosting. */
static void el057td1_delta_expected(uint8_t *out, const uint8_t *old_bw,
                                   const uint8_t *new_bw)
{
    for (size_t p = 0; p < 600u * 448u; p += 2) {
        uint8_t value = 0;
        for (size_t k = 0; k < 2; ++k) {
            const size_t pixel = p + k;
            const uint8_t mask = (uint8_t)(0x80u >> (pixel % 8));
            const bool old_white = (old_bw[pixel / 8] & mask) != 0;
            const bool new_white = (new_bw[pixel / 8] & mask) != 0;
            const uint8_t code = old_white == new_white ? 0 : new_white ? 15 : 1;
            value = (uint8_t)((value << 4) | code);
        }
        out[p / 2] = value;
    }
}

static void el057td1_delta_begin(const fb_t *fb)
{
    reset_fake(EPD_PANEL_EL057TD1_BW);
    assert(!spi_calls && !gpio_calls && !nvs_writes && !s_previous_bw_valid);
    assert(epd_refresh_capabilities() == (EPD_REFRESH_CAP_FULL | EPD_REFRESH_CAP_PARTIAL_BW));
    assert(epd_refresh_mode_supported(EPD_REFRESH_PARTIAL));
    assert(!epd_refresh_mode_supported(EPD_REFRESH_FAST));
    assert(epd_display_from_buffer_mode(fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == 3 && s_previous_bw_valid && s_previous_bw);
    assert(s_previous_bw_bytes == 33600 && !memcmp(s_previous_bw, fb->black, 33600));
    assert(s_experimental_refresh_count == 0 && alloc_count == 1);
}

static void test_el057td1_delta_pixels(void)
{
    const size_t pb = 33600, frame = 134400;
    uint8_t *old = malloc(pb), *target = malloc(pb), *expected = malloc(frame);
    uint8_t *actual = malloc(frame * 3);
    assert(old && target && expected && actual);
    memset(old, 0xFF, pb);
    /* Four old pairs x four new pairs = all sixteen two-pixel transitions. */
    for (unsigned pair = 0; pair < 4; ++pair) old[pair] = (uint8_t)(pair * 0x55u);
    memcpy(target, old, pb);
    for (unsigned pair = 0; pair < 4; ++pair) target[pair] = 0x1B;
    fb_t fb = {.width=600,.height=448,.row_bytes=75,.plane_bytes=33600,.black=old};
    el057td1_delta_begin(&fb);
    fb.black = target;
    el057td1_delta_expected(expected, old, target);
    const uint8_t transition_pairs[] = {
        0x00,0x0F,0xF0,0xFF,0x01,0x00,0xF1,0xF0,
        0x10,0x1F,0x00,0x0F,0x11,0x10,0x01,0x00
    };
    assert(!memcmp(expected, transition_pairs, sizeof(transition_pairs)));
    wire_capture = actual; wire_capacity = frame * 3; wire_length = 0;
    el057_shadow_before_ack = old;
    const int before = refreshes, old_resets = resets;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    el057_shadow_before_ack = NULL;
    assert(refreshes == before + 1 && wire_length == frame && !memcmp(actual, expected, frame));
    assert(el057_frame_cdi[el057_frame_count - 1] == 0x77);
    assert(el057_frame_pll[el057_frame_count - 1] == 0x27);
    assert(resets == old_resets && s_experimental_refresh_count == 1);
    assert(s_previous_bw_valid && !memcmp(s_previous_bw, target, pb) && alloc_count == 1);
    assert(!el057td1_command_count(0x12) && !el057td1_command_count(0x02) && !el057td1_command_count(0x07));

    /* Identical targets must not allocate, send a frame, or count as refresh. */
    const int no_spi = spi_calls, no_gpio = gpio_calls, no_alloc = alloc_calls, no_complete = complete_count;
    wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(!wire_length && spi_calls == no_spi && gpio_calls == no_gpio && alloc_calls == no_alloc);
    assert(complete_count == no_complete && s_experimental_refresh_count == 1);

    /* Eight actual deltas are allowed; unchanged ticks at the limit stay no-op. */
    for (unsigned i = 1; i < 8; ++i) {
        memcpy(old, target, pb); target[40 + i] ^= 0x80;
        el057td1_delta_expected(expected, old, target);
        wire_length = 0; el057_shadow_before_ack = old;
        assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
        el057_shadow_before_ack = NULL;
        assert(wire_length == frame && !memcmp(actual, expected, frame));
        assert(s_experimental_refresh_count == i + 1);
    }
    const int limit_spi = spi_calls, limit_alloc = alloc_calls, limit_complete = complete_count;
    wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(spi_calls == limit_spi && alloc_calls == limit_alloc && complete_count == limit_complete);
    assert(s_experimental_refresh_count == 8 && !wire_length);
    target[90] ^= 0x01;
    const int maintenance_before = refreshes;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == maintenance_before + 3 && wire_length == frame * 3);
    assert(s_experimental_refresh_count == 0 && !memcmp(s_previous_bw, target, pb));

    /* Explicit full requests still clean, even when the target is unchanged. */
    const int full_before = refreshes;
    wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FULL) == ESP_OK);
    assert(refreshes == full_before + 3 && wire_length == frame * 3);
    assert(s_previous_bw_valid && !memcmp(s_previous_bw, target, pb) && !nvs_writes);
    previous_bw_release(); assert(!alloc_count);
    free(actual); free(expected); free(target); free(old);
    puts("ID62 delta: all sixteen pair transitions, eraser/hold, no-op and 8-update maintenance passed");
}

static void test_el057td1_delta_fallbacks(void)
{
    const size_t pb = 33600, frame = 134400;
    uint8_t *bw = malloc(pb), *actual = malloc(frame * 3);
    assert(bw && actual); memset(bw, 0xFF, pb);
    fb_t fb = {.width=600,.height=448,.row_bytes=75,.plane_bytes=33600,.black=bw};
    reset_fake(EPD_PANEL_42_BWR);
    assert(!epd_refresh_mode_supported(EPD_REFRESH_PARTIAL));
    reset_fake(EPD_PANEL_EL057TD1_BW); s_epd_ready = false;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_ERR_INVALID_STATE);
    s_epd_ready = true;
    assert(!spi_calls && !gpio_calls && !nvs_writes);

    el057td1_delta_begin(&fb);
    wire_capture = actual; wire_capacity = frame * 3; wire_length = 0;
    memset(bw, 0, 8400); /* Exactly one quarter: 67,200 changed pixels. */
    int before = refreshes;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == before + 1 && wire_length == frame);
    for (size_t i = 0; i < 8401; ++i) bw[i] ^= 0xFF;
    before = refreshes; wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == before + 3 && wire_length == frame * 3 && !s_experimental_refresh_count);
    assert(!memcmp(s_previous_bw, bw, pb));

    s_panel_seq_done = false; bw[12000] ^= 0x80;
    before = refreshes; const int old_resets = resets; wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == before + 3 && resets > old_resets && wire_length == frame * 3);
    assert(s_previous_bw_valid && !memcmp(s_previous_bw, bw, pb));
    bw[12001] ^= 0x40; before = refreshes; wire_length = 0;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
    assert(refreshes == before + 3 && wire_length == frame * 3 && !s_experimental_refresh_count);

    /* A completed full display may survive cache OOM, but cannot use a delta. */
    reset_fake(EPD_PANEL_EL057TD1_BW);
    fail_alloc_from = 2; /* DMA chunk succeeds; both shadow allocation attempts fail. */
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == 3 && !s_previous_bw_valid && !s_previous_bw && !alloc_count);
    fail_alloc_from = 0; bw[12002] ^= 1; before = refreshes;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == before + 3 && s_previous_bw_valid && !memcmp(s_previous_bw, bw, pb));

    /* Files and explicit fill/clear must publish the actual displayed baseline. */
    const char *path = "epd-el057td1-delta.raw";
    for (size_t i = 0; i < pb; ++i) bw[i] = (uint8_t)(i * 13u + i / 75u);
    FILE *file = fopen(path, "wb"); assert(file);
    assert(fwrite(bw, 1, pb, file) == pb && !fclose(file));
    assert(epd_display_from_file(path) == ESP_OK);
    assert(s_previous_bw_valid && !memcmp(s_previous_bw, bw, pb) && !s_experimental_refresh_count);
    assert(!remove(path));
    assert(panel_fill_bw_red(0xFF, 0, (int)pb) == ESP_OK);
    assert(s_previous_bw_valid);
    for (size_t i = 0; i < pb; ++i) assert(s_previous_bw[i] == 0xFF);
    memset(bw, 0xFF, pb); bw[100] = 0xFE;
    before = refreshes;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == before + 1 && !memcmp(s_previous_bw, bw, pb));

    assert(epd_set_panel(EPD_PANEL_HINK_E0583A51_BW) == ESP_OK);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    assert(!s_previous_bw && !alloc_count);
    assert(epd_set_panel(EPD_PANEL_EL057TD1_BW) == ESP_OK);
    assert(epd_refresh_capabilities() == (EPD_REFRESH_CAP_FULL | EPD_REFRESH_CAP_PARTIAL_BW));
    assert(!s_previous_bw_valid); before = refreshes;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == before + 3 && s_previous_bw_valid && !memcmp(s_previous_bw, bw, pb));
    previous_bw_release(); assert(!alloc_count);
    free(actual); free(bw);
    puts("ID62 delta: automatic boot capability, threshold, reset, cache OOM, file/fill and model-change fallback passed");
}

static void test_el057td1_delta_failures(void)
{
    const size_t pb = 33600;
    uint8_t *old = malloc(pb), *bw = malloc(pb);
    assert(old && bw); memset(old, 0xFF, pb); memcpy(bw, old, pb); bw[100] = 0x7F;
    fb_t base = {.width=600,.height=448,.row_bytes=75,.plane_bytes=33600,.black=old};
    fb_t next = base; next.black = bw;
    el057td1_delta_begin(&base);
    int start_spi = spi_calls;
    assert(epd_display_from_buffer_mode(&next, EPD_REFRESH_PARTIAL) == ESP_OK);
    const int delta_spi = spi_calls - start_spi;
    for (int fault = 1; fault <= delta_spi; ++fault) {
        el057td1_delta_begin(&base); complete_count = 0;
        const size_t frames_before = el057_frame_count;
        fail_spi_at = spi_calls + fault; el057_shadow_before_ack = old;
        assert_failed(epd_display_from_buffer_mode(&next, EPD_REFRESH_PARTIAL), SPI_FAULT);
        el057_shadow_before_ack = NULL;
        assert(!s_previous_bw_valid && !s_experimental_refresh_count);
        if (s_previous_bw) assert(!memcmp(s_previous_bw, old, pb));
        assert(el057_frame_count <= frames_before + 1 && alloc_count == (s_previous_bw != NULL));
        assert(el057_cs_level == 1);
    }
    el057td1_delta_begin(&base); complete_count = 0;
    el057_flg_value = 0; el057_shadow_before_ack = old;
    assert_failed(epd_display_from_buffer_mode(&next, EPD_REFRESH_PARTIAL), ESP_ERR_INVALID_RESPONSE);
    el057_shadow_before_ack = NULL;
    assert(el057_frame_count == 4 && !s_previous_bw_valid && !memcmp(s_previous_bw, old, pb));
    el057_flg_value = 0x1D; complete_count = 0;
    const int before = refreshes, old_resets = resets;
    assert(epd_display_from_buffer_mode(&next, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(refreshes == before + 3 && resets > old_resets && s_previous_bw_valid);
    assert(!memcmp(s_previous_bw, bw, pb) && !s_experimental_refresh_count);

    el057td1_delta_begin(&base); complete_count = 0;
    fail_alloc_at = alloc_calls + 1;
    const int oom_spi = spi_calls;
    assert_failed(epd_display_from_buffer_mode(&next, EPD_REFRESH_PARTIAL), ESP_ERR_NO_MEM);
    assert(spi_calls == oom_spi && !s_previous_bw_valid && !memcmp(s_previous_bw, old, pb));
    el057td1_delta_begin(&base); complete_count = 0;
    missing_on_refresh = refreshes + 1;
    assert_failed(epd_display_from_buffer_mode(&next, EPD_REFRESH_PARTIAL), ESP_ERR_TIMEOUT);
    assert(el057_frame_count == 4 && !s_previous_bw_valid && !memcmp(s_previous_bw, old, pb));
    el057td1_delta_begin(&base); complete_count = 0;
    stuck_on_refresh = refreshes + 1;
    assert_failed(epd_display_from_buffer_mode(&next, EPD_REFRESH_PARTIAL), ESP_ERR_TIMEOUT);
    assert(el057_frame_count == 4 && !s_previous_bw_valid && !memcmp(s_previous_bw, old, pb));

    el057td1_delta_begin(&base);
    const int stale_spi = spi_calls;
    assert(epd_display_fb_free_mode_epoch(NULL, EPD_REFRESH_PARTIAL, current_epoch) == ESP_ERR_INVALID_ARG);
    fb_t *stale = fb_create(); assert(stale); memcpy(stale->black, bw, pb);
    assert(epd_display_fb_free_mode_epoch(stale, EPD_REFRESH_PARTIAL, current_epoch - 1) == ESP_ERR_INVALID_STATE);
    assert(spi_calls == stale_spi && s_previous_bw_valid && !memcmp(s_previous_bw, old, pb));
    previous_bw_release(); assert(!alloc_count);
    free(bw); free(old);
    puts("ID62 delta: ACK-before-shadow commit, SPI/readback/OOM/BUSY rollback and stale epoch passed");
}
