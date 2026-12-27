#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "fb_render.h"

typedef enum {
#include "epd/generated/panel_ids.inc"
} epd_panel_t;

typedef struct {
    const char *stage;  /* Driver-owned string literal. */
    epd_panel_t panel;
    int gpio_pin, gpio_level, busy_idle;
    bool saw_busy;
    uint32_t duration_ms;
    esp_err_t error;
} epd_busy_failure_t;

static inline bool epd_panel_supports_photo_gray16(epd_panel_t panel)
{
    return panel == EPD_PANEL_REF_UC8176_42_BW;
}

/* Manual lab capability only. Never advertise this as a production photo mode. */
static inline const char *epd_gray42_method(epd_panel_t panel)
{
    switch (panel) {
    case EPD_PANEL_REF_UC8176_42_BW:
    case EPD_PANEL_REF_UC8176_42_BWR: return "uc8176-exposure";
    case EPD_PANEL_42_BWR:
    case EPD_PANEL_REF_SSD1619_42_BW:
    case EPD_PANEL_REF_SSD1619_42_BWR: return "ssd1619-exposure";
    case EPD_PANEL_REF_SSD1683_42_BWR:
    case EPD_PANEL_REF_SSD1683_42_LEGACY:
    case EPD_PANEL_REF_SSD1683_42_BW:
    case EPD_PANEL_FPC194_SSD1683_42_BWR: return "ssd1683-exposure";
    case EPD_PANEL_REF_JD79668_42_BWRY: return "jd79668-history";
    default: return NULL;
    }
}

esp_err_t epd_gray42_trial(epd_panel_t expected, const uint8_t *frame, size_t bytes, unsigned epoch);
static inline bool epd_supports_bwr42_trial(epd_panel_t panel)
{
    return panel == EPD_PANEL_42_BWR || panel == EPD_PANEL_REF_SSD1619_42_BWR;
}
esp_err_t epd_bwr42_trial(epd_panel_t expected, const uint8_t *frame, size_t bytes, unsigned epoch);
esp_err_t epd_bwr42_trial_v2(epd_panel_t expected, const uint8_t *frame, size_t bytes, unsigned epoch);
/* ID61 manual trial. NULL/0 displays a mirrored ramp; photos are native
 * 648x480, high nibble first, code 0 = black and 15 = paper white. */
esp_err_t epd_hink_gray16_trial(const uint8_t *frame, size_t bytes, unsigned epoch);
esp_err_t epd_hink_gray16_trial_v2(const uint8_t *frame, size_t bytes, unsigned epoch);
esp_err_t epd_hink_gray_grain_card(unsigned epoch);
esp_err_t epd_hink_gray_lift_trial(const uint8_t *frame,size_t bytes,unsigned epoch);
esp_err_t epd_hink_portrait_photo(const uint8_t *frame,size_t bytes,unsigned epoch);

#include "epd/generated/panel_features.inc"

typedef enum {
    EPD_REFRESH_FULL = 0,
    EPD_REFRESH_FAST,
    EPD_REFRESH_PARTIAL,
    /* Private clock intent, never advertised as a generic FAST/PARTIAL capability. */
    EPD_REFRESH_CLOCK_TICK,
} epd_refresh_mode_t;

bool epd_jd37_smart_enabled(void);
esp_err_t epd_set_jd37_smart(bool enabled);

typedef struct {
    uint32_t baseline_ms;
    uint32_t candidate_ms;
    bool baseline_busy_ok;
    bool candidate_busy_ok;
    int x;
    int y;
    int w;
    int h;
} epd_refresh_test_result_t;

typedef epd_refresh_test_result_t epd_uc8159_test_result_t;
typedef epd_refresh_test_result_t epd_ssd16xx_213_test_result_t;
typedef epd_refresh_test_result_t epd_gd7965_75_test_result_t;

typedef enum {
    EPD_REFRESH_CAP_FULL          = 1u << 0,
    EPD_REFRESH_CAP_FAST_BW       = 1u << 1,
    EPD_REFRESH_CAP_PARTIAL_BW    = 1u << 2,
    EPD_REFRESH_CAP_FAST_COLOR    = 1u << 3,
    EPD_REFRESH_CAP_PARTIAL_COLOR = 1u << 4,
} epd_refresh_capability_t;

/**
 * 从 NVS 读取面板类型 / busy_idle（不写 SPI、不初始化墨水屏）。
 * 在 epd_init() 之前调用，便于 HTTP 已启动后 /panel_config 与网页使用正确分辨率；
 * 换屏后若 NVS 仍是小屏，先起网再改配置可避免长时间卡在 BUSY 等待。
 */
void         epd_load_panel_from_nvs(void);

esp_err_t    epd_init(void);
/** false 直至 epd_init() 成功返回；HTTP 等应在刷图前检查 */
bool         epd_is_ready(void);
/** Wait until no EPD transfer/refresh function is holding the display mutex. */
bool         epd_wait_idle(uint32_t timeout_ms);
/** Called after sleep admission blocks new requests. ID64 enters controller
 * deep sleep; existing panels keep their established shutdown behavior. */
esp_err_t    epd_prepare_sleep(void);
esp_err_t    epd_display_from_file(const char *path);
esp_err_t    epd_display_from_buffer(const fb_t *fb);
/** 同上，但 SPI 传输完成后立即释放 fb，再等待 EPD 刷新——节省 18s 内存占用 */
esp_err_t    epd_display_fb_free(fb_t *fb);
/** Mode-aware variants. Unsupported modes safely fall back to a supported mode. */
esp_err_t    epd_display_from_file_mode(const char *path, epd_refresh_mode_t mode);
esp_err_t    epd_display_from_buffer_mode(const fb_t *fb, epd_refresh_mode_t mode);
esp_err_t    epd_display_fb_free_mode(fb_t *fb, epd_refresh_mode_t mode);
/** Check epoch after locking, before panel I/O. Stale requests return
 * ESP_ERR_INVALID_STATE; the consuming framebuffer variant always destroys fb. */
esp_err_t    epd_display_fb_free_mode_epoch(fb_t *fb, epd_refresh_mode_t mode,
                                           unsigned epoch);
esp_err_t    epd_display_from_file_mode_epoch(const char *path, epd_refresh_mode_t mode,
                                             unsigned epoch);
/** Force the next framebuffer/file display to reload the full refresh setup. */
void         epd_request_full_refresh_next(void);
esp_err_t    epd_clear_screen(void);
esp_err_t    epd_clear_screen_epoch(unsigned epoch);
esp_err_t    epd_display_test_pattern(void);
esp_err_t    epd_jd37_code_bars(unsigned epoch);
#ifdef MSP_ID37_REFRESH_LAB
/* One built-in L04 test card per request. Never enables production refresh modes. */
typedef enum {
    EPD_JD37_REF,
    EPD_JD37_COLOR_FAST,
    EPD_JD37_WINDOW,
    EPD_JD37_BW_FAST,
    EPD_JD37_BW_WINDOW,
    EPD_JD37_BW_TUNE,
    EPD_JD37_BW_14,
    EPD_JD37_BW_20,
    EPD_JD37_BW_KICK,
    EPD_JD37_WINDOW_FAST,
    EPD_JD37_BW_SHAPE,
    EPD_JD37_CLOCK_CYCLE,
    EPD_JD37_CLOCK_AUTO,
} epd_jd37_trial_t;
typedef struct {
    const char *stage;
    uint32_t base_ms, update_ms, refresh_ms, total_ms;
    uint16_t x, y, w, h;
    bool readback_matched, refresh_complete;
    unsigned completed_steps;
    unsigned ink_only_mask; /* Bit n marks completed add-only step n + 1. */
    uint32_t step_ms[7]; /* Successful, fully powered-off target passes only. */
} epd_jd37_trial_result_t;
esp_err_t epd_jd37_refresh_trial(epd_jd37_trial_t trial, unsigned epoch,
                                epd_jd37_trial_result_t *out);
#endif
typedef struct {
    uint8_t revision[3];
    uint8_t bytes[4096];
} epd_jd37_mtp_t;
esp_err_t epd_jd37_read_mtp(epd_jd37_mtp_t *out);
#define EPD_JD37_REG_LUT_READ_BYTES 1074
typedef struct {
    uint8_t revision[3];
    uint8_t bytes[EPD_JD37_REG_LUT_READ_BYTES];
} epd_jd37_reg_lut_t;
/* Standby read of the current register LUT after reset, without interpreting the wire data. */
esp_err_t epd_jd37_read_reg_lut(epd_jd37_reg_lut_t *out);
typedef struct {
    bool write_attempted;
    bool readback_matched;
    bool refresh_complete;
    uint32_t refresh_ms;
} epd_jd37_gray_lut_result_t;
#define EPD_JD37_TONE16_PASSES 10u
#define EPD_JD37_TONE16_IMAGE_BYTES (400u * 300u)
/* Current panel has passed the L04 revision and waveform-region fingerprint check. */
bool epd_supports_jd37_tone16(epd_panel_t panel);
#ifdef MSP_ID37_USB_LUT_LAB
#define EPD_JD37_TONE8_PASSES 5u
#define EPD_JD37_TONE8_IMAGE_BYTES (400u * 300u)
#define EPD_JD37_TONE8_MAX_CODE 31u
esp_err_t epd_jd37_tone8_chart(unsigned epoch,
                               epd_jd37_gray_lut_result_t results[EPD_JD37_TONE8_PASSES]);
/* Uniform native-dose cells, each repeated in the reverse column order. */
esp_err_t epd_jd37_tone16_chart(unsigned epoch,
                                epd_jd37_gray_lut_result_t results[EPD_JD37_TONE16_PASSES]);
/* Native 400x300 row-major image, immutable until return. Each byte selects
 * a stock base (white, black, red, yellow) in bits 4:3 and a dose in bits 2:0. */
esp_err_t epd_jd37_tone8_image(const uint8_t *indices, size_t bytes, unsigned epoch,
                               epd_jd37_gray_lut_result_t results[EPD_JD37_TONE8_PASSES]);
#endif
/* One guarded, fixed-register waveform attempt on the measured L04 sample. */
esp_err_t epd_jd37_gray_lut_trial(unsigned epoch, epd_jd37_gray_lut_result_t *out);
#define EPD_JD37_GRAY_IMAGE_BYTES (400u * 300u / 2u)
#define EPD_JD37_IMAGE_MAX_CODE 12u
/* ID37 L04 image: immutable until return, row-major 4bpp, left pixel in the high nibble.
 * Values 0..4 select white, light gray, dark gray, near black and factory black.
 * Codes 5..8 start on factory red, 9..12 on factory yellow; each group selects
 * hold, 1, 2 or 4 pulse pairs respectively. Optical shades depend on the glass. */
esp_err_t epd_jd37_gray_lut_image(const uint8_t *levels, size_t bytes, unsigned epoch,
                                  epd_jd37_gray_lut_result_t *out);
typedef struct {
    bool captured;
    bool body_matched;
    uint8_t bytes[EPD_JD37_REG_LUT_READ_BYTES];
} epd_jd37_lut_probe_stage_t;
typedef struct {
    epd_jd37_lut_probe_stage_t stock;
    epd_jd37_lut_probe_stage_t standby;
    epd_jd37_lut_probe_stage_t powered;
} epd_jd37_lut_probe_t;
/* Retains completed wire captures even on later failure. This probe performs no refresh. */
esp_err_t epd_jd37_gray_lut_probe(unsigned epoch, epd_jd37_lut_probe_t *out);
/* NULL + zero generates four test stripes. A frame contains row-major Gray4
 * codes, four pixels per byte, most significant pair first. The second pass
 * accepts the fixed 100 Hz or 120 Hz diagnostic setting. */
esp_err_t    epd_jd37_gray_trial(const uint8_t *frame, size_t bytes, unsigned epoch,
                                 unsigned requested_hz);
/* ID26 only: NULL/0 for solid bars, otherwise 400x300 packed Gray4 (0 black,
 * 3 white, MSB pair first). Success confirms BUSY completion on the bus. */
esp_err_t    epd_id26_gray_trial(const uint8_t *frame, size_t bytes, unsigned epoch);
/* NULL/0: two mirrored ramps. Otherwise native 400x300 4-bpp, high nibble
 * first, 0 black through 15 white. One white base and two weighted passes. */
esp_err_t    epd_id26_gray16_trial(const uint8_t *frame, size_t bytes, unsigned epoch);
/* Same 4-bpp input. White base followed by five disjoint exposure masks. */
esp_err_t    epd_id26_gray16_exposure_trial(const uint8_t *frame, size_t bytes, unsigned epoch);
esp_err_t    epd_id26_gray16_highlight_trial(const uint8_t *frame, size_t bytes, unsigned epoch);
/** Isolated UC8159 640x384 BW experiment; normal refresh capabilities stay unchanged. */
esp_err_t    epd_uc8159_refresh_test(epd_refresh_mode_t candidate,
                                     epd_uc8159_test_result_t *result);
/** Isolated SSD16xx 2.13" 128x250 BW fast/partial experiment. */
esp_err_t    epd_ssd16xx_213_refresh_test(epd_refresh_mode_t candidate,
                                       epd_ssd16xx_213_test_result_t *result);
/** Isolated GD7965/UC8179 7.5" 800x480 BW fast/partial LUT experiment. */
esp_err_t    epd_gd7965_75_refresh_test(epd_refresh_mode_t candidate,
                                        epd_gd7965_75_test_result_t *result);
esp_err_t    epd_repair_ghosting(int cycles, int pattern);

epd_panel_t  epd_get_panel(void);
/** Descriptor name; unsupported IDs return "Unknown panel". */
const char  *epd_panel_name(epd_panel_t panel);
typedef struct {
    int width;
    int height;
    const char *id;
    const char *color_type;
    bool has_red;
    bool has_yellow;
} epd_image_profile_t;
/** Read-only logical canvas contract; never applies RAM offsets or scan direction. */
bool epd_panel_image_profile(epd_panel_t panel, epd_image_profile_t *out);

/** ID55 active adapter identity, separate from image/pixel profile. Saved
 * selection is applied at boot only; every build contains all three adapters. */
const char *epd_ac073_driver_id(void);
bool epd_ac073_driver_experimental(void);
const char *epd_ac073_transport_id(void);
/** Configured SPI clock; not an electrical measurement. */
unsigned epd_ac073_spi_hz(void);
bool epd_ac073_driver_valid(const char *id);
esp_err_t epd_get_saved_ac073_driver(const char **id);
/** ID58 initialization-reference selection; applied only at boot. */
const char *epd_ac057_driver_id(void);
bool epd_ac057_driver_valid(const char *id);
esp_err_t epd_get_saved_ac057_driver(const char **id);

typedef struct {
    uint32_t sequence;
    uint32_t frame_bytes;
    uint32_t frame_crc32;       /* CRC32/ISO-HDLC of successfully sent rows. */
    uint32_t ink_pixels[7];     /* Wire-code order: black, white, green, blue, red, yellow, orange. */
    bool frame_complete;        /* Full SPI frame, not proof of optical success. */
    esp_err_t result;
    uint64_t init_us;
    uint64_t pack_us;
    uint64_t spi_us;
    uint64_t power_on_us;
    uint64_t refresh_us;
    uint64_t power_off_us;
    uint64_t total_us;
} epd_ac073_diagnostic_t;

/** Nonblocking snapshot of the last ID55 driver attempt; false during display
 * I/O, before the first attempt or on another panel. Never exposes partial data. */
bool epd_ac073_diagnostic_get(epd_ac073_diagnostic_t *out);
/** As epd_display_test_pattern(), capturing this call's ID55 result under lock.
 * Other panels and calls rejected before taking the lock leave out zeroed. */
esp_err_t epd_display_test_pattern_diagnostic_epoch(epd_ac073_diagnostic_t *out,
                                                   unsigned epoch);

/* Independent of the panel filter. The 180 degree transform is only
 * valid for supported 400x300 layouts, including the JD79668 panel. */
bool epd_panel_supports_rotation(epd_panel_t panel);
#if (defined(MSP_EDITION_42) && MSP_EDITION_42) || (defined(MSP_ROTATION_42) && MSP_ROTATION_42)
#define EPD_HAS_ROTATION_42 1
#else
#define EPD_HAS_ROTATION_42 0
#endif
#if EPD_HAS_ROTATION_42
/* Clockwise degrees. Only the committed setting changes until the normal panel restart. */
int epd_rotation(void);
int epd_pending_rotation(void);
void epd_orient_gray_frame(uint8_t *frame, size_t bytes);
esp_err_t epd_stage_panel_rotation(epd_panel_t panel, int idle, int degrees);
#endif
esp_err_t    epd_set_panel(epd_panel_t panel);
esp_err_t    epd_save_panel_config(epd_panel_t panel, int busy_idle);
/** Null driver preserves its saved selection. Non-null must match ID55 or ID58's
 * own driver list. Try-locks display I/O; never changes the running configuration. */
esp_err_t    epd_save_panel_config_with_driver(epd_panel_t panel, int busy_idle,
                                               const char *driver);
/** Persist a complete pending configuration without taking the display mutex.
 * Writers serialize through the NVS config mutex; running pins/polarity/driver
 * remain unchanged. Successful return means the pending record is committed. */
esp_err_t    epd_stage_panel_config_with_driver(epd_panel_t panel, int busy_idle,
                                                const char *driver);
esp_err_t    epd_get_saved_panel_config(epd_panel_t *panel, int *busy_idle);
/** A readable, malformed or blank-version screen record may be explicitly replaced. */
bool         epd_panel_config_can_recover(void);
esp_err_t    epd_recover_panel_config_with_driver(epd_panel_t panel, int busy_idle,
                                                  const char *driver);
/** The display startup was blocked by a failed screen-config load. */
bool         epd_panel_config_boot_blocked(void);
/** The BUSY level used for panel configuration and persistence. */
int          epd_panel_config_busy_idle(epd_panel_t panel, int idle);
/** Wait for display I/O then NVS config writes, recheck saved config, and retain
 * both mutexes only if a restart is still needed. On true immediately call
 * esp_restart(); on false both mutexes are released. */
bool         epd_lock_for_config_restart(void);

/** 当前 BUSY 空闲电平：0=空闲时低，1=空闲时高（与 NVS epd/busy_idle 一致） */
int          epd_busy_idle_level(void);
/** 指定面板的默认 BUSY 空闲电平；非法面板返回 -1。 */
int          epd_panel_default_busy_idle(epd_panel_t panel);
esp_err_t    epd_set_busy_idle(int level); /* 0 或 1，写入 NVS 并立即生效 */

int          epd_width(void);
int          epd_height(void);
int          epd_plane_bytes(void);
bool         epd_has_red(void);
bool         epd_has_yellow(void);
uint32_t     epd_refresh_capabilities(void);
bool         epd_refresh_mode_supported(epd_refresh_mode_t mode);
const char  *epd_refresh_mode_name(epd_refresh_mode_t mode);
