/* Private EPD implementation: catalog. Single translation unit; preserve model-specific sequences. */
bool epd_panel_supports_rotation(epd_panel_t panel)
{
    /* Fixed persisted IDs with size_hundredths == 420. Keep 39 readable as
     * the legacy alias of 38, but never include the 4.26-inch panels. */
    switch (panel) {
    case EPD_PANEL_42_BWR:
    case EPD_PANEL_REF_UC8176_42_BW:
    case EPD_PANEL_REF_UC8176_42_BWR:
    case EPD_PANEL_REF_SSD1619_42_BW:
    case EPD_PANEL_REF_SSD1619_42_BWR:
    case EPD_PANEL_REF_JD79668_42_BWRY:
    case EPD_PANEL_REF_SSD1683_42_BWR:
    case EPD_PANEL_REF_SSD1683_42_LEGACY:
    case EPD_PANEL_REF_SSD1683_42_BW:
    case EPD_PANEL_FPC194_SSD1683_42_BWR:
        return true;
    default:
        return false;
    }
}

static bool panel_valid(epd_panel_t panel)
{
    if (panel < 0 || panel >= EPD_PANEL_COUNT || !s_specs[panel].name) return false;
#if defined(MSP_EDITION_42) && MSP_EDITION_42
    return epd_panel_supports_rotation(panel);
#else
    return true;
#endif
}

static const epd_panel_desc_t *panel_desc(void)
{
    if (!panel_valid(s_panel))
        s_panel = EPD_PANEL_42_BWR;
    return &s_specs[s_panel];
}


static epd_panel_t panel_normalize(epd_panel_t panel)
{
    return panel == EPD_PANEL_REF_SSD1683_42_LEGACY
               ? EPD_PANEL_REF_SSD1683_42_BWR
               : panel;
}


int  epd_width(void)       { return panel_desc()->w; }

int  epd_height(void)      { return panel_desc()->h; }

int  epd_plane_bytes(void) { return panel_desc()->w * panel_desc()->h / 8; }

bool epd_has_red(void)     { return panel_desc()->has_red; }

bool epd_has_yellow(void)  { return panel_desc()->has_yellow; }

epd_panel_t epd_get_panel(void) { return s_panel; }


uint32_t epd_refresh_capabilities(void)
{
    return EPD_REFRESH_CAP_FULL | panel_desc()->optional_refresh_caps;
}


bool epd_refresh_mode_supported(epd_refresh_mode_t mode)
{
    const epd_panel_desc_t *d = panel_desc();
    const bool color = d->has_red || d->has_yellow;
    switch (mode) {
    case EPD_REFRESH_FULL:
        return true;
    case EPD_REFRESH_FAST:
        return (d->optional_refresh_caps &
                (color ? EPD_REFRESH_CAP_FAST_COLOR : EPD_REFRESH_CAP_FAST_BW)) != 0;
    case EPD_REFRESH_PARTIAL:
        return (d->optional_refresh_caps &
                (color ? EPD_REFRESH_CAP_PARTIAL_COLOR : EPD_REFRESH_CAP_PARTIAL_BW)) != 0;
    default:
        return false;
    }
}


const char *epd_refresh_mode_name(epd_refresh_mode_t mode)
{
    switch (mode) {
    case EPD_REFRESH_FULL: return "full";
    case EPD_REFRESH_FAST: return "fast";
    case EPD_REFRESH_PARTIAL: return "partial";
    case EPD_REFRESH_CLOCK_TICK: return "clock-tick";
    default: return "invalid";
    }
}


static bool panel_is_atc_29_flexible(void)
{
    return s_panel == EPD_PANEL_HINK_SSD1619_29_BWR ||
           s_panel == EPD_PANEL_ATC_UC8151_29_BWR;
}


static bool panel_is_hink_29(void)
{
    return s_panel == EPD_PANEL_HINK_SSD1619_29_BWR;
}


static bool panel_is_ssd16xx_213_bw(void)
{
    return s_panel == EPD_PANEL_SSD16XX_213_BW;
}


static bool panel_is_gd7965_uc8179_75_bw(void)
{
    return s_panel == EPD_PANEL_GD7965_UC8179_75_BW;
}


static bool panel_is_visionpeak_ei0583_bw(void)
{
    return s_panel == EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW;
}


static bool panel_is_visionpeak_wf0750(void)
{
    return s_panel == EPD_PANEL_VISIONPEAK_WF0750T8_BW ||
           s_panel == EPD_PANEL_VISIONPEAK_WF0750_BWR;
}


static bool panel_uses_hink_ssd1619_wire_format(void)
{
    return panel_is_hink_29() || panel_is_ssd16xx_213_bw();
}


static bool panel_is_ws426_bw(void)
{
    return s_panel == EPD_PANEL_WS_426_BW;
}


static bool panel_is_ref_ssd1683_bwr(void)
{
    return s_panel == EPD_PANEL_REF_SSD1683_42_BWR ||
           s_panel == EPD_PANEL_REF_SSD1683_42_LEGACY ||
           s_panel == EPD_PANEL_FPC194_SSD1683_42_BWR;
}


static bool panel_is_ref_uc42_bwr(void)
{
    return s_panel == EPD_PANEL_REF_UC8176_42_BWR;
}


static bool panel_is_jd796xx(void)
{
    return panel_desc()->data_mode == EPD_CMD_DATA_JD796XX_2BPP;
}


static bool panel_is_jd79668_42(void)
{
    return s_panel == EPD_PANEL_REF_JD79668_42_BWRY;
}


static bool panel_is_ssd1667_102(void)
{
    return s_panel == EPD_PANEL_REF_SSD1667_102_BWR;
}


static bool panel_is_ssd2677_97(void)
{
    return s_panel == EPD_PANEL_REF_SSD2677_97_BWRY;
}


static bool panel_is_uc8253_37(void)
{
    return s_panel == EPD_PANEL_GDEY037T03_UC8253_BW;
}


static bool panel_is_uc8179_75_bwr(void)
{
    return s_panel == EPD_PANEL_REF_UC8179_75_BWR;
}


static bool panel_is_e6_6c(void)
{
    return epd_panel_has_full_color(s_panel);
}


static bool panel_uses_bwry_2bpp(void)
{
    return panel_desc()->data_mode == EPD_CMD_DATA_JD796XX_2BPP ||
           panel_desc()->data_mode == EPD_CMD_DATA_SSD2677_2BPP;
}


static bool panel_is_42_400x300(void)
{
    return s_panel == EPD_PANEL_42_BWR ||
           s_panel == EPD_PANEL_REF_UC8176_42_BW ||
           s_panel == EPD_PANEL_REF_UC8176_42_BWR ||
           s_panel == EPD_PANEL_REF_SSD1619_42_BW ||
           s_panel == EPD_PANEL_REF_SSD1619_42_BWR ||
           s_panel == EPD_PANEL_REF_SSD1683_42_BWR ||
           s_panel == EPD_PANEL_REF_SSD1683_42_LEGACY ||
           s_panel == EPD_PANEL_REF_SSD1683_42_BW ||
           s_panel == EPD_PANEL_FPC194_SSD1683_42_BWR;
}


static bool panel_uses_noninverted_ssd16xx_red_plane(void)
{
    return panel_is_ref_ssd1683_bwr() ||
           s_panel == EPD_PANEL_HINK_E075A07_A0_BWR ||
           s_panel == EPD_PANEL_REF_SSD1667_102_BWR;
}


static bool panel_uses_inverted_ssd16xx_black_plane(void)
{
    return s_panel == EPD_PANEL_REF_SSD1667_102_BWR;
}


static bool panel_needs_inverted_black_plane(void)
{
    /* The pinned ATC unissd source sends 1=black ink with 0x21=08.
     * MSP stores 1=white, so convert only these four reviewed tag profiles.
     * The red plane already uses 1=red and must stay unchanged. */
    return panel_uses_hink_ssd1619_wire_format() ||
           s_panel == EPD_PANEL_ATC_SSD1619_16_BWR ||
           s_panel == EPD_PANEL_ATC_SSD1619_22_BWR ||
           s_panel == EPD_PANEL_ATC_SSD1619_26_BWR ||
           s_panel == EPD_PANEL_ATC_PEGHOOK_13_BWR;
}


int epd_panel_default_busy_idle(epd_panel_t panel)
{
    if (!panel_valid(panel))
        return -1;
    return s_specs[panel].default_busy_idle;
}


const char *epd_panel_name(epd_panel_t panel)
{
    return panel_valid(panel) ? s_specs[panel_normalize(panel)].name : "Unknown panel";
}


bool epd_panel_image_profile(epd_panel_t panel, epd_image_profile_t *out)
{
    if (!out || !panel_valid(panel))
        return false;
    *out = s_image_profiles[panel_normalize(panel)];
    return true;
}
