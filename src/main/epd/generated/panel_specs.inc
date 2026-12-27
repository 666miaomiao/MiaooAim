/* Generated from config/panels.json. Do not edit. */
static esp_err_t ac057tc1_init(void);
static esp_err_t ac057tc1_refresh(void);
static esp_err_t ac073tc1_init(void);
static esp_err_t ac073tc1_refresh(void);
static esp_err_t atc_dualssd_init(void);
static esp_err_t atc_uc8159_init(void);
static esp_err_t atc_uc8179_init(void);
static esp_err_t atc_ucvar29_init(void);
static esp_err_t atc_ucvar29_refresh(void);
static esp_err_t atc_ucvar43_init(void);
static esp_err_t atc_unissd_97_cursor_home(void);
static esp_err_t atc_unissd_97_init(void);
static esp_err_t atc_unissd_cursor_home(void);
static esp_err_t atc_unissd_init(void);
static esp_err_t cursor_none(void);
static esp_err_t e029a01_cursor_home(void);
static esp_err_t e029a01_init(void);
static esp_err_t e029a01_refresh(void);
static esp_err_t e6_37_init(void);
static esp_err_t e6_37_refresh(void);
static esp_err_t e6_gdeh037e01_init(void);
static esp_err_t e6_gdeh037e01_refresh(void);
static esp_err_t ed057tc1_init(void);
static esp_err_t ed057tc1_refresh(void);
static esp_err_t el057td1_init(void);
static esp_err_t el057td1_refresh(void);
static esp_err_t el057tr1_init(void);
static esp_err_t el057tr1_refresh(void);
static esp_err_t el073tf1_init(void);
static esp_err_t el073tf1_refresh(void);
static esp_err_t fpc194_ssd1683_cursor_home(void);
static esp_err_t fpc194_ssd1683_init(void);
static esp_err_t fpc194_ssd1683_refresh(void);
static esp_err_t fpc_c001_75_bwr_init(void);
static esp_err_t fpc_c001_75_bwr_refresh(void);
static esp_err_t gd7965_uc8179_75_bw_init(void);
static esp_err_t hink_e0154a05_cursor_home(void);
static esp_err_t hink_e0154a05_init(void);
static esp_err_t hink_e0154a05_refresh(void);
static esp_err_t hink_e037a16_init(void);
static esp_err_t hink_e037a16_refresh(void);
static esp_err_t hink_e0583a51_init(void);
static esp_err_t hink_e0583a51_refresh(void);
static esp_err_t hink_e075a07_init(void);
static esp_err_t hink_e075a07_refresh(void);
static esp_err_t hink_ssd1619_29_cursor_home(void);
static esp_err_t hink_ssd1619_29_init(void);
static esp_err_t hink_ssd1619_29_refresh(void);
static esp_err_t huawei_398_a0_init(void);
static esp_err_t huawei_398_a11_init(void);
static esp_err_t huawei_398_a1_init(void);
static esp_err_t huawei_398_a1_refresh(void);
static esp_err_t miaoyue_ssd1677_init(void);
static esp_err_t miaoyue_ssd1677_refresh(void);
static esp_err_t ref_jd79665_init(void);
static esp_err_t ref_jd79668_init(void);
static esp_err_t ref_jd796xx_cursor_home(void);
static esp_err_t ref_jd796xx_refresh(void);
static esp_err_t ref_ssd1619_cursor_home(void);
static esp_err_t ref_ssd1619_init(void);
static esp_err_t ref_ssd1667_102_cursor_home(void);
static esp_err_t ref_ssd1667_102_init(void);
static esp_err_t ref_ssd1667_102_refresh(void);
static esp_err_t ref_ssd1677_cursor_home(void);
static esp_err_t ref_ssd1677_init(void);
static esp_err_t ref_ssd1683_cursor_home(void);
static esp_err_t ref_ssd1683_init(void);
static esp_err_t ref_ssd1683_refresh(void);
static esp_err_t ref_ssd16xx_refresh(void);
static esp_err_t ref_ssd2677_97_cursor_home(void);
static esp_err_t ref_ssd2677_97_init(void);
static esp_err_t ref_ssd2677_97_refresh(void);
static esp_err_t ref_uc8159_init(void);
static esp_err_t ref_uc8179_75_bwr_init(void);
static esp_err_t ref_uc8179_75_bwr_refresh(void);
static esp_err_t ref_uc81xx_cursor_home(void);
static esp_err_t ref_uc81xx_init(void);
static esp_err_t ref_uc81xx_refresh(void);
static esp_err_t refresh_12(void);
static esp_err_t refresh_22_f7_20(void);
static esp_err_t refresh_atc_dualssd(void);
static esp_err_t refresh_power_on_12(void);
static esp_err_t ssd1619_init_sequence(void);
static esp_err_t ssd1619_refresh(void);
static esp_err_t ssd1680_266_bw_cursor_home(void);
static esp_err_t ssd1680_266_bw_init(void);
static esp_err_t ssd1680_266_bw_refresh(void);
static esp_err_t ssd16xx_213_bw_cursor_home(void);
static esp_err_t ssd16xx_213_bw_init(void);
static esp_err_t ssd16xx_213_bw_refresh(void);
static esp_err_t uc8179_init_sequence(void);
static esp_err_t uc8179_refresh(void);
static esp_err_t uc8253_init(void);
static esp_err_t uc8253_refresh(void);
static esp_err_t visionpeak_wf0750_bwr_init(void);
static esp_err_t visionpeak_wf0750t8_init(void);
static esp_err_t visionpeak_wf0750t8_refresh(void);
static esp_err_t ws_426_bw_cursor_home(void);
static esp_err_t ws_426_bw_init(void);
static esp_err_t ws_583_bwr_init(void);
static esp_err_t yms037_bwr_init(void);
static esp_err_t yms037_bwr_refresh(void);

static const epd_panel_desc_t s_specs[EPD_PANEL_COUNT] = {
    [EPD_PANEL_42_BWR] = { 400, 300, true, 0, false, EPD_CMD_DATA_24_26, "SSD1619 4.2\" BWR", ssd1619_init_sequence, ssd1619_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_583_BWR] = { 648, 480, true, 1, true, EPD_CMD_DATA_10_13, "UC8179 5.83\" BWR", uc8179_init_sequence, uc8179_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_WS_426_BW] = { 800, 480, false, 0, false, EPD_CMD_DATA_24_26, "P426010 4.26\" BW", ws_426_bw_init, refresh_22_f7_20, ws_426_bw_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = EPD_REFRESH_CAP_PARTIAL_BW },
    [EPD_PANEL_WS_583_BWR] = { 648, 480, true, 1, true, EPD_CMD_DATA_10_13, "Waveshare 5.83\" BWR B V2", ws_583_bwr_init, refresh_12, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_SSD1619_16_BWR] = { 200, 200, true, 0, false, EPD_CMD_DATA_24_26, "ATC/Solum 1.6\" BWR SSD1619", atc_unissd_init, refresh_22_f7_20, atc_unissd_cursor_home, .x_offset = 0, .mirror_v = true, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_SSD1619_22_BWR] = { 160, 296, true, 0, false, EPD_CMD_DATA_24_26, "ATC/Solum 2.2\" BWR SSD1619", atc_unissd_init, refresh_22_f7_20, atc_unissd_cursor_home, .x_offset = 8, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_SSD1619_26_BWR] = { 184, 360, true, 0, false, EPD_CMD_DATA_24_26, "ATC/Solum 2.6\" BWR SSD1619", atc_unissd_init, refresh_22_f7_20, atc_unissd_cursor_home, .x_offset = 8, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_HINK_SSD1619_29_BWR] = { 128, 296, true, 0, false, EPD_CMD_DATA_24_26, "HINK-E029A14-A1 2.9\" BWR SSD1619", hink_ssd1619_29_init, hink_ssd1619_29_refresh, hink_ssd1619_29_cursor_home, .x_offset = 8, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_UC8151_29_BWR] = { 168, 384, true, 1, false, EPD_CMD_DATA_10_13_DUMMY, "ATC/Solum 2.9\" BWR UC8151", atc_ucvar29_init, atc_ucvar29_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_UCVAR43_BWR] = { 152, 522, true, 1, false, EPD_CMD_DATA_10_13_DUMMY, "ATC/Solum 4.3\" BWR UC", atc_ucvar43_init, refresh_power_on_12, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_DUALSSD_585_BWR] = { 792, 272, true, 0, false, EPD_CMD_DATA_DUAL_SSD, "ATC/Solum 5.85\" BWR dual SSD", atc_dualssd_init, refresh_atc_dualssd, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_DUALSSD_585_BW] = { 792, 272, false, 0, false, EPD_CMD_DATA_DUAL_SSD, "ATC/Solum 5.85\" BW dual SSD", atc_dualssd_init, refresh_atc_dualssd, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_UC8159_60_BWR] = { 600, 448, true, 1, false, EPD_CMD_DATA_UC8159_INTERLEAVED, "ATC/Solum 6.0\" BWR UC8159", atc_uc8159_init, refresh_12, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_UC8179_74_BWR] = { 800, 480, true, 1, false, EPD_CMD_DATA_10_13, "ATC/Solum 7.4\" BWR UC8179", atc_uc8179_init, refresh_power_on_12, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_SSD_97_BWR] = { 960, 672, true, 0, false, EPD_CMD_DATA_24_26, "ATC/Solum 9.7\" BWR SSD", atc_unissd_97_init, refresh_22_f7_20, atc_unissd_97_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ATC_PEGHOOK_13_BWR] = { 144, 200, true, 0, false, EPD_CMD_DATA_24_26, "ATC/Solum 1.3\" peghook BWR SSD", atc_unissd_init, refresh_22_f7_20, atc_unissd_cursor_home, .x_offset = 8, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_UC8176_42_BW] = { 400, 300, false, 1, false, EPD_CMD_DATA_UC81XX_REF, "UC8176 4.2\" BW", ref_uc81xx_init, ref_uc81xx_refresh, ref_uc81xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = EPD_REFRESH_CAP_FAST_BW | EPD_REFRESH_CAP_PARTIAL_BW },
    [EPD_PANEL_REF_UC8176_42_BWR] = { 400, 300, true, 1, false, EPD_CMD_DATA_UC81XX_REF, "UC 4.2\" BWR reference", ref_uc81xx_init, ref_uc81xx_refresh, ref_uc81xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_UC8179_75_BW] = { 800, 480, false, 1, false, EPD_CMD_DATA_UC81XX_REF, "UC8179 7.5\" BW", ref_uc81xx_init, ref_uc81xx_refresh, ref_uc81xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_UC8179_75_BWR] = { 800, 480, true, 1, true, EPD_CMD_DATA_UC8179_75_BWR, "GDEY075Z08 7.5\" HD BWR UC8179", ref_uc8179_75_bwr_init, ref_uc8179_75_bwr_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = EPD_REFRESH_CAP_PARTIAL_COLOR },
    [EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW] = { 600, 448, false, 1, false, EPD_CMD_DATA_UC8159_INTERLEAVED, "Vision Peak EI0583T5PCZ 5.83\" BW", ref_uc8159_init, ref_uc81xx_refresh, ref_uc81xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_UC8159_75_LOW_BWR] = { 640, 384, true, 1, false, EPD_CMD_DATA_UC8159_INTERLEAVED, "UC8159 7.5\" low BWR", ref_uc8159_init, ref_uc81xx_refresh, ref_uc81xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_SSD1677_75_HD_BW] = { 880, 528, false, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "SSD1677 7.5\" HD BW", ref_ssd1677_init, ref_ssd16xx_refresh, ref_ssd1677_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_HINK_E075A07_A0_BWR] = { 880, 528, true, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "HINK-E075A07-A0 / GDEH075Z90 7.5\" 880x528 BWR", hink_e075a07_init, hink_e075a07_refresh, ref_ssd1677_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_JD79665_75_BWRY] = { 800, 480, true, 1, false, EPD_CMD_DATA_JD796XX_2BPP, "JD79665 7.5\" BWRY", ref_jd79665_init, ref_jd796xx_refresh, ref_jd796xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_SSD1619_42_BW] = { 400, 300, false, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "SSD1619A 4.2\" BW reference", ref_ssd1619_init, ref_ssd16xx_refresh, ref_ssd1619_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_SSD1619_42_BWR] = { 400, 300, true, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "SSD1619 4.2\" BWR", ref_ssd1619_init, ref_ssd16xx_refresh, ref_ssd1619_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_JD79668_42_BWRY] = { 400, 300, true, 1, false, EPD_CMD_DATA_JD796XX_2BPP, "JD79668 4.2\" BWRY", ref_jd79668_init, ref_jd796xx_refresh, ref_jd796xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_SSD1683_42_BWR] = { 400, 300, true, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "SSD1683 4.2\" BWR", ref_ssd1683_init, ref_ssd1683_refresh, ref_ssd1683_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_SSD1683_42_LEGACY] = { 400, 300, true, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "SSD1683 4.2\" BWR", ref_ssd1683_init, ref_ssd1683_refresh, ref_ssd1683_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_SSD1683_42_BW] = { 400, 300, false, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "SSD1683 4.2\" BW", ref_ssd1683_init, ref_ssd1683_refresh, ref_ssd1683_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_FPC194_SSD1683_42_BWR] = { 400, 300, true, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "FPC-194 4.2\" BWR SSD1683", fpc194_ssd1683_init, fpc194_ssd1683_refresh, fpc194_ssd1683_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_SSD1667_102_BWR] = { 960, 640, true, 0, false, EPD_CMD_DATA_24_26_SSD16XX, "SSD1667 10.2\" BWR", ref_ssd1667_102_init, ref_ssd1667_102_refresh, ref_ssd1667_102_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_E6_37_6C] = { 792, 528, true, 1, false, EPD_CMD_DATA_E6_3IN7_6C, "E6 3.7\" six-color 792x528", e6_37_init, e6_37_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_REF_SSD2677_97_BWRY] = { 960, 672, true, 1, false, EPD_CMD_DATA_SSD2677_2BPP, "SSD2677 9.7\" BWRY", ref_ssd2677_97_init, ref_ssd2677_97_refresh, ref_ssd2677_97_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_GDEY037T03_UC8253_BW] = { 416, 240, false, 1, false, EPD_CMD_DATA_UC8253_BW, "GDEY037T03 3.7\" BW UC8253", uc8253_init, uc8253_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = EPD_REFRESH_CAP_FAST_BW | EPD_REFRESH_CAP_PARTIAL_BW },
    [EPD_PANEL_REF_UC8159_75_LOW_BW] = { 640, 384, false, 0, false, EPD_CMD_DATA_UC8159_INTERLEAVED, "UC8159 7.5\" low BW", ref_uc8159_init, ref_uc81xx_refresh, ref_uc81xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_SSD16XX_213_BW] = { 128, 250, false, 0, false, EPD_CMD_DATA_24_26, "SSD16xx 2.13\" BW 128x250", ssd16xx_213_bw_init, ssd16xx_213_bw_refresh, ssd16xx_213_bw_cursor_home, .x_offset = 8, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_GD7965_UC8179_75_BW] = { 800, 480, false, 1, true, EPD_CMD_DATA_UC81XX_REF, "GD7965/UC8179 7.5\" BW 800x480", gd7965_uc8179_75_bw_init, ref_uc81xx_refresh, ref_uc81xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_E6_GDEH037E01_480X720] = { 480, 720, true, 1, false, EPD_CMD_DATA_E6_GDEH037E01_4BPP, "GDEH037E01 3.7\" E6 IST7601 480x720", e6_gdeh037e01_init, e6_gdeh037e01_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_OPM026AH_SSD1680_266_BW] = { 152, 296, false, 1, false, EPD_CMD_DATA_24_26, "OPM026AH 2.66\" BW SSD1680", ssd1680_266_bw_init, ssd1680_266_bw_refresh, ssd1680_266_bw_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_HUAWEI_398_A1_BWRY] = { 768, 552, true, 1, false, EPD_CMD_DATA_JD796XX_2BPP, "Huawei 3.98\" A1 BWRY JD79665 candidate", huawei_398_a1_init, huawei_398_a1_refresh, ref_jd796xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_HUAWEI_398_A1_202511_BWRY] = { 768, 552, true, 1, false, EPD_CMD_DATA_JD796XX_2BPP, "Huawei 3.98\" A1-202511 BWRY RAM-height candidate", huawei_398_a11_init, huawei_398_a1_refresh, ref_jd796xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_HUAWEI_398_A0_BWRY] = { 768, 552, true, 1, false, EPD_CMD_DATA_JD796XX_2BPP, "Huawei 3.98\" A0 BWRY bank-map candidate", huawei_398_a0_init, huawei_398_a1_refresh, ref_jd796xx_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_EL073TF1_E6] = { 800, 480, true, 1, false, EPD_CMD_DATA_EL073TF1_4BPP, "EL073TF1 7.3\" Spectra 6 800x480 (test)", el073tf1_init, el073tf1_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_AC073TC1_7C] = { 800, 480, true, 1, false, EPD_CMD_DATA_AC073TC1_4BPP, "AC073TC1 / P730010 7.3\" 800x480 seven-color", ac073tc1_init, ac073tc1_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_EL057TR1_BWR] = { 600, 448, true, 1, false, EPD_CMD_DATA_UC8159_INTERLEAVED, "EL057TR1 5.7\" 600x448 BWR", el057tr1_init, el057tr1_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_ED057TC1_BWY] = { 600, 448, false, 1, true, EPD_CMD_DATA_UC8159_INTERLEAVED, "ED057TC1 5.7\" 600x448 BWY (experimental)", ed057tc1_init, ed057tc1_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_AC057TC1_7C] = { 600, 448, true, 1, false, EPD_CMD_DATA_AC057TC1_4BPP, "AC057TC1 / AB1024-EGA 5.65\" 600x448 seven-color", ac057tc1_init, ac057tc1_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = true, .optional_refresh_caps = 0 },
    [EPD_PANEL_VISIONPEAK_WF0750T8_BW] = { 640, 384, false, 1, false, EPD_CMD_DATA_UC8159_INTERLEAVED, "Vision Peak WF0750T8 7.5\" 640x384 BW (reference)", visionpeak_wf0750t8_init, visionpeak_wf0750t8_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_VISIONPEAK_WF0750_BWR] = { 640, 384, true, 1, false, EPD_CMD_DATA_UC8159_INTERLEAVED, "Vision Peak WF0750 / WF0583CZ09 7.5\" 640x384 BWR (reference)", visionpeak_wf0750_bwr_init, visionpeak_wf0750t8_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_HINK_E0583A51_BW] = { 648, 480, false, 1, false, EPD_CMD_DATA_10_13, "HINK-E0583A51 5.83\" 648x480 BW (reference)", hink_e0583a51_init, hink_e0583a51_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_EL057TD1_BW] = { 600, 448, false, 1, false, EPD_CMD_DATA_EL057TD1_4BPP, "EL057TD1C5-ZBY 5.7\" 600x448 BW (reference)", el057td1_init, el057td1_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = EPD_REFRESH_CAP_PARTIAL_BW },
    [EPD_PANEL_FPC_C001_75_BWR] = { 800, 480, true, 1, false, EPD_CMD_DATA_10_13, "FPC-C001 7.5\" 800x480 BWR (reference)", fpc_c001_75_bwr_init, fpc_c001_75_bwr_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_MIAOYUE_GDEY0426T82_BW] = { 800, 480, false, 0, false, EPD_CMD_DATA_MIAOYUE_SSD1677, "Miaoyue GDEY0426T82 4.26\" 800x480 BW", miaoyue_ssd1677_init, miaoyue_ssd1677_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = EPD_REFRESH_CAP_FAST_BW | EPD_REFRESH_CAP_PARTIAL_BW },
    [EPD_PANEL_HINK_E037A16_BW] = { 240, 416, false, 1, false, EPD_CMD_DATA_UC8253_BW, "E037A16 3.7\" 240x416 BW (OTP reference)", hink_e037a16_init, hink_e037a16_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_HINK_E0154A05_BW] = { 200, 200, false, 0, false, EPD_CMD_DATA_24_26, "HINK-E0154A05 1.54\" 200x200 BW (reference)", hink_e0154a05_init, hink_e0154a05_refresh, hink_e0154a05_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_YMS037_BWR_REFERENCE] = { 240, 416, true, 1, true, EPD_CMD_DATA_10_13, "YMS037 3.7\" 240x416 BWR (ZJY reference)", yms037_bwr_init, yms037_bwr_refresh, cursor_none, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
    [EPD_PANEL_E029A01_BW] = { 128, 296, false, 0, false, EPD_CMD_DATA_24_26, "E029A01 2.9\" 128x296 BW (SSD1608 reference)", e029a01_init, e029a01_refresh, e029a01_cursor_home, .x_offset = 0, .mirror_v = false, .has_yellow = false, .optional_refresh_caps = 0 },
};

static const epd_image_profile_t s_image_profiles[EPD_PANEL_COUNT] = {
    [EPD_PANEL_42_BWR] = { 400, 300, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_583_BWR] = { 648, 480, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_WS_426_BW] = { 800, 480, "mono-v1", "bw", false, false },
    [EPD_PANEL_WS_583_BWR] = { 648, 480, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_SSD1619_16_BWR] = { 200, 200, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_SSD1619_22_BWR] = { 160, 296, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_SSD1619_26_BWR] = { 184, 360, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_HINK_SSD1619_29_BWR] = { 128, 296, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_UC8151_29_BWR] = { 168, 384, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_UCVAR43_BWR] = { 152, 522, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_DUALSSD_585_BWR] = { 792, 272, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_DUALSSD_585_BW] = { 792, 272, "mono-v1", "bw", false, false },
    [EPD_PANEL_ATC_UC8159_60_BWR] = { 600, 448, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_UC8179_74_BWR] = { 800, 480, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_SSD_97_BWR] = { 960, 672, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ATC_PEGHOOK_13_BWR] = { 144, 200, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_REF_UC8176_42_BW] = { 400, 300, "mono-v1", "bw", false, false },
    [EPD_PANEL_REF_UC8176_42_BWR] = { 400, 300, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_REF_UC8179_75_BW] = { 800, 480, "mono-v1", "bw", false, false },
    [EPD_PANEL_REF_UC8179_75_BWR] = { 800, 480, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW] = { 600, 448, "mono-v1", "bw", false, false },
    [EPD_PANEL_REF_UC8159_75_LOW_BWR] = { 640, 384, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_REF_SSD1677_75_HD_BW] = { 880, 528, "mono-v1", "bw", false, false },
    [EPD_PANEL_HINK_E075A07_A0_BWR] = { 880, 528, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_REF_JD79665_75_BWRY] = { 800, 480, "jd79665-v1", "bwry", true, true },
    [EPD_PANEL_REF_SSD1619_42_BW] = { 400, 300, "mono-v1", "bw", false, false },
    [EPD_PANEL_REF_SSD1619_42_BWR] = { 400, 300, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_REF_JD79668_42_BWRY] = { 400, 300, "jd79668-v1", "bwry", true, true },
    [EPD_PANEL_REF_SSD1683_42_BWR] = { 400, 300, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_REF_SSD1683_42_LEGACY] = { 400, 300, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_REF_SSD1683_42_BW] = { 400, 300, "mono-v1", "bw", false, false },
    [EPD_PANEL_FPC194_SSD1683_42_BWR] = { 400, 300, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_REF_SSD1667_102_BWR] = { 960, 640, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_E6_37_6C] = { 792, 528, "e6-v1", "e6", true, true },
    [EPD_PANEL_REF_SSD2677_97_BWRY] = { 960, 672, "ssd2677-v1", "bwry", true, true },
    [EPD_PANEL_GDEY037T03_UC8253_BW] = { 416, 240, "mono-v1", "bw", false, false },
    [EPD_PANEL_REF_UC8159_75_LOW_BW] = { 640, 384, "mono-v1", "bw", false, false },
    [EPD_PANEL_SSD16XX_213_BW] = { 128, 250, "mono-v1", "bw", false, false },
    [EPD_PANEL_GD7965_UC8179_75_BW] = { 800, 480, "mono-v1", "bw", false, false },
    [EPD_PANEL_E6_GDEH037E01_480X720] = { 480, 720, "e6-gdeh037e01-v1", "e6", true, true },
    [EPD_PANEL_OPM026AH_SSD1680_266_BW] = { 152, 296, "mono-v1", "bw", false, false },
    [EPD_PANEL_HUAWEI_398_A1_BWRY] = { 768, 552, "huawei-a1-jd79665-v1", "bwry", true, true },
    [EPD_PANEL_HUAWEI_398_A1_202511_BWRY] = { 768, 552, "huawei-a1-202511-jd79665-v1", "bwry", true, true },
    [EPD_PANEL_HUAWEI_398_A0_BWRY] = { 768, 552, "huawei-a0-jd79665-candidate-v1", "bwry", true, true },
    [EPD_PANEL_EL073TF1_E6] = { 800, 480, "e6-el073tf1-v1", "e6", true, true },
    [EPD_PANEL_AC073TC1_7C] = { 800, 480, "ac073tc1-7c-v1", "e7", true, true },
    [EPD_PANEL_EL057TR1_BWR] = { 600, 448, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_ED057TC1_BWY] = { 600, 448, "coverage-three-v1", "bwy", false, true },
    [EPD_PANEL_AC057TC1_7C] = { 600, 448, "ac057tc1-7c-v1", "e7", true, true },
    [EPD_PANEL_VISIONPEAK_WF0750T8_BW] = { 640, 384, "mono-v1", "bw", false, false },
    [EPD_PANEL_VISIONPEAK_WF0750_BWR] = { 640, 384, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_HINK_E0583A51_BW] = { 648, 480, "mono-v1", "bw", false, false },
    [EPD_PANEL_EL057TD1_BW] = { 600, 448, "mono-v1", "bw", false, false },
    [EPD_PANEL_FPC_C001_75_BWR] = { 800, 480, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_MIAOYUE_GDEY0426T82_BW] = { 800, 480, "mono-v1", "bw", false, false },
    [EPD_PANEL_HINK_E037A16_BW] = { 240, 416, "mono-v1", "bw", false, false },
    [EPD_PANEL_HINK_E0154A05_BW] = { 200, 200, "mono-v1", "bw", false, false },
    [EPD_PANEL_YMS037_BWR_REFERENCE] = { 240, 416, "coverage-three-v1", "bwr", true, false },
    [EPD_PANEL_E029A01_BW] = { 128, 296, "mono-v1", "bw", false, false },
};
