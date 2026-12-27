/* Bounded optical experiments for 400x300 ID37 L04 only.
 * JD79668AA v1.0.4 §§8.2.7, 8.2.9, 8.2.11, 8.2.24. See docs/jd37-refresh-lab.md.
 * No external data, voltages, LUTs or persistent refresh capability. */

enum {
    JD37_X = 264, JD37_Y = 96, JD37_W = 80, JD37_H = 108,
    JD37_PAIR_X = 152, JD37_PAIR_W = 216,
};
_Static_assert(JD37_PAIR_X % 4 == 0 && JD37_PAIR_W % 4 == 0 &&
               JD37_PAIR_X + JD37_PAIR_W <= 400, "R83 comparison window");
_Static_assert(JD37_X % 4 == 0 && JD37_W % 4 == 0 && JD37_W >= 8 && JD37_H >= 2 &&
               JD37_X + JD37_W <= 400 && JD37_Y + JD37_H <= 300, "R83 pixel window");

/* Seven segments, bits A..G. The fourth digit 2 -> 3 removes the lower
 * left stroke and adds the lower right one, without moving the baseline. */
static bool jd37_digit_ink(unsigned x, unsigned y, unsigned segments)
{
    if (x >= 64 || y >= 96) return false;
    if (x >= 8 && x < 56) {
        if (y < 10 && (segments & 1)) return true;
        if (y >= 43 && y < 53 && (segments & 64)) return true;
        if (y >= 86 && (segments & 8)) return true;
    }
    if (y < 6 || y >= 90) return false;
    if (x < 10) return segments & (y < 48 ? 32 : 16);
    if (x >= 54) return segments & (y < 48 ? 2 : 4);
    return false;
}

/* Last digit only, 12:52 through 12:59. The cycle has no boundary probes. */
static const uint8_t jd37_minute_segments[] = {0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
static uint8_t jd37_trial_pixel(unsigned x, unsigned y, bool changed, bool comparison,
                                uint8_t minute)
{
    /* Factory RAM codes 00 black, 01 white, 10 yellow, 11 red.
     * The upper reference swatches and the lower comb must stay fixed. */
    if (y >= 32 && y < 68) {
        if (x >= 32 && x < 184) return 3;
        if (x >= 216 && x < 368) return 2;
    }
    if (y >= 232 && y < 268 && x >= 32 && x < 368) {
        if (x < 144) return 0;
        if (x < 256) return (x / 4) & 1;
        return x < 312 ? 2 : 3;
    }
    if (comparison) {
        /* Stock reference on the left. Compare two erase profiles on the
         * same sheet, without relying on exposure across different photos. */
        const unsigned pair = changed ? 0x4f : 0x5b;
        return !(jd37_digit_ink(x - 48, y - 102, 0x4f) ||
                 jd37_digit_ink(x - 168, y - 102, pair) ||
                 jd37_digit_ink(x - 288, y - 102, pair));
    }
    /* Deliberately command two strokes across the top and right edges.
     * Same SRAM in both BW tests. Only R83 can clip the protruding ends. */
    if (!minute && changed && ((x >= 298 && x < 310 && y >= 76 && y < 102) ||
                    (x >= 336 && x < 360 && y >= 144 && y < 156))) return 0;
    if (y < 102 || y >= 198) return 1;
    y -= 102;
    if (x >= 188 && x < 196 && ((y >= 24 && y < 32) || (y >= 64 && y < 72))) return 0;
    return !(jd37_digit_ink(x - 48, y, 0x06) || jd37_digit_ink(x - 120, y, 0x5b) ||
             jd37_digit_ink(x - 200, y, 0x6d) || jd37_digit_ink(x - 272, y, minute ? minute : (changed ? 0x4f : 0x5b)));
}

static bool jd37_pair_card(epd_jd37_trial_t trial)
{
    return trial == EPD_JD37_BW_TUNE || trial == EPD_JD37_BW_KICK ||
           trial == EPD_JD37_BW_SHAPE;
}

static bool jd37_clock_card(epd_jd37_trial_t trial)
{
    return trial == EPD_JD37_CLOCK_CYCLE || trial == EPD_JD37_CLOCK_AUTO;
}

/* Only a strict superset of illuminated segments can add black without
 * erasing any ink. Segment geometry and the surrounding image stay fixed. */
static bool jd37_adds_ink(uint8_t before, uint8_t after)
{
    return before != after && (before & after) == before;
}

static esp_err_t jd37_trial_send(uint8_t *row, unsigned epoch, epd_jd37_trial_t trial,
                                  bool changed, bool bw, uint8_t minute, uint8_t previous)
{
    const bool comparison = jd37_pair_card(trial);
    esp_err_t epd_err;
    EPD_TRY(epd_cmd(0x10));
    for (unsigned y = 0; y < 300; ++y) {
        if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
        for (unsigned x = 0; x < 400; x += 4) {
            uint8_t packed = 0;
            for (unsigned n = 0; n < 4; ++n) {
                uint8_t code = jd37_trial_pixel(x + n, y, changed, comparison, minute);
                if (bw) {
                    uint8_t old = jd37_trial_pixel(x + n, y, false, comparison, previous);
                    if (trial == EPD_JD37_CLOCK_AUTO && code != old &&
                        (old != 1 || code != 0 || x + n < JD37_X || x + n >= JD37_X + JD37_W ||
                         y < JD37_Y || y >= JD37_Y + JD37_H))
                        return ESP_ERR_INVALID_ARG;
                    /* Hold unchanged pixels. Each changing pixel receives one
                     * balanced sequence. Never try to erase red or yellow. */
                    if (code == old) code = 0;
                    else if (old >= 2 || code >= 2) return ESP_ERR_INVALID_ARG;
                    else if (old == 1) code = 1;
                    else code = (trial == EPD_JD37_BW_20 || (comparison && x + n >= 288)) ? 3 : 2;
                }
                packed = (uint8_t)((packed << 2) | code);
            }
            row[x / 4] = packed;
        }
        EPD_TRY(epd_bulk(row, 100));
    }
    return ESP_OK;
epd_fail:
    return epd_err;
}

static uint32_t jd37_since_ms(int64_t start)
{
    return (uint32_t)((esp_timer_get_time() - start) / 1000);
}

static esp_err_t jd37_trial_pass(epd_jd37_trial_t trial, unsigned epoch, bool base,
                                 uint8_t *row, epd_jd37_trial_result_t *out)
{
    const bool window = !base && out->w < 400;
    const bool cycle = jd37_clock_card(trial);
    const uint8_t minute = cycle ? jd37_minute_segments[base ? 0 : out->completed_steps + 1] : 0;
    const uint8_t previous = cycle ? jd37_minute_segments[out->completed_steps] : 0;
    const bool add_only = !base && trial == EPD_JD37_CLOCK_AUTO && jd37_adds_ink(previous, minute);
    /* Window size alone never implies a custom waveform. The initial
     * reference always uses the stock dynamic cadence, even for fast PTL. */
    const uint8_t *lut = NULL;
    if (!base) {
        switch (trial) {
        case EPD_JD37_CLOCK_AUTO:
            if (add_only) lut = jd37_bw_tune_lut;
            break;
        case EPD_JD37_BW_FAST:
        case EPD_JD37_BW_WINDOW:
            lut = jd37_bw_lut;
            break;
        case EPD_JD37_BW_SHAPE:
            lut = jd37_bw_shape_lut;
            break;
        case EPD_JD37_BW_KICK:
            lut = jd37_bw_kick_lut;
            break;
        case EPD_JD37_BW_TUNE:
        case EPD_JD37_BW_14:
        case EPD_JD37_BW_20:
            lut = jd37_bw_tune_lut;
            break;
        default:
            break; /* MTP */
        }
    }
    bool bw = lut != NULL;
    const bool shaped = bw && trial == EPD_JD37_BW_SHAPE;
    const bool accelerated = !base && (cycle || trial == EPD_JD37_COLOR_FAST || trial == EPD_JD37_WINDOW_FAST);
    const uint8_t pll = bw ? lut[6] : (accelerated ? 0x07 : 0x08);
    esp_err_t epd_err = ESP_OK;
    out->stage = base ? "base-init" : "init";
    if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
    EPD_TRY(jd37_configure_standby(pll, bw));
    if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
    if (trial == EPD_JD37_BW_SHAPE || add_only) {
        out->stage = "stock-band";
        epd_err = jd37_conditioning_band(row);
        if (add_only && epd_err == ESP_ERR_NOT_SUPPORTED) {
            /* No register LUT has been written. Reinitialize into MTP mode
             * and submit absolute colors instead of differential codes. */
            if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
            out->stage = "stock-fallback";
            EPD_TRY(jd37_configure_standby(0x07, false));
            bw = false;
        }
        if (epd_err != ESP_OK) goto epd_fail;
        if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
    }
    if (bw) {
        out->stage = "write-lut";
        EPD_TRY(jd37_gray_lut_write(row, lut));
        out->stage = "readback";
        EPD_TRY(jd37_gray_lut_readback(row, lut));
        out->readback_matched = true;
        if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
    }

    out->stage = base ? "base-power-on" : "power-on";
    EPD_TRY(jd37_power_on());
    out->stage = base ? "base-data" : "data";
    epd_err = jd37_trial_send(row, epoch, trial, bw || window, bw, minute, previous);
    if (epd_err == ESP_ERR_INVALID_STATE && !display_policy_epoch_is_current(epoch)) goto superseded;
    if (epd_err != ESP_OK) goto epd_fail;
    if (!display_policy_epoch_is_current(epoch)) goto superseded;
    out->stage = base ? "base-window" : "window";
    EPD_TRY(window ? jd37_pixel_window(out->x, out->y, out->w, out->h) : ref_jd796xx_full_window());
    if (!display_policy_epoch_is_current(epoch)) goto superseded;

    out->stage = base ? "base-refresh" : "refresh";
    const int64_t started = esp_timer_get_time();
    /* The shaped candidate lasts 333 frames. Use the ordinary bounded
     * BUSY path, with task sleeps, instead of the short-pulse polling loop. */
    if (bw && !shaped) {
        bool timeout = false;
        epd_err = jd37_short_refresh(&out->refresh_ms, &timeout);
    } else {
        EPD_TRY(cmd1(0x12, 0x00));
        delay_ms(100);
        epd_err = epd_wait_ready_stage(out->stage, true, true);
    }
    if (!base) out->refresh_ms = jd37_since_ms(started);
    if (epd_err != ESP_OK) goto epd_fail;
    if (!bw) delay_ms(200);
    out->stage = base ? "base-power-off" : "power-off";
    EPD_TRY(jd37_gray_lut_power_off());
    if (bw && out->refresh_ms >= (shaped ? 5000u : JD37_GRAY_LUT_EXPECTED_LIMIT_MS)) {
        out->stage = "refresh-overrun";
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (!base) out->refresh_complete = true;
    return display_policy_epoch_is_current(epoch) ? ESP_OK : ESP_ERR_INVALID_STATE;

superseded:
    /* No DRF yet. Only close a known idle, healthy transaction. */
    if (gpio_get_level(PIN_EPD_BUSY) == 1) (void)jd37_gray_lut_power_off();
    return ESP_ERR_INVALID_STATE;
epd_fail:
    /* Never send another SPI command on a transport failure or stuck BUSY.
     * The caller invalidates the session and uses the reset pin only. */
    return epd_err;
}

esp_err_t epd_jd37_refresh_trial(epd_jd37_trial_t trial, unsigned epoch,
                                epd_jd37_trial_result_t *out)
{
    if (!out) return ESP_ERR_INVALID_ARG;
    *out = (epd_jd37_trial_result_t){ .stage = "check", .w = 400, .h = 300 };
    switch (trial) {
    case EPD_JD37_REF:
    case EPD_JD37_COLOR_FAST:
    case EPD_JD37_BW_FAST:
        break;
    case EPD_JD37_WINDOW:
    case EPD_JD37_WINDOW_FAST:
    case EPD_JD37_CLOCK_CYCLE:
    case EPD_JD37_CLOCK_AUTO:
    case EPD_JD37_BW_SHAPE:
    case EPD_JD37_BW_WINDOW:
    case EPD_JD37_BW_TUNE:
    case EPD_JD37_BW_KICK:
    case EPD_JD37_BW_14:
    case EPD_JD37_BW_20:
        out->x = jd37_pair_card(trial) ? JD37_PAIR_X : JD37_X;
        out->w = jd37_pair_card(trial) ? JD37_PAIR_W : JD37_W;
        out->y = JD37_Y;
        out->h = JD37_H;
        break;
    default:
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_epd_mutex || !s_epd_ready || !epoch) return ESP_ERR_INVALID_STATE;
    const int64_t started = esp_timer_get_time();
    const unsigned previous = s_busy_request_epoch;
    esp_err_t epd_err = ESP_OK;
    uint8_t *scratch = NULL;
    bool base_complete = false;
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    if (!jd37_gray_lut_panel_eligible()) { epd_err = ESP_ERR_NOT_SUPPORTED; goto done; }
    if (!display_policy_epoch_is_current(epoch)) { epd_err = ESP_ERR_INVALID_STATE; goto done; }
    /* Leave >300 s for one worst-case pass under the HTTP 600 s hold:
     * init/PON/POF up to 60 s each and a 120 s DRF. Never truncate DRF. */
    const uint32_t latest_start_ms = 240000;
    if (jd37_since_ms(started) >= latest_start_ms) {
        out->stage = "budget";
        epd_err = ESP_ERR_TIMEOUT;
        goto done;
    }
    scratch = heap_caps_malloc(JD37_GRAY_LUT_SCRATCH_BYTES, MALLOC_CAP_DMA);
    if (!scratch) { epd_err = ESP_ERR_NO_MEM; goto done; }
    s_busy_request_epoch = epoch;
    prepare_for_forced_full_refresh();
    epd_request_full_refresh_next();
    out->stage = "fingerprint";
    EPD_TRY(jd37_gray_lut_check_panel(scratch));

    /* Never rely on whatever the previous app or a reboot left on the glass.
     * A cycle uses one stock base, not one full flash between digits. */
    if (out->w < 400 || trial == EPD_JD37_BW_FAST) {
        if (jd37_since_ms(started) >= latest_start_ms) {
            out->stage = "budget";
            epd_err = ESP_ERR_TIMEOUT;
            goto epd_fail;
        }
        const int64_t base_started = esp_timer_get_time();
        epd_err = jd37_trial_pass(trial, epoch, true, scratch, out);
        out->base_ms = jd37_since_ms(base_started);
        if (epd_err != ESP_OK) goto epd_fail;
        base_complete = true;
    }
    enum { CYCLE_STEPS = sizeof(jd37_minute_segments) - 1 };
    _Static_assert(CYCLE_STEPS == sizeof(out->step_ms) / sizeof(out->step_ms[0]), "clock step capacity");
    const unsigned count = jd37_clock_card(trial) ? CYCLE_STEPS : 1;
    for (unsigned step = 0; step < count; ++step) {
        out->refresh_complete = false;
        out->readback_matched = false;
        out->update_ms = out->refresh_ms = 0;
        if (jd37_since_ms(started) >= latest_start_ms) {
            out->stage = "budget";
            epd_err = ESP_ERR_TIMEOUT;
            goto epd_fail;
        }
        const int64_t update_started = esp_timer_get_time();
        epd_err = jd37_trial_pass(trial, epoch, false, scratch, out);
        out->update_ms = jd37_since_ms(update_started);
        if (epd_err != ESP_OK) {
            out->refresh_complete = false;
            goto epd_fail;
        }
        if (trial == EPD_JD37_CLOCK_AUTO && out->readback_matched)
            out->ink_only_mask |= 1u << step;
        out->step_ms[out->completed_steps++] = out->update_ms;
        if (count > 1)
            ESP_LOGI(TAG, "JD37 cycle 12:5%u update=%u refresh=%u ms",
                     3u + step, (unsigned)out->update_ms, (unsigned)out->refresh_ms);
    }
    out->stage = "reset";
    EPD_TRY(epd_hw_reset());
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto done;
    }
    out->stage = "done";
    goto done;

epd_fail:
    (void)epd_hw_reset();
    epd_failure(epd_err);
done:
    if (base_complete || out->refresh_complete) power_mgr_note_epd_refresh_complete();
    free(scratch);
    s_busy_request_epoch = previous;
    xSemaphoreGive(s_epd_mutex);
    out->total_ms = jd37_since_ms(started);
    ESP_LOGI(TAG, "JD37 trial=%d stage=%s base=%u update=%u refresh=%u total=%u ms result=%s",
             (int)trial, out->stage, (unsigned)out->base_ms, (unsigned)out->update_ms,
             (unsigned)out->refresh_ms, (unsigned)out->total_ms, esp_err_to_name(epd_err));
    return epd_err;
}
