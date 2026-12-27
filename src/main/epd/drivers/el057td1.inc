/* EL057TD1C5-ZBY monochrome adapter, derived from the user-supplied
 * EL057_TOUCH_SOURCE_20261017 protocol and verified sample settings.
 * This is not a generic ED057TC6 or EL057TR1 controller identification.
 * Source provenance and physical validation limits: docs/el057td1-display-bringup.md.
 *
 * All helpers below run under the EPD mutex. Only this panel uses the MOSI
 * wire bidirectionally and keeps manual CS asserted across command/data/read.
 * The reference's drawing worker uses three full frames and leaves power on.
 */
enum {
    EL057TD1_WIDTH = 600,
    EL057TD1_HEIGHT = 448,
    EL057TD1_PLANE_BYTES = 33600,
    EL057TD1_TRANSFER_BYTES = 134400,
    EL057TD1_CHUNK_BYTES = 2048,
    EL057TD1_WAIT_MS = 15000,
    EL057TD1_DELTA_LIMIT = 8,
    EL057TD1_DELTA_MAX_PIXELS = EL057TD1_WIDTH * EL057TD1_HEIGHT / 4,
};

static bool s_el057td1_powered;

static unsigned el057td1_changed_pixels(const uint8_t *target)
{
    unsigned changed = 0;
    for (int i = 0; i < EL057TD1_PLANE_BYTES; ++i)
        changed += (unsigned)__builtin_popcount((unsigned)(s_previous_bw[i] ^ target[i]));
    return changed;
}

static void el057td1_store_baseline(const uint8_t *bw, uint8_t fill)
{
    bool stored = bw ? previous_bw_store(bw, EL057TD1_PLANE_BYTES)
                     : previous_bw_fill(fill, EL057TD1_PLANE_BYTES);
    if (!stored) previous_bw_invalidate();
    s_experimental_refresh_count = 0;
}

static bool el057td1_busy(void)
{
    return gpio_get_level(PIN_EPD_BUSY) != busy_idle_effective();
}

/* A real RTOS tick is required even at 100 Hz. Unlike delay_ms(1), this
 * cannot turn status polling into an unbounded CPU spin with zero ticks. */
static void el057td1_poll_pause(void)
{
    vTaskDelay(1);
}

static esp_err_t el057td1_wait_idle(const char *stage)
{
    const int64_t start = esp_timer_get_time();
    const int64_t deadline = start + (int64_t)EL057TD1_WAIT_MS * 1000;
    bool saw_busy = false;
    while (el057td1_busy()) {
        saw_busy = true;
        if (esp_timer_get_time() >= deadline) {
            ESP_LOGE(TAG, "EL057TD1 stage=%s BUSY timeout after %d ms",
                     stage, EL057TD1_WAIT_MS);
            return ESP_ERR_TIMEOUT;
        }
        el057td1_poll_pause();
    }
    ESP_LOGI(TAG, "EL057TD1 stage=%s idle=%d busy_seen=%d wait_ms=%lld",
             stage, busy_idle_effective(), saw_busy,
             (long long)((esp_timer_get_time() - start) / 1000));
    return ESP_OK;
}

static bool el057td1_detect_busy(uint32_t ms)
{
    const int64_t deadline = esp_timer_get_time() + (int64_t)ms * 1000;
    do {
        if (el057td1_busy()) return true;
        if (esp_timer_get_time() >= deadline) return false;
        el057td1_poll_pause();
    } while (true);
}

/* Errors remain plain values until the public entry's one cleanup path. */
static esp_err_t el057td1_command(uint8_t command)
{
    esp_err_t err = gpio_set_level(PIN_EPD_CS, 0);
    if (err != ESP_OK) return err;
    err = gpio_set_level(PIN_EPD_DC, 0);
    if (err != ESP_OK) return err;
    return spi_tx(&command, 1);
}

static esp_err_t el057td1_data(const uint8_t *data, size_t bytes)
{
    esp_err_t err = gpio_set_level(PIN_EPD_DC, 1);
    if (err != ESP_OK) return err;
    return spi_tx(data, bytes);
}

static esp_err_t el057td1_write_register(uint8_t command,
                                        const uint8_t *data, size_t bytes)
{
    esp_err_t err = el057td1_command(command);
    if (err != ESP_OK) return err;
    if (bytes) err = el057td1_data(data, bytes);
    return err;
}

static esp_err_t el057td1_read_register(uint8_t command, uint8_t *value)
{
    esp_err_t err = el057td1_command(command);
    if (err != ESP_OK) return err;
    err = gpio_set_level(PIN_EPD_DC, 1);
    if (err != ESP_OK) return err;
    spi_transaction_t read = {0};
    read.flags = SPI_TRANS_USE_RXDATA;
    read.rxlength = 8;
    /* SPI_DEVICE_3WIRE turns MOSI into input for this RX-only transaction.
     * CS stays low over the preceding command and this read byte. Match the
     * reference HAL's two-microsecond high/low bit-banged read clock; SPI TX
     * restores 4 MHz on the following transaction. */
    read.override_freq_hz = 250000;
    esp_rom_delay_us(2);
    err = spi_device_transmit(s_spi, &read);
    if (err != ESP_OK) return err;
    *value = read.rx_data[0];
    esp_rom_delay_us(2);
    return gpio_set_level(PIN_EPD_CS, 1);
}

static esp_err_t el057td1_fail(esp_err_t error)
{
    /* Releasing manual CS is cleanup, not a further command. Do not attempt
     * POF or sleep after unknown SPI/BUSY state; a retry starts with reset. */
    (void)gpio_set_level(PIN_EPD_CS, 1);
    s_el057td1_powered = false;
    return epd_failure(error);
}

static esp_err_t el057td1_init(void)
{
    esp_err_t epd_err = ESP_OK;
    s_el057td1_powered = false;
    previous_bw_invalidate();
    if (epd_width() != EL057TD1_WIDTH || epd_height() != EL057TD1_HEIGHT)
        return epd_failure(ESP_ERR_INVALID_SIZE);
    EPD_TRY(configure_spi_device());
    EPD_TRY(gpio_set_level(PIN_EPD_CS, 0));
    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(20);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(20);
    EPD_TRY(el057td1_wait_idle("reset"));

    /* Preserve the supplied sample's values, including its calibrated VDCS.
     * Do not infer these voltages or pixel codes from another EL057 panel. */
    static const struct {
        uint8_t command, bytes, data[4];
    } registers[] = {
        {0x00, 1, {0xCF}},
        {0x61, 4, {0x02, 0x58, 0x01, 0xC0}},
        {0x01, 4, {0x07, 0x07, 0x3F, 0x3F}},
        {0x03, 1, {0x00}},
        {0x06, 3, {0xC7, 0xCC, 0x28}},
        {0x30, 1, {0x27}},
        {0x13, 1, {0x00}},
        {0x41, 1, {0x00}},
        {0x50, 1, {0x77}},
        {0x82, 1, {0x22}},
        {0x65, 1, {0x00}},
    };
    for (size_t i = 0; i < sizeof(registers) / sizeof(registers[0]); ++i) {
        EPD_TRY(el057td1_write_register(registers[i].command,
                                        registers[i].data, registers[i].bytes));
    }
    EPD_TRY(gpio_set_level(PIN_EPD_CS, 1));
    ESP_LOGI(TAG, "EL057TD1 init OK: driver=el057td1-bw-delta-v2 600x448 white=3 black=1 SPI=4MHz KeepOn delta=automatic");
    return ESP_OK;

epd_fail:
    return el057td1_fail(epd_err);
}

static esp_err_t el057td1_complete_frame(const char *stage)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t dsp = 0, flag = 0;
    const bool automatic = el057td1_detect_busy(20);
    if (!automatic) EPD_TRY(el057td1_read_register(0x11, &dsp));
    const bool saw_busy = automatic || el057td1_detect_busy(20);
    EPD_TRY(el057td1_wait_idle(stage));
    EPD_TRY(el057td1_read_register(0x71, &flag));
    /* The source checks DSP D7 for manual DSP and FLG D3 for auto start.
     * Additionally reject all-zero/all-one FLG so a missing read wire cannot
     * masquerade as successful acceptance. This is a fail-closed guard. */
    if (!saw_busy || flag == 0x00 || flag == 0xFF ||
        !(automatic ? (flag & 0x08u) : (dsp & 0x80u))) {
        ESP_LOGE(TAG, "EL057TD1 stage=%s rejected: auto=%d busy_seen=%d DSP=%02X FLG=%02X",
                 stage, automatic, saw_busy, dsp, flag);
        return !saw_busy ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_RESPONSE;
    }
    ESP_LOGI(TAG, "EL057TD1 stage=%s accepted: bytes=%d auto=%d DSP=%02X FLG=%02X",
             stage, EL057TD1_TRANSFER_BYTES, automatic, dsp, flag);
    return ESP_OK;

epd_fail:
    return epd_err;
}

static esp_err_t el057td1_frame(uint8_t cdi, bool content,
                               const uint8_t *bw, uint8_t fill,
                               uint8_t *chunk, const char *stage,
                               const uint8_t *old_bw)
{
    esp_err_t epd_err = ESP_OK;
    const uint8_t pll = 0x27;
    EPD_TRY(el057td1_wait_idle("frame-ready"));
    EPD_TRY(el057td1_write_register(0x50, &cdi, 1));
    EPD_TRY(el057td1_write_register(0x30, &pll, 1));
    EPD_TRY(gpio_set_level(PIN_EPD_CS, 1));
    EPD_TRY(el057td1_command(0x10));
    for (size_t offset = 0; offset < EL057TD1_TRANSFER_BYTES; offset += EL057TD1_CHUNK_BYTES) {
        const size_t remaining = EL057TD1_TRANSFER_BYTES - offset;
        const size_t count = remaining < EL057TD1_CHUNK_BYTES ? remaining : EL057TD1_CHUNK_BYTES;
        if (!content) {
            memset(chunk, 0xFF, count);
        } else if (old_bw) {
            /* User reference refreshDelta: hold=0, draw black=1, erase=15.
             * Lookup index is two old bits followed by two target bits. */
            static const uint8_t codes[16] = {
                0x00,0x0F,0xF0,0xFF, 0x01,0x00,0xF1,0xF0,
                0x10,0x1F,0x00,0x0F, 0x11,0x10,0x01,0x00
            };
            for (size_t i = 0; i < count; ++i) {
                const size_t pair = offset + i;
                const unsigned shift = 6u - 2u * (pair % 4u);
                const unsigned old_pair = (old_bw[pair / 4u] >> shift) & 3u;
                const unsigned new_pair = (bw[pair / 4u] >> shift) & 3u;
                chunk[i] = codes[(old_pair << 2) | new_pair];
            }
        } else {
            for (size_t i = 0; i < count; ++i) {
                const size_t pair = offset + i;
                const uint8_t source = bw ? bw[pair / 4u] : fill;
                const unsigned shift = 6u - 2u * (pair % 4u);
                const uint8_t left = (source & (1u << (shift + 1u))) ? 3u : 1u;
                const uint8_t right = (source & (1u << shift)) ? 3u : 1u;
                chunk[i] = (uint8_t)((left << 4) | right);
            }
        }
        EPD_TRY(el057td1_data(chunk, count));
    }
    EPD_TRY(gpio_set_level(PIN_EPD_CS, 1));
    return el057td1_complete_frame(stage);

epd_fail:
    return epd_err;
}

static esp_err_t el057td1_write_image(const uint8_t *bw, uint8_t fill)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *chunk = NULL;
    if (epd_width() != EL057TD1_WIDTH || epd_height() != EL057TD1_HEIGHT ||
        epd_plane_bytes() != EL057TD1_PLANE_BYTES)
        return epd_failure(ESP_ERR_INVALID_SIZE);
    /* Reserve before any cleaning frame so OOM cannot erase the prior image. */
    chunk = heap_caps_malloc(EL057TD1_CHUNK_BYTES, MALLOC_CAP_DMA);
    if (!chunk) return epd_failure(ESP_ERR_NO_MEM);
    EPD_TRY(configure_spi_device());
    if (!s_el057td1_powered) {
        EPD_TRY(el057td1_wait_idle("power-ready"));
        EPD_TRY(el057td1_command(0x04));
        EPD_TRY(gpio_set_level(PIN_EPD_CS, 1));
        /* Observe the short PON assertion window before trusting idle. */
        (void)el057td1_detect_busy(20);
        EPD_TRY(el057td1_wait_idle("power-on"));
        s_el057td1_powered = true;
    }
    EPD_TRY(el057td1_frame(0x67, false, bw, fill, chunk, "clean-black", NULL));
    EPD_TRY(el057td1_frame(0x77, false, bw, fill, chunk, "clean-white", NULL));
    EPD_TRY(el057td1_frame(0x77, true, bw, fill, chunk, "content", NULL));
    el057td1_store_baseline(bw, fill);
    free(chunk);
    ESP_LOGI(TAG, "EL057TD1 three-frame update accepted; power retained");
    return ESP_OK;

epd_fail:
    free(chunk);
    return el057td1_fail(epd_err);
}

static esp_err_t el057td1_refresh(void)
{
    /* The data writer completes each of the three frames via DSP/FLG.
     * A generic trailing DRF(0x12), POF or sleep would change that sequence. */
    return ESP_OK;
}

static esp_err_t el057td1_display_delta(const uint8_t *target, bool *did_refresh)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *chunk = NULL;
    if (did_refresh) *did_refresh = false;
    if (!target || s_panel != EPD_PANEL_EL057TD1_BW || !s_panel_seq_done ||
        !s_el057td1_powered || !previous_bw_matches_current_panel())
        return epd_failure(ESP_ERR_INVALID_STATE);
    const unsigned changed = el057td1_changed_pixels(target);
    if (!changed) {
        ESP_LOGI(TAG, "EL057TD1 differential: unchanged target, no drive");
        return ESP_OK;
    }
    chunk = heap_caps_malloc(EL057TD1_CHUNK_BYTES, MALLOC_CAP_DMA);
    if (!chunk) return epd_failure(ESP_ERR_NO_MEM);
    EPD_TRY(el057td1_frame(0x77, true, target, 0xFF, chunk, "delta", s_previous_bw));
    /* Publish the shadow only after a complete accepted frame. Periodic
     * cleaning remains necessary for the sample's observed residual image. */
    memcpy(s_previous_bw, target, EL057TD1_PLANE_BYTES);
    ++s_experimental_refresh_count;
    free(chunk);
    if (did_refresh) *did_refresh = true;
    ESP_LOGI(TAG, "EL057TD1 differential update accepted: changed=%u hold=0 black=1 erase=15 count=%u/%u full_payload=%u",
             changed, s_experimental_refresh_count, EL057TD1_DELTA_LIMIT,
             EL057TD1_TRANSFER_BYTES);
    return ESP_OK;

epd_fail:
    free(chunk);
    return el057td1_fail(epd_err);
}
