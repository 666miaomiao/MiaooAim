/* Compile the same unrestricted catalog and orientation gates as the USB build. */
#define main all_panels_main
#include "test_epd.c"
#undef main

int main(void)
{
    int selectable = 0, orientable = 0;
    for (int id = 0; id < EPD_PANEL_COUNT; ++id) {
        epd_panel_t p = (epd_panel_t)id;
        if (!panel_valid(p)) continue;
        bool eligible = (id == 0 || id == 26 || id == 27 || (id >= 35 && id <= 41));
        assert(epd_panel_supports_rotation(p) == eligible);
        if (id != 39) {
            ++selectable;
            if (eligible) ++orientable;
        }
        reset_fake(EPD_PANEL_42_BWR);
        int idle = epd_panel_default_busy_idle(p);
        assert(idle == 0 || idle == 1);
        assert(epd_stage_panel_rotation(p, idle, 90) == ESP_ERR_INVALID_ARG);
        assert(!nvs_writes);
        if (eligible) {
            assert(epd_stage_panel_rotation(p, idle, 180) == ESP_OK);
            epd_load_panel_from_nvs();
            assert(epd_rotation() == 180 && epd_pending_rotation() == 180);
            assert(epd_get_panel() == (epd_panel_t)(id == 39 ? 38 : id));
        } else {
            assert(epd_stage_panel_rotation(p, idle, 180) == ESP_ERR_INVALID_ARG);
            assert(epd_stage_panel_rotation(p, idle, 0) == ESP_ERR_INVALID_ARG);
            assert(!nvs_writes);
            assert(epd_stage_panel_config_with_driver(p, idle, NULL) == ESP_OK);
            saved_record.reserved[0] = 1; /* Stale value from a previous panel. */
            epd_load_panel_from_nvs();
            assert(!epd_rotation() && !epd_pending_rotation());
            assert(epd_get_panel() == p);
        }
    }
    assert(selectable == 58 && orientable == 9);
    reset_fake(EPD_PANEL_42_BWR);
    assert(epd_stage_panel_rotation(37, 1, 180) == ESP_OK);
    epd_load_panel_from_nvs();
    assert(epd_rotation() == 180);
    assert(epd_stage_panel_config_with_driver(64, 0, NULL) == ESP_OK);
    assert(epd_rotation() == 180 && epd_pending_rotation() == 0);
    epd_load_panel_from_nvs();
    assert(epd_get_panel() == 64 && epd_rotation() == 0);
    assert(epd_stage_panel_config_with_driver(26, 0, NULL) == ESP_OK);
    epd_load_panel_from_nvs();
    assert(epd_get_panel() == 26 && epd_rotation() == 0);
    assert(epd_stage_panel_rotation(26, 0, 180) == ESP_OK);
    epd_load_panel_from_nvs();
    assert(epd_rotation() == 180);
    assert(!spi_calls && !config_lock_depth && !mutex_depth);
    puts("PASS 58 community presets, 9 rotatable, legacy 39, 37->64->26 and stale state");
    return 0;
}
