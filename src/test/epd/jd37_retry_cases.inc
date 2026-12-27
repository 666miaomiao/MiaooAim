/* Production driver recovery with simulated BUSY and SPI faults. */
static void jd37_retry_probe(void)
{
    assert(xSemaphoreTake(s_epd_mutex, portMAX_DELAY) == pdTRUE);
    jd37_probe_tone16_locked();
    xSemaphoreGive(s_epd_mutex);
}

static esp_err_t jd37_retry_show(bool native)
{
    fb_t *fb = fb_create();
    assert(fb);
    if (native) {
        fb->jd37_tone16 = heap_caps_malloc(EPD_JD37_TONE16_IMAGE_BYTES, MALLOC_CAP_8BIT);
        assert(fb->jd37_tone16);
        memset(fb->jd37_tone16, 0, EPD_JD37_TONE16_IMAGE_BYTES);
    }
    return epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, current_epoch);
}

static void test_jd37_tone16_retry(void)
{
    const epd_panel_t panel = EPD_PANEL_REF_JD79668_42_BWRY;
    reset_fake(panel);
    jd37_l04_stock = jd37_expect_tone16_writes = jd37_linear_lut_readback = true;
    jd37_retry_probe();
    assert(epd_supports_jd37_tone16(panel));

    busy_mode = BUSY_STUCK;
    assert(jd37_retry_show(true) == ESP_ERR_TIMEOUT);
    assert(epd_supports_jd37_tone16(panel));
    assert(!data_bytes_by_cmd[0x20] && !refreshes && !s_spi_jd37_read_transport);

    busy_mode = BUSY_AUTO;
    assert(jd37_retry_show(true) == ESP_OK);
    assert(jd37_reg_lut_reads == EPD_JD37_TONE16_PASSES && refreshes == 1 + EPD_JD37_TONE16_PASSES);
    assert(!alloc_count && !mutex_depth && !s_spi_jd37_read_transport);

    reset_fake(panel);
    jd37_l04_stock = true;
    busy_mode = BUSY_STUCK;
    jd37_retry_probe();
    assert(!epd_supports_jd37_tone16(panel) && !jd37_dump_reads);

    busy_mode = BUSY_AUTO;
    fail_spi_at = spi_calls + 1; /* The first runtime fingerprint read fails. */
    assert(jd37_retry_show(false) == ESP_OK && refreshes == 1);
    assert(!epd_supports_jd37_tone16(panel) && !jd37_dump_reads);
    assert(jd37_retry_show(false) == ESP_OK && refreshes == 2);
    assert(!epd_supports_jd37_tone16(panel) && !jd37_dump_reads);
    now_ms = (s_jd37_retry_after_us + 999) / 1000;
    assert(jd37_retry_show(false) == ESP_OK && refreshes == 3);
    assert(epd_supports_jd37_tone16(panel) && jd37_dump_reads == 1);
    assert(!data_bytes_by_cmd[0x20] && !alloc_count && !mutex_depth);

    reset_fake(panel);
    jd37_retry_probe(); /* Successful read of a different panel's fingerprint. */
    assert(atomic_load(&s_jd37_fingerprint) == JD37_FINGERPRINT_MISMATCH);
    const int mismatch_reads = jd37_dump_reads;
    jd37_l04_stock = true;
    assert(jd37_retry_show(false) == ESP_OK);
    assert(!epd_supports_jd37_tone16(panel) && jd37_dump_reads == mismatch_reads);
    assert(!data_bytes_by_cmd[0x20] && !alloc_count && !mutex_depth);
}
