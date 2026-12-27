/* Private to epd_stub.c; not a component API. */
#pragma once
/**
 * EPD 驱动 — 主测 SSD1619 / UC8179，并接入 ATC/Solum 面板配置
 *
 * 引脚与工程原理图一致：SCK=4 MOSI=5 DC=7 CS=15 RST=6 BUSY=16，SPI2，Mode0，2MHz。
 * BUSY：Waveshare SSD1619 4.2 B（epd4in2b_V2 ReadBusy，flag=新）为「忙=高、空闲=低」，默认 idle=0。
 * 其它模组（如部分 GDE）可能为空闲高，可在 NVS epd/busy_idle=1。
 * 参考：https://github.com/waveshareteam/e-Paper/blob/master/Arduino/epd4in2b_V2/epd4in2b_V2.cpp
 */

#include "epd.h"
#include "nvs_utils.h"

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#ifndef CONFIG_MIAOOAIM_DEFAULT_PANEL_ID
#define CONFIG_MIAOOAIM_DEFAULT_PANEL_ID EPD_PANEL_42_BWR
#endif
#ifndef CONFIG_MIAOOAIM_DEFAULT_BUSY_IDLE
#define CONFIG_MIAOOAIM_DEFAULT_BUSY_IDLE -1
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <sys/stat.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "power_mgr.h"
#include "display_policy.h"
#include "ui_theme.h"

/* ── 硬件引脚 ─────────────────────────────────────────────────────── */

#define PIN_EPD_SCK   4
#define PIN_EPD_MOSI  5
#define PIN_EPD_DC    7
#define PIN_EPD_CS    15
#define PIN_EPD_RST   6
#define PIN_EPD_BUSY  16

#define EPD_SPI_HOST      SPI2_HOST
#define EPD_SPI_HZ        (2 * 1000 * 1000)
#define EPD_QC_SPI_HZ     250000
#define EPD_EL057TD1_SPI_HZ (4 * 1000 * 1000)
#define EPD_MIAOYUE_SPI_HZ  (2 * 1000 * 1000)
#define EPD_SPI_MAX_TX    16384
#define EPD_FILL_CHUNK    4096
#define EPD_BUSY_TIMEOUT_MS  60000
#define EPD_BUSY_UPDATE_TIMEOUT_MS  12000
#define EPD_EL057TR1_UPDATE_TIMEOUT_MS  90000
#define EPD_SSD1619_42_BWR_UPDATE_TIMEOUT_MS 60000
#define EPD_UC8179_75_BUSY_UPDATE_TIMEOUT_MS  35000
#define EPD_JD796XX_BUSY_UPDATE_TIMEOUT_MS  120000
#define EPD_HUAWEI_A1_BUSY_TIMEOUT_MS  180000
#define EPD_SSD1667_102_BUSY_UPDATE_TIMEOUT_MS  120000
#define EPD_SSD2677_97_BUSY_UPDATE_TIMEOUT_MS  120000
#define EPD_ATC29_SAFE_REFRESH_MS  12000
#define EPD_E6_BUSY_TIMEOUT_MS     180000
#define HINK29_REFRESH_MS          15000
#define EPD_BUSY_FALLBACK_REFRESH_MS  14000
#define HINK29_LOGICAL_W 128
#define HINK29_LOGICAL_H 296
#define SSD16XX_213_RAM_W     128
#define SSD16XX_213_ACTIVE_W  122
#define SSD16XX_213_H         250
#define SSD16XX_213_X_OFFSET  8
#define SSD1680_266_W          152
#define SSD1680_266_H          296
#define EPD_REPAIR_MAX_CYCLES      8
#define UC8176_EXPERIMENTAL_REFRESH_LIMIT  8
#define UC8179_75_PARTIAL_REFRESH_LIMIT     8
#define UC8253_PARTIAL_REFRESH_LIMIT       5
#define WS426_PARTIAL_REFRESH_LIMIT       8

static const char *TAG = "epd";

static spi_device_handle_t s_spi;
static bool               s_spi_qc_transport;
static bool               s_spi_el057td1_transport;
static bool               s_spi_miaoyue_transport;
static bool               s_spi_jd37_read_transport;
static bool               s_spi_bus_initialized;
static SemaphoreHandle_t   s_epd_mutex;
static epd_panel_t         s_panel = EPD_PANEL_42_BWR;

/** 已为当前面板跑过完整上电初始化序列（避免每次刷屏都硬件复位） */
static bool s_panel_seq_done;

/** epd_init() 完全结束后再为 true，供 HTTP 与其它任务判断 */
static bool s_epd_ready;

static atomic_bool s_force_full_refresh_next = ATOMIC_VAR_INIT(false);

static uint8_t    *s_previous_bw;
static int         s_previous_bw_bytes;
static epd_panel_t s_previous_bw_panel = EPD_PANEL_COUNT;
static bool        s_previous_bw_valid;
/* ID64 retains its differential baseline in the controller, not host RAM. */
static bool        s_miaoyue_ssd1677_baseline_valid;
static bool        s_ws426_partial_active;
static unsigned    s_ws426_partial_count;
static unsigned    s_experimental_refresh_count;
static unsigned    s_uc8179_partial_refresh_count;
static unsigned    s_uc8253_partial_refresh_count;
static bool        s_uc8176_register_lut_active;
static bool        s_uc8179_register_lut_active;
static uint64_t    s_uc8179_red_signature;
static bool        s_uc8179_red_signature_valid;
static bool        s_last_wait_saw_busy_phase = true;

/* Accessed only under s_epd_mutex; status reads use a nonblocking snapshot. */
static epd_ac073_diagnostic_t s_ac073_diag;
static bool s_ac073_diag_active;
static int64_t s_ac073_diag_start_us;

enum { AC073_WAVESHARE, AC073_QC, AC073_INKY, AC073_DRIVER_COUNT };
#if defined(CONFIG_MIAOOAIM_AC073_P730010_QC_EXPERIMENTAL) && CONFIG_MIAOOAIM_AC073_P730010_QC_EXPERIMENTAL
#define AC073_DEFAULT_DRIVER AC073_QC
#elif defined(CONFIG_MIAOOAIM_AC073_INKY_EXPERIMENTAL) && CONFIG_MIAOOAIM_AC073_INKY_EXPERIMENTAL
#define AC073_DEFAULT_DRIVER AC073_INKY
#else
#define AC073_DEFAULT_DRIVER AC073_WAVESHARE
#endif
static atomic_int s_ac073_driver = ATOMIC_VAR_INIT(AC073_DEFAULT_DRIVER);


enum { AC057_WAVESHARE, AC057_ZEPHYR_INIT, AC057_DRIVER_COUNT };
static atomic_int s_ac057_driver = ATOMIC_VAR_INIT(AC057_WAVESHARE);

/**
 * NVS 键 busy_idle：0 = 空闲时 BUSY 为低；1 = 空闲时为高。
 * 未配置时：SSD1619 4.2 默认 0（与 Waveshare 官方一致）；5.83 UC8179 默认 1。
 */
static int s_busy_idle_level = -1;

static int busy_idle_effective(void);
static bool panel_is_e6_6c(void);

/* ── 面板规格 / 回调 ─────────────────────────────────────────────── */

typedef enum {
    EPD_CMD_DATA_24_26,          /* black:0x24, red:0x26, red bit 1 = red */
    EPD_CMD_DATA_24_26_SSD16XX,  /* SSD16xx 0x24/0x26; SSD1683 BWR uses red bit 1 = red */
    EPD_CMD_DATA_10_13,          /* black:0x10, red:0x13, red bit 1 = red */
    EPD_CMD_DATA_10_92_13,       /* black:0x10, partial-out marker, red:0x13 */
    EPD_CMD_DATA_10_13_INV_RED,  /* black:0x10, red:0x13, red bit 0 = red */
    EPD_CMD_DATA_UC81XX_REF,     /* UC8176/UC8179 reference path with partial window */
    EPD_CMD_DATA_UC8179_75_BWR,  /* GDEY075Z08: black 0x10, inverted red 0x13 */
    EPD_CMD_DATA_10_13_DUMMY,    /* dummy data byte, black:0x10, red:0x13 */
    EPD_CMD_DATA_10_13_INV_BLACK_DUMMY, /* dummy byte, inverted black on 0x10 */
    EPD_CMD_DATA_DUAL_SSD,       /* split 792x272 frame over two SSD controllers */
    EPD_CMD_DATA_UC8159_INTERLEAVED, /* 4 bits/pixel UC8159 stream on 0x10, two pixels/byte */
    EPD_CMD_DATA_JD796XX_2BPP,   /* JD79665/668 native 2-bit-per-pixel stream on 0x10 */
    EPD_CMD_DATA_SSD2677_2BPP,   /* SSD2677/2667 9.7" BWRY 2-bit-per-pixel stream on 0x10 */
    EPD_CMD_DATA_E6_3IN7_6C,     /* E6 3.7" six-color 2-bit compact stream, two refresh passes */
    EPD_CMD_DATA_UC8253_BW,      /* UC8253 old/new BW planes on 0x10/0x13 */
    EPD_CMD_DATA_E6_GDEH037E01_4BPP, /* GDEH037E01 IST7601 4-bit pixels on 0x10 */
    EPD_CMD_DATA_EL073TF1_4BPP,   /* ED2208-GCA 800x480, row-major Spectra 6 */
    EPD_CMD_DATA_AC073TC1_4BPP,
    EPD_CMD_DATA_AC057TC1_4BPP,
    EPD_CMD_DATA_EL057TD1_4BPP, /* EL057TD1C5-ZBY BW: white 3, black 1, DSP readback. */
    EPD_CMD_DATA_MIAOYUE_SSD1677, /* GDEY0426T82 row-reversed BW, F7/FF, RAM baseline. */
} epd_data_mode_t;

typedef struct epd_panel_desc {
    int w;
    int h;
    bool has_red;
    int default_busy_idle;
    bool busy_probe_0x71;
    epd_data_mode_t data_mode;
    const char *name;
    esp_err_t (*init)(void);
    esp_err_t (*refresh)(void);
    esp_err_t (*cursor_home)(void);
    uint16_t x_offset;
    bool mirror_v;
    bool has_yellow;
    /* FULL is always available; optional modes stay disabled unless whitelisted. */
    uint32_t optional_refresh_caps;
} epd_panel_desc_t;

static esp_err_t ssd1619_init_sequence(void);
static esp_err_t ssd1619_refresh(void);
static esp_err_t ssd1619_cursor_home(void);
static esp_err_t uc8179_init_sequence(void);
static esp_err_t uc8179_refresh(void);
static esp_err_t ws_426_bw_init(void);
static esp_err_t ws_583_bwr_init(void);
static esp_err_t atc_unissd_init(void);
static esp_err_t hink_ssd1619_29_init(void);
static esp_err_t hink_ssd1619_29_refresh(void);
static esp_err_t ssd16xx_213_bw_init(void);
static esp_err_t ssd16xx_213_bw_refresh(void);
static esp_err_t ssd1680_266_bw_init(void);
static esp_err_t ssd1680_266_bw_refresh(void);
static esp_err_t gd7965_uc8179_75_bw_init(void);
static esp_err_t atc_unissd_97_init(void);
static esp_err_t atc_ucvar29_init(void);
static esp_err_t atc_ucvar43_init(void);
static esp_err_t atc_dualssd_init(void);
static esp_err_t atc_uc8159_init(void);
static esp_err_t atc_uc8179_init(void);
static esp_err_t ref_uc81xx_init(void);
static esp_err_t ref_uc8179_75_bwr_init(void);
static esp_err_t ref_uc8159_init(void);
static esp_err_t visionpeak_wf0750t8_init(void);
static esp_err_t visionpeak_wf0750_bwr_init(void);
static esp_err_t visionpeak_wf0750t8_refresh(void);
static esp_err_t ref_ssd1619_init(void);
static esp_err_t ref_ssd1683_init(void);
static esp_err_t fpc194_ssd1683_init(void);
static esp_err_t ref_ssd1677_init(void);
static esp_err_t hink_e075a07_init(void);
static esp_err_t hink_e075a07_refresh(void);
static esp_err_t ref_ssd1667_102_init(void);
static esp_err_t ref_ssd2677_97_init(void);
static esp_err_t ref_ssd2677_97_sleep(void);
static esp_err_t e6_37_init(void);
static esp_err_t e6_gdeh037e01_init(void);
static esp_err_t el073tf1_init(void);
static esp_err_t el073tf1_refresh(void);
static esp_err_t ac073tc1_init(void);
static esp_err_t ac073tc1_refresh(void);
static esp_err_t el057tr1_init(void);
static esp_err_t el057tr1_refresh(void);
static esp_err_t el057td1_init(void);
static esp_err_t el057td1_write_image(const uint8_t *bw, uint8_t fill);
static esp_err_t miaoyue_ssd1677_init(void);
static esp_err_t miaoyue_ssd1677_write_image(const uint8_t *bw, uint8_t fill);
static esp_err_t miaoyue_ssd1677_display_fast(const uint8_t *bw, bool *did_refresh);
static esp_err_t miaoyue_ssd1677_refresh(void);
static esp_err_t miaoyue_ssd1677_sleep(void);
static esp_err_t el057td1_refresh(void);
static esp_err_t ed057tc1_init(void);
static esp_err_t ed057tc1_refresh(void);
static esp_err_t ac057tc1_init(void);
static esp_err_t ac057tc1_refresh(void);
static esp_err_t uc8253_init(void);
static esp_err_t ref_jd79665_init(void);
static esp_err_t ref_jd79668_init(void);
static esp_err_t huawei_398_a0_init(void);
static esp_err_t huawei_398_a1_init(void);
static esp_err_t huawei_398_a11_init(void);
static esp_err_t huawei_398_a1_init_common(bool a11_geometry);
static esp_err_t refresh_22_f7_20(void);
static esp_err_t refresh_12(void);
static esp_err_t refresh_power_on_12(void);
static esp_err_t ref_uc81xx_refresh(void);
static esp_err_t ref_uc8179_75_bwr_refresh(void);
static esp_err_t ref_ssd16xx_refresh(void);
static esp_err_t ref_ssd1683_refresh(void);
static esp_err_t fpc194_ssd1683_refresh(void);
static esp_err_t ref_ssd1667_102_refresh(void);
static esp_err_t ref_ssd2677_97_refresh(void);
static esp_err_t e6_37_refresh(void);
static esp_err_t e6_gdeh037e01_refresh(void);
static esp_err_t uc8253_refresh(void);
static esp_err_t ref_jd796xx_refresh(void);
static esp_err_t huawei_398_a1_refresh(void);
static esp_err_t refresh_atc_dualssd(void);
static esp_err_t panel_ensure_ready(void);
static esp_err_t atc_unissd_cursor_home(void);
static esp_err_t hink_ssd1619_29_cursor_home(void);
static esp_err_t ssd16xx_213_bw_cursor_home(void);
static esp_err_t ssd1680_266_bw_cursor_home(void);
static esp_err_t atc_unissd_97_cursor_home(void);
static esp_err_t ref_uc81xx_cursor_home(void);
static esp_err_t ref_ssd1619_cursor_home(void);
static esp_err_t ref_ssd1683_cursor_home(void);
static esp_err_t fpc194_ssd1683_cursor_home(void);
static esp_err_t ref_ssd1677_cursor_home(void);
static esp_err_t ref_ssd1667_102_cursor_home(void);
static esp_err_t ref_ssd2677_97_cursor_home(void);
static esp_err_t ref_jd796xx_cursor_home(void);
static esp_err_t ws_426_bw_cursor_home(void);
static esp_err_t cursor_none(void);
static esp_err_t file_read_row(FILE *f, long base, int row, int rb,
                               uint8_t *dst, uint8_t fill);

#include "generated/panel_specs.inc"

#define EPD_TRY(call) do { \
    epd_err = (call); \
    if (epd_err != ESP_OK) goto epd_fail; \
} while (0)

/*
 * UC8176/GDEW042T2 register LUT from Waveshare epd4in2.cpp (2017).
 * Copyright (C) Waveshare
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

/* GDEY075Z08 UC8179 black/white differential waveform, 42 bytes per bank. */

typedef struct {
    int x;
    int y;
    int w;
    int h;
} epd_dirty_rect_t;

/* GDEH037E01 / IST7601 uses one 4-bit color code per pixel.  This is a
 * separate wire path from the older 792x528 compact two-bit E6 profile. */
#define EPD_GDEH037E01_WIRE_WIDTH   720
#define EPD_GDEH037E01_WIRE_HEIGHT  480

#include "drivers/acep7_data.inc"
#include "drivers/e6_data.inc"
#include "drivers/uc81xx_data.inc"

/* Complete private forward declarations preserve static cross-module calls. */
static int ac057_driver_index(const char *id);
const char *epd_ac057_driver_id(void);
bool epd_ac057_driver_valid(const char *id);
esp_err_t epd_get_saved_ac057_driver(const char **id);
static int ac073_driver_index(const char *id);
const char *epd_ac073_driver_id(void);
bool epd_ac073_driver_experimental(void);
static bool ac073_qc_transport(void);
const char *epd_ac073_transport_id(void);
unsigned epd_ac073_spi_hz(void);
bool epd_ac073_driver_valid(const char *id);
esp_err_t epd_get_saved_ac073_driver(const char **id);
static void ac073_diag_begin(void);
static void ac073_diag_finish(esp_err_t result);
bool epd_ac073_diagnostic_get(epd_ac073_diagnostic_t *out);
static bool panel_valid(epd_panel_t panel);
static const epd_panel_desc_t *panel_desc(void);
static epd_panel_t panel_normalize(epd_panel_t panel);
int  epd_width(void);
int  epd_height(void);
int  epd_plane_bytes(void);
bool epd_has_red(void);
bool epd_has_yellow(void);
epd_panel_t epd_get_panel(void);
uint32_t epd_refresh_capabilities(void);
bool epd_refresh_mode_supported(epd_refresh_mode_t mode);
const char *epd_refresh_mode_name(epd_refresh_mode_t mode);
static void previous_bw_invalidate(void);
static esp_err_t epd_failure(esp_err_t err);
static void previous_bw_release(void);
static bool previous_bw_store(const uint8_t *data, int bytes);
static bool previous_bw_fill(uint8_t value, int bytes);
static bool previous_bw_matches_current_panel(void);
static esp_err_t ws426_prepare_full(void);
static uint64_t plane_signature(const uint8_t *data, int bytes, uint8_t fill);
static bool panel_is_atc_29_flexible(void);
static bool panel_is_hink_29(void);
static bool panel_is_ssd16xx_213_bw(void);
static bool panel_is_gd7965_uc8179_75_bw(void);
static bool panel_is_visionpeak_ei0583_bw(void);
static bool panel_is_visionpeak_wf0750(void);
static bool panel_uses_hink_ssd1619_wire_format(void);
static bool panel_is_ws426_bw(void);
static bool panel_is_ref_ssd1683_bwr(void);
static bool panel_is_ref_uc42_bwr(void);
static bool panel_is_jd796xx(void);
static bool panel_is_jd79668_42(void);
static bool panel_is_ssd1667_102(void);
static bool panel_is_ssd2677_97(void);
static bool panel_is_uc8253_37(void);
static bool panel_is_uc8179_75_bwr(void);
static bool panel_is_e6_6c(void);
static bool panel_uses_bwry_2bpp(void);
static bool panel_is_42_400x300(void);
static bool panel_uses_noninverted_ssd16xx_red_plane(void);
static bool panel_uses_inverted_ssd16xx_black_plane(void);
static bool panel_needs_inverted_black_plane(void);
esp_err_t epd_save_panel_config(epd_panel_t panel, int busy_idle);
esp_err_t epd_save_panel_config_with_driver(epd_panel_t panel, int busy_idle,
                                            const char *driver);
esp_err_t epd_stage_panel_config_with_driver(epd_panel_t panel, int busy_idle,
                                             const char *driver);
bool epd_lock_for_config_restart(void);
esp_err_t epd_get_saved_panel_config(epd_panel_t *panel, int *busy_idle);
esp_err_t epd_set_panel(epd_panel_t panel);
int epd_busy_idle_level(void);
int epd_panel_default_busy_idle(epd_panel_t panel);
const char *epd_panel_name(epd_panel_t panel);
bool epd_panel_image_profile(epd_panel_t panel, epd_image_profile_t *out);
esp_err_t epd_set_busy_idle(int level);
static void nvs_load_panel(void);
void epd_load_panel_from_nvs(void);
static int busy_idle_effective(void);
static inline void delay_ms(uint32_t ms);
static void delay_ms_minimum(uint32_t ms);
static void ac073_delay_ms(uint32_t ms);
static esp_err_t configure_spi_device(void);
static esp_err_t spi_tx(const void *data, size_t len_bytes);
static esp_err_t epd_cmd(uint8_t cmd);
static esp_err_t epd_dat(uint8_t data);
static esp_err_t epd_bulk(const uint8_t *data, size_t len);
static esp_err_t epd_fill(uint8_t value, size_t len);
static esp_err_t epd_hw_reset(void);
static esp_err_t epd_hw_reset_waveshare_v2(void);
static esp_err_t epd_wait_ready(const char *stage, bool after_update_cmd);
static esp_err_t cmd1(uint8_t c, uint8_t v1);
static esp_err_t cmd2(uint8_t c, uint8_t v1, uint8_t v2);
static esp_err_t cmd3(uint8_t c, uint8_t v1, uint8_t v2, uint8_t v3);
static esp_err_t cmd4(uint8_t c, uint8_t v1, uint8_t v2, uint8_t v3, uint8_t v4);
static esp_err_t cmd5(uint8_t c, uint8_t v1, uint8_t v2, uint8_t v3, uint8_t v4, uint8_t v5);
static esp_err_t cursor_none(void);
static esp_err_t ws_426_bw_cursor_home(void);
static esp_err_t atc_unissd_cursor_home(void);
static esp_err_t hink_ssd1619_29_cursor_home(void);
static esp_err_t atc_unissd_97_cursor_home(void);
static esp_err_t ref_ssd2677_97_full_window(void);
static esp_err_t ref_ssd2677_97_cursor_home(void);
static esp_err_t ref_ssd1667_102_full_window(void);
static esp_err_t ref_ssd1667_102_cursor_home(void);
static esp_err_t ref_send_tres(void);
static esp_err_t ref_uc81xx_set_window_scan(int x, int y, int w, int h,
                                      uint8_t scan_control);
static esp_err_t ref_uc81xx_set_window(int x, int y, int w, int h);
static esp_err_t ref_uc81xx_full_window(void);
static esp_err_t ref_ssd1619_full_window(void);
static esp_err_t ref_ssd1683_set_window(int x, int y, int w, int h);
static esp_err_t ref_ssd1683_full_window(void);
static esp_err_t ref_ssd1683_apply_full_refresh_config(void);
static esp_err_t ref_ssd1677_full_window(void);
static esp_err_t ref_jd796xx_full_window(void);
static esp_err_t ref_uc81xx_cursor_home(void);
static esp_err_t ref_ssd1619_cursor_home(void);
static esp_err_t ref_ssd1683_cursor_home(void);
static esp_err_t fpc194_ssd1683_cursor_home(void);
static esp_err_t ref_ssd1677_cursor_home(void);
static esp_err_t ref_jd796xx_cursor_home(void);
static esp_err_t refresh_22_f7_20(void);
static esp_err_t hink_ssd1619_29_refresh(void);
static esp_err_t ssd16xx_213_bw_refresh(void);
static esp_err_t ssd1680_266_bw_refresh(void);
static esp_err_t refresh_12(void);
static esp_err_t refresh_power_on_12(void);
static esp_err_t ref_uc81xx_refresh(void);
static esp_err_t ref_uc8179_75_bwr_refresh(void);
static esp_err_t uc8179_75_load_bw_partial_lut(void);
static esp_err_t uc8176_load_stable_register_lut(void);
static bool epd_find_dirty_rect(const uint8_t *old_data,
                                const uint8_t *new_data,
                                epd_dirty_rect_t *rect);
static bool plane_region_is_clear(const uint8_t *data,
                                  const epd_dirty_rect_t *rect);
static esp_err_t uc81xx_write_region(uint8_t command, const uint8_t *data,
                                     const epd_dirty_rect_t *rect);
static esp_err_t uc8176_refresh_region(const uint8_t *old_data,
                                       const uint8_t *new_data,
                                       const epd_dirty_rect_t *rect);
static esp_err_t uc8176_display_experimental(const uint8_t *new_data,
                                              epd_refresh_mode_t mode,
                                              bool *did_refresh);
static esp_err_t uc8179_75_write_bw_region(uint8_t command,
                                           const uint8_t *data,
                                           const epd_dirty_rect_t *rect);
static esp_err_t uc8179_75_refresh_bw_region(const uint8_t *old_data,
                                             const uint8_t *new_data,
                                             const epd_dirty_rect_t *rect);
static esp_err_t uc8179_75_display_partial(const uint8_t *new_data,
                                           bool *did_refresh);
static esp_err_t ref_ssd16xx_refresh(void);
static esp_err_t ref_ssd1683_update_once(uint8_t ctrl2, const char *label);
static esp_err_t ref_ssd1683_update(uint8_t ctrl2, const char *label);
static esp_err_t ref_ssd1683_refresh(void);
static esp_err_t fpc194_ssd1683_refresh(void);
static esp_err_t ref_jd796xx_refresh(void);
static esp_err_t huawei_398_a1_refresh(void);
static esp_err_t refresh_atc_dualssd(void);
static esp_err_t panel_write_plane(uint8_t cmd, const uint8_t *data, uint8_t fill, bool invert, int pb);
static esp_err_t hink_ssd1619_write_plane(uint8_t cmd, const uint8_t *data,
                                     uint8_t fill, bool invert, int pb);
static esp_err_t hink_ssd1619_file_plane(uint8_t cmd, FILE *f, int pb, bool has_data,
                                         bool invert, uint8_t fill);
static uint8_t plane_byte_or_fill(const uint8_t *data, size_t index, uint8_t fill);
static bool plane_bit_set(uint8_t byte, int bit);
static esp_err_t panel_write_dualssd_plane(uint8_t cmd, const uint8_t *data,
                                      uint8_t fill, bool right_half);
static esp_err_t panel_write_dualssd_data(const uint8_t *bw, const uint8_t *red,
                                     uint8_t bw_fill, uint8_t red_fill);
static void uc8159_interleave_color(uint8_t *dst, uint8_t bw, uint8_t red);
static esp_err_t uc8159_data_stop(void);
static esp_err_t panel_write_uc8159_interleaved(const uint8_t *bw, const uint8_t *red,
                                           uint8_t bw_fill, uint8_t red_fill);
static uint8_t jd796xx_pack4(uint8_t bw, uint8_t red, uint8_t yellow, int start_bit);
static int huawei_398_a0_source_row(int ram_row);
static uint8_t huawei_398_a0_reverse_pixels(uint8_t packed);
static void huawei_398_a0_mirror_row(uint8_t *line, size_t bytes);
static esp_err_t panel_write_bwry_2bpp_cmd(uint8_t data_cmd,
                                      const uint8_t *bw, const uint8_t *red,
                                      const uint8_t *yellow,
                                      uint8_t bw_fill, uint8_t red_fill,
                                      uint8_t yellow_fill);
static esp_err_t panel_write_jd796xx_2bpp(const uint8_t *bw, const uint8_t *red,
                                     const uint8_t *yellow,
                                     uint8_t bw_fill, uint8_t red_fill,
                                     uint8_t yellow_fill);
static esp_err_t panel_write_ssd2677_2bpp(const uint8_t *bw, const uint8_t *red,
                                     const uint8_t *yellow,
                                     uint8_t bw_fill, uint8_t red_fill,
                                     uint8_t yellow_fill);
static void e6_37_log_elapsed(const char *stage, int64_t start_us);
static esp_err_t e6_37_wait_ready(const char *stage);
static esp_err_t e6_37_hw_reset(void);
static esp_err_t e6_37_set_temperature_waveform(uint8_t value);
static esp_err_t e6_37_refresh_once(const char *stage);
static esp_err_t e6_37_sleep(void);
static uint8_t e6_37_pixel_code(uint8_t bw, uint8_t red, uint8_t yellow,
                                uint8_t blue, uint8_t green, int bit);
static uint8_t e6_37_pack4(uint8_t bw, uint8_t red, uint8_t yellow,
                           uint8_t blue, uint8_t green,
                           int start_bit, const uint8_t color_map[16]);
static esp_err_t e6_37_write_pass_from_planes(const uint8_t *bw, const uint8_t *red,
                                         const uint8_t *yellow,
                                         const uint8_t *blue,
                                         const uint8_t *green,
                                         uint8_t bw_fill, uint8_t red_fill,
                                         uint8_t yellow_fill,
                                         uint8_t blue_fill,
                                         uint8_t green_fill,
                                         const uint8_t color_map[16],
                                         const char *stage);
static esp_err_t panel_write_e6_37_6c(const uint8_t *bw, const uint8_t *red,
                                 const uint8_t *yellow,
                                 const uint8_t *blue,
                                 const uint8_t *green,
                                 uint8_t bw_fill, uint8_t red_fill,
                                 uint8_t yellow_fill,
                                 uint8_t blue_fill,
                                 uint8_t green_fill);
static uint8_t e6_gdeh037e01_pixel_code(uint8_t bw, uint8_t red,
                                        uint8_t yellow, uint8_t blue,
                                        uint8_t green, int bit);
static inline uint8_t e6_gdeh037e01_pack_pair(uint8_t bw, uint8_t red,
                                       uint8_t yellow, uint8_t blue,
                                       uint8_t green, int bit);
static uint8_t e6_gdeh037e01_pixel_code_at(const uint8_t *bw,
                                           const uint8_t *red,
                                           const uint8_t *yellow,
                                           const uint8_t *blue,
                                           const uint8_t *green,
                                           int rb, int x, int y,
                                           uint8_t bw_fill, uint8_t red_fill,
                                           uint8_t yellow_fill, uint8_t blue_fill,
                                           uint8_t green_fill);
static inline uint8_t e6_gdeh037e01_pack_pair_at(const uint8_t *bw,
                                          const uint8_t *red,
                                          const uint8_t *yellow,
                                          const uint8_t *blue,
                                          const uint8_t *green,
                                          int rb, int logical_x,
                                          int logical_y, uint8_t bw_fill,
                                          uint8_t red_fill, uint8_t yellow_fill,
                                          uint8_t blue_fill, uint8_t green_fill);
static uint8_t e6_gdeh037e01_pack_pair_reverse_at(const uint8_t *bw,
                                                  const uint8_t *red,
                                                  const uint8_t *yellow,
                                                  const uint8_t *blue,
                                                  const uint8_t *green,
                                                  int rb, int logical_x,
                                                  int logical_y_last,
                                                  uint8_t bw_fill,
                                                  uint8_t red_fill,
                                                  uint8_t yellow_fill,
                                                  uint8_t blue_fill,
                                                  uint8_t green_fill);
static esp_err_t e6_gdeh037e01_refresh_sequence(void);
static esp_err_t panel_write_e6_gdeh037e01_4bpp(const uint8_t *bw,
                                                const uint8_t *red,
                                                const uint8_t *yellow,
                                                const uint8_t *blue,
                                                const uint8_t *green,
                                                uint8_t bw_fill, uint8_t red_fill,
                                                uint8_t yellow_fill, uint8_t blue_fill,
                                                uint8_t green_fill);
static const char *el073tf1_log_name(void);
static esp_err_t el073tf1_wait_ready(const char *stage, bool require_busy, int timeout_ms);
static uint8_t el073tf1_pixel(uint8_t bw, uint8_t red, uint8_t yellow,
                            uint8_t blue, uint8_t green, int bit);
static esp_err_t panel_write_el073tf1(const uint8_t *bw, const uint8_t *red,
                                     const uint8_t *yellow, const uint8_t *blue,
                                     const uint8_t *green, uint8_t bw_fill,
                                     uint8_t red_fill);
static esp_err_t el073tf1_refresh(void);
static uint8_t ac073tc1_pixel(const uint8_t *const planes[6], size_t offset,
                             uint8_t mask, uint8_t bw_fill, uint8_t red_fill);
static esp_err_t panel_write_ac057tc1(const uint8_t *bw, const uint8_t *red,
                                     const uint8_t *yellow, const uint8_t *blue,
                                     const uint8_t *green, const uint8_t *orange,
                                     uint8_t bw_fill, uint8_t red_fill);
static esp_err_t panel_write_ac073tc1(const uint8_t *bw, const uint8_t *red,
                                      const uint8_t *yellow, const uint8_t *blue,
                                      const uint8_t *green, const uint8_t *orange,
                                      uint8_t bw_fill, uint8_t red_fill);
static esp_err_t ac073_power_step(uint8_t cmd, bool data_zero, const char *stage,
                                  int timeout_ms, uint64_t *duration_us);
static esp_err_t ac073tc1_refresh(void);
static esp_err_t panel_write_bw_red_data(const uint8_t *bw, const uint8_t *red, int pb);
static esp_err_t ssd16xx_213_bw_cursor_home(void);
static esp_err_t ssd1680_266_bw_cursor_home(void);
static esp_err_t panel_write_bw_red(const uint8_t *bw, const uint8_t *red, int pb);
static esp_err_t file_send_plane(FILE *f, int pb, bool invert);
static esp_err_t file_read_row(FILE *f, long base, int row, int rb,
                               uint8_t *dst, uint8_t fill);
static esp_err_t file_read_plane(FILE *f, long base, size_t bytes,
                                 uint8_t *dst, uint8_t fill);
static esp_err_t file_send_el073tf1(FILE *f, int pb, bool red, bool yellow,
                                   bool blue, bool green);
static esp_err_t file_send_acep7(FILE *f, int pb);
static esp_err_t file_send_e6_gdeh037e01(FILE *f, int pb,
                                         bool has_red_file,
                                         bool has_yellow_file,
                                         bool has_blue_file,
                                         bool has_green_file);
static esp_err_t file_send_dualssd_plane(FILE *f, long base, int rb, int H,
                                         uint8_t fill, uint8_t cmd,
                                         bool right_half);
static esp_err_t file_send_dualssd(FILE *f, int pb, bool has_red_file);
static esp_err_t file_send_uc8159_interleaved(FILE *f, int pb, bool has_red_file);
static esp_err_t file_send_bwry_2bpp_cmd(FILE *f, int pb, bool has_red_file,
                                         bool has_yellow_file,
                                         uint8_t data_cmd);
static esp_err_t file_send_jd796xx_2bpp(FILE *f, int pb, bool has_red_file,
                                        bool has_yellow_file);
static esp_err_t file_send_ssd2677_2bpp(FILE *f, int pb, bool has_red_file,
                                        bool has_yellow_file);
static esp_err_t e6_37_write_pass_from_file(FILE *f, int pb, bool has_red_file,
                                            bool has_yellow_file,
                                            bool has_blue_file,
                                            bool has_green_file,
                                            const uint8_t color_map[16],
                                            const char *stage);
static esp_err_t file_send_e6_37_6c(FILE *f, int pb, bool has_red_file,
                                    bool has_yellow_file,
                                    bool has_blue_file,
                                    bool has_green_file);
static esp_err_t panel_write_bw_red_file(FILE *f, int pb, bool has_red_file,
                                         bool has_yellow_file,
                                         bool has_blue_file,
                                         bool has_green_file);
static esp_err_t panel_fill_bw_red(uint8_t bw_byte, uint8_t red_byte, int pb);
static esp_err_t atc_unissd_init(void);
static esp_err_t hink_ssd1619_29_init(void);
static esp_err_t ssd16xx_213_bw_init(void);
static esp_err_t ssd1680_266_bw_init(void);
static esp_err_t atc_unissd_97_init(void);
static esp_err_t ref_ssd2677_97_init(void);
static esp_err_t ref_ssd1667_102_init(void);
static esp_err_t e6_37_init(void);
static esp_err_t el073tf1_init(void);
static esp_err_t ac073tc1_init(void);
static esp_err_t e6_gdeh037e01_init(void);
static esp_err_t uc8253_init_mode(epd_refresh_mode_t mode);
static esp_err_t uc8253_init(void);
static esp_err_t ws_426_bw_init(void);
static esp_err_t atc_ucvar29_init(void);
static esp_err_t atc_ucvar43_init(void);
static esp_err_t atc_dualssd_init(void);
static esp_err_t el057tr1_init(void);
static esp_err_t el057tr1_refresh(void);
static esp_err_t ed057tc1_wait_settled(const char *stage, bool after_update);
static esp_err_t ed057tc1_init(void);
static esp_err_t ed057tc1_refresh(void);
static esp_err_t ac057tc1_wait_level(const char *stage, int ready_level,
                                    bool require_busy, uint32_t timeout_ms);
static bool ac057tc1_observe_power_off(uint32_t settle_ms);
static esp_err_t ac057tc1_init(void);
static esp_err_t ac057tc1_refresh(void);
static esp_err_t atc_uc8159_init(void);
static esp_err_t atc_uc8179_init(void);
static esp_err_t ref_uc81xx_init(void);
static esp_err_t gd7965_uc8179_75_bw_init(void);
static esp_err_t ref_uc8179_75_bwr_init(void);
static esp_err_t visionpeak_wf0750t8_init(void);
static esp_err_t visionpeak_wf0750_bwr_init(void);
static esp_err_t visionpeak_wf0750t8_refresh(void);
static esp_err_t ref_uc8159_init(void);
static esp_err_t ref_ssd1619_init(void);
static esp_err_t ref_ssd1683_init(void);
static esp_err_t fpc194_ssd1683_init(void);
static esp_err_t hink_e075a07_init(void);
static esp_err_t hink_e075a07_refresh(void);
static esp_err_t ref_ssd1677_init(void);
static esp_err_t ref_jd79665_init(void);
static esp_err_t huawei_398_a0_init(void);
static esp_err_t huawei_398_a1_init_common(bool a11_geometry);
static esp_err_t huawei_398_a1_init(void);
static esp_err_t huawei_398_a11_init(void);
static esp_err_t ref_jd79668_init(void);
static esp_err_t ssd1619_cursor_home(void);
static esp_err_t ssd1619_init_sequence(void);
static esp_err_t ssd1619_refresh(void);
static esp_err_t ref_ssd1667_102_refresh(void);
static esp_err_t ref_ssd2677_97_refresh(void);
static esp_err_t ref_ssd2677_97_sleep(void);
static esp_err_t e6_37_refresh(void);
static esp_err_t e6_gdeh037e01_refresh(void);
static esp_err_t uc8253_refresh(void);
static esp_err_t uc8179_init_sequence(void);
static esp_err_t uc8179_refresh(void);
static esp_err_t ws_583_bwr_init(void);
static esp_err_t panel_run_full_init(void);
static bool consume_force_full_refresh_request(void);
static void prepare_for_forced_full_refresh(void);
void epd_request_full_refresh_next(void);
static esp_err_t panel_ensure_ready(void);
static esp_err_t epd_clear_to_white_locked(void);
bool epd_is_ready(void);
bool epd_wait_idle(uint32_t timeout_ms);
static bool fb_matches_current_panel(const fb_t *fb);
esp_err_t epd_init(void);
static esp_err_t huawei_398_a0_full_ram_window(void);
static void huawei_398_a0_map_row(uint8_t *line, int y);
static esp_err_t huawei_398_a0_full_ram_display(bool row_map);
static esp_err_t epd_clear_screen_internal(const unsigned *epoch);
esp_err_t epd_clear_screen(void);
esp_err_t epd_clear_screen_epoch(unsigned epoch);
static inline void test_set_black(uint8_t *bw, uint8_t *red, int rb, int x, int y);
static inline void test_set_red(uint8_t *bw, uint8_t *red, int rb, int x, int y);
static void test_fill_rect(uint8_t *bw, uint8_t *red, int rb, int x, int y,
                           int w, int h, bool color_red);
static void test_rect(uint8_t *bw, uint8_t *red, int rb, int x, int y,
                      int w, int h, int t, bool color_red);
static void test_checker(uint8_t *bw, uint8_t *red, int rb, int x, int y,
                         int w, int h, int cell, bool color_red);
static void draw_jd79668_test_pattern(uint8_t *bw, uint8_t *red,
                                      uint8_t *yellow, int pb, int rb,
                                      int W, int H);
static void draw_e6_test_pattern(uint8_t *bw, uint8_t *red, uint8_t *yellow,
                                 uint8_t *blue, uint8_t *green, uint8_t *orange, int pb,
                                 int rb, int W, int H);
static void draw_ed057tc1_test_pattern(fb_t *chart);
static uint8_t *diagnostic_plane_alloc(size_t bytes, uint8_t fill, const char *name);
static esp_err_t display_test_pattern_common(epd_ac073_diagnostic_t *out,
                                             const unsigned *epoch);
esp_err_t epd_display_test_pattern(void);
esp_err_t epd_display_test_pattern_diagnostic_epoch(epd_ac073_diagnostic_t *out,
                                                    unsigned epoch);
static void draw_bw_refresh_test_pattern(uint8_t *bw,
                                         epd_refresh_mode_t mode,
                                         int target_x, int target_y,
                                         int target_w, int target_h,
                                         const char *title);
static bool uc8159_bw_render_regression_check(void);
static esp_err_t uc8159_write_test_region(const uint8_t *bw,
                                           int x, int y, int w, int h);
static esp_err_t uc8159_refresh_test_window(const uint8_t *bw,
                                             int x, int y, int w, int h,
                                             uint8_t scan_control,
                                             bool sleep_after,
                                             uint32_t *elapsed_ms,
                                             bool *busy_ok);
esp_err_t epd_uc8159_refresh_test(epd_refresh_mode_t candidate,
                                  epd_uc8159_test_result_t *result);
static esp_err_t gd7965_uc8179_75_load_partial_lut(void);
static esp_err_t gd7965_uc8179_75_partial_init(void);
static esp_err_t gd7965_uc8179_75_refresh_candidate(
    const uint8_t *bw, int x, int y, int w, int h,
    uint32_t *elapsed_ms, bool *busy_ok);
esp_err_t epd_gd7965_75_refresh_test(epd_refresh_mode_t candidate,
                                     epd_gd7965_75_test_result_t *result);
static void ssd16xx_213_prepare_refresh_test_patterns(
    uint8_t *baseline, uint8_t *changed, epd_refresh_mode_t candidate,
    int target_x, int target_y, int target_w, int target_h);
static esp_err_t ssd16xx_213_set_test_window(int x, int y, int w, int h);
static esp_err_t ssd16xx_213_write_test_region(const uint8_t *bw,
                                            int x, int y, int w, int h);
static esp_err_t ssd16xx_213_refresh_test_candidate(
    const uint8_t *bw, epd_refresh_mode_t candidate,
    int x, int y, int w, int h, uint32_t *elapsed_ms, bool *busy_ok);
esp_err_t epd_ssd16xx_213_refresh_test(epd_refresh_mode_t candidate,
                                   epd_ssd16xx_213_test_result_t *result);
static void repair_fill_pattern(uint8_t *bw, uint8_t *red, uint8_t *yellow,
                                int variant, bool color_pattern);
static esp_err_t repair_display_pattern(const uint8_t *bw, const uint8_t *red,
                                   const uint8_t *yellow);
esp_err_t epd_repair_ghosting(int cycles, int pattern);
static epd_refresh_mode_t resolve_refresh_mode(epd_refresh_mode_t requested,
                                               bool force_full,
                                               const fb_t *fb,
                                               const char **fallback_reason);
static esp_err_t display_framebuffer_locked(const fb_t *fb,
                                            epd_refresh_mode_t requested,
                                            bool force_full,
                                            bool *did_refresh);
static esp_err_t display_buffer_common(fb_t *fb, epd_refresh_mode_t mode,
                                       bool destroy_fb, const unsigned *epoch);
static esp_err_t display_file_common(const char *path, epd_refresh_mode_t mode,
                                     const unsigned *epoch);
esp_err_t epd_display_from_file(const char *path);
esp_err_t epd_display_from_file_mode(const char *path, epd_refresh_mode_t mode);
esp_err_t epd_display_from_file_mode_epoch(const char *path, epd_refresh_mode_t mode,
                                         unsigned epoch);
esp_err_t epd_display_from_buffer_mode(const fb_t *fb, epd_refresh_mode_t mode);
esp_err_t epd_display_from_buffer(const fb_t *fb);
esp_err_t epd_display_fb_free_mode(fb_t *fb, epd_refresh_mode_t mode);
esp_err_t epd_display_fb_free_mode_epoch(fb_t *fb, epd_refresh_mode_t mode,
                                       unsigned epoch);
esp_err_t epd_display_fb_free(fb_t *fb);
