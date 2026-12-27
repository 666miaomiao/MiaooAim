static void test_panel_control_timing(void)
{
    const epd_panel_t ssd1683_panels[] = {
        EPD_PANEL_REF_SSD1683_42_BWR,
        EPD_PANEL_REF_SSD1683_42_BW,
        EPD_PANEL_FPC194_SSD1683_42_BWR,
    };
    for (size_t i = 0; i < sizeof(ssd1683_panels) / sizeof(ssd1683_panels[0]); ++i) {
        epd_panel_t panel = ssd1683_panels[i];
        reset_fake(panel);
        fake_tick_ms = 10;
        assert(s_specs[panel].init() == ESP_OK);
        assert(reset_trace_count == 3 && reset_levels[1] == 0 && reset_levels[2] == 1);
        assert(reset_times[2] - reset_times[1] >= 2);
    }

    reset_fake(EPD_PANEL_GDEY037T03_UC8253_BW);
    fake_tick_ms = 10;
    /* The fake schedules BUSY to assert 20 ms after PON or POF. */
    assert(uc8253_init() == ESP_OK);
    assert(last_cmd == 0x50 && s_last_wait_saw_busy_phase && now_ms >= busy_until);
    assert(uc8253_refresh() == ESP_OK);
    assert(last_cmd == 0x07 && s_last_wait_saw_busy_phase && now_ms >= busy_until);

    reset_fake(EPD_PANEL_GDEY037T03_UC8253_BW);
    fake_tick_ms = 10;
    busy_mode = BUSY_IDLE;
    assert(uc8253_init() == ESP_ERR_TIMEOUT);
    assert(last_cmd == 0x04 && !s_last_wait_saw_busy_phase);

    reset_fake(EPD_PANEL_GDEY037T03_UC8253_BW);
    fake_tick_ms = 10;
    stuck_on_poweroff = 1;
    assert(uc8253_refresh() == ESP_ERR_TIMEOUT);
    assert(last_cmd == 0x02 && s_last_wait_saw_busy_phase);
}
