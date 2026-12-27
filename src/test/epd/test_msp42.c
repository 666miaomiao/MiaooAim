/* Compile the production catalog and NVS paths with the compact edition selected. */
#define main all_panels_main
#include "test_epd.c"
#undef main

static void check_incompatible(bool legacy)
{
    reset_fake(EPD_PANEL_42_BWR);
    if (legacy) {
        saved_panel = 64; /* 4.26 inch, not 4.2 */
        saved_idle = 1;
        saved_driver = AC073_QC;
        saved_ac057_driver = 1;
    } else {
        saved_record = (epd_config_record_t){.version=1, .panel=55, .busy_idle=1,
                                           .ac073_driver=AC073_QC, .ac057_driver=1};
        saved_record_size = sizeof(saved_record);
    }
    epd_load_panel_from_nvs();
    assert(epd_panel_config_boot_blocked() && epd_panel_config_can_recover());
    assert(epd_init() == ESP_ERR_INVALID_STATE && !epd_is_ready() && !spi_calls && !nvs_writes);
    epd_panel_t id;
    assert(epd_get_saved_panel_config(&id, NULL) == ESP_ERR_INVALID_STATE);
    assert(epd_stage_panel_config_with_driver(37, 1, NULL) == ESP_ERR_INVALID_STATE);
    assert(epd_recover_panel_config_with_driver(8, 0, NULL) == ESP_ERR_INVALID_ARG);
    assert(!nvs_writes && !config_lock_depth && !mutex_depth);
    assert(epd_recover_panel_config_with_driver(39, 0, NULL) == ESP_OK);
    assert(saved_record.panel == 38 && saved_record.busy_idle == 0);
    assert(saved_record.ac073_driver == AC073_QC && saved_record.ac057_driver == 1);
    assert(nvs_writes == 1 && !spi_calls && !config_lock_depth && !mutex_depth);
    epd_load_panel_from_nvs();
    assert(!epd_panel_config_boot_blocked() && epd_get_panel() == 38);
}

static void check_rotation_config(void)
{
    reset_fake(37);
    saved_panel = 37;
    saved_idle = saved_jd37_smart = 1;
    epd_load_panel_from_nvs();
    assert(!epd_rotation() && !epd_pending_rotation() && !nvs_writes);
    const int invalid[] = {-180, 1, 90, 179, 181, 270, 360};
    for (size_t i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i)
        assert(epd_stage_panel_rotation(37, 1, invalid[i]) == ESP_ERR_INVALID_ARG);
    assert(epd_stage_panel_rotation(64, 1, 180) == ESP_ERR_INVALID_ARG && !nvs_writes);
    assert(epd_stage_panel_rotation(37, 1, 180) == ESP_OK);
    assert(epd_pending_rotation() == 180 && epd_rotation() == 0);
    assert(epd_stage_panel_rotation(37, 1, 0) == ESP_OK);
    assert(!epd_lock_for_config_restart()); /* Revert cancels a queued reboot. */
    assert(epd_stage_panel_rotation(37, 1, 180) == ESP_OK);
    assert(epd_lock_for_config_restart() && !epd_is_ready());
    nvs_config_unlock();
    xSemaphoreGive(s_epd_mutex);
    epd_load_panel_from_nvs();
    assert(epd_rotation() == 180 && epd_pending_rotation() == 180);
    assert(epd_get_panel() == 37 && epd_busy_idle_level() == 1 && epd_jd37_smart_enabled());
    assert(!epd_lock_for_config_restart() && !config_lock_depth && !mutex_depth);
    /* Older clients omit rotation when editing BUSY or changing the panel. */
    assert(epd_stage_panel_config_with_driver(26, 0, NULL) == ESP_OK);
    epd_load_panel_from_nvs();
    assert(epd_rotation() == 180 && epd_get_panel() == 26 && epd_busy_idle_level() == 0);
    nvs_error_commit = ESP_FAIL;
    assert(epd_stage_panel_rotation(26, 0, 0) == ESP_FAIL);
    assert(epd_rotation() == 180 && epd_pending_rotation() == 180 && !config_lock_depth);
    nvs_error_commit = 0;
    assert(epd_stage_panel_rotation(26, 0, 0) == ESP_OK);
    epd_load_panel_from_nvs();
    assert(epd_rotation() == 0 && !spi_calls);
    saved_record.reserved[0] = 0xff;
    epd_load_panel_from_nvs();
    assert(epd_rotation() == 0 && !epd_panel_config_boot_blocked());
}

static unsigned packed_pixel(const uint8_t *p, unsigned i, unsigned bits)
{
    unsigned offset = i * bits;
    return (p[offset / 8] >> (8 - bits - offset % 8)) & ((1u << bits) - 1);
}

static void check_rotation_packing(void)
{
    reset_fake(37);
    for (unsigned bits = 1; bits <= 8; bits *= 2) {
        const size_t bytes = 15000 * bits;
        uint8_t *src = malloc(bytes), *dst = malloc(bytes);
        assert(src && dst);
        for (unsigned i = 0; i < bytes; ++i)
            src[i] = (uint8_t)(i * 79u + i / 149u);
        memcpy(dst, src, bytes);
        if (bits == 2 || bits == 4) {
            assert(epd_stage_panel_rotation(37, 1, 0) == ESP_OK);
            epd_load_panel_from_nvs();
            epd_orient_gray_frame(dst, bytes);
            assert(!memcmp(src, dst, bytes));
            assert(epd_stage_panel_rotation(37, 1, 180) == ESP_OK);
            epd_load_panel_from_nvs();
            epd_orient_gray_frame(dst, bytes);
        } else {
            rotate_plane_180(dst, bytes, bits);
        }
        for (unsigned i = 0; i < 120000; ++i)
            assert(packed_pixel(dst, i, bits) == packed_pixel(src, 119999 - i, bits));
        rotate_plane_180(dst, bytes, bits);
        assert(!memcmp(src, dst, bytes));
        free(src);
        free(dst);
    }
}

static void check_rotation_clock(unsigned y, bool inverted)
{
    j37_case_setup(true);
    assert(epd_stage_panel_rotation(37, 1, inverted ? 180 : 0) == ESP_OK);
    epd_load_panel_from_nvs();
    uint8_t *wire = malloc(30000);
    assert(wire);
    const unsigned left = inverted ? 68 : 272;
    const unsigned top = inverted ? 300 - (y + 90) : y - 2;
    const uint8_t window[] = {left >> 8, left, (left + 59) >> 8, left + 59,
                              top >> 8, top, (top + 91) >> 8, top + 91, 1};
    for (unsigned pass = 0; pass < 4; ++pass) {
        fb_t *fb = j37_case_frame(y, pass == 1);
        if (pass == 3) fb_pixel(fb, 1, 1, COLOR_BLACK); /* Outside digit: full refresh. */
        wire_capture = wire;
        wire_length = 0;
        wire_capacity = 30000;
        assert(epd_display_fb_free_mode_epoch(fb, pass ? EPD_REFRESH_CLOCK_TICK : EPD_REFRESH_FULL,
                                              current_epoch) == ESP_OK);
        wire_capture = NULL;
        assert(wire_length == 30000 && refreshes == (int)pass + 1);
        if (!pass || pass == 3) j37_case_check_drf(pass, 8, y);
        else {
            assert(jd37_drf_pll[pass] == (pass == 1 ? 6 : 7));
            assert(!memcmp(jd37_drf_windows[pass], window, sizeof(window)));
        }
        /* Decode each physical SPI pixel and compare against logical test artwork. */
        for (unsigned row = 0; row < 300; ++row) for (unsigned x = 0; x < 400; ++x) {
            unsigned expected = 1;
            if (pass == 1) expected = x >= 274 && x < 281 && row >= y+50 && row < y+74;
            else if (x >= 24 && x < 44 && row >= 152 && row < 168) expected = 3;
            else if (x >= 370 && x < 382 && row >= 30 && row < 62) expected = 2;
            else if (x >= 288 && x < 312 && row >= y+2 && row < y+8) expected = 0;
            else if (pass == 3 && x == 1 && row == 1) expected = 0;
            assert(jd37_card_pixel(wire, inverted ? 399-x : x, inverted ? 299-row : row) == expected);
        }
    }
    free(wire);
}

static void check_rotation_borrowed(void)
{
    j37_case_setup(false);
    assert(epd_stage_panel_rotation(37, 1, 180) == ESP_OK);
    epd_load_panel_from_nvs();
    fb_t *fb = j37_case_frame(43, true);
    uint8_t *snapshot = malloc(45000);
    assert(snapshot);
    memcpy(snapshot, fb->black, 45000);
    int before = alloc_count;
    fail_alloc_at = alloc_calls + 1;
    assert(epd_display_from_buffer(fb) == ESP_ERR_NO_MEM);
    assert(!memcmp(fb->black, snapshot, 45000) && !refreshes && alloc_count == before);
    assert(epd_display_from_buffer(fb) == ESP_OK);
    assert(!memcmp(fb->black, snapshot, 45000) && refreshes == 1 && alloc_count == before);
    fail_spi_at = spi_calls + 1;
    assert(epd_display_from_buffer(fb) != ESP_OK);
    assert(!memcmp(fb->black, snapshot, 45000) && !mutex_depth && alloc_count == before);
    free(snapshot);
    fb_destroy(fb);
    assert(!alloc_count);
}

int main(void)
{
    for (int id=0; id<=EPD_PANEL_COUNT; ++id) {
        const bool allowed = id==0 || id==26 || id==27 || (id>=35 && id<=41);
        reset_fake(EPD_PANEL_42_BWR);
        assert(panel_valid((epd_panel_t)id) == allowed);
        assert((epd_panel_default_busy_idle((epd_panel_t)id) >= 0) == allowed);
        if (!allowed) {
            assert(epd_set_panel((epd_panel_t)id) == ESP_ERR_INVALID_ARG);
            assert(epd_stage_panel_config_with_driver((epd_panel_t)id, 0, NULL) == ESP_ERR_INVALID_ARG);
            assert(epd_get_panel() == 0 && !nvs_writes && !spi_calls);
        } else {
            saved_panel = id;
            epd_load_panel_from_nvs();
            assert(epd_get_panel() == (epd_panel_t)(id == 39 ? 38 : id));
            assert(!epd_panel_config_boot_blocked() && !nvs_writes && !spi_calls);
        }
    }
    check_incompatible(false);
    check_incompatible(true);
    check_rotation_config();
    check_rotation_packing();
    check_rotation_clock(18, false);
    check_rotation_clock(43, false);
    check_rotation_clock(18, true);
    check_rotation_clock(43, true);
    check_rotation_borrowed();
    puts("PASS 0/180 rotation, NVS staging, 1/2/4/8bpp packing, JD37 SPI and borrowed inputs");
    puts("PASS msp42 fixed IDs, compact NVS migration and recovery");
    return 0;
}
