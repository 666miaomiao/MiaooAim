/* Miaoyue GDEY0426T82 / SSD1677 native 800x480 monochrome adapter.
 * Derived from the user's current FreeInk Miaoyue branch: Ssd1677Driver,
 * EpdBus::sendPlaneFlipped and BoardConfig::MIAOYUE_S3.
 * Copyright (c) 2026 FreeInk; derived SSD1677 work credits Open X4 E-Paper
 * Contributors (2025) and CidVonHighwind. MIT attribution and source hashes
 * are recorded in the Miaoyue port documentation accompanying this adapter.
 *
 * Native row order is 479 -> 0, while bytes and bits inside each row retain
 * their order. The SSD1677 gate-layout byte remains 02, never the reserved TB
 * mirror workaround. Both F7 and FF sequences power down their drive rails.
 */
enum {
    MIAOYUE_SSD1677_WIDTH = 800,
    MIAOYUE_SSD1677_HEIGHT = 480,
    MIAOYUE_SSD1677_ROW_BYTES = 100,
    MIAOYUE_SSD1677_PLANE_BYTES = 48000,
    MIAOYUE_SSD1677_CHUNK_ROWS = 10,
    MIAOYUE_SSD1677_CHUNK_BYTES = 1000,
    MIAOYUE_SSD1677_BUSY_MS = 30000,
    MIAOYUE_SSD1677_ASSERT_MS = 800,
};

static esp_err_t miaoyue_ssd1677_command(uint8_t command)
{
    esp_err_t err = gpio_set_level(PIN_EPD_DC, 0);
    if (err != ESP_OK) return err;
    err = gpio_set_level(PIN_EPD_CS, 0);
    if (err != ESP_OK) return err;
    err = spi_tx(&command, 1);
    if (err != ESP_OK) return err;
    return gpio_set_level(PIN_EPD_CS, 1);
}

static esp_err_t miaoyue_ssd1677_register(uint8_t command,
                                       const uint8_t *data, size_t bytes)
{
    esp_err_t err = miaoyue_ssd1677_command(command);
    if (err != ESP_OK) return err;
    err = gpio_set_level(PIN_EPD_DC, 1);
    if (err != ESP_OK) return err;
    err = gpio_set_level(PIN_EPD_CS, 0);
    if (err != ESP_OK) return err;
    err = spi_tx(data, bytes);
    if (err != ESP_OK) return err;
    return gpio_set_level(PIN_EPD_CS, 1);
}

static esp_err_t miaoyue_ssd1677_wait(const char *stage, bool require_busy)
{
    const int idle = busy_idle_effective();
    const int64_t started = esp_timer_get_time();
    bool saw_busy = gpio_get_level(PIN_EPD_BUSY) != idle;
    if (require_busy) {
        const int64_t assert_deadline = started + (int64_t)MIAOYUE_SSD1677_ASSERT_MS * 1000;
        while (!saw_busy && esp_timer_get_time() < assert_deadline) {
            vTaskDelay(1); /* At least one real tick, including 100Hz builds. */
            saw_busy = gpio_get_level(PIN_EPD_BUSY) != idle;
        }
        if (!saw_busy) {
            ESP_LOGE(TAG, "Miaoyue SSD1677 stage=%s: no BUSY assertion", stage);
            return ESP_ERR_TIMEOUT;
        }
    }
    const int64_t deadline = started + (int64_t)MIAOYUE_SSD1677_BUSY_MS * 1000;
    while (gpio_get_level(PIN_EPD_BUSY) != idle) {
        saw_busy = true;
        if (esp_timer_get_time() >= deadline) {
            ESP_LOGE(TAG, "Miaoyue SSD1677 stage=%s: BUSY timeout", stage);
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(1);
    }
    ESP_LOGI(TAG, "Miaoyue SSD1677 stage=%s idle=%d busy_seen=%d wait_ms=%lld",
             stage, idle, saw_busy, (long long)((esp_timer_get_time() - started) / 1000));
    return ESP_OK;
}

static esp_err_t miaoyue_ssd1677_reset(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_CS, 1));
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(10);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(10);
    EPD_TRY(miaoyue_ssd1677_wait("hardware-reset", false));
    return ESP_OK;
epd_fail:
    return epd_err;
}

static esp_err_t miaoyue_ssd1677_window(void)
{
    esp_err_t epd_err = ESP_OK;
    static const uint8_t entry = 0x03;
    static const uint8_t x_range[] = {0x00, 0x00, 0x1F, 0x03};
    static const uint8_t y_range[] = {0x00, 0x00, 0xDF, 0x01};
    static const uint8_t origin[] = {0x00, 0x00};
    EPD_TRY(miaoyue_ssd1677_register(0x11, &entry, 1));
    EPD_TRY(miaoyue_ssd1677_register(0x44, x_range, sizeof(x_range)));
    EPD_TRY(miaoyue_ssd1677_register(0x45, y_range, sizeof(y_range)));
    EPD_TRY(miaoyue_ssd1677_register(0x4E, origin, sizeof(origin)));
    EPD_TRY(miaoyue_ssd1677_register(0x4F, origin, sizeof(origin)));
    return ESP_OK;
epd_fail:
    return epd_err;
}

static esp_err_t miaoyue_ssd1677_controller_init(void)
{
    esp_err_t epd_err = ESP_OK;
    static const uint8_t temperature = 0x80;
    static const uint8_t booster[] = {0xAE, 0xC7, 0xC3, 0xC0, 0x80};
    static const uint8_t gate[] = {0xDF, 0x01, 0x02};
    static const uint8_t border = 0x01;
    s_miaoyue_ssd1677_baseline_valid = false;
    EPD_TRY(miaoyue_ssd1677_command(0x12));
    delay_ms_minimum(10);
    EPD_TRY(miaoyue_ssd1677_wait("software-reset", false));
    EPD_TRY(miaoyue_ssd1677_register(0x18, &temperature, 1));
    EPD_TRY(miaoyue_ssd1677_register(0x0C, booster, sizeof(booster)));
    EPD_TRY(miaoyue_ssd1677_register(0x01, gate, sizeof(gate)));
    EPD_TRY(miaoyue_ssd1677_register(0x3C, &border, 1));
    EPD_TRY(miaoyue_ssd1677_window());
    EPD_TRY(miaoyue_ssd1677_wait("initialized", false));
    return ESP_OK;
epd_fail:
    return epd_err;
}

static esp_err_t miaoyue_ssd1677_fail(esp_err_t error)
{
    /* The only operation after an I/O fault is releasing our manual CS.
     * No post-refresh RAM synchronization, power activation or retry follows. */
    (void)gpio_set_level(PIN_EPD_CS, 1);
    s_miaoyue_ssd1677_baseline_valid = false;
    return epd_failure(error);
}

static esp_err_t miaoyue_ssd1677_init(void)
{
    esp_err_t epd_err = ESP_OK;
    s_miaoyue_ssd1677_baseline_valid = false;
    if (s_panel != EPD_PANEL_MIAOYUE_GDEY0426T82_BW ||
        epd_width() != MIAOYUE_SSD1677_WIDTH || epd_height() != MIAOYUE_SSD1677_HEIGHT)
        return epd_failure(ESP_ERR_INVALID_SIZE);
    EPD_TRY(configure_spi_device());
    EPD_TRY(miaoyue_ssd1677_reset());
    EPD_TRY(miaoyue_ssd1677_controller_init());
    ESP_LOGI(TAG, "Miaoyue GDEY0426T82 init OK: driver=miaoyue-ssd1677-v1 800x480 BW SPI=2MHz row_order=479->0 BUSY_idle=%d",
             busy_idle_effective());
    return ESP_OK;
epd_fail:
    return miaoyue_ssd1677_fail(epd_err);
}

static esp_err_t miaoyue_ssd1677_plane(uint8_t command, const uint8_t *bw,
                                    uint8_t fill, uint8_t *chunk)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(miaoyue_ssd1677_command(command));
    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    EPD_TRY(gpio_set_level(PIN_EPD_CS, 0));
    /* Keep one continuous CS-low data transaction for the complete plane.
     * Ten reversed rows fit in the bounded DMA staging buffer. */
    for (int row = MIAOYUE_SSD1677_HEIGHT - 1; row >= 0; row -= MIAOYUE_SSD1677_CHUNK_ROWS) {
        if (bw) {
            for (int r = 0; r < MIAOYUE_SSD1677_CHUNK_ROWS; ++r)
                memcpy(chunk + r * MIAOYUE_SSD1677_ROW_BYTES,
                       bw + (row - r) * MIAOYUE_SSD1677_ROW_BYTES,
                       MIAOYUE_SSD1677_ROW_BYTES);
        } else {
            memset(chunk, fill, MIAOYUE_SSD1677_CHUNK_BYTES);
        }
        EPD_TRY(spi_tx(chunk, MIAOYUE_SSD1677_CHUNK_BYTES));
    }
    EPD_TRY(gpio_set_level(PIN_EPD_CS, 1));
    return ESP_OK;
epd_fail:
    return epd_err;
}

static esp_err_t miaoyue_ssd1677_update(const uint8_t *bw, uint8_t fill,
                                     bool partial, bool *did_refresh)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *chunk = NULL;
    if (did_refresh) *did_refresh = false;
    if (s_panel != EPD_PANEL_MIAOYUE_GDEY0426T82_BW ||
        epd_width() != MIAOYUE_SSD1677_WIDTH || epd_height() != MIAOYUE_SSD1677_HEIGHT ||
        epd_plane_bytes() != MIAOYUE_SSD1677_PLANE_BYTES)
        return epd_failure(ESP_ERR_INVALID_SIZE);
    if (partial && (!bw || !s_panel_seq_done || !s_miaoyue_ssd1677_baseline_valid))
        return epd_failure(ESP_ERR_INVALID_STATE);
    /* Controller RAM supplies the old frame. Only a 1,000-byte DMA scratch
     * buffer is needed; allocating a second 48KB host plane is unnecessary. */
    chunk = heap_caps_malloc(MIAOYUE_SSD1677_CHUNK_BYTES, MALLOC_CAP_DMA);
    if (!chunk) return epd_failure(ESP_ERR_NO_MEM);
    const int64_t started = esp_timer_get_time();
    EPD_TRY(configure_spi_device());
    EPD_TRY(miaoyue_ssd1677_reset());
    if (partial) {
        static const uint8_t temperature = 0x80;
        static const uint8_t gate[] = {0xDF, 0x01, 0x02};
        /* Vendor partial reset retains old RAM; restore module gate layout. */
        EPD_TRY(miaoyue_ssd1677_register(0x18, &temperature, 1));
        EPD_TRY(miaoyue_ssd1677_register(0x01, gate, sizeof(gate)));
    } else {
        EPD_TRY(miaoyue_ssd1677_controller_init());
    }
    EPD_TRY(miaoyue_ssd1677_window());
    EPD_TRY(miaoyue_ssd1677_plane(0x24, bw, fill, chunk));
    if (!partial) EPD_TRY(miaoyue_ssd1677_plane(0x26, bw, fill, chunk));
    const uint8_t border = partial ? 0x80 : 0x01;
    const uint8_t update = partial ? 0xFF : 0xF7;
    EPD_TRY(miaoyue_ssd1677_register(0x3C, &border, 1));
    EPD_TRY(miaoyue_ssd1677_register(0x22, &update, 1));
    EPD_TRY(miaoyue_ssd1677_command(0x20));
    EPD_TRY(miaoyue_ssd1677_wait("refresh", true));
    /* Ordinary Miaoyue single-buffer flow synchronizes both controller RAM
     * banks after activation. A failed wait never reaches these writes. */
    EPD_TRY(miaoyue_ssd1677_window());
    EPD_TRY(miaoyue_ssd1677_plane(0x24, bw, fill, chunk));
    EPD_TRY(miaoyue_ssd1677_plane(0x26, bw, fill, chunk));
    s_miaoyue_ssd1677_baseline_valid = true;
    free(chunk);
    if (did_refresh) *did_refresh = true;
    ESP_LOGI(TAG, "Miaoyue SSD1677 update complete: mode=%s ctrl2=0x%02X row_order=479->0 baseline=ready elapsed_ms=%lld",
             partial ? "differential" : "full", update,
             (long long)((esp_timer_get_time() - started) / 1000));
    return ESP_OK;
epd_fail:
    free(chunk);
    return miaoyue_ssd1677_fail(epd_err);
}

static esp_err_t miaoyue_ssd1677_write_image(const uint8_t *bw, uint8_t fill)
{
    return miaoyue_ssd1677_update(bw, fill, false, NULL);
}

static esp_err_t miaoyue_ssd1677_display_fast(const uint8_t *bw, bool *did_refresh)
{
    return miaoyue_ssd1677_update(bw, 0xFF, true, did_refresh);
}

static esp_err_t miaoyue_ssd1677_refresh(void)
{
    /* Data writer already activated one waveform and synchronized old RAM. */
    return ESP_OK;
}

static esp_err_t miaoyue_ssd1677_sleep(void)
{
    esp_err_t epd_err = ESP_OK;
    static const uint8_t sleep = 0x01;
    /* Called with the display mutex only after system sleep is committed.
     * An uninitialized/failed controller must not receive a guessed command. */
    if (s_panel != EPD_PANEL_MIAOYUE_GDEY0426T82_BW || !s_panel_seq_done)
        return epd_failure(ESP_ERR_INVALID_STATE);
    EPD_TRY(configure_spi_device());
    EPD_TRY(miaoyue_ssd1677_wait("before-sleep", false));
    EPD_TRY(miaoyue_ssd1677_register(0x10, &sleep, 1));
    delay_ms_minimum(100);
    previous_bw_invalidate();
    s_panel_seq_done = false;
    atomic_store(&s_force_full_refresh_next, true);
    ESP_LOGI(TAG, "Miaoyue SSD1677 sleep accepted: ctrl=0x10 data=0x01 baseline=invalid");
    return ESP_OK;
epd_fail:
    return miaoyue_ssd1677_fail(epd_err);
}
