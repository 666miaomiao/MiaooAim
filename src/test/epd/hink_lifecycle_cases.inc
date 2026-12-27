/* Exercise the production persisted-config/init path, not only a mock that
 * starts with epd_ready=true. This cannot establish physical optical output. */
static void test_hink_boot_lifecycle(void)
{
    const struct { epd_panel_t panel; int width, height, idle; } panels[] = {
        {EPD_PANEL_HINK_E037A16_BW, 240, 416, 1},
        {EPD_PANEL_HINK_E0154A05_BW, 200, 200, 0},
        {EPD_PANEL_E029A01_BW, 128, 296, 0},
    };
    for (size_t p = 0; p < sizeof(panels) / sizeof(panels[0]); ++p) {
        const epd_panel_t panel = panels[p].panel;
        const int idle = panels[p].idle;
        reset_fake(EPD_PANEL_42_BWR);
        assert(epd_stage_panel_config_with_driver(panel, idle, NULL) == ESP_OK);
        assert(s_panel == EPD_PANEL_42_BWR && saved_record.panel == panel);
        assert(!spi_calls && !gpio_calls);
        assert(epd_init() == ESP_OK);
        assert(epd_is_ready() && s_panel == panel && s_panel_seq_done);
        assert(epd_busy_idle_level() == idle && !refreshes && !complete_count);
        const size_t pb = (size_t)(panels[p].width / 8) * (size_t)panels[p].height;
        assert(epd_plane_bytes() == (int)pb);
        uint8_t *bw = malloc(pb);
        assert(bw);
        fb_t fb = {.width = panels[p].width, .height = panels[p].height,
                   .row_bytes = panels[p].width / 8, .plane_bytes = (int)pb, .black = bw};
        for (int frame = 0; frame < 3; ++frame) {
            memset(bw, frame == 0 ? 0x00 : frame == 1 ? 0xFF : 0xA5, pb);
            const int old_resets = resets;
            assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
            if (panel == EPD_PANEL_HINK_E037A16_BW) {
                const uint8_t cdi = first_data_by_cmd[0x50][0];
                /* Physical old contents may be black, white or unknown after
                 * boot; the commanded transition must depend on NEW only. */
                for (unsigned old = 0; old <= 1; ++old)
                    for (unsigned next = 0; next <= 1; ++next)
                        assert(hink65_lut_for_bits(cdi, next, old) ==
                               (next ? HINK65_LUT_KW : HINK65_LUT_WK));
            }
            assert(refreshes == frame + 1 && complete_count == frame + 1);
            assert(!s_panel_seq_done && epd_is_ready() && !alloc_count && !mutex_depth);
            /* First frame uses boot initialization; sleeping frames re-init. */
            assert(frame == 0 ? resets == old_resets : resets > old_resets);
        }
        /* A transfer failure must invalidate init and allow a clean retry. */
        const int completed = complete_count;
        fail_spi_at = spi_calls + 1;
        assert(epd_display_from_buffer(&fb) == SPI_FAULT);
        assert(!s_previous_bw_valid && atomic_load(&s_force_full_refresh_next));
        assert(!mutex_depth && !calls_after_error);
        assert(complete_count == completed && !s_panel_seq_done && !alloc_count);
        fail_spi_at = 0;
        injected = calls_after_error = 0;
        assert(epd_display_from_buffer(&fb) == ESP_OK);
        assert(complete_count == completed + 1 && !s_panel_seq_done && !alloc_count);
        free(bw);
    }
    puts("HINK boot lifecycle: persisted ID65/66/68 -> epd_init -> three frames/sleep -> failed transfer/retry passed");
}
