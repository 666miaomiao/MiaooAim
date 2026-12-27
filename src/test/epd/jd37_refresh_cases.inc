/* Raw JD79668 2bpp coordinates. Check the actual transfers, not the card renderer. */
static unsigned jd37_card_pixel(const uint8_t *frame, unsigned x, unsigned y)
{
    return (frame[100 * y + x / 4] >> (6 - 2 * (x & 3))) & 3;
}

static void jd37_lab_setup(void)
{
    reset_fake(EPD_PANEL_REF_JD79668_42_BWRY);
    jd37_l04_stock = jd37_linear_lut_readback = true;
    refresh_duration_ms = 180;
}

static void jd37_lab_idle(void)
{
    assert(!alloc_count && !mutex_depth && !nvs_writes && !s_spi_jd37_read_transport);
    assert(!s_busy_request_epoch);
    assert(!s_panel_seq_done && epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    assert(!epd_refresh_mode_supported(EPD_REFRESH_FAST));
    assert(!epd_refresh_mode_supported(EPD_REFRESH_PARTIAL));
}

static void jd37_lab_success(epd_jd37_trial_t mode, uint8_t *wire)
{
    static const uint8_t full[] = {0, 0, 1, 0x8f, 0, 0, 1, 0x2b, 1};
    static const uint8_t digit[] = {1, 8, 1, 0x57, 0, 96, 0, 203, 1};
    static const uint8_t pair[] = {0, 152, 1, 0x6f, 0, 96, 0, 203, 1};
    const bool tune = mode == EPD_JD37_BW_TUNE || mode == EPD_JD37_BW_KICK;
    const bool extended = tune || mode == EPD_JD37_BW_14 || mode == EPD_JD37_BW_20;
    const bool fast_window = mode == EPD_JD37_WINDOW_FAST;
    const bool window = extended || fast_window || mode == EPD_JD37_WINDOW || mode == EPD_JD37_BW_WINDOW;
    const bool bw = extended || mode == EPD_JD37_BW_FAST || mode == EPD_JD37_BW_WINDOW;
    const int passes = bw || window ? 2 : 1;
    epd_jd37_trial_result_t r;
    jd37_lab_setup();
    if (extended) refresh_duration_ms = 410;
    /* The fake applies the duration to both DRFs. The target must wait for
     * the whole factory waveform, well past the 2 s register-LUT limit. */
    if (fast_window) refresh_duration_ms = 9300;
    wire_capture = wire;
    wire_capacity = 30000u * passes;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_OK);
    assert(!strcmp(r.stage, "done") && r.refresh_complete && r.readback_matched == bw);
    assert((r.base_ms > 0) == (passes == 2) && r.refresh_ms >= (uint32_t)refresh_duration_ms);
    assert(r.update_ms >= r.refresh_ms && r.total_ms >= r.base_ms + r.update_ms);
    assert(r.x == (tune ? 152 : window ? 264 : 0) && r.y == (window ? 96 : 0));
    assert(r.w == (tune ? 216 : window ? 80 : 400) && r.h == (window ? 108 : 300));
    assert(refreshes == passes && jd37_dump_reads == 1 && jd37_reg_lut_reads == bw);
    assert(wire_length == wire_capacity && data_bytes_by_cmd[0x10] == wire_capacity);
    assert(first_data_count[0x30] == passes && first_data_count[0x00] == 2 * passes);
    assert(first_data_by_cmd[0x30][0] == (mode == EPD_JD37_COLOR_FAST ? 7 : 8));
    if (passes == 2) assert(first_data_by_cmd[0x30][1] == (bw ? 6 : fast_window ? 7 : 8));
    assert(!memcmp(first_data_by_cmd[0x00], bw ? "\x0f\x29\x0f\xa9" : "\x0f\x29\x0f\x29", 2 * passes));
    assert(!memcmp(jd37_drf_windows[0], full, sizeof(full)));
    assert(!memcmp(jd37_drf_windows[passes-1], tune ? pair : window ? digit : full, sizeof(full)));
    assert(data_bytes_by_cmd[0x20] == (bw ? 535u : 0u));
    if (extended) {
        const uint8_t *lut = mode == EPD_JD37_BW_KICK ? jd37_bw_kick_lut : jd37_bw_tune_lut;
        assert(!memcmp(jd37_lut_wire, lut, 535));
        assert(!memcmp(jd37_lut_wire, jd37_tone16_luts[5], 7)); /* L04 rails and 100 Hz. */
    } else if (bw) {
        /* Header, VCOM, pixel slots and power block must all be known L04 data. */
        const uint8_t *wk = jd37_tone16_luts[5], *kw = jd37_tone16_luts[7];
        assert(!memcmp(jd37_lut_wire, wk, 7 + 2 * 88));
        assert(!memcmp(jd37_lut_wire + 7 + 2 * 88, wk + 7 + 4 * 88, 88));
        assert(!memcmp(jd37_lut_wire + 7 + 3 * 88, kw + 7 + 4 * 88, 88));
        assert(!memcmp(jd37_lut_wire + 7 + 4 * 88, wk + 7 + 1 * 88, 88));
        assert(!memcmp(jd37_lut_wire + 7 + 5 * 88, wk + 7 + 5 * 88, 88));
    }
    /* Every pass writes the entire RAM first. PTL immediately before DRF
     * selects the update area, independently of the SRAM write cursor. */
    const uint8_t sequence[] = {0x04, 0x10, 0x12, 0x02, 0x20, 0xa1, 0x04, 0x10, 0x12, 0x02};
    size_t next = 0;
    for (size_t i = 0; i < command_count; ++i) {
        uint8_t cmd = command_trace[i];
        assert(cmd != 0x90 && cmd != 0x91 && cmd != 0xa2);
        if (cmd == 0x12) assert(i >= 2 && command_trace[i-1] == 0x83 && command_trace[i-2] == 0x10);
        if (!memchr(sequence, cmd, sizeof(sequence))) continue;
        if (next == 4 && !bw) next = 6;
        assert(next < sizeof(sequence) && cmd == sequence[next++]);
    }
    assert(next == (passes == 2 ? sizeof(sequence) : 4));
    if (fast_window) {
        assert(command_trace[command_count-2] == 0x12 && command_trace[command_count-1] == 0x02);
        assert(command_time_us[command_count-1] - command_time_us[command_count-2] >= 9300000);
        assert(r.refresh_ms <= 9500 && !busy_receipt.stage);
    }
    assert(atomic_load(&s_force_full_refresh_next));
    wire_capture = NULL;
    jd37_lab_idle();
}

static void jd37_lab_check_tuning(const uint8_t *stock, const uint8_t *fast, uint8_t *wire)
{
    /* The single-digit trials must retain the original reference and probes.
     * The long erase changes only K-to-W pixels from slot 2 to slot 3. */
    jd37_lab_success(EPD_JD37_BW_14, wire);
    assert(!memcmp(wire, fast, 60000));
    jd37_lab_success(EPD_JD37_BW_20, wire);
    assert(!memcmp(wire, fast, 30000));
    for (unsigned y = 0; y < 300; ++y) {
        for (unsigned x = 0; x < 400; ++x) {
            unsigned code = jd37_card_pixel(fast + 30000, x, y);
            assert(jd37_card_pixel(wire + 30000, x, y) == (code == 2 ? 3 : code));
        }
    }

    /* Use the two factory RAM images of the prior trial as the glyph oracle.
     * Their final digit is at x=272. Both protruding test bars lie outside
     * that 64x96 cell and must not be driven on the 322 -> 333 card. */
    jd37_lab_success(EPD_JD37_BW_TUNE, wire);
    assert(jd37_card_pixel(wire, 80, 48) == 3 && jd37_card_pixel(wire, 300, 48) == 2);
    for (unsigned y = 0; y < 300; ++y) {
        for (unsigned x = 0; x < 400; ++x) {
            unsigned code = 0;
            if (x >= 48 && x < 352 && (x - 48) % 120 < 64 && y >= 102 && y < 198) {
                unsigned column = (x - 48) / 120, src_x = 272 + (x - 48) % 120;
                unsigned after = jd37_card_pixel(stock + 30000, src_x, y);
                unsigned before = column ? jd37_card_pixel(stock, src_x, y) : after;
                assert(jd37_card_pixel(wire, x, y) == before);
                if (before != after) code = before ? 1 : column + 1;
            }
            assert(jd37_card_pixel(wire + 30000, x, y) == code);
        }
    }
}

static void jd37_lab_clock_auto(const uint8_t *factory)
{
    /* Bit 0 is 52->53. Only 55->56 (bit 3) and 57->58 (bit 5)
     * add black without removing any existing stroke. */
    const struct { unsigned bad_crc, bad_tail, mask; } cases[] = {
        {0, 0, 0x28}, {1, 0, 0x20}, {2, 0, 0x08}, {1, 2, 0}
    };
    uint8_t *wire = malloc(8 * 30000);
    assert(wire);
    epd_jd37_trial_result_t r;
    for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
        jd37_lab_setup();
        jd37_stock_band = 1 + i % 2;
        jd37_bad_stock_crc_at = cases[i].bad_crc;
        jd37_bad_stock_tail_at = cases[i].bad_tail;
        refresh_duration_ms = 1000;
        wire_capture = wire;
        wire_capacity = 8 * 30000;
        assert(epd_jd37_refresh_trial(EPD_JD37_CLOCK_AUTO, current_epoch, &r) == ESP_OK);
        wire_capture = NULL;
        assert(!strcmp(r.stage, "done") && r.completed_steps == 7 && r.refresh_complete);
        assert(r.ink_only_mask == cases[i].mask && wire_length == wire_capacity);
        assert(refreshes == 8 && jd37_dump_reads == 1 && jd37_stock_reads == 2);
        assert(data_bytes_by_cmd[0x02] == 8 && r.x == 264 && r.y == 96 && r.w == 80 && r.h == 108);
        unsigned tables = 0, powered = 0;
        /* A temperature fallback reconfigures PSR/PLL within the same
         * step. Check the effective settings at DRF, not the init count. */
        for (unsigned pass = 0; pass < 8; ++pass) {
            const bool ink = pass && (cases[i].mask & (1u << (pass - 1)));
            const uint8_t *src = factory + pass * 30000;
            const uint8_t *tx = wire + pass * 30000;
            if (pass) assert(r.step_ms[pass-1] >= 1000);
            assert(jd37_bytes_at_drf[pass] == (pass + 1) * 30000);
            assert(!memcmp(jd37_drf_windows[pass], pass ? "\x01\x08\x01\x57\x00\x60\x00\xcb\x01"
                                                      : "\x00\x00\x01\x8f\x00\x00\x01\x2b\x01", 9));
            assert(jd37_drf_pll[pass] == (ink ? 6 : pass ? 7 : 8));
            assert(jd37_drf_psr[pass] == (ink ? 0xa9 : 0x29) && jd37_drf_tune[pass] == ink);
            if (!ink) {
                assert(!memcmp(src, tx, 30000));
                continue;
            }
            ++tables;
            unsigned additions = 0;
            for (unsigned y = 0; y < 300; ++y) {
                for (unsigned x = 0; x < 400; ++x) {
                    unsigned before = jd37_card_pixel(src - 30000, x, y);
                    unsigned after = jd37_card_pixel(src, x, y);
                    if (before != after) {
                        assert(before == 1 && after == 0 && x >= 272 && x < 336 && y >= 102 && y < 198);
                        ++additions;
                    }
                    assert(jd37_card_pixel(tx, x, y) == (before != after));
                }
            }
            assert(additions > 0);
        }
        assert(data_bytes_by_cmd[0x20] == tables * 535 && (unsigned)jd37_reg_lut_reads == 2 + tables);
        /* Only the two eligible steps may probe stock. Only a successful
         * probe may proceed to write and verify R20 before power-on. */
        unsigned phase = 0;
        for (size_t n = 0; n < command_count; ++n) {
            uint8_t cmd = command_trace[n];
            if (cmd == 0x30 && !phase) phase = 1;
            if (cmd == 0xa1) {
                assert(phase == 1 || phase == 3);
                ++phase;
            } else if (cmd == 0x20) {
                assert(phase == 2);
                ++phase;
            } else if (cmd == 0x04) {
                assert(powered < 8);
                bool candidate = powered == 4 || powered == 6;
                assert(phase == (jd37_drf_tune[powered] ? 4u : candidate ? 2u : 1u));
                ++powered;
                phase = 0;
            }
        }
        assert(powered == 8 && phase == 0);
        jd37_lab_idle();
    }
    free(wire);

    /* An invalid custom-table readback must abort before PON rather
     * than taking the stock-temperature fallback or counting the step. */
    for (unsigned probe = 1; probe <= 2; ++probe) {
        jd37_lab_setup();
        jd37_stock_band = probe;
        refresh_duration_ms = 1000;
        jd37_bad_read_number = 2 * probe;
        unsigned completed = probe == 1 ? 3 : 5;
        assert(epd_jd37_refresh_trial(EPD_JD37_CLOCK_AUTO, current_epoch, &r) == ESP_ERR_INVALID_RESPONSE);
        assert(!strcmp(r.stage, "readback") && !r.refresh_complete && r.completed_steps == completed);
        assert(r.ink_only_mask == (probe == 1 ? 0u : 0x08u));
        for (unsigned n = 0; n < 7; ++n) assert((r.step_ms[n] != 0) == (n < completed));
        assert((unsigned)refreshes == completed + 1 && data_bytes_by_cmd[0x10] == (completed + 1) * 30000);
        assert(data_bytes_by_cmd[0x20] == probe * 535 && command_trace[command_count-1] == 0xa1);
        jd37_lab_idle();
        assert(jd37_retry_show(false) == ESP_OK && jd37_drf_pll[completed + 1] == 8);
        assert(!memcmp(last_83_window, jd37_drf_windows[0], 9));
    }
}

static void jd37_lab_clock_cycle(const uint8_t *reference)
{
    /* Sample the center of each segment, in A..G order. No part of the
     * calibration strokes may escape into an actual series of clock ticks. */
    static const unsigned xy[][2] = {
        {304, 106}, {330, 125}, {330, 172}, {304, 193}, {276, 172}, {276, 125}, {304, 150}
    };
    static const uint8_t digits[] = {0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    static const uint8_t digit_window[] = {1, 8, 1, 0x57, 0, 96, 0, 203, 1};
    epd_jd37_trial_result_t r;
    jd37_lab_setup();
    refresh_duration_ms = 9300;
    wire_capacity = 8 * 30000;
    wire_capture = malloc(wire_capacity);
    assert(wire_capture);
    assert(epd_jd37_refresh_trial(EPD_JD37_CLOCK_CYCLE, current_epoch, &r) == ESP_OK);
    assert(!strcmp(r.stage, "done") && r.completed_steps == 7 && r.refresh_complete && !r.readback_matched);
    assert(r.x == 264 && r.y == 96 && r.w == 80 && r.h == 108);
    assert(wire_length == wire_capacity && !memcmp(wire_capture, reference, 30000));
    assert(refreshes == 8 && data_bytes_by_cmd[0x02] == 8 && !data_bytes_by_cmd[0x20]);
    assert(jd37_dump_reads == 1 && !jd37_reg_lut_reads && first_data_count[0x30] == 8);
    assert(data_bytes_by_cmd[0x00] == 16 && first_data_count[0x00] == 16);
    assert(!memcmp(jd37_drf_windows[0], "\x00\x00\x01\x8f\x00\x00\x01\x2b\x01", 9));
    for (unsigned pass = 0; pass < 8; ++pass) {
        assert(jd37_bytes_at_drf[pass] == (pass + 1) * 30000);
        assert(!memcmp(first_data_by_cmd[0x00] + 2 * pass, "\x0f\x29", 2));
        assert(first_data_by_cmd[0x30][pass] == (pass ? 7 : 8));
        if (pass) {
            assert(!memcmp(jd37_drf_windows[pass], digit_window, sizeof(digit_window)));
            assert(r.step_ms[pass - 1] >= 9300);
        }
        const uint8_t *frame = wire_capture + pass * 30000;
        for (unsigned bit = 0; bit < 7; ++bit)
            assert(jd37_card_pixel(frame, xy[bit][0], xy[bit][1]) == !(digits[pass] & (1u << bit)));
        for (unsigned y = 0; y < 300; ++y) {
            if (y < 102 || y >= 198) assert(!memcmp(frame + 100*y, reference + 100*y, 100));
            else {
                assert(!memcmp(frame + 100*y, reference + 100*y, 68));
                assert(!memcmp(frame + 100*y + 84, reference + 100*y + 84, 16));
            }
        }
    }
    uint8_t *factory = wire_capture;
    wire_capture = NULL;
    jd37_lab_idle();
    jd37_lab_clock_auto(factory);
    free(factory);

    /* Fail 12:55 after a base and two completed updates. Reuse the result
     * populated by success to catch stale step counters and durations. */
    jd37_lab_setup();
    stuck_on_refresh = 4;
    assert(epd_jd37_refresh_trial(EPD_JD37_CLOCK_CYCLE, current_epoch, &r) == ESP_ERR_TIMEOUT);
    assert(!strcmp(r.stage, "refresh") && r.completed_steps == 2 && !r.refresh_complete);
    for (unsigned n = 0; n < 7; ++n) assert((r.step_ms[n] != 0) == (n < 2));
    assert(refreshes == 4 && data_bytes_by_cmd[0x10] == 120000 && data_bytes_by_cmd[0x02] == 3);
    assert(!jd37_reg_lut_reads && !data_bytes_by_cmd[0x20] && command_trace[command_count-1] == 0x12);
    jd37_lab_idle();
    busy_mode = BUSY_AUTO;
    assert(jd37_retry_show(false) == ESP_OK && refreshes == 5 && first_data_by_cmd[0x30][4] == 8);
    assert(!memcmp(last_83_window, jd37_drf_windows[0], 9));

    /* Never cut a running DRF short to meet the request deadline. After
     * three 90 s passes, finish POF and reject starting the next step. */
    jd37_lab_setup();
    refresh_duration_ms = 90000;
    assert(epd_jd37_refresh_trial(EPD_JD37_CLOCK_CYCLE, current_epoch, &r) == ESP_ERR_TIMEOUT);
    assert(!strcmp(r.stage, "budget") && r.completed_steps == 2 && !r.refresh_complete);
    assert(r.step_ms[0] >= 90000 && r.step_ms[1] >= 90000 && !r.step_ms[2]);
    assert(refreshes == 3 && data_bytes_by_cmd[0x02] == 3 && data_bytes_by_cmd[0x10] == 90000);
    assert(first_data_count[0x30] == 3 && command_trace[command_count-1] == 0x02 && !busy_receipt.stage);
    jd37_lab_idle();
}

static void jd37_lab_shape(const uint8_t *kick, uint8_t *wire)
{
    const epd_jd37_trial_t mode = EPD_JD37_BW_SHAPE;
    epd_jd37_trial_result_t r;
    for (unsigned band = 1; band <= 2; ++band) {
        jd37_lab_setup();
        jd37_stock_band = band;
        refresh_duration_ms = 2780; /* 333 frames at 120 Hz, rounded up to 10 ms. */
        wire_capacity = 60000;
        wire_capture = wire;
        assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_OK);
        wire_capture = NULL;
        assert(!strcmp(r.stage, "done") && r.completed_steps == 1 && r.refresh_complete && r.readback_matched);
        assert(r.refresh_ms >= 2780 && r.refresh_ms <= 2980 && r.step_ms[0] >= r.refresh_ms);
        assert(r.x == 152 && r.y == 96 && r.w == 216 && r.h == 108);
        assert(refreshes == 2 && jd37_dump_reads == 1 && jd37_stock_reads == 2 && jd37_reg_lut_reads == 3);
        assert(wire_length == 60000 && !memcmp(wire, kick, 60000));
        assert(jd37_bytes_at_drf[0] == 30000 && jd37_bytes_at_drf[1] == 60000);
        assert(!memcmp(jd37_drf_windows[0], "\x00\x00\x01\x8f\x00\x00\x01\x2b\x01", 9));
        assert(!memcmp(jd37_drf_windows[1], "\x00\x98\x01\x6f\x00\x60\x00\xcb\x01", 9));
        assert(first_data_count[0x30] == 2 && !memcmp(first_data_by_cmd[0x30], "\x08\x07", 2));
        assert(first_data_count[0x00] == 4 && !memcmp(first_data_by_cmd[0x00], "\x0f\x29\x0f\xa9", 4));
        assert(data_bytes_by_cmd[0x20] == 535 && !memcmp(jd37_lut_wire, jd37_bw_shape_lut, 535));
        /* Both stock checks must precede the matching PON. After R20 a
         * third A1 must verify the custom table before the second PON. */
        const uint8_t phases[] = {0x30,0xa1,0x04,0x10,0x12,0x02,0x30,0xa1,0x20,0xa1,0x04,0x10,0x12,0x02};
        size_t next = 0;
        for (size_t n = 0; n < command_count; ++n) {
            uint8_t cmd = command_trace[n];
            assert(cmd != 0x90 && cmd != 0x91 && cmd != 0xa2);
            if (memchr(phases, cmd, sizeof(phases))) assert(next < sizeof(phases) && cmd == phases[next++]);
        }
        assert(next == sizeof(phases));
        jd37_lab_idle();
    }

    /* Neither a new temperature band nor a malformed stock reply can
     * authorize a write, including when the initial check was successful. */
    for (unsigned probe = 1; probe <= 2; ++probe) {
        for (unsigned tail = 0; tail <= 1; ++tail) {
            jd37_lab_setup();
            jd37_stock_band = 1;
            if (tail) jd37_bad_stock_tail_at = probe;
            else jd37_bad_stock_crc_at = probe;
            assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_NOT_SUPPORTED);
            assert(!strcmp(r.stage, "stock-band") && !r.completed_steps && !r.refresh_complete);
            assert(jd37_stock_reads == probe && refreshes == (int)probe - 1 && !data_bytes_by_cmd[0x20]);
            assert(command_trace[command_count-1] == 0xa1 && !memchr(command_trace, 0x20, command_count));
            jd37_lab_idle();
        }
    }
    jd37_lab_setup();
    jd37_stock_band = 2;
    jd37_bad_lut_readback = true;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_INVALID_RESPONSE);
    assert(!strcmp(r.stage, "readback") && !r.readback_matched && !r.refresh_complete && !r.completed_steps);
    assert(jd37_stock_reads == 2 && jd37_reg_lut_reads == 3 && refreshes == 1);
    assert(command_trace[command_count-1] == 0xa1 && data_bytes_by_cmd[0x10] == 30000);
    jd37_lab_idle();
    jd37_lab_setup();
    jd37_stock_band = 1;
    missing_on_refresh = 2;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_TIMEOUT);
    assert(!strcmp(r.stage, "refresh") && !r.completed_steps && !r.refresh_complete && r.readback_matched);
    assert(busy_receipt_epoch == current_epoch && !busy_receipt.saw_busy && busy_receipt.duration_ms >= 800);
    assert(refreshes == 2 && data_bytes_by_cmd[0x02] == 1 && command_trace[command_count-1] == 0x12);
    jd37_lab_idle();
    jd37_lab_setup();
    jd37_stock_band = 1;
    refresh_duration_ms = 5100;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_INVALID_RESPONSE);
    assert(!strcmp(r.stage, "refresh-overrun") && !r.completed_steps && !r.refresh_complete && !r.step_ms[0]);
    assert(r.refresh_ms >= 5100 && data_bytes_by_cmd[0x02] == 2 && command_trace[command_count-1] == 0x02);
    assert(command_time_us[command_count-1] - command_time_us[command_count-2] >= 5100000);
    jd37_lab_idle();
    assert(jd37_retry_show(false) == ESP_OK && refreshes == 3 && first_data_by_cmd[0x30][2] == 8);
    assert(!memcmp(last_83_window, jd37_drf_windows[0], 9));
}

static void jd37_lab_check_cards(void)
{
    uint8_t *stock = malloc(60000), *fast = malloc(60000), *other = malloc(60000);
    assert(stock && fast && other);
    jd37_lab_success(EPD_JD37_WINDOW, stock);
    jd37_lab_success(EPD_JD37_WINDOW_FAST, other);
    assert(!memcmp(stock, other, 60000)); /* Identical 12:52 base and 12:53 target. */
    jd37_lab_clock_cycle(stock);
    jd37_lab_success(EPD_JD37_REF, other);
    assert(!memcmp(stock, other, 30000));
    jd37_lab_success(EPD_JD37_COLOR_FAST, other);
    assert(!memcmp(stock, other, 30000));
    jd37_lab_success(EPD_JD37_BW_FAST, fast);
    jd37_lab_success(EPD_JD37_BW_WINDOW, other);
    assert(!memcmp(fast, other, 60000) && !memcmp(stock, fast, 30000));
    const uint8_t *target = stock + 30000, *pulse = fast + 30000;
    assert(jd37_card_pixel(stock, 80, 48) == 3 && jd37_card_pixel(stock, 300, 48) == 2);
    assert(jd37_card_pixel(stock, 304, 150) == 0 && jd37_card_pixel(target, 304, 150) == 0);
    assert(jd37_card_pixel(pulse, 276, 172) == 2 && jd37_card_pixel(pulse, 330, 172) == 1);
    /* Both probes extend outside the window. A wrongly full refresh would
     * produce longer strokes even where the ordinary background is white. */
    for (unsigned y = 0; y < 300; ++y) {
        for (unsigned x = 0; x < 400; ++x) {
            unsigned before = jd37_card_pixel(stock, x, y), after = jd37_card_pixel(target, x, y);
            unsigned drive = jd37_card_pixel(pulse, x, y);
            bool marker = (x >= 298 && x < 310 && y >= 76 && y < 102) ||
                          (x >= 336 && x < 360 && y >= 144 && y < 156);
            if (marker) assert(before == 1 && after == 0);
            if (before != after) {
                assert(before < 2 && after < 2);
                assert(marker || (x >= 264 && x < 344 && y >= 96 && y < 204));
            }
            assert(drive == (before == after ? 0 : before ? 1 : 2));
        }
    }
    jd37_lab_check_tuning(stock, fast, other);
    jd37_lab_success(EPD_JD37_BW_KICK, fast);
    assert(!memcmp(fast, other, 60000)); /* Only the erase tracks change. */
    assert(!memcmp(jd37_bw_kick_lut, jd37_bw_tune_lut, 7 + 3 * 88));
    assert(!memcmp(jd37_bw_kick_lut + 7 + 3 * 88, jd37_bw_tune_lut + 7 + 4 * 88, 88));
    assert(memcmp(jd37_bw_kick_lut + 7 + 4 * 88, jd37_bw_tune_lut + 7 + 4 * 88, 88));
    assert(!memcmp(jd37_bw_kick_lut + 7 + 5 * 88, jd37_bw_tune_lut + 7 + 5 * 88, 88));
    jd37_lab_shape(fast, other);
    free(stock);
    free(fast);
    free(other);
}

static void test_jd37_refresh_trials(void)
{
    const epd_jd37_trial_t mode = EPD_JD37_BW_WINDOW;
    epd_jd37_trial_result_t r;
    jd37_lab_check_cards();
    reset_fake(34);
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_NOT_SUPPORTED && !spi_calls);
    jd37_lab_setup();
    assert(epd_jd37_refresh_trial(mode, current_epoch, NULL) == ESP_ERR_INVALID_ARG);
    assert(epd_jd37_refresh_trial((epd_jd37_trial_t)99, current_epoch, &r) == ESP_ERR_INVALID_ARG);
    s_busy_idle_level = 0;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_NOT_SUPPORTED && !spi_calls);
    jd37_lab_setup();
    change_epoch_on_take = true;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_INVALID_STATE && !spi_calls);
    jd37_lab_setup();
    fail_alloc_at = 1;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_NO_MEM && !spi_calls);
    for (int bad_rev = 0; bad_rev <= 1; ++bad_rev) {
        reset_fake(37); /* No L04 CRC patch. */
        jd37_rx_fault = bad_rev;
        assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_NOT_SUPPORTED);
        assert(!refreshes && !jd37_lut_wire_bytes && !memchr(command_trace, 0x04, command_count));
        jd37_lab_idle();
    }
    const epd_jd37_trial_t readback_modes[] = {EPD_JD37_BW_KICK, EPD_JD37_BW_TUNE, EPD_JD37_BW_14, EPD_JD37_BW_20, mode};
    for (size_t i = 0; i < sizeof(readback_modes) / sizeof(*readback_modes); ++i) {
        jd37_lab_setup();
        jd37_bad_lut_readback = true;
        assert(epd_jd37_refresh_trial(readback_modes[i], current_epoch, &r) == ESP_ERR_INVALID_RESPONSE);
        assert(!strcmp(r.stage, "readback") && !r.readback_matched && !r.refresh_complete);
        assert(refreshes == 1 && command_trace[command_count-1] == 0xa1);
        assert(data_bytes_by_cmd[0x10] == 30000);
        jd37_lab_idle();
    }
    const int failures[] = {jd37_lut_data_spi_call, jd37_lut_read_spi_call};
    for (size_t i = 0; i < sizeof(failures) / sizeof(*failures); ++i) {
        jd37_lab_setup();
        fail_spi_at = failures[i];
        assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == SPI_FAULT);
        assert(spi_calls == fail_spi_at && refreshes == 1 && !r.readback_matched && !r.refresh_complete);
        jd37_lab_idle();
    }
    jd37_lab_setup();
    supersede_jd37_update = true;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_INVALID_STATE);
    assert(refreshes == 1 && !r.refresh_complete && data_bytes_by_cmd[0x10] < 60000);
    jd37_lab_idle();
    /* A long pulse must finish before POF. It is still an unsuccessful trial. */
    jd37_lab_setup();
    refresh_duration_ms = 3000;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_INVALID_RESPONSE);
    assert(!strcmp(r.stage, "refresh-overrun") && !r.refresh_complete && r.refresh_ms >= 3000);
    assert(refreshes == 2 && data_bytes_by_cmd[0x02] == 2);
    assert(command_trace[command_count-2] == 0x12 && command_trace[command_count-1] == 0x02);
    assert(command_time_us[command_count-1] - command_time_us[command_count-2] >= 3000000);
    assert(jd37_last_reset_low_us >= power_off_idle_us && power_off_idle_us > command_time_us[command_count-1]);
    jd37_lab_idle();
    /* Drop the final PTL byte (the last two commands each have one data byte).
     * A failed window must not trigger DRF using the old full-screen bounds. */
    const int window_fault = spi_calls - 4;
    jd37_lab_setup();
    fail_spi_at = window_fault;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == SPI_FAULT);
    assert(!strcmp(r.stage, "window") && refreshes == 1 && !r.refresh_complete);
    assert(spi_calls == fail_spi_at && command_trace[command_count-1] == 0x83 && last_83_count == 8);
    jd37_lab_idle();
    /* Exercise both passes of the short pulse trial and the second DRF
     * of the accelerated MTP window, which uses the factory BUSY path. */
    const struct { epd_jd37_trial_t trial; int pass; } timeouts[] = {
        {mode, 1}, {mode, 2}, {EPD_JD37_WINDOW_FAST, 2}
    };
    for (size_t i = 0; i < sizeof(timeouts) / sizeof(*timeouts); ++i) {
        const int pass = timeouts[i].pass;
        const bool fast_window = timeouts[i].trial == EPD_JD37_WINDOW_FAST;
        for (int stuck = 0; stuck <= 1; ++stuck) {
            jd37_lab_setup();
            if (stuck) stuck_on_refresh = pass;
            else missing_on_refresh = pass;
            assert(epd_jd37_refresh_trial(timeouts[i].trial, current_epoch, &r) == ESP_ERR_TIMEOUT);
            assert(!strcmp(r.stage, pass == 1 ? "base-refresh" : "refresh") && !r.refresh_complete);
            assert(refreshes == pass && command_trace[command_count-1] == 0x12);
            assert(jd37_reg_lut_reads == (fast_window ? 0 : pass - 1) && data_bytes_by_cmd[0x02] == (size_t)(pass-1));
            if (fast_window) {
                assert(!data_bytes_by_cmd[0x20] && !r.readback_matched);
                assert(busy_receipt_epoch == current_epoch && !strcmp(busy_receipt.stage, "refresh"));
                assert(busy_receipt.saw_busy == (stuck != 0));
                assert(busy_receipt.duration_ms >= (stuck ? EPD_JD796XX_BUSY_UPDATE_TIMEOUT_MS : 800));
            }
            jd37_lab_idle();
            /* Restore only the GPIO. The next ordinary job must initialize
             * the factory driver even when the previous R20 was loaded. */
            int resets_before = resets;
            busy_mode = BUSY_AUTO;
            assert(jd37_retry_show(false) == ESP_OK);
            assert(refreshes == pass + 1 && resets > resets_before);
            assert(first_data_by_cmd[0x30][pass] == 8 && !memcmp(last_83_window, jd37_drf_windows[0], 9));
        }
    }
    jd37_lab_setup();
    stuck_on_poweroff = 1;
    assert(epd_jd37_refresh_trial(mode, current_epoch, &r) == ESP_ERR_TIMEOUT);
    assert(!strcmp(r.stage, "base-power-off") && refreshes == 1 && !jd37_lut_wire_bytes);
    assert(command_trace[command_count-1] == 0x02 && !r.refresh_complete);
    jd37_lab_idle();
}
