/* ID8 P426010: Waveshare EPD_4in26.c, pinned
 * d28b3c4cfc78eef1c6cd6e6e3013654e449d2864, MIT.
 * Full Base writes both RAMs. Display_Part writes 24 only and activates FF.
 * See docs/p426010-partial-refresh.md for source and coordinate contract.
 */
static esp_err_t ws426_prepare_full(void)
{
    esp_err_t epd_err = ESP_OK;
    if (!panel_is_ws426_bw()) return ESP_OK;
    bool restore_window = s_ws426_partial_active;
    previous_bw_invalidate();
    if (restore_window) {
        EPD_TRY(ws_426_bw_init());
        s_panel_seq_done = true;
    }
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t ws426_display_partial(const uint8_t *bw, bool *did_refresh)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *chunk = NULL;
    if (did_refresh) *did_refresh = false;
    if (!panel_is_ws426_bw() || !bw || !s_panel_seq_done ||
        !previous_bw_matches_current_panel()) return epd_failure(ESP_ERR_INVALID_STATE);
    epd_dirty_rect_t dirty;
    if (!epd_find_dirty_rect(s_previous_bw, bw, &dirty)) {
        ESP_LOGI(TAG, "P426010 partial skipped: pixels unchanged");
        return ESP_OK;
    }
    chunk = heap_caps_malloc(1000, MALLOC_CAP_DMA);
    if (!chunk) return epd_failure(ESP_ERR_NO_MEM);
    const int64_t started = esp_timer_get_time();
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(100);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms_minimum(100);
    EPD_TRY(epd_wait_ready("partial-reset", false));
    EPD_TRY(cmd1(0x18, 0x80));
    EPD_TRY(cmd1(0x3C, 0x80));
    /* Explicit reset default (SSD1677 Table8-3): X+/Y+, local rows in order.
     * Full uses the existing separate 01 / descending-Y reference sequence. */
    EPD_TRY(cmd1(0x11, 0x03));
    int x1 = dirty.x + dirty.w - 1, y1 = dirty.y + dirty.h - 1;
    EPD_TRY(cmd4(0x44, dirty.x & 255, dirty.x >> 8, x1 & 255, x1 >> 8));
    EPD_TRY(cmd4(0x45, dirty.y & 255, dirty.y >> 8, y1 & 255, y1 >> 8));
    EPD_TRY(cmd2(0x4E, dirty.x & 255, dirty.x >> 8));
    EPD_TRY(cmd2(0x4F, dirty.y & 255, dirty.y >> 8));
    EPD_TRY(epd_cmd(0x24));
    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    int row_bytes = dirty.w / 8;
    int rows_per_chunk = 1000 / row_bytes;
    for (int row = 0; row < dirty.h; ) {
        int rows = dirty.h - row;
        if (rows > rows_per_chunk) rows = rows_per_chunk;
        for (int n = 0; n < rows; n++)
            memcpy(chunk + n * row_bytes,
                   bw + (dirty.y + row + n) * 100 + dirty.x / 8, (size_t)row_bytes);
        EPD_TRY(spi_tx(chunk, (size_t)rows * row_bytes));
        row += rows;
    }
    EPD_TRY(cmd1(0x22, 0xFF));
    EPD_TRY(epd_cmd(0x20));
    EPD_TRY(epd_wait_ready("refresh", true));
    delay_ms_minimum(20);
    /* The official repeated-partial example writes no 26 between FF jobs.
     * Advance our comparison image only after the controller completion. */
    memcpy(s_previous_bw, bw, 48000);
    s_ws426_partial_active = true;
    ++s_ws426_partial_count;
    if (did_refresh) *did_refresh = true;
    ESP_LOGI(TAG, "P426010 window partial complete: x=%d y=%d w=%d h=%d bytes=%d ctrl2=0xFF count=%u/%u elapsed_ms=%lld",
             dirty.x, dirty.y, dirty.w, dirty.h, row_bytes * dirty.h,
             s_ws426_partial_count, WS426_PARTIAL_REFRESH_LIMIT,
             (long long)((esp_timer_get_time() - started) / 1000));
    free(chunk);
    return ESP_OK;
epd_fail:
    free(chunk);
    return epd_failure(epd_err);
}
