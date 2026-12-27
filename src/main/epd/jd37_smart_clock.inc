/* ID37 L04 smart mode. Only the clock renderer can supply a digit origin.
 * Window/cadence validation and scope: docs/jd37-refresh-lab.md. */
#include "jd37_bw_candidate.inc"

/* These two measured stock bands have identical Mode-0 conditioning.
 * Require the linear L04 A1 capture including its zero tail. The first
 * byte can hold a band index. Check in standby, before writing R20. */
static esp_err_t jd37_conditioning_band(uint8_t *scratch)
{
    esp_err_t err = jd37_gray_lut_read_wire(scratch);
    if (err != ESP_OK) return err;
    for (size_t i = 1 + JD37_GRAY_LUT_BYTES; i < EPD_JD37_REG_LUT_READ_BYTES; ++i)
        if (scratch[i]) return ESP_ERR_NOT_SUPPORTED;
    uint32_t crc = esp_rom_crc32_le(0, scratch + 1, JD37_GRAY_LUT_BYTES);
    if (crc != 0x58f36721u && crc != 0xb113f382u) return ESP_ERR_NOT_SUPPORTED;
    ESP_LOGI(TAG, "JD37 verified stock band %u", crc == 0x58f36721u ? 6u : 7u);
    return ESP_OK;
}

enum { JD37_CLOCK_WIDTH = 56, JD37_CLOCK_HEIGHT = 88, JD37_CLOCK_LIMIT = 7 };
typedef enum { JD37_FULL, JD37_SAME, JD37_DIGIT, JD37_ADD_BLACK } jd37_action_t;

static esp_err_t jd37_pixel_window(unsigned x, unsigned y, unsigned w, unsigned h)
{
    /* JD79668AA v1.0.4 R83. Source output follows the aligned horizontal bounds. */
    if ((x | w) & 3u || w < 8 || h < 2 || w > 400 || h > 300 || x > 400 - w || y > 300 - h)
        return ESP_ERR_INVALID_ARG;
    const unsigned bounds[] = {x, x + w - 1, y, y + h - 1};
    esp_err_t epd_err;
    EPD_TRY(epd_cmd(0x83));
    for (unsigned i = 0; i < 4; ++i) {
        EPD_TRY(epd_dat((uint8_t)(bounds[i] >> 8)));
        EPD_TRY(epd_dat((uint8_t)bounds[i]));
    }
    return epd_dat(1);
epd_fail:
    return epd_err;
}

static uint8_t jd37_clock_byte(const fb_t *fb, unsigned i)
{
    return jd796xx_pack4(fb->black[i/2], fb->red ? fb->red[i/2] : 0,
                         fb->yellow ? fb->yellow[i/2] : 0, (i & 1) * 4);
}

/* Renderer provenance stays in logical coordinates. Both the difference
 * check and R83 must refer to the same digit on the physical panel. */
static void jd37_clock_origin(const fb_t *fb, unsigned *left, unsigned *top)
{
    *left = fb->jd37_clock_x;
    *top = fb->jd37_clock_y;
#if EPD_HAS_ROTATION_42
    if (epd_rotation() == 180) {
        *left = 400 - *left - JD37_CLOCK_WIDTH;
        *top = 300 - *top - JD37_CLOCK_HEIGHT;
    }
#endif
}

/* Compare the complete native frame, including status and weather. A single
 * changed pixel anywhere else or color under the window requires full quality. */
static jd37_action_t jd37_clock_plan(const fb_t *fb, bool tick)
{
    if (!tick || !s_jd37_clock.valid || s_jd37_clock.y != fb->jd37_clock_y ||
        s_jd37_clock.count >= JD37_CLOCK_LIMIT) return JD37_FULL;
    bool changed = false, erase = false;
    unsigned left, top;
    jd37_clock_origin(fb, &left, &top);
    for (unsigned i = 0; i < 30000; ++i) {
        uint8_t before = s_jd37_clock.pixels[i], after = jd37_clock_byte(fb, i);
        unsigned x = (i % 100) * 4, y = i / 100;
        if (x < left - 2 || x >= left + JD37_CLOCK_WIDTH + 2 || y < top - 2 || y >= top + JD37_CLOCK_HEIGHT + 2) {
            if (before != after) return JD37_FULL;
            continue;
        }
        if ((before | after) & 0xaa) return JD37_FULL;
        if (before == after) continue;
        for (unsigned bit = 0; bit < 4; ++bit) {
            uint8_t mask = (uint8_t)(0x40u >> (2 * bit));
            if (!((before ^ after) & mask)) continue;
            if (x + bit < left || x + bit >= left + JD37_CLOCK_WIDTH ||
                y < top || y >= top + JD37_CLOCK_HEIGHT) return JD37_FULL;
            changed = true;
            if (after & mask) erase = true;
        }
    }
    if (!changed) return JD37_SAME;
    return erase ? JD37_DIGIT : JD37_ADD_BLACK;
}

static void jd37_remember_clock(const fb_t *fb, bool partial)
{
    if (!s_jd37_clock.pixels)
        s_jd37_clock.pixels = heap_caps_malloc(30000, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_jd37_clock.pixels) return; /* Next minute will use stock full. */
    for (unsigned i = 0; i < 30000; ++i)
        s_jd37_clock.pixels[i] = jd37_clock_byte(fb, i);
    s_jd37_clock.y = fb->jd37_clock_y;
    s_jd37_clock.count = partial ? s_jd37_clock.count + 1 : 0;
    s_jd37_clock.valid = true;
}

static esp_err_t jd37_clock_send(const fb_t *fb, uint8_t *row, unsigned epoch, bool ink_only)
{
    esp_err_t epd_err;
    EPD_TRY(epd_cmd(0x10));
    for (unsigned y = 0; y < 300; ++y) {
        if (!display_policy_epoch_is_current(epoch)) return ESP_ERR_INVALID_STATE;
        for (unsigned x = 0; x < 100; ++x) {
            unsigned i = 100*y+x;
            uint8_t value = jd37_clock_byte(fb, i);
            if (ink_only) {
                /* Absolute 01 -> 00 becomes drive 01. All other positions
                 * must be identical and receive hold 00, including red/yellow. */
                uint8_t delta = value ^ s_jd37_clock.pixels[i];
                if ((delta & 0xaa) || (delta & value)) return ESP_ERR_INVALID_STATE;
                value = delta;
            }
            row[x] = value;
        }
        EPD_TRY(epd_bulk(row, 100));
    }
    return ESP_OK;
epd_fail:
    return epd_err;
}

/* Called only under s_epd_mutex. Never retry a failed SPI transaction by
 * issuing another refresh. Force the next request to re-establish its base. */
static esp_err_t jd37_clock_locked(const fb_t *fb, unsigned epoch, bool tick, bool *did_refresh)
{
    jd37_action_t action = jd37_clock_plan(fb, tick);
    if (action == JD37_SAME) return ESP_OK;
    esp_err_t epd_err = ESP_OK;
    uint8_t *scratch = NULL;
    s_panel_seq_done = false;
    if (action != JD37_FULL) {
        scratch = heap_caps_malloc(JD37_GRAY_LUT_SCRATCH_BYTES, MALLOC_CAP_DMA);
        if (!scratch) action = JD37_FULL;
    }
    if (action != JD37_FULL) {
        epd_err = jd37_gray_lut_check_panel(scratch);
        if (epd_err == ESP_ERR_NOT_SUPPORTED) action = JD37_FULL;
        else if (epd_err != ESP_OK) goto epd_fail;
    }
    if (action != JD37_FULL) {
        bool add = action == JD37_ADD_BLACK;
        EPD_TRY(jd37_configure_standby(add ? jd37_bw_tune_lut[6] : 0x07, add));
        epd_err = jd37_conditioning_band(scratch);
        if (epd_err == ESP_ERR_NOT_SUPPORTED) action = JD37_FULL;
        else if (epd_err != ESP_OK) goto epd_fail;
    }
    if (action == JD37_FULL) {
        free(scratch);
        scratch = NULL;
        EPD_TRY(jd37_configure_standby(0x08, false));
    } else if (action == JD37_ADD_BLACK) {
        EPD_TRY(jd37_gray_lut_write(scratch, jd37_bw_tune_lut));
        EPD_TRY(jd37_gray_lut_readback(scratch, jd37_bw_tune_lut));
    }
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }
    EPD_TRY(jd37_power_on());
    if (action == JD37_FULL) {
        EPD_TRY(panel_write_jd796xx_2bpp(fb->black, fb->red, fb->yellow, 0xff, 0, 0));
        EPD_TRY(ref_jd796xx_full_window());
    } else {
        epd_err = jd37_clock_send(fb, scratch, epoch, action == JD37_ADD_BLACK);
        if (epd_err == ESP_ERR_INVALID_STATE) goto canceled;
        if (epd_err != ESP_OK) goto epd_fail;
        unsigned left, top;
        jd37_clock_origin(fb, &left, &top);
        EPD_TRY(jd37_pixel_window(left - 2, top - 2, JD37_CLOCK_WIDTH + 4, JD37_CLOCK_HEIGHT + 4));
    }
    if (!display_policy_epoch_is_current(epoch)) goto canceled;
    uint32_t elapsed = 0;
    if (action == JD37_ADD_BLACK) {
        bool timeout = false;
        EPD_TRY(jd37_short_refresh(&elapsed, &timeout));
    } else {
        EPD_TRY(cmd1(0x12, 0));
        delay_ms(100);
        EPD_TRY(epd_wait_ready("refresh", true));
        delay_ms(200);
    }
    EPD_TRY(jd37_gray_lut_power_off());
    if (elapsed >= JD37_GRAY_LUT_EXPECTED_LIMIT_MS) {
        epd_err = ESP_ERR_INVALID_RESPONSE;
        goto epd_fail;
    }
    if (!display_policy_epoch_is_current(epoch)) {
        epd_err = ESP_ERR_INVALID_STATE;
        goto epd_fail;
    }
    *did_refresh = true;
    jd37_remember_clock(fb, action != JD37_FULL);
    ESP_LOGI(TAG, "ID37 clock refresh=%s count=%u", action == JD37_ADD_BLACK ? "add-black" :
             action == JD37_DIGIT ? "digit" : "full", (unsigned)s_jd37_clock.count);
    free(scratch);
    return ESP_OK;
canceled:
    if (gpio_get_level(PIN_EPD_BUSY) == 1) (void)jd37_gray_lut_power_off();
    epd_err = ESP_ERR_INVALID_STATE;
epd_fail:
    free(scratch);
    (void)epd_hw_reset();
    return epd_failure(epd_err);
}
