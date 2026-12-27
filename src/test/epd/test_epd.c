#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <assert.h>

static void tracked_free(void *ptr);
static int counted_fseek(FILE *file, long offset, int origin);
#define free tracked_free
#define fseek counted_fseek
#ifndef MSP_ID37_USB_LUT_LAB
#define MSP_ID37_USB_LUT_LAB 1
#endif
#ifndef MSP_ID37_REFRESH_LAB
#define MSP_ID37_REFRESH_LAB 1
#endif
/* Compile production code directly: callbacks, packing, BUSY and all public paths. */
#include "../../main/epd_stub.c"
#undef free
#undef fseek

#define SPI_FAULT 0x7001
#define GPIO_FAULT 0x7002
typedef struct { void *ptr; size_t size; unsigned caps; } allocation_t;
static allocation_t allocations[256];
static int alloc_count, alloc_calls, fail_alloc_at;
static size_t dma_budget;
static size_t internal_budget, largest_dma_limit, peak_dma_bytes;
static size_t first_spi_psram_bytes, first_spi_internal_bytes;
static uint32_t stream_hash;
/* Deterministic hardware-control trace, used by the migration compatibility probe. */
static uint32_t control_hash;
static void control_event(uint32_t kind, uint32_t value)
{
    control_hash=(control_hash^kind)*16777619u;
    control_hash=(control_hash^value)*16777619u;
}
static unsigned large_dma_requests;
static bool reject_psram;
static bool probe_diag_during_busy;
static unsigned busy_snapshot_checks;
static int fail_frame_row;
static int reset_levels[8];
static int64_t reset_times[8];
static unsigned reset_trace_count;
static int64_t jd37_last_reset_low_us;
static int spi_calls, fail_spi_at, gpio_calls, fail_gpio_at;
static int64_t perf_test_clock_us, perf_test_lock_us, perf_test_transfer_us;
static unsigned perf_logs;
static char last_perf_log[384];
static int mutex_depth, complete_count, resets, reads, refreshes;
static int config_lock_depth;
static esp_err_t config_lock_error;
static int bus_calls, add_calls, fail_bus, fail_add;
static int remove_calls, fail_remove;
static spi_device_interface_config_t device_config;
static uint64_t rom_delay_us_total;
static uint64_t rom_since_block_us, max_rom_since_block_us;
static unsigned rtos_block_calls;
unsigned fake_tick_ms = 1;
static bool partial_tick_wakeup;
static size_t ram_transactions, largest_ram_transaction;
static size_t fail_frame_byte;
static int dc_level, last_cmd, saved_panel = -1, saved_idle = -1, nvs_writes;
static int saved_jd37_smart = -1, pending_jd37_smart = -1;
static uint8_t ssd_update_control;
static int saved_driver = -1, runtime_driver_for_test = AC073_DEFAULT_DRIVER;
static int saved_ac057_driver = -1;
static epd_config_record_t saved_record;
static size_t saved_record_size;
static int nvs_error_open, nvs_error_read, nvs_fail_write_at, nvs_error_commit;
static int64_t now_ms, busy_until, busy_from;
static enum { BUSY_AUTO, BUSY_IDLE, BUSY_STUCK } busy_mode;
static bool busy_until_swreset;
static int stuck_on_refresh, missing_on_refresh, stuck_on_poweroff;
static bool stuck_on_swreset;
static bool circled_ssd_lut_loaded, circled_ssd_lut_pending;
static unsigned circled_ssd_lut_loads, circled_ssd_displays;
static int circled_ssd_stuck_phase;
static bool circled_atc_mock_panel(void)
{
    return s_panel == EPD_PANEL_ATC_SSD1619_16_BWR ||
           s_panel == EPD_PANEL_ATC_SSD1619_22_BWR ||
           s_panel == EPD_PANEL_ATC_SSD1619_26_BWR ||
           s_panel == EPD_PANEL_ATC_PEGHOOK_13_BWR;
}
static bool circled_ssd_mock_panel(void)
{
    return s_panel == EPD_PANEL_HINK_SSD1619_29_BWR ||
           s_panel == EPD_PANEL_SSD16XX_213_BW ||
           s_panel == EPD_PANEL_OPM026AH_SSD1680_266_BW;
}
static int ac057_pof_release_ms, ac057_pof_high_duration_ms;
static int data_stop_duration_ms;
static bool stuck_on_data_stop;
static int fail_alloc_from, refresh_duration_ms;
static int injected, calls_after_error;
static char last_busy_log[768];
static char last_alloc_log[768];
static size_t data_bytes_by_cmd[256];
static size_t nonwhite_10_bytes;
static size_t trailing_white_10_bytes;
static uint8_t a0_wire_first[600];
static uint8_t a0_wire_last[600];
static size_t a0_wire_rows;
static uint8_t last_83_window[9];
static size_t last_83_count;
enum { JD37_TRACE_PASSES = 14 };
static uint8_t jd37_drf_windows[JD37_TRACE_PASSES][9];
static size_t jd37_bytes_at_drf[JD37_TRACE_PASSES];
static uint8_t jd37_active_pll, jd37_active_psr;
static uint8_t jd37_drf_pll[JD37_TRACE_PASSES], jd37_drf_psr[JD37_TRACE_PASSES];
static bool jd37_register_loaded, jd37_drf_tune[JD37_TRACE_PASSES];
static bool supersede_jd37_update;
static uint8_t first_data_by_cmd[256][16];
static uint8_t first_data_count[256];
/* Capture the entire old 1.54-inch LUT from SPI, not from its C constant. */
static uint8_t hink_lut_wire[30];
static size_t hink_lut_wire_bytes;
static uint8_t e029_lut_wire[30];
static size_t e029_lut_wire_bytes;
static uint8_t command_trace[2048];
static int64_t command_time_us[2048];
static size_t command_count;
static int64_t power_on_idle_us, refresh_idle_us, power_off_idle_us;
static unsigned current_epoch;
static bool change_epoch_on_take;
static bool supersede_hink_on_sleep;
static bool supersede_hink_gray_on_mask;
static uint8_t hink_gray_luts[6][6][60];
static int file_seek_calls;
static uint8_t *wire_capture;
static bool capture_gray42_ssd;
static uint8_t *capture_bwr42_luts;
static uint8_t gray26_banks[6][6][42];
static size_t wire_capacity, wire_length;
/* ID62's shared SDA register reads are modeled separately from TX. */
static int el057_cs_level, el057_rx_calls, el057_dsp_reads, el057_flg_reads;
static int el057_safe_cs_cleanup;
static unsigned el057_cs_generation, el057_command_cs_generation;
static bool el057_auto_start, el057_frame_pending, el057_rx_disconnected;
static uint8_t el057_dsp_value, el057_flg_value, el057_cdi, el057_pll;
static size_t el057_current_frame_bytes, el057_frame_count;
static size_t el057_frame_sizes[32];
static uint8_t el057_frame_cdi[32], el057_frame_pll[32];
static const uint8_t *el057_shadow_before_ack;
/* ID64 manual CS and SSD1677 RAM/activation oracle. */
static int miaoyue_cs_level, miaoyue_safe_cs_cleanup;
static unsigned miaoyue_cs_generation, miaoyue_plane_cs_generation;
static bool miaoyue_plane_pending;
static size_t miaoyue_current_plane_bytes, miaoyue_plane_count;
static size_t miaoyue_plane_sizes[64];
static uint8_t miaoyue_plane_commands[64], miaoyue_activation_controls[32];
static int miaoyue_plane_refreshes[64], miaoyue_plane_first_spi[64];
static size_t miaoyue_activation_planes[32], miaoyue_activation_count;

static void el057_mock_begin_refresh(void)
{
    refreshes++;
    const int64_t pin_now = esp_timer_get_time() / 1000;
    busy_from = pin_now + 1;
    busy_until = pin_now + (refresh_duration_ms ? refresh_duration_ms : 600);
    if (stuck_on_refresh == refreshes) busy_mode = BUSY_STUCK;
    if (missing_on_refresh == refreshes) busy_mode = BUSY_IDLE;
}

static int counted_fseek(FILE *file, long offset, int origin)
{
    file_seek_calls++;
    return fseek(file, offset, origin);
}

static void tracked_free(void *ptr)
{
    if (!ptr) return;
    for (int i = 0; i < alloc_count; ++i) {
        if (allocations[i].ptr == ptr) {
            free(ptr);
            allocations[i] = allocations[--alloc_count];
            return;
        }
    }
    assert(!"unowned or double free");
}

void *heap_caps_malloc(size_t size, unsigned caps)
{
    if (++alloc_calls == fail_alloc_at || (fail_alloc_from && alloc_calls >= fail_alloc_from)) return NULL;
    if ((caps & MALLOC_CAP_SPIRAM) && reject_psram) return NULL;
    if (!(caps & MALLOC_CAP_SPIRAM) && internal_budget) {
        size_t used=0;
        for(int i=0;i<alloc_count;i++)if(!(allocations[i].caps&MALLOC_CAP_SPIRAM))used+=allocations[i].size;
        if(used+size>internal_budget)return NULL;
    }
    if (caps & MALLOC_CAP_DMA) {
        if (size > EPD_FILL_CHUNK) large_dma_requests++;
        size_t used = 0;
        for (int i=0;i<alloc_count;++i) if (allocations[i].caps & MALLOC_CAP_DMA) used += allocations[i].size;
        if(largest_dma_limit && size>largest_dma_limit)return NULL;
        if (dma_budget && used + size > dma_budget) return NULL;
        if(used+size>peak_dma_bytes)peak_dma_bytes=used+size;
    }
    void *ptr = malloc(size);
    assert(ptr && alloc_count < 256);
    allocations[alloc_count++] = (allocation_t){ptr, size, caps};
    return ptr;
}
void *heap_caps_calloc(size_t count, size_t size, unsigned caps)
{
    void *ptr = heap_caps_malloc(count * size, caps);
    if (ptr) memset(ptr, 0, count * size);
    return ptr;
}
bool esp_ptr_dma_capable(const void *ptr)
{
    for (int i = 0; i < alloc_count; ++i)
        if (allocations[i].ptr == ptr) return (allocations[i].caps & MALLOC_CAP_DMA) != 0;
    return false;
}
size_t heap_caps_get_free_size(unsigned caps)
{
    size_t limit=(caps&MALLOC_CAP_SPIRAM)?(reject_psram?0:8u*1024u*1024u):
                 (caps&MALLOC_CAP_DMA)?(dma_budget?dma_budget:65536):
                 (internal_budget?internal_budget:256u*1024u);
    size_t used=0;
    for(int i=0;i<alloc_count;i++){
        bool match=(caps&MALLOC_CAP_SPIRAM)?!!(allocations[i].caps&MALLOC_CAP_SPIRAM):
                   (caps&MALLOC_CAP_DMA)?!!(allocations[i].caps&MALLOC_CAP_DMA):!(allocations[i].caps&MALLOC_CAP_SPIRAM);
        if(match)used+=allocations[i].size;
    }
    return used<limit?limit-used:0;
}
size_t heap_caps_get_largest_free_block(unsigned caps)
{
    size_t available=heap_caps_get_free_size(caps);
    if((caps&MALLOC_CAP_DMA)&&largest_dma_limit&&largest_dma_limit<available)return largest_dma_limit;
    return available;
}
const char *esp_err_to_name(esp_err_t err)
{
    if (err == ESP_OK) return "ESP_OK";
    if (err == ESP_ERR_TIMEOUT) return "ESP_ERR_TIMEOUT";
    return "INJECTED_OR_OTHER_ERROR";
}
void fake_log(const char *tag, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    if (strstr(format, "BUSY panel=")) {
        vsnprintf(last_busy_log, sizeof(last_busy_log), format, args);
        if (strstr(last_busy_log, "result=ESP_OK")) {
            if (strstr(last_busy_log, "stage=power-on ")) power_on_idle_us = esp_timer_get_time();
            if (strstr(last_busy_log, "stage=refresh ")) refresh_idle_us = esp_timer_get_time();
            if (strstr(last_busy_log, "stage=power-off ")) power_off_idle_us = esp_timer_get_time();
        }
    }
    else if (strstr(format, "EPD timing source=")) {
        assert(!mutex_depth && !s_display_perf);
        perf_logs++;
        vsnprintf(last_perf_log, sizeof(last_perf_log), format, args);
    } else if(strstr(format,"diagnostic buffer alloc failed:"))vsnprintf(last_alloc_log,sizeof(last_alloc_log),format,args);
    va_end(args);
}
void vTaskDelay(TickType_t ticks)
{
    control_event(1,ticks);
    if (ticks) { rtos_block_calls++; rom_since_block_us = 0; }
    now_ms += pdTICKS_TO_MS(ticks) - (ticks && partial_tick_wakeup ? fake_tick_ms - 1 : 0);
}
TickType_t xTaskGetTickCount(void) { return pdMS_TO_TICKS((TickType_t)now_ms); }
int64_t esp_timer_get_time(void) { return now_ms * 1000 + (int64_t)rom_delay_us_total + perf_test_clock_us; }
void esp_rom_delay_us(uint32_t us)
{
    control_event(2,us);
    assert(us <= 1000000); rom_delay_us_total += us; rom_since_block_us += us;
    if (rom_since_block_us > max_rom_since_block_us) max_rom_since_block_us = rom_since_block_us;
}
SemaphoreHandle_t xSemaphoreCreateMutex(void) { return (void *)1; }
int xSemaphoreTake(SemaphoreHandle_t handle, TickType_t timeout)
{
    if (mutex_depth && timeout == 0) return 0;
    assert(handle && !mutex_depth); mutex_depth++;
    perf_test_clock_us += perf_test_lock_us;
    if (change_epoch_on_take) current_epoch++;
    return pdTRUE;
}
int xSemaphoreGive(SemaphoreHandle_t handle)
{
    assert(handle && mutex_depth == 1); mutex_depth--; return pdTRUE;
}
esp_err_t nvs_config_lock(void)
{
    assert(!config_lock_depth);
    if (config_lock_error != ESP_OK) return config_lock_error;
    config_lock_depth = 1;
    return ESP_OK;
}
void nvs_config_unlock(void)
{
    assert(config_lock_depth == 1); config_lock_depth = 0;
}
esp_err_t gpio_config(const gpio_config_t *config)
{
    if (++gpio_calls == fail_gpio_at) { injected = 1; return GPIO_FAULT; }
    return ESP_OK;
}
esp_err_t gpio_set_level(int pin, int level)
{
    control_event(3,(uint32_t)pin*2u+(uint32_t)level);
    if (injected) {
        if (s_panel == EPD_PANEL_EL057TD1_BW && pin == PIN_EPD_CS && level == 1)
            el057_safe_cs_cleanup++;
        else if (s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW && pin == PIN_EPD_CS && level == 1)
            miaoyue_safe_cs_cleanup++;
        else calls_after_error++;
    }
    if (++gpio_calls == fail_gpio_at) { injected = 1; return GPIO_FAULT; }
    if (pin == PIN_EPD_DC) dc_level = level;
    if (s_panel == EPD_PANEL_EL057TD1_BW && pin == PIN_EPD_CS) {
        if (level == 0 && el057_cs_level == 1) el057_cs_generation++;
        el057_cs_level = level;
        if (level == 1 && el057_frame_pending) {
            assert(el057_frame_count < 32);
            el057_frame_sizes[el057_frame_count] = el057_current_frame_bytes;
            el057_frame_cdi[el057_frame_count] = el057_cdi;
            el057_frame_pll[el057_frame_count++] = el057_pll;
            el057_frame_pending = false;
            if (!injected && el057_auto_start && el057_current_frame_bytes == 134400)
                el057_mock_begin_refresh();
        }
    }
    if (s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW && pin == PIN_EPD_CS) {
        if (level == 0 && miaoyue_cs_level == 1) miaoyue_cs_generation++;
        miaoyue_cs_level = level;
        if (level == 1 && miaoyue_plane_pending) {
            if (!injected) assert(miaoyue_current_plane_bytes == 48000);
            assert(miaoyue_plane_count < 64);
            miaoyue_plane_sizes[miaoyue_plane_count++] = miaoyue_current_plane_bytes;
            miaoyue_plane_pending = false;
        }
    }
    if (pin == PIN_EPD_RST && level == 0) { resets++; busy_until = 0; }
    if (pin == PIN_EPD_RST && level == 0 && s_panel == EPD_PANEL_REF_JD79668_42_BWRY) {
        jd37_last_reset_low_us = esp_timer_get_time();
        /* Keep the last on-wire bytes for assertions. Reset restores the
         * factory A1 source even when an earlier clock step loaded R20. */
        jd37_register_loaded = false;
        jd37_active_pll = jd37_active_psr = 0;
    }
    if (pin == PIN_EPD_RST && level == 0 && circled_ssd_mock_panel()) {
        circled_ssd_lut_loaded = circled_ssd_lut_pending = false;
    }
    if (pin == PIN_EPD_RST && level == 0 && s_panel == EPD_PANEL_AC057TC1_7C) last_cmd = -1;
    if (pin == PIN_EPD_RST && reset_trace_count < 8) {
        reset_levels[reset_trace_count] = level;
        reset_times[reset_trace_count++] = esp_timer_get_time() / 1000;
    }
    return ESP_OK;
}
int gpio_get_level(int pin)
{
    if (probe_diag_during_busy) {
        epd_ac073_diagnostic_t snapshot;
        memset(&snapshot, 0xFF, sizeof(snapshot));
        assert(!epd_ac073_diagnostic_get(&snapshot) && !snapshot.sequence);
        busy_snapshot_checks++;
    }
    reads++;
    int idle = busy_idle_effective();
    const int64_t pin_now = (s_panel == EPD_PANEL_AC057TC1_7C || s_panel == EPD_PANEL_EL057TD1_BW ||
                            s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW ||
                            s_panel == EPD_PANEL_YMS037_BWR_REFERENCE ||
                            circled_atc_mock_panel() || circled_ssd_mock_panel() ||
                            s_panel == EPD_PANEL_ATC_UC8151_29_BWR)
                           ? esp_timer_get_time() / 1000 : now_ms;
    if (s_panel == EPD_PANEL_AC057TC1_7C && last_cmd == 0x02) {
        if (stuck_on_poweroff || pin_now < busy_from) return 1;
        return ac057_pof_release_ms >= 0 && pin_now >= busy_from + ac057_pof_release_ms &&
            (!ac057_pof_high_duration_ms || pin_now < busy_from + ac057_pof_release_ms + ac057_pof_high_duration_ms) ? 1 : 0;
    }
    if (busy_until_swreset) return !idle;
    if (busy_mode == BUSY_IDLE) return idle;
    if (busy_mode == BUSY_STUCK) return !idle;
    if (circled_ssd_lut_pending && pin_now >= busy_until) {
        circled_ssd_lut_loaded = true;
        circled_ssd_lut_pending = false;
        circled_ssd_lut_loads++;
    }
    return pin_now >= busy_from && pin_now < busy_until ? !idle : idle;
}
esp_err_t spi_bus_initialize(int host, const spi_bus_config_t *config, int dma)
{
    bus_calls++;
    return fail_bus ? SPI_FAULT : ESP_OK;
}
esp_err_t spi_bus_add_device(int host, const spi_device_interface_config_t *config, spi_device_handle_t *handle)
{
    add_calls++;
    if (fail_add) return SPI_FAULT;
    device_config = *config;
    *handle = (void *)2;
    return ESP_OK;
}
esp_err_t spi_bus_remove_device(spi_device_handle_t handle)
{
    assert(handle); remove_calls++;
    return fail_remove ? SPI_FAULT : ESP_OK;
}
static int jd37_rx_fault, jd37_read_command, jd37_dump_reads, jd37_reg_lut_reads;
static bool jd37_l04_stock, jd37_bad_lut_readback, jd37_bad_standby_readback;
static bool jd37_linear_lut_readback, jd37_bad_linear_tail;
static bool jd37_expect_tone8_writes, jd37_expect_tone16_writes;
static unsigned jd37_bad_read_number;
static uint8_t jd37_lut_wire[535];
static size_t jd37_lut_wire_bytes;
static int jd37_lut_data_spi_call, jd37_lut_read_spi_call;
static unsigned jd37_stock_band, jd37_stock_reads, jd37_bad_stock_crc_at, jd37_bad_stock_tail_at;

static void jd37_fake_stock_a1(uint8_t *dst)
{
    /* Synthetic linear reply. The four-byte CRC suffixes below solve the
     * reflected CRC32 equations over this counter, without storing any MTP LUT. */
    static const uint8_t patch[][4] = {{0xe8, 0xcc, 0xcc, 0x1c}, {0xc7, 0x5c, 0xf2, 0x76}};
    static const uint32_t expected[] = {0x58f36721u, 0xb113f382u};
    assert(jd37_stock_band == 1 || jd37_stock_band == 2);
    assert(jd37_dump_reads > 0);
    unsigned index = jd37_stock_band - 1;
    memset(dst, 0, EPD_JD37_REG_LUT_READ_BYTES);
    dst[0] = ++jd37_stock_reads == 1 ? 0xab : 0x5c; /* Discarded dummy. */
    for (unsigned i = 0; i < 531; ++i) dst[i + 1] = (uint8_t)(i * 17 + i / 256);
    memcpy(dst + 532, patch[index], sizeof(patch[index]));
    assert(esp_rom_crc32_le(0, dst + 1, 535) == expected[index]);
    if (jd37_stock_reads == jd37_bad_stock_crc_at) dst[142] ^= 0x10;
    if (jd37_stock_reads == jd37_bad_stock_tail_at) dst[EPD_JD37_REG_LUT_READ_BYTES - 1] = 1;
}

esp_err_t spi_device_transmit(spi_device_handle_t handle, spi_transaction_t *tx)
{
    if(s_spi_jd37_read_transport){
        assert(s_panel==37 && handle && mutex_depth==1);
        assert(device_config.flags==(SPI_DEVICE_HALFDUPLEX|SPI_DEVICE_3WIRE));
        assert(device_config.clock_speed_hz==250000 && device_config.spics_io_num==PIN_EPD_CS);
        if(++spi_calls==fail_spi_at)return SPI_FAULT;
        if(!dc_level){
            assert(tx->flags==SPI_TRANS_USE_TXDATA && tx->length==8 && !tx->rxlength);
            jd37_read_command=tx->tx_data[0];
            assert(jd37_read_command==0x70 || jd37_read_command==0x92 || jd37_read_command==0xa1);
            if (jd37_l04_stock && jd37_read_command == 0xa1) {
                assert(command_count < sizeof(command_trace));
                command_trace[command_count] = 0xa1;
                command_time_us[command_count++] = esp_timer_get_time();
            }
        }else{
            assert(!tx->flags && !tx->length && tx->rx_buffer && tx->tx_buffer==NULL);
            uint8_t *dst=tx->rx_buffer;
            if(jd37_read_command==0x70){
                assert(tx->rxlength==24);dst[0]=6;dst[1]=2;dst[2]=jd37_rx_fault==1?0xff:1;
            }else if(jd37_read_command==0x92){
                assert(jd37_read_command==0x92 && tx->rxlength==4097*8);
                dst[0]=0xab; /* discarded dummy */
                for(int i=0;i<4096;i++)dst[i+1]=jd37_rx_fault==2?0xff:(uint8_t)(i*17+i/256);
                if (jd37_l04_stock && jd37_rx_fault != 2) {
                    /* Synthetic stock data with only four bytes patched for the L04 CRC. */
                    static const uint8_t patch[] = {0xbb, 0x6e, 0xcb, 0xe7};
                    memcpy(dst + 1 + 0xf00 - sizeof(patch), patch, sizeof(patch));
                    assert(esp_rom_crc32_le(0, dst + 1, 0xf00) == 0xef9d53a6u);
                }
                if(jd37_rx_fault==3 && jd37_dump_reads)dst[4096]^=1;
                ++jd37_dump_reads;
            }else{
                assert(jd37_read_command==0xa1 && tx->rxlength==EPD_JD37_REG_LUT_READ_BYTES*8);
                if (jd37_l04_stock && jd37_register_loaded) {
                    assert(jd37_lut_wire_bytes == sizeof(jd37_lut_wire));
                    if (jd37_expect_tone8_writes) {
                        assert((unsigned)jd37_reg_lut_reads < EPD_JD37_TONE8_PASSES);
                        assert(memcmp(jd37_lut_wire, jd37_tone8_luts[jd37_reg_lut_reads], 535) == 0);
                    }
                    if (jd37_expect_tone16_writes) {
                        assert((unsigned)jd37_reg_lut_reads < EPD_JD37_TONE16_PASSES);
                        const uint8_t *expected = jd37_tone16_luts[jd37_reg_lut_reads];
                        assert(!memcmp(jd37_lut_wire, expected, sizeof(jd37_lut_wire)));
                        assert(first_data_count[0x30] == jd37_reg_lut_reads + 2);
                        assert(first_data_by_cmd[0x30][jd37_reg_lut_reads + 1] == expected[6]);
                    }
                    bool bad_data = jd37_bad_lut_readback || jd37_bad_read_number == (unsigned)jd37_reg_lut_reads + 1 ||
                        (jd37_bad_standby_readback && !memchr(command_trace, 0x04, command_count));
                    if (jd37_linear_lut_readback) {
                        memset(dst, 0, EPD_JD37_REG_LUT_READ_BYTES);
                        memcpy(dst + 1, jd37_lut_wire, sizeof(jd37_lut_wire));
                        if (bad_data) dst[26] ^= 0x04;
                        if (jd37_bad_linear_tail) dst[EPD_JD37_REG_LUT_READ_BYTES - 1] = 1;
                    } else {
                        uint8_t cycle[536];
                        memcpy(cycle, jd37_lut_wire, sizeof(jd37_lut_wire));
                        cycle[535] = 0xff;
                        if (bad_data) cycle[25] ^= 0x04;
                        /* Two wraps following dummy bytes, with x4 bit-0 skew. */
                        dst[0] = 0xad;
                        dst[1] = 0xbe;
                        for (size_t i = 0; i < 1072; ++i)
                            dst[i + 2] = (cycle[i % 536] & 0xfe) | (cycle[(i + 1) % 536] & 1);
                    }
                    jd37_lut_read_spi_call = spi_calls;
                } else if (jd37_stock_band) {
                    jd37_fake_stock_a1(dst);
                } else {
                    for(size_t i=0;i<EPD_JD37_REG_LUT_READ_BYTES;i++)dst[i]=jd37_rx_fault==2?0xff:(uint8_t)(i*17+i/256);
                }
                ++jd37_reg_lut_reads;
            }
            jd37_read_command=0;
        }
        return ESP_OK;
    }
    if (s_panel == EPD_PANEL_EL057TD1_BW && (tx->flags & SPI_TRANS_USE_RXDATA)) {
        assert(handle && el057_cs_level == 0 && dc_level == 1);
        assert(s_spi_el057td1_transport && tx->flags == SPI_TRANS_USE_RXDATA);
        assert(tx->length == 0 && tx->rxlength == 8);
        assert(tx->override_freq_hz == 250000);
        assert(el057_command_cs_generation == el057_cs_generation);
        if (injected) calls_after_error++;
        if (++spi_calls == fail_spi_at) { injected = 1; return SPI_FAULT; }
        el057_rx_calls++;
        assert(last_cmd == 0x11 || last_cmd == 0x71);
        if (last_cmd == 0x11) {
            el057_dsp_reads++;
            tx->rx_data[0] = el057_rx_disconnected ? 0xFF : el057_dsp_value;
        } else {
            el057_flg_reads++;
            assert(gpio_get_level(PIN_EPD_BUSY) == busy_idle_effective());
            if (el057_shadow_before_ack) {
                assert(s_previous_bw_valid && s_previous_bw && s_previous_bw_bytes == 33600);
                assert(!memcmp(s_previous_bw, el057_shadow_before_ack, 33600));
            }
            tx->rx_data[0] = el057_rx_disconnected ? 0xFF : el057_flg_value;
        }
        return ESP_OK;
    }
    const uint8_t *payload = (tx->flags & SPI_TRANS_USE_TXDATA) ? tx->tx_data : tx->tx_buffer;
    assert(handle && payload);
    if (ac073_qc_transport()) {
        assert(tx->flags == SPI_TRANS_USE_TXDATA && tx->length == 8);
        assert(s_spi_qc_transport);
    } else if (s_panel == EPD_PANEL_YMS037_BWR_REFERENCE) {
        assert(tx->flags == SPI_TRANS_USE_TXDATA && tx->length == 8);
        assert(device_config.spics_io_num == PIN_EPD_CS && device_config.clock_speed_hz == EPD_SPI_HZ);
    } else assert(!tx->flags);
    if (s_panel == EPD_PANEL_EL057TD1_BW) {
        assert(el057_cs_level == 0 && s_spi_el057td1_transport);
        assert(tx->rxlength == 0);
        assert(tx->override_freq_hz == 4000000);
    } else assert(tx->override_freq_hz == 0);
    if (s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW) {
        assert(miaoyue_cs_level == 0 && s_spi_miaoyue_transport);
        assert(!tx->rxlength && !tx->flags);
    }
    if (injected) calls_after_error++;
    if(!spi_calls)for(int i=0;i<alloc_count;i++){
        if(allocations[i].caps&MALLOC_CAP_SPIRAM)first_spi_psram_bytes+=allocations[i].size;
        else first_spi_internal_bytes+=allocations[i].size;
    }
    perf_test_clock_us += perf_test_transfer_us;
    if (++spi_calls == fail_spi_at) { injected = 1; return SPI_FAULT; }
    if (s_panel == EPD_PANEL_AC073TC1_7C && dc_level && last_cmd == 0x10 &&
        fail_frame_row && data_bytes_by_cmd[0x10] / 400 + 1 == (size_t)fail_frame_row) {
        injected = 1; return SPI_FAULT;
    }
    if (s_panel == EPD_PANEL_AC073TC1_7C && dc_level && last_cmd == 0x10 &&
        fail_frame_byte && data_bytes_by_cmd[0x10] + 1 == fail_frame_byte) {
        injected = 1; return SPI_FAULT;
    }
    /* Read all payload bytes so sanitizers validate production buffer bounds. */
    const size_t payload_bytes = tx->length / 8;
    volatile uint8_t checksum = 0;
    for (size_t i = 0; i < payload_bytes; ++i) {
        checksum ^= payload[i];
        stream_hash=(stream_hash^((unsigned)payload[i]*2u+(unsigned)dc_level))*16777619u;
    }
    (void)checksum;
    if (dc_level == 0) {
        last_cmd = payload[0];
        if (jd37_l04_stock && last_cmd == 0x20) jd37_lut_wire_bytes = 0;
        if (s_panel == EPD_PANEL_EL057TD1_BW) {
            el057_command_cs_generation = el057_cs_generation;
            if (last_cmd == 0x10) {
                assert(!el057_frame_pending);
                el057_frame_pending = true;
                el057_current_frame_bytes = 0;
            }
            if (last_cmd == 0x11) {
                assert(!el057_auto_start); /* Never double-trigger an automatic update. */
                el057_mock_begin_refresh();
            }
        }
        if (last_cmd == 0x83)
            last_83_count = 0;
        if (last_cmd == 0x10 && s_panel == EPD_PANEL_HUAWEI_398_A0_BWRY)
            a0_wire_rows = 0;
        if (command_count < sizeof(command_trace)) {
            command_trace[command_count] = (uint8_t)last_cmd;
            command_time_us[command_count++] = esp_timer_get_time();
        }
        if (last_cmd == 0x12) busy_until_swreset = false;
        bool update = last_cmd == 0x12 || last_cmd == 0x20 || last_cmd == 0x17 || last_cmd == 0xA0;
        if (s_panel == EPD_PANEL_REF_JD79668_42_BWRY) update = last_cmd == 0x12;
        if (s_panel==EPD_PANEL_HINK_E0583A51_BW) update=last_cmd==0x12; /* 0x20 loads VCOM LUT */
        if (last_cmd == 0x12 && (circled_atc_mock_panel() || circled_ssd_mock_panel())) {
            update = false; /* SWRESET is not an optical refresh. */
            busy_from = esp_timer_get_time() / 1000;
            busy_until = busy_from + 30;
            if ((circled_atc_mock_panel() && stuck_on_swreset) ||
                (circled_ssd_mock_panel() && circled_ssd_stuck_phase == 1)) busy_mode = BUSY_STUCK;
            if (circled_ssd_mock_panel()) circled_ssd_lut_loaded = circled_ssd_lut_pending = false;
        }
        if (last_cmd == 0x20 && circled_ssd_mock_panel()) {
            if (ssd_update_control == 0xB1 || ssd_update_control == 0x91) {
                update = false; /* Temperature + OTP LUT load, not a display. */
                circled_ssd_lut_loaded = false;
                circled_ssd_lut_pending = true;
                busy_from = esp_timer_get_time() / 1000;
                busy_until = busy_from + 100;
                if (circled_ssd_stuck_phase == 2) busy_mode = BUSY_STUCK;
            } else {
                if (s_panel == EPD_PANEL_OPM026AH_SSD1680_266_BW && !circled_ssd_lut_loaded) {
                    injected = 1; return SPI_FAULT;
                }
                /* ID47's existing isolated diagnostic also uses FF/F7. */
                assert(ssd_update_control == 0xC7 || ssd_update_control == 0xCF ||
                       ssd_update_control == 0xFF || ssd_update_control == 0xF7);
                circled_ssd_displays++;
                if (circled_ssd_stuck_phase == 3) busy_mode = BUSY_STUCK;
            }
        }
        if (s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW) {
            update = last_cmd == 0x20; /* 0x12 is SWRESET, not display refresh. */
            if (update) {
                assert(miaoyue_activation_count < 32);
                assert(ssd_update_control == 0xF7 || ssd_update_control == 0xFF);
                miaoyue_activation_controls[miaoyue_activation_count] = ssd_update_control;
                miaoyue_activation_planes[miaoyue_activation_count++] = miaoyue_plane_count;
            }
        }
        const bool hink_activation = s_panel == EPD_PANEL_HINK_E075A07_A0_BWR &&
                                     (last_cmd == 0x12 || last_cmd == 0x20);
        if (hink_activation)
            update = last_cmd == 0x20 && ssd_update_control == 0xC7;
        if (update) {
            if (s_panel == EPD_PANEL_REF_JD79668_42_BWRY &&
                (size_t)refreshes < sizeof(jd37_drf_windows) / sizeof(*jd37_drf_windows) && last_83_count == 9) {
                memcpy(jd37_drf_windows[refreshes], last_83_window, sizeof(last_83_window));
                jd37_bytes_at_drf[refreshes] = data_bytes_by_cmd[0x10];
                jd37_drf_pll[refreshes] = jd37_active_pll;
                jd37_drf_psr[refreshes] = jd37_active_psr;
                jd37_drf_tune[refreshes] = jd37_register_loaded &&
                    !memcmp(jd37_lut_wire, jd37_bw_tune_lut, sizeof(jd37_lut_wire));
            }
            refreshes++;
            if (stuck_on_refresh == refreshes) busy_mode = BUSY_STUCK;
            if (missing_on_refresh == refreshes) busy_mode = BUSY_IDLE;
        }
        if (last_cmd == 0x02 && stuck_on_poweroff) busy_mode = BUSY_STUCK;
        if (last_cmd==0x07 && s_panel==EPD_PANEL_HINK_E0583A51_BW && supersede_hink_on_sleep) {
            current_epoch++;
            supersede_hink_on_sleep=false;
        }
        if (last_cmd == 0x11 && s_panel == EPD_PANEL_ED057TC1_BWY) {
            if(stuck_on_data_stop)busy_mode=BUSY_STUCK;
            if(data_stop_duration_ms){busy_from=now_ms+20;busy_until=now_ms+data_stop_duration_ms;}
        }
        if (update || hink_activation || last_cmd == 0x04 || last_cmd == 0x02) {
            const int64_t pin_now = (s_panel == EPD_PANEL_AC057TC1_7C || s_panel == EPD_PANEL_EL057TD1_BW ||
                                    s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW ||
                                    s_panel == EPD_PANEL_YMS037_BWR_REFERENCE ||
                                    circled_atc_mock_panel() || circled_ssd_mock_panel() ||
                                    s_panel == EPD_PANEL_ATC_UC8151_29_BWR)
                                   ? esp_timer_get_time() / 1000 : now_ms;
            busy_from = pin_now + 20;
            busy_until = pin_now + 1000;
            if (update && refresh_duration_ms) busy_until = pin_now + refresh_duration_ms;
        }
    } else if (last_cmd >= 0 && last_cmd <= 0xFF) {
        const uint8_t *bytes = payload;
        if (s_panel == EPD_PANEL_REF_JD79668_42_BWRY && payload_bytes) {
            if (last_cmd == 0x30) jd37_active_pll = bytes[payload_bytes-1];
            if (last_cmd == 0x00) jd37_active_psr = bytes[payload_bytes-1];
        }
        if (jd37_l04_stock && last_cmd == 0x20) {
            assert(jd37_lut_wire_bytes + payload_bytes <= sizeof(jd37_lut_wire));
            if (!jd37_lut_wire_bytes) jd37_lut_data_spi_call = spi_calls;
            memcpy(jd37_lut_wire + jd37_lut_wire_bytes, bytes, payload_bytes);
            jd37_lut_wire_bytes += payload_bytes;
            jd37_register_loaded = jd37_lut_wire_bytes == sizeof(jd37_lut_wire);
        }
        if (s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW && (last_cmd == 0x24 || last_cmd == 0x26)) {
            if (!miaoyue_plane_pending) {
                assert(miaoyue_plane_count < 64);
                miaoyue_plane_pending = true;
                miaoyue_current_plane_bytes = 0;
                miaoyue_plane_cs_generation = miaoyue_cs_generation;
                miaoyue_plane_commands[miaoyue_plane_count] = (uint8_t)last_cmd;
                miaoyue_plane_refreshes[miaoyue_plane_count] = refreshes;
                miaoyue_plane_first_spi[miaoyue_plane_count] = spi_calls;
            }
            assert(miaoyue_plane_cs_generation == miaoyue_cs_generation);
            assert(payload_bytes <= 1000 && payload_bytes % 100 == 0);
            miaoyue_current_plane_bytes += payload_bytes;
            assert(miaoyue_current_plane_bytes <= 48000);
        }
        if (s_panel == EPD_PANEL_EL057TD1_BW) {
            assert(el057_command_cs_generation == el057_cs_generation);
            if (last_cmd == 0x10) el057_current_frame_bytes += payload_bytes;
            if (last_cmd == 0x50 && payload_bytes) el057_cdi = bytes[0];
            if (last_cmd == 0x30 && payload_bytes) el057_pll = bytes[0];
        }
        if (last_cmd == 0x22 && payload_bytes) ssd_update_control = bytes[0];
        if (last_cmd == 0x10) {
            if (supersede_jd37_update && s_panel == EPD_PANEL_REF_JD79668_42_BWRY && refreshes == 1) {
                current_epoch++;
                supersede_jd37_update = false;
            }
            ram_transactions++;
            if (payload_bytes > largest_ram_transaction) largest_ram_transaction = payload_bytes;
        }
        data_bytes_by_cmd[last_cmd] += payload_bytes;
        if(s_panel==EPD_PANEL_HINK_E0583A51_BW && last_cmd>=0x20 && last_cmd<=0x25 && wire_capture){
            unsigned bank=last_cmd-0x20, length=(bank==1||bank==5)?42:60;
            size_t offset=data_bytes_by_cmd[last_cmd]-payload_bytes;
            assert(offset/length<6 && offset%length+payload_bytes<=length);
            memcpy(hink_gray_luts[offset/length][bank]+offset%length,bytes,payload_bytes);
        }
        if(supersede_hink_gray_on_mask && s_panel==EPD_PANEL_HINK_E0583A51_BW && last_cmd==0x10 && refreshes==1){
            current_epoch++;
            supersede_hink_gray_on_mask=false;
        }
        if(capture_bwr42_luts && last_cmd==0x32){
            size_t end=data_bytes_by_cmd[last_cmd];assert(end<=420);
            memcpy(capture_bwr42_luts+end-payload_bytes,bytes,payload_bytes);
        }
        if (s_panel == EPD_PANEL_REF_UC8176_42_BW && wire_capture && last_cmd >= 0x20 && last_cmd <= 0x25) {
            size_t offset=data_bytes_by_cmd[last_cmd]-payload_bytes;
            assert(offset/42<6 && offset%42+payload_bytes<=42);
            memcpy(gray26_banks[offset/42][last_cmd-0x20]+offset%42,bytes,payload_bytes);
        }
        const bool capture_frame = (capture_gray42_ssd || circled_atc_mock_panel() || circled_ssd_mock_panel() ||
                                    s_panel == EPD_PANEL_HINK_E075A07_A0_BWR ||
                                    s_panel == EPD_PANEL_HINK_E0154A05_BW ||
                                    s_panel == EPD_PANEL_E029A01_BW ||
                                    s_panel == EPD_PANEL_WS_426_BW ||
                                    s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW)
                                 ? (last_cmd == 0x24 || last_cmd == 0x26)
                                 : (s_panel == EPD_PANEL_REF_UC8176_42_BW ||
                                    s_panel == EPD_PANEL_ATC_UC8151_29_BWR ||
                                    s_panel == EPD_PANEL_HINK_E0583A51_BW ||
                                    s_panel == EPD_PANEL_HINK_E037A16_BW ||
                                    s_panel == EPD_PANEL_YMS037_BWR_REFERENCE ||
                                    s_panel == EPD_PANEL_FPC_C001_75_BWR)
                                 ? (last_cmd == 0x10 || last_cmd == 0x13) : last_cmd == 0x10;
        if (capture_frame && wire_capture) {
            assert(wire_length + payload_bytes <= wire_capacity);
            memcpy(wire_capture + wire_length, bytes, payload_bytes);
            wire_length += payload_bytes;
        }
        if (last_cmd == 0x10)
            for (size_t i = 0; i < payload_bytes; i++) {
                nonwhite_10_bytes += bytes[i] != 0x55;
                trailing_white_10_bytes = bytes[i] == 0x55 ? trailing_white_10_bytes + 1 : 0;
            }
        if (last_cmd == 0x10 && s_panel == EPD_PANEL_HUAWEI_398_A0_BWRY &&
            payload_bytes == 768 / 4) {
            assert(a0_wire_rows < sizeof(a0_wire_first));
            a0_wire_first[a0_wire_rows] = bytes[0];
            a0_wire_last[a0_wire_rows++] = bytes[payload_bytes - 1];
        }
        if (last_cmd == 0x83)
            for (size_t i = 0; i < payload_bytes && last_83_count < sizeof(last_83_window); i++)
                last_83_window[last_83_count++] = bytes[i];
        if (s_panel == EPD_PANEL_HINK_E0154A05_BW && last_cmd == 0x32)
            for (size_t i = 0; i < payload_bytes && hink_lut_wire_bytes < sizeof(hink_lut_wire); ++i)
                hink_lut_wire[hink_lut_wire_bytes++] = bytes[i];
        if (s_panel == EPD_PANEL_E029A01_BW && last_cmd == 0x32)
            for (size_t i = 0; i < payload_bytes && e029_lut_wire_bytes < sizeof(e029_lut_wire); ++i)
                e029_lut_wire[e029_lut_wire_bytes++] = bytes[i];
        for (size_t i = 0; i < payload_bytes && first_data_count[last_cmd] < 16; ++i)
            first_data_by_cmd[last_cmd][first_data_count[last_cmd]++] = bytes[i];
    }
    return ESP_OK;
}
esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle)
{ if (nvs_error_open) return nvs_error_open; *handle = !strcmp(name, "epd") ? 1 : 2; return ESP_OK; }
esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *value)
{
    if (nvs_error_read) return nvs_error_read;
    if (!strcmp(key, "jd37_smart")) assert(handle == 1);
    int result = !strcmp(key, "panel") ? saved_panel : !strcmp(key, "busy_idle") ? saved_idle :
                 !strcmp(key, "jd37_smart") ? saved_jd37_smart :
                 !strcmp(key, "ac073_driver") ? saved_driver : !strcmp(key,"ac057_driver") ? saved_ac057_driver : -1;
    if (result < 0) return ESP_ERR_NVS_NOT_FOUND;
    *value = (uint8_t)result; return ESP_OK;
}
esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    nvs_writes++;
    if (nvs_writes == nvs_fail_write_at) return ESP_FAIL;
    if (!strcmp(key, "panel")) saved_panel = value;
    else if (!strcmp(key, "busy_idle")) saved_idle = value;
    else if (!strcmp(key, "jd37_smart")) {
        assert(handle == 1 && config_lock_depth == 1 && value <= 1);
        pending_jd37_smart = value;
    }
    else if (!strcmp(key, "ac073_driver")) saved_driver = value;
    else if (!strcmp(key, "ac057_driver")) saved_ac057_driver = value;
    else assert(!"unknown NVS key");
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t handle)
{
    if (nvs_error_commit) return nvs_error_commit;
    if (pending_jd37_smart >= 0) saved_jd37_smart = pending_jd37_smart;
    return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *value, size_t *size)
{
    assert(!strcmp(key,"config_v1"));
    if (nvs_error_read) return nvs_error_read;
    if (!saved_record_size) return ESP_ERR_NVS_NOT_FOUND;
    if (value) { if (*size < saved_record_size) return ESP_ERR_INVALID_SIZE; memcpy(value,&saved_record,saved_record_size); }
    *size=saved_record_size;return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t size)
{
    assert(config_lock_depth == 1 && !strcmp(key,"config_v1")&&size==sizeof(saved_record));
    nvs_writes++;if(nvs_writes==nvs_fail_write_at)return ESP_FAIL;
    memcpy(&saved_record,value,size);saved_record_size=size;return ESP_OK;
}
void nvs_close(nvs_handle_t handle) { pending_jd37_smart = -1; }
void power_mgr_note_epd_refresh_complete(void) { complete_count++; }
unsigned display_policy_display_epoch(void) { return current_epoch; }
static epd_busy_failure_t busy_receipt;
static unsigned busy_receipt_epoch;
void display_policy_record_busy_failure(unsigned epoch, const epd_busy_failure_t *failure)
{
    assert(mutex_depth == 1);
    if (epoch == current_epoch && !busy_receipt.stage) {
        busy_receipt = *failure;
        busy_receipt_epoch = epoch;
    }
}
bool display_policy_epoch_is_current(unsigned epoch)
{
    assert(mutex_depth == 1);
    return epoch == current_epoch;
}
void fb_release_reserved_planes(void) {}
fb_t *fb_create(void)
{
    fb_t *fb = heap_caps_calloc(1, sizeof(*fb), MALLOC_CAP_8BIT);
    if (!fb) return NULL;
    fb->width = epd_width(); fb->height = epd_height();
    fb->row_bytes = fb->width / 8; fb->plane_bytes = epd_plane_bytes();
    fb->black = heap_caps_malloc(fb->plane_bytes, MALLOC_CAP_8BIT);
    if (!fb->black) { tracked_free(fb); return NULL; }
    memset(fb->black, 0xFF, fb->plane_bytes);
    return fb;
}
void fb_destroy(fb_t *fb) { if (fb) { tracked_free(fb->jd37_tone16); tracked_free(fb->photo_gray16); tracked_free(fb->photo_bwr); tracked_free(fb->black); tracked_free(fb); } }
void fb_clear(fb_t *fb)
{
    if (!fb) return;
    memset(fb->black, 0xFF, (size_t)fb->plane_bytes);
    if (fb->red) memset(fb->red, 0x00, (size_t)fb->plane_bytes);
    if (fb->yellow) memset(fb->yellow, 0x00, (size_t)fb->plane_bytes);
    if (fb->blue) memset(fb->blue, 0x00, (size_t)fb->plane_bytes);
    if (fb->green) memset(fb->green, 0x00, (size_t)fb->plane_bytes);
}
esp_err_t fb_import(fb_t *fb, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_FAIL;
    size_t size = fread(fb->black, 1, fb->plane_bytes, f);
    fclose(f);
    return size == (size_t)fb->plane_bytes ? ESP_OK : ESP_ERR_INVALID_SIZE;
}
void fb_fill_rect(fb_t *fb, int x, int y, int w, int h, fb_color_t color)
{
    for (int yy = y; yy < y + h; ++yy) for (int xx = x; xx < x + w; ++xx) {
        if (xx < 0 || yy < 0 || xx >= fb->width || yy >= fb->height) continue;
        int off = yy * fb->row_bytes + xx / 8;
        uint8_t bit = 0x80 >> (xx & 7);
        if (color == COLOR_BLACK) fb->black[off] &= ~bit; else fb->black[off] |= bit;
        uint8_t *planes[] = {fb->red, fb->yellow, fb->blue, fb->green, fb->orange};
        const fb_color_t inks[] = {COLOR_RED, COLOR_YELLOW, COLOR_BLUE, COLOR_GREEN, COLOR_ORANGE};
        for (size_t p = 0; p < 5; ++p) if (planes[p]) {
            if (color == inks[p]) planes[p][off] |= bit; else planes[p][off] &= ~bit;
        }
    }
}
void fb_pixel(fb_t *fb, int x, int y, fb_color_t color) { fb_fill_rect(fb,x,y,1,1,color); }
void fb_rect(fb_t *fb, int x, int y, int w, int h, fb_color_t c)
{
    fb_fill_rect(fb,x,y,w,1,c); fb_fill_rect(fb,x,y+h-1,w,1,c);
    fb_fill_rect(fb,x,y,1,h,c); fb_fill_rect(fb,x+w-1,y,1,h,c);
}
void fb_hline(fb_t *fb, int x, int y, int w, fb_color_t c) { fb_fill_rect(fb,x,y,w,1,c); }
int ui_fixed_text_width(const fb_t *fb, const char *text, int scale) { return (int)strlen(text)*6*scale; }
int ui_draw_fixed_text(fb_t *fb, int x, int y, const char *text, fb_color_t color, int scale)
{
    fb_fill_rect(fb,x,y,ui_fixed_text_width(fb,text,scale),8*scale,color);
    return ui_fixed_text_width(fb,text,scale);
}

static void reset_fake(epd_panel_t panel)
{
    busy_receipt = (epd_busy_failure_t){0};
    busy_receipt_epoch = 0;
    previous_bw_release();
    assert(!alloc_count && !mutex_depth && !config_lock_depth);
    s_panel = panel; s_busy_idle_level = -1; s_panel_seq_done = false;
    atomic_store(&s_panel_config_error, ESP_OK);
    atomic_store(&s_ac073_driver, runtime_driver_for_test);
    atomic_store(&s_ac057_driver, AC057_WAVESHARE);
    s_spi_qc_transport = panel == EPD_PANEL_AC073TC1_7C && runtime_driver_for_test == AC073_QC;
    s_spi_el057td1_transport = false; /* Exercise actual transport selection for ID62. */
    s_spi_jd37_read_transport=false;jd37_rx_fault=jd37_dump_reads=jd37_reg_lut_reads=jd37_read_command=0;
    jd37_l04_stock = jd37_bad_lut_readback = jd37_bad_standby_readback = false;
    jd37_linear_lut_readback = jd37_bad_linear_tail = false;
    jd37_expect_tone8_writes = false;
    jd37_expect_tone16_writes = false;
    atomic_store(&s_jd37_fingerprint, JD37_FINGERPRINT_UNCHECKED);
    atomic_store(&s_jd37_smart, false);
    s_jd37_retry_after_us = 0;
    jd37_bad_read_number = 0;
    jd37_lut_wire_bytes = 0;
    jd37_register_loaded = false;
    jd37_active_pll = jd37_active_psr = 0;
    memset(jd37_drf_pll, 0, sizeof(jd37_drf_pll));
    memset(jd37_drf_psr, 0, sizeof(jd37_drf_psr));
    memset(jd37_drf_tune, 0, sizeof(jd37_drf_tune));
    jd37_stock_band = jd37_stock_reads = jd37_bad_stock_crc_at = jd37_bad_stock_tail_at = 0;
    jd37_lut_data_spi_call = jd37_lut_read_spi_call = 0;
    jd37_last_reset_low_us = -1;
    s_spi_miaoyue_transport = false; /* Exercise actual manual-CS selection for ID64. */
    s_el057td1_powered = false;
    memset(&s_ac073_diag, 0, sizeof(s_ac073_diag));s_ac073_diag_active = false;
    s_spi = (void *)2; s_spi_bus_initialized = true; s_epd_mutex = (void *)1; s_epd_ready = true;
    /* Exercise the actual hardware-CS device setup for the new byte-CS path. */
    if (panel == EPD_PANEL_YMS037_BWR_REFERENCE) s_spi = NULL;
    rom_delay_us_total = 0; ram_transactions = largest_ram_transaction = fail_frame_byte = 0;
    rtos_block_calls = 0; rom_since_block_us = max_rom_since_block_us = 0;
    fake_tick_ms = 1; partial_tick_wakeup = false;
    config_lock_error = ESP_OK;
    memset(&device_config, 0, sizeof(device_config));
    s_uc8176_register_lut_active = s_uc8179_register_lut_active = false;
    atomic_store(&s_force_full_refresh_next, false);
    alloc_calls = fail_alloc_at = spi_calls = fail_spi_at = gpio_calls = fail_gpio_at = 0;
    dma_budget = 0;large_dma_requests = 0;reject_psram = false;
    internal_budget=largest_dma_limit=peak_dma_bytes=0;
    first_spi_psram_bytes=first_spi_internal_bytes=0;stream_hash=control_hash=2166136261u;
    last_alloc_log[0]=0;
    probe_diag_during_busy = false;busy_snapshot_checks = 0;fail_frame_row = 0;reset_trace_count = 0;
    resets = reads = refreshes = complete_count = bus_calls = add_calls = fail_bus = fail_add = 0;
    perf_test_clock_us = perf_test_lock_us = perf_test_transfer_us = 0;
    perf_logs = 0;
    last_perf_log[0] = '\0';
    remove_calls = fail_remove = 0;
    injected = calls_after_error = stuck_on_refresh = missing_on_refresh = stuck_on_poweroff = 0;
    stuck_on_swreset = false;
    circled_ssd_lut_loaded = circled_ssd_lut_pending = false;
    circled_ssd_lut_loads = circled_ssd_displays = 0;
    circled_ssd_stuck_phase = 0;
    ac057_pof_release_ms = -1; ac057_pof_high_duration_ms = 0;
    data_stop_duration_ms=0;stuck_on_data_stop=false;
    busy_until_swreset = false;
    fail_alloc_from = refresh_duration_ms = 0;
    last_cmd = -1;
    ssd_update_control = 0;
    memset(data_bytes_by_cmd, 0, sizeof(data_bytes_by_cmd));
    nonwhite_10_bytes = 0;
    trailing_white_10_bytes = 0;
    a0_wire_rows = 0;
    memset(a0_wire_first, 0, sizeof(a0_wire_first));
    memset(a0_wire_last, 0, sizeof(a0_wire_last));
    last_83_count = 0;
    memset(last_83_window, 0, sizeof(last_83_window));
    memset(jd37_drf_windows, 0, sizeof(jd37_drf_windows));
    memset(jd37_bytes_at_drf, 0, sizeof(jd37_bytes_at_drf));
    supersede_jd37_update = false;
    memset(first_data_by_cmd, 0, sizeof(first_data_by_cmd));
    memset(first_data_count, 0, sizeof(first_data_count));
    memset(hink_lut_wire, 0, sizeof(hink_lut_wire));
    hink_lut_wire_bytes = 0;
    memset(e029_lut_wire, 0, sizeof(e029_lut_wire));
    e029_lut_wire_bytes = 0;
    command_count = 0;
    power_on_idle_us = refresh_idle_us = power_off_idle_us = -1;
    now_ms = busy_until = busy_from = 0; busy_mode = BUSY_AUTO;
    saved_panel = saved_idle = saved_driver = -1; nvs_writes = 0;
    saved_jd37_smart = pending_jd37_smart = -1;
    saved_ac057_driver = -1;
    saved_record_size = 0;
    nvs_error_open = nvs_error_read = nvs_fail_write_at = nvs_error_commit = 0;
    last_busy_log[0] = 0;
    current_epoch = 42; change_epoch_on_take = false;
    file_seek_calls = 0;
    wire_capture = NULL;
    wire_capacity = wire_length = 0;
    el057_cs_level = 1;
    el057_cs_generation = el057_command_cs_generation = 0;
    el057_rx_calls = el057_dsp_reads = el057_flg_reads = el057_safe_cs_cleanup = 0;
    el057_auto_start = el057_frame_pending = el057_rx_disconnected = false;
    el057_dsp_value = 0x80; el057_flg_value = 0x1D;
    el057_cdi = el057_pll = 0;
    el057_current_frame_bytes = el057_frame_count = 0;
    el057_shadow_before_ack = NULL;
    miaoyue_cs_level = 1; miaoyue_safe_cs_cleanup = 0;
    miaoyue_cs_generation = miaoyue_plane_cs_generation = 0;
    miaoyue_plane_pending = false;
    miaoyue_current_plane_bytes = miaoyue_plane_count = miaoyue_activation_count = 0;
    memset(miaoyue_plane_sizes, 0, sizeof(miaoyue_plane_sizes));
    memset(miaoyue_plane_commands, 0, sizeof(miaoyue_plane_commands));
    memset(miaoyue_plane_refreshes, 0, sizeof(miaoyue_plane_refreshes));
    memset(miaoyue_plane_first_spi, 0, sizeof(miaoyue_plane_first_spi));
    memset(miaoyue_activation_controls, 0, sizeof(miaoyue_activation_controls));
    memset(miaoyue_activation_planes, 0, sizeof(miaoyue_activation_planes));
    memset(el057_frame_sizes, 0, sizeof(el057_frame_sizes));
    memset(el057_frame_cdi, 0, sizeof(el057_frame_cdi));
    memset(el057_frame_pll, 0, sizeof(el057_frame_pll));
}
static void assert_failed_at(esp_err_t actual, esp_err_t expected, int line)
{
    if (actual != expected)
        fprintf(stderr, "line %d: expected error 0x%x, got 0x%x (panel %d)\n", line, expected, actual, s_panel);
    assert(actual == expected);
    assert(!s_panel_seq_done && !s_previous_bw_valid && !s_uc8179_red_signature_valid);
    assert(atomic_load(&s_force_full_refresh_next));
    assert(!mutex_depth && !complete_count && !calls_after_error);
}
#define assert_failed(actual, expected) assert_failed_at((actual), (expected), __LINE__)
static void test_factory_panel_defaults(void)
{
    reset_fake(EPD_PANEL_42_BWR);
    epd_load_panel_from_nvs();
    assert(s_panel == EPD_PANEL_HUAWEI_398_A1_202511_BWRY);
    assert(epd_busy_idle_level() == 1 && !nvs_writes);

    saved_panel = EPD_PANEL_OPM026AH_SSD1680_266_BW;
    epd_load_panel_from_nvs();
    assert(s_panel == EPD_PANEL_OPM026AH_SSD1680_266_BW);
    assert(epd_busy_idle_level() == epd_panel_default_busy_idle(s_panel));

    saved_panel = EPD_PANEL_42_BWR; saved_idle = 0;
    epd_load_panel_from_nvs();
    assert(s_panel == EPD_PANEL_42_BWR && epd_busy_idle_level() == 0);

    saved_panel = -1;
    epd_load_panel_from_nvs();
    assert(s_panel == EPD_PANEL_HUAWEI_398_A1_202511_BWRY);
    assert(epd_busy_idle_level() == 0 && !nvs_writes);
}
static void test_polarity_and_name(void)
{
    reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
    assert(epd_panel_default_busy_idle(s_panel) == 1 && epd_busy_idle_level() == 1);
    for (int level = 0; level <= 1; level++) {
        saved_record_size = 0; /* Start each iteration from a legacy-key fixture. */
        saved_panel = s_panel; saved_idle = level;
        epd_load_panel_from_nvs();
        assert(epd_busy_idle_level() == level && !nvs_writes);
        epd_panel_t panel; int idle;
        assert(epd_get_saved_panel_config(&panel,&idle) == ESP_OK && panel == s_panel && idle == level);
        assert(epd_save_panel_config(panel,level) == ESP_OK);
        assert(epd_set_busy_idle(level) == ESP_OK && epd_busy_idle_level() == level);
        nvs_writes = 0;
    }
    assert(!strcmp(epd_panel_name(s_panel), panel_desc()->name));
    assert(!strcmp(epd_panel_name((epd_panel_t)-1), "Unknown panel"));
    uint8_t packed[4]; uc8159_interleave_color(packed,0xA5,0);
    assert(packed[0] == 0x30 && packed[1] == 0x30 && packed[2] == 0x03 && packed[3] == 0x03);
}

static void test_atomic_panel_config(void)
{
    reset_fake(EPD_PANEL_AC073TC1_7C);
    saved_panel = EPD_PANEL_AC073TC1_7C; saved_idle = 1; saved_driver = AC073_QC;
    assert(epd_save_panel_config_with_driver(EPD_PANEL_AC057TC1_7C,1,ac057_driver_ids[1])==ESP_OK);
    assert(saved_record.ac073_driver==AC073_QC&&saved_record.ac057_driver==1&&saved_record.version==1);
    assert(saved_panel==EPD_PANEL_AC073TC1_7C&&saved_driver==AC073_QC); /* Old keys survive migration. */
    epd_config_record_t old=saved_record;
    nvs_fail_write_at=nvs_writes+1;
    assert(epd_save_panel_config(EPD_PANEL_42_BWR,0)==ESP_FAIL);
    assert(!memcmp(&old,&saved_record,sizeof(old)));
    nvs_fail_write_at=nvs_writes+1;
    assert(epd_set_panel(EPD_PANEL_42_BWR)==ESP_FAIL&&s_panel==EPD_PANEL_AC073TC1_7C);
    nvs_fail_write_at=nvs_writes+1;
    int original_busy=epd_busy_idle_level();
    assert(epd_set_busy_idle(!original_busy)==ESP_FAIL&&epd_busy_idle_level()==original_busy);
    nvs_fail_write_at=0;
    saved_record.version=255;
    epd_panel_t panel;int busy;
    assert(epd_get_saved_panel_config(&panel,&busy)==ESP_ERR_INVALID_STATE);
    assert(epd_init()==ESP_ERR_INVALID_STATE&&!s_epd_ready&&!spi_calls&&!mutex_depth);
    int writes_before_repair = nvs_writes;
    assert(epd_save_panel_config(EPD_PANEL_REF_SSD1683_42_BWR,0)==ESP_ERR_INVALID_STATE);
    assert(saved_record.version==255&&nvs_writes==writes_before_repair);
    saved_record = old; /* Model an explicitly restored valid backup. */
    assert(epd_save_panel_config(EPD_PANEL_REF_SSD1683_42_BWR,0)==ESP_OK);
    nvs_load_panel();assert(s_panel==EPD_PANEL_REF_SSD1683_42_BWR&&s_panel_config_error==ESP_OK);
    puts("EPD config: complete record, retained driver preferences, old-key migration, failure rollback and corrupted-record display gate passed");
}

static void test_panel_config_stage(void)
{
    const epd_panel_t panels[] = {EPD_PANEL_REF_UC8176_42_BW, EPD_PANEL_AC073TC1_7C, EPD_PANEL_AC057TC1_7C};
    for (unsigned i = 0; i < sizeof(panels)/sizeof(panels[0]); ++i) {
        reset_fake(panels[i]);
        const char *driver = i == 1 ? ac073_driver_ids[AC073_QC] : i == 2 ? ac057_driver_ids[1] : NULL;
        int active_busy = epd_busy_idle_level();
        mutex_depth = 1;
        assert(epd_stage_panel_config_with_driver(panels[i], 1, driver) == ESP_OK);
        assert(!now_ms && mutex_depth == 1 && !config_lock_depth && nvs_writes == 1);
        assert(saved_record.panel == panels[i] && saved_record.busy_idle == 1);
        assert(s_panel == panels[i] && epd_busy_idle_level() == active_busy && s_epd_ready && !spi_calls && !gpio_calls);
        if (i == 1) assert(saved_record.ac073_driver == AC073_QC && atomic_load(&s_ac073_driver) == runtime_driver_for_test);
        if (i == 2) assert(saved_record.ac057_driver == 1 && atomic_load(&s_ac057_driver) == AC057_WAVESHARE);

        mutex_depth = 0;
    }
    for (int stage = 0; stage < 3; ++stage) {
        reset_fake(EPD_PANEL_AC073TC1_7C); mutex_depth = 1;
        if (stage == 0) nvs_error_open = ESP_FAIL;
        else if (stage == 1) nvs_fail_write_at = 1;
        else nvs_error_commit = ESP_FAIL;
        assert(epd_stage_panel_config_with_driver(s_panel, 1, ac073_driver_ids[AC073_QC]) == ESP_FAIL);
        assert(mutex_depth == 1 && !config_lock_depth && !now_ms && s_epd_ready && !spi_calls && !gpio_calls);
        assert(atomic_load(&s_ac073_driver) == runtime_driver_for_test);
        mutex_depth = 0;
    }
    reset_fake(EPD_PANEL_AC073TC1_7C); mutex_depth = 1;
    assert(epd_save_panel_config_with_driver(s_panel, 1, NULL) == ESP_ERR_INVALID_STATE && !now_ms && !nvs_writes);
    assert(epd_stage_panel_config_with_driver(EPD_PANEL_COUNT, 1, NULL) == ESP_ERR_INVALID_ARG && !now_ms && !nvs_writes);
    mutex_depth = 0;
    reset_fake(EPD_PANEL_AC073TC1_7C); config_lock_error = ESP_ERR_NO_MEM;
    assert(epd_stage_panel_config_with_driver(s_panel, 1, NULL) == ESP_ERR_NO_MEM && !config_lock_depth && !nvs_writes);
    assert(!epd_lock_for_config_restart() && !mutex_depth && !config_lock_depth && s_epd_ready);

    reset_fake(EPD_PANEL_REF_UC8176_42_BW);
    s_busy_idle_level = 0;
    assert(epd_stage_panel_config_with_driver(s_panel, 0, NULL) == ESP_OK);
    assert(epd_stage_panel_config_with_driver(EPD_PANEL_AC057TC1_7C, 1, ac057_driver_ids[1]) == ESP_OK);
    epd_config_record_t pending = saved_record; int writes_before = nvs_writes;
    mutex_depth = 1; epd_migrate_busy_idle_locked(1); mutex_depth = 0;
    assert(epd_busy_idle_level() == 1 && !memcmp(&pending, &saved_record, sizeof(pending)) && nvs_writes == writes_before && !config_lock_depth);

    reset_fake(EPD_PANEL_REF_UC8176_42_BW); s_busy_idle_level = 0;
    saved_panel = s_panel; saved_idle = 0; saved_ac057_driver = 1;
    mutex_depth = 1; epd_migrate_busy_idle_locked(1); mutex_depth = 0;
    assert(saved_record.panel == s_panel && saved_record.busy_idle == 1 && saved_record.ac057_driver == 1 && nvs_writes == 1 && !config_lock_depth);
    s_busy_idle_level = 0; nvs_error_read = ESP_FAIL; writes_before = nvs_writes;
    mutex_depth = 1; epd_migrate_busy_idle_locked(1); mutex_depth = 0;
    assert(epd_busy_idle_level() == 1 && nvs_writes == writes_before && !config_lock_depth);
    puts("EPD stage config: refresh-held save, serialized commit, runtime unchanged, NVS errors, legacy try-lock, migration preserves pending and read errors passed");
}

static void test_e6_gdeh037e01_wire_format(void)
{
    uint8_t bw = 0x7E;
    uint8_t red = 0x10;
    uint8_t yellow = 0x20;
    uint8_t blue = 0x08;
    uint8_t green = 0x04;
    const uint8_t expected[4] = { 0x01, 0x23, 0x56, 0x10 };

    reset_fake(EPD_PANEL_E6_GDEH037E01_480X720);
    assert(epd_width() == 480 && epd_height() == 720);
    assert(epd_plane_bytes() == 480 * 720 / 8);
    for (int pair = 0; pair < 4; pair++)
        assert(e6_gdeh037e01_pack_pair(bw, red, yellow, blue, green,
                                       pair * 2) == expected[pair]);
    assert(e6_gdeh037e01_pack_pair(0xFF, 0, 0, 0, 0, 0) == 0x11);
    assert(e6_gdeh037e01_pack_pair(0xFF, 0xFF, 0, 0, 0, 0) == 0x33);
    assert(e6_gdeh037e01_pack_pair(0xFF, 0, 0xFF, 0, 0, 0) == 0x22);
    assert(e6_gdeh037e01_pack_pair(0xFF, 0, 0, 0xFF, 0, 0) == 0x55);
    assert(e6_gdeh037e01_pack_pair(0xFF, 0, 0, 0, 0xFF, 0) == 0x66);
    assert(EPD_GDEH037E01_WIRE_WIDTH == 720 &&
           EPD_GDEH037E01_WIRE_HEIGHT == 480);

    const int pb = 480 * 720 / 8;
    uint8_t *logical_bw = malloc((size_t)pb);
    uint8_t *logical_red = calloc(1, (size_t)pb);
    assert(logical_bw && logical_red);
    memset(logical_bw, 0xFF, (size_t)pb);
    logical_red[12 * (480 / 8)] = 0x01; /* logical (x=7,y=12) */
    assert(e6_gdeh037e01_pack_pair_at(
               logical_bw, logical_red, NULL, NULL, NULL, 480 / 8,
               7, 12, 0xFF, 0x00, 0x00, 0x00, 0x00) == 0x31);
    assert(e6_gdeh037e01_pack_pair_reverse_at(
               logical_bw, logical_red, NULL, NULL, NULL, 480 / 8,
               7, 13, 0xFF, 0x00, 0x00, 0x00, 0x00) == 0x13);
    free(logical_bw);
    free(logical_red);
    assert(epd_panel_default_busy_idle(EPD_PANEL_E6_GDEH037E01_480X720) == 1);
    puts("GDEH037E01: 480x720 logical to 720x480 wire packing and descriptor passed");
}

static void test_e6_gdeh037e01_file_planes(void)
{
    reset_fake(EPD_PANEL_E6_GDEH037E01_480X720);
    const int pb = epd_plane_bytes();
    FILE *file = tmpfile();
    assert(file);
    uint8_t chunk[1024];
    memset(chunk, 0xFF, sizeof(chunk));
    for (int plane = 0; plane < 5; plane++) {
        for (int left = pb; left > 0;) {
            size_t n = left < (int)sizeof(chunk) ? (size_t)left : sizeof(chunk);
            assert(fwrite(chunk, 1, n, file) == n);
            left -= (int)n;
        }
    }
    rewind(file);
    assert(file_send_e6_gdeh037e01(file, pb, true, true, true, true) == ESP_OK);
    assert(data_bytes_by_cmd[0x10] == (size_t)(720 / 2) * 480u);
    assert(!alloc_count);
    fclose(file);

    reset_fake(EPD_PANEL_E6_GDEH037E01_480X720);
    fail_alloc_at = 4;
    file = tmpfile();
    assert(file);
    assert(file_send_e6_gdeh037e01(file, pb, true, true, true, true) == ESP_ERR_NO_MEM);
    assert(!alloc_count);
    fclose(file);
}

static void test_el073tf1(epd_panel_t panel)
{
    reset_fake(panel);
    assert(epd_width() == 800 && epd_height() == 480 && epd_plane_bytes() == 48000);
    assert(epd_busy_idle_level() == 1 && epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(s_panel, &profile));
    assert(!strcmp(profile.id, "e6-el073tf1-v1") && !strcmp(profile.color_type, "e6"));
    assert(el073tf1_init() == ESP_OK);
    assert(!refreshes && data_bytes_by_cmd[0x10] == 0);
    for (size_t i = 0; i < command_count; i++) assert(command_trace[i] != 0x04);
    const uint8_t resolution[] = {0x03,0x20,0x01,0xE0};
    assert(first_data_count[0x61] == 4 && !memcmp(first_data_by_cmd[0x61],resolution,4));
    assert(first_data_count[0xAA] == 6 && first_data_by_cmd[0xAA][5] == 0x18);

    const size_t pb = 48000, wire_bytes = 192000;
    uint8_t *planes = calloc(5, pb), *expected = malloc(wire_bytes), *actual = malloc(wire_bytes);
    assert(planes && expected && actual);
    /* Coordinate-varying six-color pixels expose transposition, mirror and row-boundary errors. */
    static const uint8_t codes[] = {0,1,2,3,5,6};
    memset(planes, 0xFF, pb);
    for (int y = 0; y < 480; y++) for (int x = 0; x < 800; x++) {
        int color = (x + y * 3 + y / 7) % 6;
        size_t off = (size_t)y * 100u + (size_t)(x / 8);
        uint8_t mask = 0x80u >> (x & 7);
        if (!color) planes[off] &= (uint8_t)~mask;
        else if (color >= 2) {
            int p = color == 2 ? 2 : color == 3 ? 1 : color - 1;
            planes[pb * p + off] |= mask;
        }
        size_t dst = (size_t)y * 400u + (size_t)(x / 2);
        if (!(x & 1)) expected[dst] = codes[color] << 4;
        else expected[dst] |= codes[color];
    }
    reset_fake(panel);
    wire_capture = actual; wire_capacity = wire_bytes;
    fb_t fb = {.width=800,.height=480,.row_bytes=100,.plane_bytes=48000,
               .black=planes,.red=planes+pb,.yellow=planes+pb*2,.blue=planes+pb*3,.green=planes+pb*4};
    refresh_duration_ms = 55000;
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(wire_length == wire_bytes && !memcmp(actual,expected,wire_bytes));
    assert(refreshes == 1 && complete_count == 1 && now_ms >= 57000 && !s_panel_seq_done);
    const uint8_t tail[] = {0x04,0x10,0x12,0x02,0x07};
    assert(command_count >= sizeof(tail));
    assert(!memcmp(command_trace+command_count-sizeof(tail),tail,sizeof(tail)));
    assert(first_data_by_cmd[0x12][0] == 0 && first_data_by_cmd[0x07][0] == 0xA5);
    int first_resets = resets;
    wire_length = 0;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    assert(resets > first_resets && refreshes == 2 && complete_count == 2 && !s_panel_seq_done);
    assert(!memcmp(actual,expected,wire_bytes) && !alloc_count);

    FILE *file = tmpfile(); assert(file);
    assert(fwrite(planes,1,pb*5,file) == pb*5); fflush(file);
    for (int count = 1; count <= 5; count++) {
        reset_fake(panel);
        wire_capture = actual; wire_capacity = wire_bytes;
        if (count == 5) fail_alloc_at = 1; /* PSRAM failure -> ordinary heap fallback */
        assert(file_send_el073tf1(file,48000,count>=2,count>=3,count>=4,count>=5) == ESP_OK);
        assert(file_seek_calls == count && wire_length == wire_bytes && !alloc_count);
        if (count == 5) assert(!memcmp(actual,expected,wire_bytes));
        else for (size_t i = 0; i < wire_bytes; i++) {
            uint8_t hi = expected[i] >> 4, lo = expected[i] & 15;
            if ((hi==3&&count<2)||(hi==2&&count<3)||(hi==5&&count<4)||hi==6) hi=1;
            if ((lo==3&&count<2)||(lo==2&&count<3)||(lo==5&&count<4)||lo==6) lo=1;
            assert(actual[i] == (uint8_t)((hi<<4)|lo));
        }
    }
    reset_fake(panel);
    fail_alloc_from = 1;
    assert_failed(file_send_el073tf1(file,48000,true,true,true,true),ESP_ERR_NO_MEM);
    assert(!alloc_count && !spi_calls);
    reset_fake(panel);
    fail_alloc_at = 2; /* line allocation after plane preload */
    assert_failed(file_send_el073tf1(file,48000,true,true,true,true),ESP_ERR_NO_MEM);
    assert(!alloc_count && !spi_calls);
    fclose(file);
    file = tmpfile(); assert(file); fputc(0xFF,file); fflush(file);
    reset_fake(panel);
    assert_failed(file_send_el073tf1(file,48000,true,true,true,true),ESP_ERR_INVALID_SIZE);
    assert(!alloc_count && !spi_calls); fclose(file);

    for (int fault = 0; fault < 5; fault++) {
        reset_fake(panel);
        if (fault == 0) missing_on_refresh = 1;
        if (fault == 1) stuck_on_refresh = 1;
        if (fault == 2) stuck_on_poweroff = 1;
        if (fault == 3) busy_mode = BUSY_STUCK;
        if (fault == 4) fail_spi_at = 80;
        assert_failed(epd_display_from_buffer(&fb), fault == 4 ? SPI_FAULT : ESP_ERR_TIMEOUT);
        assert(!alloc_count);
        for (size_t i = 0; i < command_count; i++) assert(command_trace[i] != 0x07);
    }
    reset_fake(panel);
    s_busy_idle_level = 0;
    assert(epd_busy_idle_level() == 1);
    assert(el073tf1_init() == ESP_OK && !nvs_writes);
    reset_fake(panel);
    fb_t *owned = fb_create();
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(owned,EPD_REFRESH_FULL,current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!spi_calls && !gpio_calls && !complete_count && !alloc_count);
    reset_fake(panel);
    wire_capture = actual; wire_capacity = wire_bytes;
    assert(epd_clear_screen() == ESP_OK);
    assert(wire_length == wire_bytes && refreshes == 1 && !alloc_count);
    for (size_t i = 0; i < wire_bytes; i++) assert(actual[i] == 0x11);
    free(planes); free(expected); free(actual);
    printf("ID%d: init, 192000 wire bytes, six inks, file parity, two refreshes, 55s BUSY, clear, faults and epoch passed\n", panel);
}

#include "ac073_driver_cases.inc"

static void test_ssd1680_266_full_refresh(void)
{
    reset_fake(EPD_PANEL_OPM026AH_SSD1680_266_BW);
    assert(epd_width() == 152 && epd_height() == 296);
    assert(epd_plane_bytes() == 152 * 296 / 8);
    assert(epd_panel_default_busy_idle(EPD_PANEL_OPM026AH_SSD1680_266_BW) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);

    fb_t *fb = fb_create();
    assert(fb);
    busy_until_swreset = true;
    fb->black[0] = 0x7E;
    assert(epd_display_from_buffer(fb) == ESP_OK);
    assert(data_bytes_by_cmd[0x01] == 3 && first_data_by_cmd[0x01][0] == 0x27 &&
           first_data_by_cmd[0x01][1] == 0x01 && first_data_by_cmd[0x01][2] == 0x00);
    assert(data_bytes_by_cmd[0x11] == 1 && first_data_by_cmd[0x11][0] == 0x03);
    assert(data_bytes_by_cmd[0x44] == 2 && first_data_by_cmd[0x44][0] == 0x00 &&
           first_data_by_cmd[0x44][1] == 0x12);
    assert(data_bytes_by_cmd[0x45] == 4 && first_data_by_cmd[0x45][0] == 0x00 &&
           first_data_by_cmd[0x45][1] == 0x00 && first_data_by_cmd[0x45][2] == 0x27 &&
           first_data_by_cmd[0x45][3] == 0x01);
    assert(data_bytes_by_cmd[0x4E] == 2 && first_data_by_cmd[0x4E][0] == 0x00 &&
           first_data_by_cmd[0x4E][1] == 0x00);
    assert(data_bytes_by_cmd[0x4F] == 4 && first_data_by_cmd[0x4F][0] == 0x00 &&
           first_data_by_cmd[0x4F][1] == 0x00 && first_data_by_cmd[0x4F][2] == 0x00 &&
           first_data_by_cmd[0x4F][3] == 0x00);
    assert(data_bytes_by_cmd[0x24] == 5624 && first_data_by_cmd[0x24][0] == 0x7E);
    assert(data_bytes_by_cmd[0x26] == 0);
    assert(data_bytes_by_cmd[0x22] == 2 && first_data_by_cmd[0x22][0] == 0xB1 &&
           first_data_by_cmd[0x22][1] == 0xC7);
    assert(circled_ssd_lut_loads == 1 && circled_ssd_displays == 1);
    assert(complete_count == 1);
    fb_destroy(fb);
    puts("OPM026AH: SSD1680 152x296 full-refresh command and frame geometry passed");
}

static void test_huawei_a1_full_refresh(void)
{
    reset_fake(EPD_PANEL_HUAWEI_398_A1_BWRY);
    assert(epd_width() == 768 && epd_height() == 552);
    assert(epd_plane_bytes() == 768 * 552 / 8);
    assert(epd_panel_default_busy_idle(s_panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);

    fb_t *fb = fb_create();
    assert(fb);
    fb->red = calloc((size_t)fb->plane_bytes, 1);
    fb->yellow = calloc((size_t)fb->plane_bytes, 1);
    assert(fb->red && fb->yellow);
    fb->red[0] = 0x40;
    fb->yellow[0] = 0x20;
    assert(epd_display_from_buffer(fb) == ESP_OK);
    const uint8_t expected_commands[] = {
        0xAA, 0x01, 0x00, 0x05, 0x08, 0x06, 0x03, 0x60,
        0x30, 0x50, 0x61, 0x65, 0xE3, 0x84, 0x83, 0x04
    };
    assert(command_count >= sizeof(expected_commands));
    assert(memcmp(command_trace, expected_commands, sizeof(expected_commands)) == 0);
    assert(data_bytes_by_cmd[0xAA] == 6 && first_data_by_cmd[0xAA][0] == 0x49);
    const struct {
        uint8_t command;
        uint8_t length;
        uint8_t bytes[6];
    } init_data[] = {
        {0xAA, 6, {0x49, 0x55, 0x20, 0x08, 0x09, 0x18}},
        {0x01, 1, {0x3F}},
        {0x00, 2, {0x4B, 0x69}},
        {0x05, 4, {0x40, 0x1F, 0x1F, 0x2C}},
        {0x08, 4, {0x6F, 0x1F, 0x1F, 0x22}},
        {0x06, 4, {0x6F, 0x1F, 0x14, 0x14}},
        {0x03, 4, {0x00, 0x54, 0x00, 0x44}},
        {0x60, 2, {0x02, 0x00}},
        {0x30, 1, {0x08}},
        {0x50, 1, {0x3F}},
        {0x65, 4, {0x10, 0x00, 0x20, 0x00}},
        {0xE3, 1, {0x2F}},
        {0x84, 1, {0x01}},
    };
    for (size_t i = 0; i < sizeof(init_data) / sizeof(init_data[0]); ++i) {
        uint8_t command = init_data[i].command;
        assert(data_bytes_by_cmd[command] == init_data[i].length);
        assert(memcmp(first_data_by_cmd[command], init_data[i].bytes,
                      init_data[i].length) == 0);
    }
    assert(data_bytes_by_cmd[0x61] == 4 && first_data_by_cmd[0x61][0] == 0x03 &&
           first_data_by_cmd[0x61][1] == 0x00 && first_data_by_cmd[0x61][2] == 0x02 &&
           first_data_by_cmd[0x61][3] == 0x28);
    const uint8_t a1_window[] = {0x00, 0x00, 0x02, 0xFF,
                                 0x00, 0x00, 0x02, 0x27, 0x01};
    assert(memcmp(first_data_by_cmd[0x83], a1_window, sizeof(a1_window)) == 0);
    assert(data_bytes_by_cmd[0x10] == 768 * 552 / 4 && first_data_by_cmd[0x10][0] == 0x79);
    assert(data_bytes_by_cmd[0x12] == 1 && data_bytes_by_cmd[0x02] == 1);
    assert(complete_count == 1 && !s_panel_seq_done);
    const size_t first_command_count = command_count;
    assert(epd_display_from_buffer(fb) == ESP_OK);
    assert(command_count > first_command_count &&
           command_trace[first_command_count] == 0xAA);
    assert(complete_count == 2);
    free(fb->red);
    free(fb->yellow);
    fb_destroy(fb);

    reset_fake(EPD_PANEL_HUAWEI_398_A1_BWRY);
    fb = fb_create();
    stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(fb), ESP_ERR_TIMEOUT);
    fb_destroy(fb);
    assert(data_bytes_by_cmd[0x02] == 0 && !alloc_count);
    puts("Huawei A1: 768x552 JD79665 command, 2bpp and timeout paths passed");
}

static void test_huawei_a1_202511_geometry(void)
{
    reset_fake(EPD_PANEL_HUAWEI_398_A1_202511_BWRY);
    assert(epd_width() == 768 && epd_height() == 552);
    assert(epd_plane_bytes() == 768 * 552 / 8);
    assert(epd_panel_default_busy_idle(s_panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);

    fb_t *fb = fb_create();
    assert(fb);
    fb->red = calloc((size_t)fb->plane_bytes, 1);
    fb->yellow = calloc((size_t)fb->plane_bytes, 1);
    assert(fb->red && fb->yellow);
    fb->red[0] = 0x40;
    fb->yellow[0] = 0x20;
    assert(epd_display_from_buffer(fb) == ESP_OK);
    const uint8_t a11_resolution[] = {0x03, 0x00, 0x02, 0x58};
    const uint8_t a11_window[] = {0x00, 0x00, 0x02, 0xFF,
                                  0x00, 0x00, 0x02, 0x27, 0x01};
    assert(data_bytes_by_cmd[0x61] == sizeof(a11_resolution) &&
           memcmp(first_data_by_cmd[0x61], a11_resolution,
                  sizeof(a11_resolution)) == 0);
    assert(data_bytes_by_cmd[0x83] >= sizeof(a11_window) &&
           data_bytes_by_cmd[0x83] % sizeof(a11_window) == 0 &&
           memcmp(first_data_by_cmd[0x83], a11_window,
                  sizeof(a11_window)) == 0);
    assert(data_bytes_by_cmd[0x10] == 768 * 552 / 4 &&
           first_data_by_cmd[0x10][0] == 0x79);
    assert(data_bytes_by_cmd[0x12] == 1 && data_bytes_by_cmd[0x02] == 1);
    assert(complete_count == 1 && !s_panel_seq_done);
    free(fb->red);
    free(fb->yellow);
    fb_destroy(fb);

    reset_fake(EPD_PANEL_HUAWEI_398_A1_202511_BWRY);
    fb = fb_create();
    stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(fb), ESP_ERR_TIMEOUT);
    fb_destroy(fb);
    assert(data_bytes_by_cmd[0x02] == 0 && !alloc_count);
    puts("Huawei A1-202511: isolated RAM/window geometry and timeout paths passed");
}

static void test_huawei_a0_candidate(void)
{
    uint8_t asymmetric_pixels[] = {0x1B, 0x55};
    huawei_398_a0_mirror_row(asymmetric_pixels, sizeof(asymmetric_pixels));
    assert(asymmetric_pixels[0] == 0x55 && asymmetric_pixels[1] == 0xE4);
    huawei_398_a0_mirror_row(asymmetric_pixels, sizeof(asymmetric_pixels));
    assert(asymmetric_pixels[0] == 0x1B && asymmetric_pixels[1] == 0x55);

    bool seen[552] = {0};
    int white_rows = 0;
    for (int ram = 0; ram < 600; ram++) {
        int source = huawei_398_a0_source_row(ram);
        if (source < 0) {
            white_rows++;
        } else {
            assert(source < 552 && !seen[source]);
            seen[source] = true;
        }
    }
    assert(white_rows == 48);
    for (int source = 0; source < 552; source++) assert(seen[source]);
    assert(huawei_398_a0_source_row(0) == 551);
    assert(huawei_398_a0_source_row(275) == 276);
    assert(huawei_398_a0_source_row(276) == -1);
    assert(huawei_398_a0_source_row(299) == -1);
    assert(huawei_398_a0_source_row(300) == 0);
    assert(huawei_398_a0_source_row(575) == 275);
    assert(huawei_398_a0_source_row(576) == -1);
    assert(huawei_398_a0_source_row(599) == -1);

    reset_fake(EPD_PANEL_HUAWEI_398_A0_BWRY);
    assert(epd_width() == 768 && epd_height() == 552);
    assert(epd_plane_bytes() == 768 * 552 / 8);
    assert(epd_panel_default_busy_idle(s_panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);

    fb_t *fb = fb_create();
    assert(fb);
    fb->red = calloc((size_t)fb->plane_bytes, 1);
    fb->yellow = calloc((size_t)fb->plane_bytes, 1);
    assert(fb->red && fb->yellow);
    fb->black[0] = 0x7F;
    fb->red[0] = 0x10;
    fb->yellow[0] = 0x20;
    memset(fb->red + 275 * (768 / 8), 0xFF, 768 / 8);
    memset(fb->yellow + 276 * (768 / 8), 0xFF, 768 / 8);
    memset(fb->black + 551 * (768 / 8), 0x00, 768 / 8);
    assert(epd_display_from_buffer(fb) == ESP_OK);
    const uint8_t expected_commands[] = {
        0xAA, 0x01, 0x00, 0x05, 0x08, 0x06, 0x03, 0x60,
        0x30, 0x50, 0x61, 0x65, 0xE3, 0x84, 0x83, 0x04
    };
    assert(command_count >= sizeof(expected_commands));
    assert(memcmp(command_trace, expected_commands, sizeof(expected_commands)) == 0);
    const uint8_t resolution[] = {0x03, 0x00, 0x02, 0x58};
    const uint8_t window[] = {0x00, 0x00, 0x02, 0xFF,
                              0x00, 0x00, 0x02, 0x57, 0x01};
    assert(data_bytes_by_cmd[0x61] == sizeof(resolution) &&
           memcmp(first_data_by_cmd[0x61], resolution, sizeof(resolution)) == 0);
    assert(data_bytes_by_cmd[0x83] >= sizeof(window) &&
           memcmp(first_data_by_cmd[0x83], window, sizeof(window)) == 0);
    assert(data_bytes_by_cmd[0xAA] == 6 && data_bytes_by_cmd[0x02] == 1);
    assert(data_bytes_by_cmd[0x10] == 768 * 600 / 4 && a0_wire_rows == 600);
    assert(a0_wire_first[0] == 0x00 && a0_wire_first[275] == 0xAA);
    for (int y = 276; y < 300; y++)
        assert(a0_wire_first[y] == 0x55 && a0_wire_first[y + 300] == 0x55);
    assert(a0_wire_first[300] == 0x55 && a0_wire_last[300] == 0xE4);
    assert(a0_wire_first[575] == 0xFF);
    assert(data_bytes_by_cmd[0x12] == 1 && complete_count == 1 && !s_panel_seq_done);
    free(fb->red);
    free(fb->yellow);
    fb_destroy(fb);

    reset_fake(EPD_PANEL_HUAWEI_398_A0_BWRY);
    fb = fb_create();
    stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(fb), ESP_ERR_TIMEOUT);
    fb_destroy(fb);
    assert(!alloc_count);
    puts("Huawei A0: 600-row bank mapping, four color anchors and timeout passed");
}

static void test_huawei_a0_full_ram_white_clear(void)
{
    reset_fake(EPD_PANEL_HUAWEI_398_A0_BWRY);
    assert(epd_clear_screen() == ESP_OK);
    const uint8_t full_window[] = {0x00, 0x00, 0x02, 0xFF,
                                   0x00, 0x00, 0x02, 0x57, 0x01};
    assert(last_83_count == sizeof(full_window) &&
           memcmp(last_83_window, full_window, sizeof(full_window)) == 0);
    assert(data_bytes_by_cmd[0x10] == 768 * 600 / 4 && nonwhite_10_bytes == 0);
    assert(data_bytes_by_cmd[0x12] == 1 && data_bytes_by_cmd[0x02] == 1);
    assert(!s_panel_seq_done && !alloc_count);

    fb_t *fb = fb_create();
    assert(fb && epd_display_from_buffer(fb) == ESP_OK);
    assert(last_83_count == sizeof(full_window) &&
           memcmp(last_83_window, full_window, sizeof(full_window)) == 0);
    assert(data_bytes_by_cmd[0x10] == 768 * (600 + 600) / 4);
    fb_destroy(fb);

    reset_fake(EPD_PANEL_HUAWEI_398_A1_202511_BWRY);
    assert(epd_clear_screen() == ESP_OK);
    assert(data_bytes_by_cmd[0x10] == 768 * 552 / 4);
    const uint8_t image_window[] = {0x00, 0x00, 0x02, 0xFF,
                                     0x00, 0x00, 0x02, 0x27, 0x01};
    assert(last_83_count == sizeof(image_window) &&
           memcmp(last_83_window, image_window, sizeof(image_window)) == 0);

    reset_fake(EPD_PANEL_HUAWEI_398_A0_BWRY);
    stuck_on_refresh = 1;
    assert_failed(epd_clear_screen(), ESP_ERR_TIMEOUT);
    assert(data_bytes_by_cmd[0x10] == 768 * 600 / 4 && !alloc_count);
    puts("Huawei A0: full-RAM white clear, mapped image restore, A1 isolation, timeout passed");
}

static void test_huawei_a0_row_map(void)
{
    uint8_t line[768 / 4];
    for (int band = 0; band < 6; band++) {
        huawei_398_a0_map_row(line, band * 100 + 20);
        for (size_t i = 0; i < sizeof(line); i++)
            assert(line[i] == (i < (size_t)(band + 1) * 24u ? 0x00 : 0x55));
        huawei_398_a0_map_row(line, band * 100 + 55);
        assert(line[171] == 0x55 && line[172] == 0xFF && line[191] == 0xFF);
        huawei_398_a0_map_row(line, band * 100 + 80);
        assert(line[171] == 0x55 && line[172] == 0xAA && line[191] == 0xAA);
    }
    reset_fake(EPD_PANEL_HUAWEI_398_A0_BWRY);
    assert(epd_display_test_pattern() == ESP_OK);
    const uint8_t full_window[] = {0x00, 0x00, 0x02, 0xFF,
                                   0x00, 0x00, 0x02, 0x57, 0x01};
    assert(last_83_count == sizeof(full_window) &&
           memcmp(last_83_window, full_window, sizeof(full_window)) == 0);
    assert(data_bytes_by_cmd[0x10] == 768 * 600 / 4 && nonwhite_10_bytes > 0);
    assert(!s_panel_seq_done && !alloc_count && !mutex_depth);

    reset_fake(EPD_PANEL_HUAWEI_398_A0_BWRY);
    stuck_on_refresh = 1;
    assert_failed(epd_display_test_pattern(), ESP_ERR_TIMEOUT);
    assert(data_bytes_by_cmd[0x10] == 768 * 600 / 4 && !alloc_count);
    puts("Huawei A0: six-band RAM row map and timeout passed");
}
static void test_busy_recovery(void)
{
    reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
    busy_mode = BUSY_IDLE;
    assert(epd_wait_ready("refresh",true) == ESP_ERR_TIMEOUT);
    assert(now_ms == 800 && strstr(last_busy_log,"phase=0"));
    busy_mode = BUSY_STUCK;
    assert(epd_wait_ready("refresh",true) == ESP_ERR_TIMEOUT);
    int old_reads = reads;
    assert(epd_wait_ready("refresh",true) == ESP_ERR_TIMEOUT && reads > old_reads);
    busy_mode = BUSY_AUTO; busy_from = now_ms + 40; busy_until = now_ms + 1000;
    assert(epd_wait_ready("refresh",true) == ESP_OK && s_last_wait_saw_busy_phase);
    assert(strstr(last_busy_log,"stage=refresh") && strstr(last_busy_log,"idle=1"));
    const epd_panel_t panels[] = { EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW, EPD_PANEL_REF_UC8179_75_BWR, EPD_PANEL_REF_JD79668_42_BWRY };
    const int durations[] = { 12000, 35000, 120000 };
    for (size_t i = 0; i < 3; ++i) {
        reset_fake(panels[i]); busy_mode = BUSY_STUCK;
        assert(epd_wait_ready("refresh",true) == ESP_ERR_TIMEOUT);
        assert(now_ms == durations[i]);
    }
}
static void test_ssd1619_42_slow_refresh(void)
{
    const epd_panel_t panels[] = {EPD_PANEL_42_BWR, EPD_PANEL_REF_SSD1619_42_BWR};
    const int durations[] = {20000, 25000, 59800};
    for (size_t p = 0; p < 2; ++p) {
        for (size_t d = 0; d < 3; ++d) {
            reset_fake(panels[p]);
            busy_until = durations[d];
            assert(epd_wait_ready("refresh", true) == ESP_OK);
            assert(now_ms == durations[d] && s_last_wait_saw_busy_phase);
        }
        reset_fake(panels[p]); busy_mode = BUSY_STUCK;
        assert(epd_wait_ready("refresh", true) == ESP_ERR_TIMEOUT && now_ms == 60000);
        reset_fake(panels[p]); busy_mode = BUSY_IDLE;
        assert(epd_wait_ready("refresh", true) == ESP_ERR_TIMEOUT && now_ms == 800);
        reset_fake(panels[p]); refresh_duration_ms = 25000;
        fb_t *fb = fb_create();
        assert(epd_display_from_buffer_mode(fb, EPD_REFRESH_FULL) == ESP_OK);
        assert(complete_count == 1 && now_ms >= 25000 && now_ms < 30000);
        fb_destroy(fb);
    }
    reset_fake(EPD_PANEL_REF_SSD1619_42_BW); busy_mode = BUSY_STUCK;
    assert(epd_wait_ready("refresh", true) == ESP_ERR_TIMEOUT && now_ms == 12000);
    puts("SSD1619 4.2 BWR: slow refresh, release, deadline and BW isolation passed");
}
static void test_spi_dma(void)
{
    reset_fake(EPD_PANEL_42_BWR);
    uint8_t data[9000] = {0};
    fail_alloc_at = 1;
    assert_failed(epd_bulk(data,sizeof(data)), ESP_ERR_NO_MEM);
    assert(!spi_calls && !alloc_count);
    fail_alloc_at = 0; fail_spi_at = 2;
    assert_failed(epd_bulk(data,sizeof(data)), SPI_FAULT);
    assert(spi_calls == 2 && !alloc_count);
    reset_fake(EPD_PANEL_REF_UC8176_42_BW);
    epd_dirty_rect_t rect = { .x = 8, .y = 0, .w = 8, .h = 1 };
    fail_alloc_at = 1; fail_spi_at = 13;
    assert_failed(uc81xx_write_region(0x10,data,&rect),ESP_ERR_NO_MEM);
    assert(spi_calls == 12 && !alloc_count);
}
static void test_public_recovery(void)
{
    reset_fake(EPD_PANEL_REF_UC8179_75_BWR);
    fb_t *fb = fb_create();
    stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer_mode(fb,EPD_REFRESH_FULL), ESP_ERR_TIMEOUT);
    assert(refreshes == 1);
    int old_resets = resets;
    busy_mode = BUSY_AUTO; stuck_on_refresh = 0;
    assert(epd_display_from_buffer_mode(fb,EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(resets > old_resets && complete_count == 1 && s_previous_bw_valid);
    assert(epd_display_from_buffer_mode(fb,EPD_REFRESH_PARTIAL) == ESP_OK && complete_count == 1);
    fb_destroy(fb);
    reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
    fb = fb_create(); stuck_on_poweroff = 1;
    assert_failed(epd_display_from_buffer(fb),ESP_ERR_TIMEOUT);
    assert(strstr(last_busy_log,"stage=poweroff") && strstr(last_busy_log,"ESP_ERR_TIMEOUT"));
    fb_destroy(fb);
    reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
    fb = fb_create(); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(fb),ESP_ERR_TIMEOUT);
    assert(!refreshes && strstr(last_busy_log,"stage=power-on"));
    fb_destroy(fb);
}

static void test_uc_busy_receipts(void)
{
    const epd_panel_t models[] = {EPD_PANEL_REF_UC8176_42_BW, EPD_PANEL_REF_UC8176_42_BWR,
                                  EPD_PANEL_REF_UC8159_75_LOW_BWR, EPD_PANEL_REF_UC8159_75_LOW_BW};
    for (unsigned p = 0; p < 4; ++p) {
        for (unsigned fault = 0; fault < 4; ++fault) {
            reset_fake(models[p]);
            int idle = p == 3 ? 0 : 1;
            assert(epd_busy_idle_level() == idle);
            if (fault == 1) missing_on_refresh = 1;
            if (fault == 2) stuck_on_refresh = 1;
            if (fault == 3) stuck_on_poweroff = 1;
            esp_err_t result = epd_display_fb_free_mode_epoch(fb_create(), EPD_REFRESH_FULL, current_epoch);
            assert(!s_busy_request_epoch);
            if (!fault) {
                assert(result == ESP_OK && !busy_receipt.stage);
                if (p == 1) assert(last_cmd == 0x07 && !s_panel_seq_done);
                continue;
            }
            assert(result == ESP_ERR_TIMEOUT && busy_receipt_epoch == current_epoch);
            assert(busy_receipt.panel == models[p] && busy_receipt.gpio_pin == 16 &&
                   busy_receipt.busy_idle == idle && busy_receipt.error == result);
            assert(busy_receipt.gpio_level == (fault == 1 ? idle : !idle));
            assert(busy_receipt.saw_busy == (fault != 1));
            assert(!strcmp(busy_receipt.stage, fault == 3 ? "poweroff" : "refresh"));
            assert(busy_receipt.duration_ms >= (fault == 1 ? 800 : 12000));
            assert(!s_panel_seq_done && !memchr(command_trace, 0x07, command_count));
            int prior_resets = resets;
            missing_on_refresh = stuck_on_refresh = stuck_on_poweroff = 0;
            busy_mode = BUSY_AUTO;
            ++current_epoch;
            busy_receipt = (epd_busy_failure_t){0};
            assert(epd_display_fb_free_mode_epoch(fb_create(), EPD_REFRESH_FULL, current_epoch) == ESP_OK);
            assert(resets > prior_resets && !busy_receipt.stage);
        }
    }
}

static void test_init_retry(void)
{
    reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
    s_spi = NULL; s_spi_bus_initialized = false;
    fail_add = 1;
    assert_failed(epd_init(), SPI_FAULT);
    assert(!epd_is_ready() && bus_calls == 1);
    fail_add = 0; fail_spi_at = spi_calls + 1;
    assert_failed(epd_init(), SPI_FAULT);
    assert(bus_calls == 1 && add_calls == 2 && !epd_is_ready());
    fail_spi_at = injected = 0;
    assert(epd_init() == ESP_OK && epd_is_ready());
    assert(bus_calls == 1 && add_calls == 2);
}

static void test_all_panel_callbacks(void)
{
    for (int panel = 0; panel < EPD_PANEL_COUNT; ++panel) {
        if (!panel_valid(panel)) continue;
        reset_fake(panel);
        fail_spi_at = 1;
        assert_failed(panel_run_full_init(), SPI_FAULT);
        assert(spi_calls == 1);
        reset_fake(panel);
        esp_err_t err = epd_clear_screen();
        if (err != ESP_OK) fprintf(stderr,"panel %d clear: %x log=%s\n",panel,err,last_busy_log);
        assert(err == ESP_OK && !mutex_depth);
        int transfers = spi_calls;
        reset_fake(panel);
        fail_spi_at = transfers;
        assert_failed(epd_clear_screen(), SPI_FAULT);
        assert(spi_calls == transfers && !alloc_count);
        reset_fake(panel);
        fb_t *fb = fb_create();
        err = epd_display_from_buffer(fb);
        if (err != ESP_OK) fprintf(stderr,"panel %d buffer: %x log=%s\n",panel,err,last_busy_log);
        assert(err == ESP_OK && !mutex_depth);
        fb_destroy(fb);
    }
}

static void test_experiments(void)
{
    const epd_panel_t panels[] = { EPD_PANEL_REF_UC8159_75_LOW_BW, EPD_PANEL_SSD16XX_213_BW, EPD_PANEL_GD7965_UC8179_75_BW };
    esp_err_t (*tests[])(epd_refresh_mode_t, epd_refresh_test_result_t *) = {
        epd_uc8159_refresh_test, epd_ssd16xx_213_refresh_test, epd_gd7965_75_refresh_test
    };
    for (size_t i = 0; i < 3; ++i) for (int mode = EPD_REFRESH_FAST; mode <= EPD_REFRESH_PARTIAL; ++mode) {
        epd_refresh_test_result_t result;
        reset_fake(panels[i]);
        assert(tests[i](mode,&result) == ESP_OK);
        assert(result.baseline_busy_ok && result.candidate_busy_ok && complete_count == 1);
        assert(!s_panel_seq_done && !s_previous_bw_valid && !alloc_count);
        int total = spi_calls;
        for (int fault = 1; fault <= 3; ++fault) {
            reset_fake(panels[i]);
            fail_spi_at = fault == 1 ? 1 : fault == 2 ? total/2 : total;
            assert_failed(tests[i](mode,&result), SPI_FAULT);
            assert(!alloc_count);
        }
        reset_fake(panels[i]); missing_on_refresh = 1;
        assert_failed(tests[i](mode,&result),ESP_ERR_TIMEOUT);
        assert(!result.baseline_busy_ok && !result.candidate_busy_ok && !alloc_count);
        reset_fake(panels[i]); stuck_on_refresh = 2;
        assert_failed(tests[i](mode,&result),ESP_ERR_TIMEOUT);
        assert(!result.candidate_busy_ok && !alloc_count);
    }
}

static void test_repair_and_patterns(void)
{
    const epd_panel_t panels[] = { EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW, EPD_PANEL_REF_JD79668_42_BWRY, EPD_PANEL_E6_37_6C, EPD_PANEL_E6_GDEH037E01_480X720 };
    for (size_t i = 0; i < sizeof(panels) / sizeof(panels[0]); ++i) {
        for (int pattern = 0; pattern < 3; ++pattern) {
            reset_fake(panels[i]); stuck_on_refresh = 1;
            assert_failed(epd_repair_ghosting(8,pattern),ESP_ERR_TIMEOUT);
            assert(refreshes == 1 && !alloc_count);
        }
        reset_fake(panels[i]); missing_on_refresh = 1;
        assert_failed(epd_display_test_pattern(),ESP_ERR_TIMEOUT);
        assert(!alloc_count);
        reset_fake(panels[i]); fail_spi_at = 1;
        assert_failed(epd_display_test_pattern(),SPI_FAULT);
        assert(!alloc_count);
    }
}

static void test_transfer_fault_sweep(void)
{
    reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
    fb_t *fb = fb_create();
    assert(epd_display_from_buffer(fb) == ESP_OK);
    const int total = spi_calls;
    const int dma_allocations = alloc_calls - 2;
    fb_destroy(fb);
    for (int fault = 1; fault <= total; ++fault) {
        reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
        fb = fb_create(); fail_spi_at = fault;
        assert_failed(epd_display_fb_free(fb),SPI_FAULT);
        assert(spi_calls == fault && !alloc_count);
    }
    for (int fault = 1; fault <= dma_allocations; ++fault) {
        reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
        fb = fb_create(); fail_alloc_at = alloc_calls + fault;
        assert_failed(epd_display_fb_free_mode(fb,EPD_REFRESH_FULL),ESP_ERR_NO_MEM);
        assert(!alloc_count);
    }
    printf("ID30: swept %d SPI and %d DMA allocation fault positions\n",total,dma_allocations);
}

static void test_files(void)
{
    const epd_panel_t panels[] = { EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW, EPD_PANEL_REF_UC8179_75_BWR, EPD_PANEL_E6_37_6C, EPD_PANEL_E6_GDEH037E01_480X720 };
    const char *path = "epd-test-frame.bin";
    for (size_t i = 0; i < sizeof(panels) / sizeof(panels[0]); ++i) {
        reset_fake(panels[i]);
        FILE *f = fopen(path,"wb"); assert(f);
        for (int j = 0; j < epd_plane_bytes(); ++j) fputc(0xFF,f);
        assert(fclose(f) == 0);
        fail_spi_at = 10;
        assert_failed(epd_display_from_file(path),SPI_FAULT);
        assert(!alloc_count);
        fail_spi_at = injected = 0;
        assert(epd_display_from_file_mode(path,EPD_REFRESH_FULL) == ESP_OK);
        previous_bw_release(); assert(!alloc_count);
    }
    reset_fake(EPD_PANEL_HUAWEI_398_A0_BWRY);
    FILE *a0_file = fopen(path, "wb"); assert(a0_file);
    uint8_t a0_row[768 / 8];
    for (int y = 0; y < 552; y++) {
        memset(a0_row, y == 551 ? 0x00 : 0xFF, sizeof(a0_row));
        if (y == 0) a0_row[0] = 0x7F;
        assert(fwrite(a0_row, 1, sizeof(a0_row), a0_file) == sizeof(a0_row));
    }
    for (int y = 0; y < 552; y++) {
        memset(a0_row, y == 275 ? 0xFF : 0x00, sizeof(a0_row));
        if (y == 0) a0_row[0] = 0x10;
        assert(fwrite(a0_row, 1, sizeof(a0_row), a0_file) == sizeof(a0_row));
    }
    for (int y = 0; y < 552; y++) {
        memset(a0_row, y == 276 ? 0xFF : 0x00, sizeof(a0_row));
        if (y == 0) a0_row[0] = 0x20;
        assert(fwrite(a0_row, 1, sizeof(a0_row), a0_file) == sizeof(a0_row));
    }
    assert(fclose(a0_file) == 0);
    assert(epd_display_from_file_mode(path, EPD_REFRESH_FULL) == ESP_OK);
    const uint8_t image_window[] = {0x00, 0x00, 0x02, 0xFF,
                                     0x00, 0x00, 0x02, 0x57, 0x01};
    assert(last_83_count == sizeof(image_window) &&
           memcmp(last_83_window, image_window, sizeof(image_window)) == 0);
    assert(data_bytes_by_cmd[0x10] == 768 * 600 / 4 && a0_wire_rows == 600);
    assert(a0_wire_first[0] == 0x00 && a0_wire_first[275] == 0xAA);
    for (int y = 276; y < 300; y++)
        assert(a0_wire_first[y] == 0x55 && a0_wire_first[y + 300] == 0x55);
    assert(a0_wire_first[300] == 0x55 && a0_wire_last[300] == 0xE4);
    assert(a0_wire_first[575] == 0xFF);
    assert(trailing_white_10_bytes == 24 * (768 / 4) && !alloc_count);
    reset_fake(EPD_PANEL_42_BWR);
    FILE *f = tmpfile(); assert(f); fputc(0xFF,f); rewind(f);
    assert(panel_write_bw_red_file(f,epd_plane_bytes(),false,false,false,false) == ESP_ERR_INVALID_SIZE);
    assert(!refreshes && !alloc_count); fclose(f);
    reset_fake(EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW);
    f = tmpfile(); assert(f); fputc(0xFF,f); rewind(f);
    fail_spi_at = 2;
    assert_failed(file_send_uc8159_interleaved(f,epd_plane_bytes(),false),ESP_ERR_INVALID_SIZE);
    assert(spi_calls == 1 && !alloc_count); fclose(f);
    remove(path);
}

static void test_bwry_file_preload(void)
{
    const epd_panel_t panels[] = {
        EPD_PANEL_REF_JD79665_75_BWRY, EPD_PANEL_REF_JD79668_42_BWRY,
        EPD_PANEL_HUAWEI_398_A1_BWRY, EPD_PANEL_HUAWEI_398_A1_202511_BWRY,
        EPD_PANEL_HUAWEI_398_A0_BWRY
    };
    for (size_t n = 0; n < sizeof(panels) / sizeof(panels[0]); n++) {
        reset_fake(panels[n]);
        int pb = epd_plane_bytes();
        size_t bytes = (size_t)epd_width() / 4u *
                      (panels[n] == EPD_PANEL_HUAWEI_398_A0_BWRY ? 600 : epd_height());
        uint8_t *planes = malloc((size_t)pb * 3u);
        uint8_t *expected = malloc(bytes), *actual = malloc(bytes);
        assert(planes && expected && actual);
        for (int i = 0; i < pb * 3; i++) planes[i] = (uint8_t)(i * 37 + i / 97);
        FILE *file = tmpfile(); assert(file);
        assert(fwrite(planes, 1, (size_t)pb * 3u, file) == (size_t)pb * 3u);
        assert(fflush(file) == 0);
        for (int mask = 0; mask < 4; mask++) {
            bool red = (mask & 1) != 0, yellow = (mask & 2) != 0;
            reset_fake(panels[n]);
            wire_capture = expected; wire_capacity = bytes;
            assert(panel_write_bwry_2bpp_cmd(0x10, planes, red ? planes + pb : NULL,
                       yellow ? planes + 2 * pb : NULL, 0xFF, 0x00, 0x00) == ESP_OK);
            assert(wire_length == bytes && !alloc_count);

            if (panels[n] == EPD_PANEL_HUAWEI_398_A0_BWRY) {
                /* Independently reconstruct the photo-derived 276+276 visible gate rows. */
                for (int y = 0; y < 552; y++) for (int x = 0; x < 768; x++) {
                    int ram_y = y < 276 ? 300 + y : 551 - y;
                    int ram_x = 767 - x;
                    uint8_t packed = expected[ram_y * 192 + ram_x / 4];
                    unsigned actual_pixel = (packed >> (6 - 2 * (ram_x % 4))) & 3;
                    int offset = y * 96 + x / 8;
                    uint8_t bit = 0x80 >> (x % 8);
                    unsigned source_pixel = !(planes[offset] & bit) ? 0 :
                        yellow && (planes[2 * pb + offset] & bit) ? 2 :
                        red && (planes[pb + offset] & bit) ? 3 : 1;
                    assert(actual_pixel == source_pixel);
                }
                for (int y = 276; y < 300; y++) for (int x = 0; x < 192; x++)
                    assert(expected[y * 192 + x] == 0x55 && expected[(y + 300) * 192 + x] == 0x55);
            }

            reset_fake(panels[n]);
            wire_capture = actual; wire_capacity = bytes;
            assert(file_send_jd796xx_2bpp(file, pb, red, yellow) == ESP_OK);
            assert(file_seek_calls == 1 + red + yellow);
            assert(wire_length == bytes && memcmp(expected, actual, bytes) == 0 && !alloc_count);

            reset_fake(panels[n]);
            fail_alloc_at = 1;
            wire_capture = actual; wire_capacity = bytes;
            assert(file_send_jd796xx_2bpp(file, pb, red, yellow) == ESP_OK);
            assert(file_seek_calls == epd_height() * (1 + red + yellow));
            assert(wire_length == bytes && memcmp(expected, actual, bytes) == 0 && !alloc_count);
        }
        reset_fake(panels[n]);
        fail_alloc_at = 2;
        assert_failed(file_send_jd796xx_2bpp(file, pb, true, true), ESP_ERR_NO_MEM);
        assert(!alloc_count && !spi_calls);
        reset_fake(panels[n]);
        fail_spi_at = 5;
        assert_failed(file_send_jd796xx_2bpp(file, pb, true, true), SPI_FAULT);
        assert(!alloc_count);
        fclose(file); free(planes); free(expected); free(actual);
    }
    reset_fake(EPD_PANEL_HUAWEI_398_A0_BWRY);
    FILE *short_file = tmpfile(); assert(short_file);
    fputc(0xFF, short_file); fflush(short_file);
    assert_failed(file_send_jd796xx_2bpp(short_file, epd_plane_bytes(), true, true),
                  ESP_ERR_INVALID_SIZE);
    assert(!alloc_count && !spi_calls);
    fclose(short_file);
    puts("BWRY preload: all wire bytes match framebuffer and low-memory stream; 3 seeks vs 3 per row; faults release memory");
}

static void test_epoch_cancellation(void)
{
    const epd_panel_t panels[] = { EPD_PANEL_VISIONPEAK_EI0583T5PCZ_BW, EPD_PANEL_E6_37_6C, EPD_PANEL_E6_GDEH037E01_480X720 };
    for (size_t i = 0; i < sizeof(panels) / sizeof(panels[0]); ++i) {
        reset_fake(panels[i]);
        change_epoch_on_take = true;
        assert(epd_clear_screen_epoch(current_epoch) == ESP_ERR_INVALID_STATE);
        assert(!spi_calls && !gpio_calls && !mutex_depth);
        change_epoch_on_take = false;
        fb_t *fb = fb_create();
        unsigned epoch = current_epoch;
        change_epoch_on_take = true;
        assert(epd_display_fb_free_mode_epoch(fb,EPD_REFRESH_FULL,epoch) == ESP_ERR_INVALID_STATE);
        assert(!alloc_count && !spi_calls && !gpio_calls && !mutex_depth && !complete_count);
        assert(!atomic_load(&s_force_full_refresh_next));

        const char *path = "epd-epoch-frame.bin";
        FILE *f = fopen(path,"wb"); assert(f);
        for (int j = 0; j < epd_plane_bytes(); ++j) fputc(0xFF,f);
        fclose(f);
        epoch = current_epoch;
        assert(epd_display_from_file_mode_epoch(path,EPD_REFRESH_FULL,epoch) == ESP_ERR_INVALID_STATE);
        assert(!alloc_count && !spi_calls && !gpio_calls && !mutex_depth && !complete_count);
        assert(!atomic_load(&s_force_full_refresh_next));
        change_epoch_on_take = false;
        assert(epd_display_from_file_mode_epoch(path,EPD_REFRESH_FULL,current_epoch) == ESP_OK);
        remove(path);
    }
}

static void test_partial_failure_recovery(void)
{
    const epd_panel_t panels[] = { EPD_PANEL_REF_UC8176_42_BW, EPD_PANEL_REF_UC8179_75_BWR, EPD_PANEL_GDEY037T03_UC8253_BW };
    for (size_t i = 0; i < 3; ++i) {
        reset_fake(panels[i]);
        fb_t *fb = fb_create();
        assert(epd_display_from_buffer(fb) == ESP_OK && s_previous_bw_valid);
        fb->black[0] &= 0x7F;
        assert(epd_display_from_buffer_mode(fb,EPD_REFRESH_PARTIAL) == ESP_OK);
        fb->black[1] &= 0x7F;
        fail_spi_at = spi_calls + 3; complete_count = 0;
        assert_failed(epd_display_from_buffer_mode(fb,EPD_REFRESH_PARTIAL),SPI_FAULT);
        int before = resets;
        fail_spi_at = injected = 0;
        assert(epd_display_from_buffer_mode(fb,EPD_REFRESH_PARTIAL) == ESP_OK);
        assert(resets > before && s_previous_bw_valid && complete_count == 1);
        fb->black[2] &= 0x7F;
        complete_count = 0; missing_on_refresh = refreshes + 1;
        assert_failed(epd_display_from_buffer_mode(fb,EPD_REFRESH_PARTIAL),ESP_ERR_TIMEOUT);
        fb_destroy(fb);
    }
}

static void test_image_profiles(void)
{
    epd_image_profile_t p;
    assert(!epd_panel_image_profile(-1, &p));
    assert(!epd_panel_image_profile(EPD_PANEL_COUNT, &p));
    assert(!epd_panel_image_profile(34, NULL));
    for (int id = 0; id < EPD_PANEL_COUNT; ++id) {
        if (!s_specs[id].name) {
            assert(!epd_panel_image_profile(id, &p));
            continue;
        }
        assert(epd_panel_image_profile(id, &p));
        assert(p.width == s_specs[id].w && p.height == s_specs[id].h);
        assert(p.has_red == s_specs[id].has_red && p.has_yellow == s_specs[id].has_yellow);
        assert((strcmp(p.color_type, "e6") == 0) ==
               (id == EPD_PANEL_E6_37_6C || id == EPD_PANEL_E6_GDEH037E01_480X720 ||
                epd_panel_uses_el073tf1_encoding(id)));
    }
    assert(epd_panel_image_profile(47, &p) && p.width == 128 && p.height == 250);
    assert(epd_panel_image_profile(34, &p) && strcmp(p.id, "jd79665-v1") == 0);
    assert(epd_panel_image_profile(37, &p) && strcmp(p.id, "jd79668-v1") == 0);
    assert(epd_panel_image_profile(44, &p) && strcmp(p.id, "ssd2677-v1") == 0);
    assert(epd_panel_image_profile(49, &p) && p.width == 480 && p.height == 720 &&
           strcmp(p.color_type, "e6") == 0 && strcmp(p.id, "e6-gdeh037e01-v1") == 0);
    assert(epd_panel_image_profile(50, &p) && p.width == 152 && p.height == 296 &&
           strcmp(p.color_type, "bw") == 0 && strcmp(p.id, "mono-v1") == 0);
    assert(epd_panel_image_profile(51, &p) && p.width == 768 && p.height == 552 &&
           strcmp(p.color_type, "bwry") == 0 &&
           strcmp(p.id, "huawei-a1-jd79665-v1") == 0);
    assert(epd_panel_image_profile(52, &p) && p.width == 768 && p.height == 552 &&
           strcmp(p.color_type, "bwry") == 0 &&
           strcmp(p.id, "huawei-a1-202511-jd79665-v1") == 0);
    assert(epd_panel_image_profile(53, &p) && p.width == 768 && p.height == 552 &&
           strcmp(p.color_type, "bwry") == 0 &&
           strcmp(p.id, "huawei-a0-jd79665-candidate-v1") == 0);
}

#include "el057tr1_cases.inc"
#include "ed057tc1_cases.inc"
#include "ac057tc1_cases.inc"
#include "wf0750t8_cases.inc"
#include "hink_e075a07_cases.inc"
#include "hink_e0583a51_cases.inc"
#include "hink_e0154a05_cases.inc"
#include "hink_e037a16_cases.inc"
#include "hink_lifecycle_cases.inc"
#include "yms037_bwr_cases.inc"
#include "e029a01_cases.inc"
#include "circled_atc_cases.inc"
#include "circled_ssd_cases.inc"
#include "fpc_c001_cases.inc"
#include "miaoyue_ssd1677_cases.inc"
#include "p426010_cases.inc"
#include "el057td1_cases.inc"
#include "el057td1_delta_cases.inc"
#include "diagnostic_memory_cases.inc"

static void test_bwy_diagnostic_dma_budget(void)
{
    reset_fake(EPD_PANEL_ED057TC1_BWY);
    dma_budget=65536;
    esp_err_t result=epd_display_test_pattern();
    if(result!=ESP_OK)fprintf(stderr,"ID57 diagnostic under 64KiB DMA: result=0x%x allocations=%d spi=%d\n",result,alloc_calls,spi_calls);
    assert(result==ESP_OK&&!alloc_count&&!mutex_depth&&refreshes==1);
}

static void assert_display_perf(const char *source, const char *result, bool locked,
                                bool refreshed, bool busy)
{
    assert(perf_logs == 1 && !s_display_perf && !mutex_depth);
    char actual_source[8], actual_result[64];
    int actual_panel;
    unsigned refresh_field, lock_field, calls, ready_calls;
    unsigned long bytes;
    long long locked_us, spi_us, ready_us, total_us;
    assert(sscanf(last_perf_log, "EPD timing source=%7s panel=%d requested=%*s result=%63s "
                  "refreshed=%u lock_acquired=%u lock_wait_us=%lld spi_tx_us=%lld spi_tx_bytes=%lu "
                  "spi_tx_calls=%u ready_incl_probe_us=%lld ready_calls=%u total_us=%lld",
                  actual_source, &actual_panel, actual_result, &refresh_field, &lock_field, &locked_us,
                  &spi_us, &bytes, &calls, &ready_us, &ready_calls, &total_us) == 12);
    assert(!strcmp(actual_source, source) && !strcmp(actual_result, result));
    assert(actual_panel == (locked ? (int)s_panel : -1));
    assert(lock_field == (unsigned)locked && refresh_field == (unsigned)refreshed);
    assert(locked_us == (locked ? perf_test_lock_us : 0));
    assert(calls == (unsigned)spi_calls && spi_us == spi_calls * perf_test_transfer_us);
    size_t expected_bytes = command_count;
    for (unsigned i = 0; i < 256; i++) expected_bytes += data_bytes_by_cmd[i];
    assert(bytes == expected_bytes);
    if ((ready_us > 0) != busy)
        fprintf(stderr, "Unexpected BUSY duration: %s\n", last_perf_log);
    assert((ready_us > 0) == busy);
    if (busy) assert(ready_calls > 0);
    if (!locked) assert(!ready_calls);
    assert(total_us == esp_timer_get_time());
    /* The ready duration may overlap 0x71 traffic. */
    assert(total_us >= locked_us + spi_us && total_us >= ready_us);
}

static void test_display_perf(void)
{
    reset_fake(EPD_PANEL_42_BWR);
    const int pb = epd_plane_bytes();
    fb_t *fb = fb_create();
    assert(fb);
    perf_test_lock_us = 2700;
    perf_test_transfer_us = 60;
    assert(epd_display_from_buffer(fb) == ESP_OK);
    assert_display_perf("buffer", "ESP_OK", true, true, true);
    fb_destroy(fb);

    reset_fake(EPD_PANEL_42_BWR);
    fb = fb_create();
    assert(fb);
    perf_test_lock_us = 1700;
    perf_test_transfer_us = 75;
    fail_spi_at = 2;
    assert_failed(epd_display_fb_free_mode(fb, EPD_REFRESH_FULL), SPI_FAULT);
    assert_display_perf("buffer", esp_err_to_name(SPI_FAULT), true, false, false);

    reset_fake(EPD_PANEL_42_BWR);
    fb = fb_create();
    assert(fb);
    perf_test_lock_us = 100;
    busy_mode = BUSY_STUCK;
    assert_failed(epd_display_fb_free_mode(fb, EPD_REFRESH_FULL), ESP_ERR_TIMEOUT);
    assert_display_perf("buffer", "ESP_ERR_TIMEOUT", true, false, true);

    const char *path = "epd-perf-fixture.raw";
    reset_fake(EPD_PANEL_42_BWR);
    FILE *f = fopen(path, "wb");
    assert(f);
    for (int i = 0; i < pb; i++) assert(fputc(0xFF, f) != EOF);
    assert(!fclose(f));
    perf_test_lock_us = 3300;
    perf_test_transfer_us = 50;
    assert(epd_display_from_file(path) == ESP_OK);
    assert_display_perf("file", "ESP_OK", true, true, true);
    assert(!remove(path));

    reset_fake(EPD_PANEL_WS_426_BW);
    const int ws_bytes = epd_plane_bytes();
    f = fopen(path, "wb");
    assert(f);
    for (int i = 0; i < ws_bytes; i++) assert(fputc(0xFF, f) != EOF);
    assert(!fclose(f));
    assert(epd_display_from_file(path) == ESP_OK);
    assert_display_perf("file", "ESP_OK", true, true, true);
    assert(!remove(path));

    reset_fake(EPD_PANEL_42_BWR);
    assert(epd_display_from_file(path) == ESP_FAIL);
    assert_display_perf("file", esp_err_to_name(ESP_FAIL), false, false, false);
    assert(!alloc_count);
    puts("EPD timing: measured lock and TX, BUSY, one file/import and buffer sample, error and cleanup passed");
}

static void test_jd37_mtp_reader(void)
{
    epd_jd37_mtp_t blob={0};
    reset_fake(34);
    assert(epd_jd37_read_mtp(&blob)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_read_mtp(&blob)==ESP_OK && jd37_dump_reads==2 && spi_calls==8);
    assert(!memcmp(blob.revision,"\x06\x02\x01",3));
    for(size_t i=0;i<4096;i++)assert(blob.bytes[i]==(uint8_t)(i*17+i/256));
    assert(!s_spi_jd37_read_transport && device_config.clock_speed_hz==EPD_SPI_HZ &&
           !alloc_count && !mutex_depth && !s_panel_seq_done && !refreshes);
    for(int fault=1;fault<=3;fault++){
        reset_fake(37);jd37_rx_fault=fault;
        assert(epd_jd37_read_mtp(&blob)!=ESP_OK && !s_spi_jd37_read_transport && !alloc_count && !mutex_depth);
        if(fault==1)assert(jd37_dump_reads==0);
    }
    for(int f=1;f<=8;f++){
        reset_fake(37);fail_spi_at=f;
        assert(epd_jd37_read_mtp(&blob)==SPI_FAULT && !mutex_depth && !alloc_count && !s_spi_jd37_read_transport);
    }
}

static void test_jd37_reg_lut_reader(void)
{
    epd_jd37_reg_lut_t blob = {0};
    reset_fake(34);
    assert(epd_jd37_read_reg_lut(&blob)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_read_reg_lut(&blob)==ESP_OK && jd37_reg_lut_reads==1 && !jd37_dump_reads && spi_calls==4);
    assert(!memcmp(blob.revision,"\x06\x02\x01",3));
    for(size_t i=0;i<sizeof(blob.bytes);i++)assert(blob.bytes[i]==(uint8_t)(i*17+i/256));
    assert(!s_spi_jd37_read_transport && device_config.clock_speed_hz==EPD_SPI_HZ &&
           !alloc_count && !mutex_depth && !s_panel_seq_done && !refreshes);
    for(int fault=1;fault<=2;fault++){
        reset_fake(37);jd37_rx_fault=fault;
        assert(epd_jd37_read_reg_lut(&blob)!=ESP_OK && !s_spi_jd37_read_transport && !alloc_count && !mutex_depth);
        if(fault==1)assert(jd37_reg_lut_reads==0);
    }
    for(int fail=1;fail<=4;fail++){
        reset_fake(37);fail_spi_at=fail;
        assert(epd_jd37_read_reg_lut(&blob)==SPI_FAULT && !mutex_depth && !alloc_count && !s_spi_jd37_read_transport);
    }
}

static void test_jd37_gray_lut_trial(void)
{
    epd_jd37_gray_lut_result_t result;
    reset_fake(34);
    assert(epd_jd37_gray_lut_trial(current_epoch, &result) == ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_gray_lut_trial(current_epoch + 1, &result) == ESP_ERR_INVALID_STATE && !spi_calls);
    reset_fake(37);
    jd37_rx_fault = 1;
    assert(epd_jd37_gray_lut_trial(current_epoch, &result) != ESP_OK);
    assert(!result.write_attempted && !jd37_dump_reads && !refreshes && !mutex_depth && !alloc_count);
    reset_fake(37);
    assert(epd_jd37_gray_lut_trial(current_epoch, &result) != ESP_OK);
    assert(jd37_dump_reads && !result.write_attempted && !refreshes && !mutex_depth && !alloc_count);

    uint8_t *wire = malloc(60000);
    assert(wire);
    reset_fake(37);
    jd37_l04_stock = true;
    wire_capture = wire;
    wire_capacity = 60000;
    assert(epd_jd37_gray_lut_trial(current_epoch, &result) == ESP_OK);
    assert(result.write_attempted && result.readback_matched && result.refresh_complete);
    assert(result.refresh_ms > 0 && result.refresh_ms < 2000);
    assert(jd37_lut_wire_bytes == 535 && !memcmp(jd37_lut_wire, jd37_gray_lut, sizeof(jd37_lut_wire)));
    assert(jd37_reg_lut_reads && refreshes == 2 && complete_count == 1);
    assert(!s_spi_jd37_read_transport && !s_panel_seq_done && !mutex_depth && !alloc_count);
    assert(!nvs_writes && wire_length == 60000);
    assert(first_data_count[0x00] == 4 && first_data_count[0x30] == 2);
    assert(!memcmp(first_data_by_cmd[0x00], "\x0f\x29\x0f\xa9", 4));
    assert(!memcmp(first_data_by_cmd[0x30], "\x08\x02", 2));
    const uint8_t phases[] = {0x04, 0x10, 0x12, 0x02, 0x20, 0xa1, 0x04, 0x10, 0x12, 0x02};
    size_t phase = 0;
    for (size_t i = 0; i < command_count; ++i) {
        const uint8_t cmd = command_trace[i];
        assert(cmd != 0x90 && cmd != 0x91 && cmd != 0xa2);
        if (memchr(phases, cmd, sizeof(phases)))
            assert(phase < sizeof(phases) && cmd == phases[phase++]);
    }
    assert(phase == sizeof(phases));
    for (size_t i = 0; i < 30000; ++i) {
        assert(wire[i] == (i < 4000 && i % 100 < 50 ? 0x00 : 0x55));
        assert(wire[i + 30000] == (i < 4000 ? 0x00 : 0x55u * ((i % 100) / 25)));
    }
    const int write_fault = jd37_lut_data_spi_call;
    const int read_fault = jd37_lut_read_spi_call;
    assert(write_fault > 0 && read_fault > write_fault);
    wire_capture = NULL;
    free(wire);

    reset_fake(37);
    jd37_l04_stock = jd37_bad_lut_readback = true;
    assert(epd_jd37_gray_lut_trial(current_epoch, &result) == ESP_ERR_INVALID_RESPONSE);
    assert(jd37_reg_lut_reads && result.write_attempted && !result.readback_matched && !result.refresh_complete);
    assert(refreshes == 1 && data_bytes_by_cmd[0x10] == 30000 && complete_count == 1);
    assert(!s_spi_jd37_read_transport && !s_panel_seq_done && !mutex_depth && !alloc_count);
    const int faults[] = {write_fault, read_fault};
    for (size_t i = 0; i < sizeof(faults) / sizeof(faults[0]); ++i) {
        reset_fake(37);
        jd37_l04_stock = true;
        fail_spi_at = faults[i];
        assert(epd_jd37_gray_lut_trial(current_epoch, &result) == SPI_FAULT);
        assert(result.write_attempted && !result.readback_matched && !result.refresh_complete);
        assert(refreshes == 1 && data_bytes_by_cmd[0x10] == 30000);
        assert(!s_spi_jd37_read_transport && !s_panel_seq_done && !mutex_depth && !alloc_count);
    }

    reset_fake(37);
    jd37_l04_stock = true;
    refresh_duration_ms = 3000;
    assert(epd_jd37_gray_lut_trial(current_epoch, &result) == ESP_ERR_INVALID_RESPONSE);
    assert(result.write_attempted && result.readback_matched && result.refresh_complete && result.refresh_ms >= 3000);
    assert(refreshes == 2 && data_bytes_by_cmd[0x02] == 2 && complete_count == 1);
    assert(command_trace[command_count - 1] == 0x02);
    assert(power_off_idle_us > command_time_us[command_count - 1]);
    assert(jd37_last_reset_low_us >= power_off_idle_us);
    assert(!s_spi_jd37_read_transport && !s_panel_seq_done && !mutex_depth && !alloc_count);
}

static void test_jd37_gray_lut_probe(void)
{
    epd_jd37_lut_probe_t out;
    reset_fake(34);
    assert(epd_jd37_gray_lut_probe(current_epoch, &out) == ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_gray_lut_probe(current_epoch + 1, &out) == ESP_ERR_INVALID_STATE && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_gray_lut_probe(current_epoch, &out) == ESP_ERR_NOT_SUPPORTED);
    assert(jd37_dump_reads == 1 && !jd37_reg_lut_reads && !jd37_lut_wire_bytes);
    assert(!refreshes && !mutex_depth && !alloc_count && !s_spi_jd37_read_transport);

    reset_fake(37);
    jd37_l04_stock = jd37_bad_standby_readback = true;
    assert(epd_jd37_gray_lut_probe(current_epoch, &out) == ESP_OK);
    assert(out.stock.captured && !out.stock.body_matched);
    assert(out.standby.captured && !out.standby.body_matched);
    assert(out.powered.captured && out.powered.body_matched);
    for (size_t i = 0; i < sizeof(out.stock.bytes); ++i)
        assert(out.stock.bytes[i] == (uint8_t)(i * 17 + i / 256));
    assert(out.standby.bytes[27] != out.powered.bytes[27]);
    assert(jd37_reg_lut_reads == 3 && data_bytes_by_cmd[0x20] == 535);
    const uint8_t phases[] = {0xa1, 0x20, 0xa1, 0x04, 0xa1, 0x02};
    size_t phase = 0;
    for (size_t i = 0; i < command_count; ++i) {
        uint8_t cmd = command_trace[i];
        assert(cmd != 0x10 && cmd != 0x12 && cmd != 0x90 && cmd != 0x91 && cmd != 0xa2);
        if (memchr(phases, cmd, sizeof(phases)))
            assert(phase < sizeof(phases) && cmd == phases[phase++]);
    }
    assert(phase == sizeof(phases) && !refreshes && !complete_count && !nvs_writes);
    assert(power_off_idle_us > 0 && jd37_last_reset_low_us >= power_off_idle_us);
    assert(!s_spi_jd37_read_transport && !s_panel_seq_done && !mutex_depth && !alloc_count);

    const int powered_read_failure = jd37_lut_read_spi_call;
    assert(powered_read_failure > 0);
    reset_fake(37);
    jd37_l04_stock = true;
    fail_spi_at = powered_read_failure;
    assert(epd_jd37_gray_lut_probe(current_epoch, &out) == SPI_FAULT);
    assert(out.stock.captured && out.standby.captured && !out.powered.captured);
    assert(!refreshes && data_bytes_by_cmd[0x02] == 1 && !complete_count);
    assert(power_off_idle_us > 0 && jd37_last_reset_low_us >= power_off_idle_us);
    assert(!s_spi_jd37_read_transport && !s_panel_seq_done && !mutex_depth && !alloc_count);
}

static void test_jd37_gray_lut_linear_readback(void)
{
    epd_jd37_gray_lut_result_t result;
    reset_fake(37);
    jd37_l04_stock = jd37_linear_lut_readback = true;
    assert(epd_jd37_gray_lut_trial(current_epoch, &result) == ESP_OK);
    assert(result.write_attempted && result.readback_matched && result.refresh_complete);
    assert(jd37_reg_lut_reads == 1 && refreshes == 2);
    const uint8_t *const read = memchr(command_trace, 0xa1, command_count);
    assert(read && read + 1 < command_trace + command_count && read[1] == 0x04);

    for (unsigned fault = 0; fault < 2; ++fault) {
        reset_fake(37);
        jd37_l04_stock = jd37_linear_lut_readback = true;
        jd37_bad_lut_readback = fault == 0;
        jd37_bad_linear_tail = fault == 1;
        assert(epd_jd37_gray_lut_trial(current_epoch, &result) == ESP_ERR_INVALID_RESPONSE);
        assert(result.write_attempted && !result.readback_matched && !result.refresh_complete);
        assert(jd37_reg_lut_reads == 1 && refreshes == 1 && command_trace[command_count - 1] == 0xa1);
        assert(!s_spi_jd37_read_transport && !mutex_depth && !alloc_count);
    }
}

static unsigned jd37_image_test_level(unsigned x, unsigned y)
{
    return (x + 2 * y + x / 17) % 13;
}

static void test_jd37_tone8_chart(void)
{
    epd_jd37_gray_lut_result_t steps[EPD_JD37_TONE8_PASSES];
    reset_fake(34);
    assert(epd_jd37_tone8_chart(current_epoch, steps) == ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_tone8_chart(current_epoch + 1, steps) == ESP_ERR_INVALID_STATE && !spi_calls);
    assert(epd_jd37_tone8_chart(current_epoch, steps) == ESP_ERR_NOT_SUPPORTED && !refreshes);

    reset_fake(37);
    jd37_expect_tone8_writes = jd37_l04_stock = jd37_linear_lut_readback = true;
    wire_capacity = 30000 * (1 + EPD_JD37_TONE8_PASSES);
    uint8_t *frames = wire_capture = malloc(wire_capacity);
    assert(frames);
    assert(epd_jd37_tone8_chart(current_epoch, steps) == ESP_OK);
    assert(wire_length == wire_capacity && refreshes == 6 && jd37_reg_lut_reads == 5);
    assert(data_bytes_by_cmd[0x20] == 535 * 5 && data_bytes_by_cmd[0x02] == 6);
    for (unsigned i = 0; i < EPD_JD37_TONE8_PASSES; ++i)
        assert(steps[i].write_attempted && steps[i].readback_matched && steps[i].refresh_complete && steps[i].refresh_ms > 0);
    const unsigned band_y[] = {36, 128, 220, 312};
    const unsigned base[] = {1, 0, 3, 2};
    for (unsigned x = 0; x < 300; x++) {
        unsigned tone = x * 8 / 300;
        for (unsigned y = 0; y < 400; y++) {
            size_t byte = (299 - x) * 100 + y / 4;
            unsigned shift = 6 - (y % 4) * 2;
            unsigned expected_base = y < 32 && x < 150 ? 0 : 1;
            int active_pass = -1;
            unsigned slot = 0;
            for (unsigned row = 0; row < 4; row++) {
                if (y < band_y[row] || y >= band_y[row] + 84) continue;
                expected_base = base[row];
                if (tone) {
                    unsigned slot_index = tone - 1 + ((row == 1 || row == 2) ? 7 : 0);
                    active_pass = (int)(slot_index / 3);
                    slot = 1 + slot_index % 3;
                }
            }
            assert(((frames[byte] >> shift) & 3) == expected_base);
            for (unsigned i=0; i<EPD_JD37_TONE8_PASSES; i++)
                assert(((frames[(i+1)*30000+byte] >> shift) & 3) == ((int)i == active_pass ? slot : 0));
        }
    }
    free(frames);
    wire_capture = NULL;
    assert(!alloc_count && !mutex_depth && !s_spi_jd37_read_transport && !nvs_writes);
    reset_fake(37);
    jd37_expect_tone8_writes = jd37_l04_stock = jd37_linear_lut_readback = true;
    jd37_bad_read_number = 3;
    assert(epd_jd37_tone8_chart(current_epoch, steps) == ESP_ERR_INVALID_RESPONSE);
    assert(steps[0].refresh_complete && steps[1].refresh_complete);
    assert(steps[2].write_attempted && !steps[2].readback_matched && !steps[2].refresh_complete);
    assert(!steps[3].write_attempted && !steps[4].write_attempted);
    assert(jd37_reg_lut_reads == 3 && refreshes == 3 && data_bytes_by_cmd[0x20] == 535 * 3);
    assert(!alloc_count && !mutex_depth && !s_spi_jd37_read_transport && !nvs_writes);
}

static unsigned tone16_wire_pixel(const uint8_t *wire, unsigned frame, unsigned x, unsigned y)
{
    size_t offset = frame * 30000 + (299 - x) * 100 + y / 4;
    return (wire[offset] >> (6 - 2*(y % 4))) & 3;
}

static void test_jd37_tone16_chart(void)
{
    epd_jd37_gray_lut_result_t steps[EPD_JD37_TONE16_PASSES];
    const unsigned base[] = {1, 0, 3, 2};
    reset_fake(34);
    assert(epd_jd37_tone16_chart(current_epoch, steps) == ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_tone16_chart(current_epoch + 1, steps) == ESP_ERR_INVALID_STATE && !spi_calls);
    assert(epd_jd37_tone16_chart(current_epoch, steps) == ESP_ERR_NOT_SUPPORTED && !refreshes);

    reset_fake(37);
    jd37_expect_tone16_writes = jd37_l04_stock = jd37_linear_lut_readback = true;
    wire_capacity = 30000 * (1 + EPD_JD37_TONE16_PASSES);
    uint8_t *frames = wire_capture = malloc(wire_capacity);
    assert(frames && epd_jd37_tone16_chart(current_epoch, steps) == ESP_OK);
    assert(wire_length == wire_capacity && refreshes == 11 && jd37_reg_lut_reads == 10);
    assert(data_bytes_by_cmd[0x20] == 535 * 10 && data_bytes_by_cmd[0x02] == 11);
    for (unsigned pass = 0; pass < EPD_JD37_TONE16_PASSES; ++pass)
        assert(steps[pass].write_attempted && steps[pass].readback_matched &&
               steps[pass].refresh_complete && steps[pass].refresh_ms > 0);
    for (unsigned x = 0; x < 300; ++x) {
        for (unsigned y = 0; y < 400; ++y) {
            unsigned stock = tone16_wire_pixel(frames, 0, x, y);
            unsigned route = 0;
            if (y < 12) {
                assert(stock == base[x/75]);
            } else if (x >= 6 && x < 294 && y >= 32 && y < 384) {
                unsigned row = (y - 32) % 88;
                unsigned family = (y - 32) / 88;
                if (row < 38 || (row >= 42 && row < 80)) {
                    unsigned level = (x - 6) / 18;
                    if (row >= 42) level = 15 - level;
                    assert(stock == base[family]);
                    route = jd37_tone16_routes[family == 1 || family == 2][level];
                } else assert(stock == 1);
            } else assert(stock <= 1);
            for (unsigned pass = 0; pass < EPD_JD37_TONE16_PASSES; ++pass) {
                unsigned expected = route && (route - 1)/3 == pass ? 1 + (route - 1)%3 : 0;
                assert(tone16_wire_pixel(frames, 1 + pass, x, y) == expected);
            }
        }
    }
    free(frames);
    wire_capture = NULL;
    assert(!alloc_count && !mutex_depth && !s_spi_jd37_read_transport && !nvs_writes);
    reset_fake(37);
    jd37_expect_tone16_writes = jd37_l04_stock = jd37_linear_lut_readback = true;
    jd37_bad_read_number = 8;
    assert(epd_jd37_tone16_chart(current_epoch, steps) == ESP_ERR_INVALID_RESPONSE);
    assert(steps[6].refresh_complete && steps[7].write_attempted && !steps[7].readback_matched);
    assert(!steps[7].refresh_complete && !steps[8].write_attempted && !steps[9].write_attempted);
    assert(jd37_reg_lut_reads == 8 && refreshes == 8 && data_bytes_by_cmd[0x20] == 535 * 8);
    assert(!alloc_count && !mutex_depth && !s_spi_jd37_read_transport && !nvs_writes);
}

static void test_jd37_tone16_framebuffer(void)
{
    reset_fake(37);
    assert(!epd_supports_jd37_tone16(EPD_PANEL_REF_JD79668_42_BWRY));
    jd37_l04_stock = true;
    assert(xSemaphoreTake(s_epd_mutex, portMAX_DELAY) == pdTRUE);
    jd37_probe_tone16_locked();
    xSemaphoreGive(s_epd_mutex);
    int after_probe = spi_calls;
    assert(epd_supports_jd37_tone16(EPD_PANEL_REF_JD79668_42_BWRY));
    assert(!epd_supports_jd37_tone16(EPD_PANEL_42_BWR) && spi_calls == after_probe);
    jd37_expect_tone16_writes = jd37_linear_lut_readback = true;
    fb_t *fb = fb_create();
    assert(fb && (fb->jd37_tone16 = heap_caps_malloc(EPD_JD37_TONE16_IMAGE_BYTES, MALLOC_CAP_8BIT)));
    memset(fb->jd37_tone16, 0, EPD_JD37_TONE16_IMAGE_BYTES);
    fb->jd37_tone16[EPD_JD37_TONE16_IMAGE_BYTES-1] = 64;
    assert(epd_display_from_buffer(fb) == ESP_ERR_INVALID_ARG && spi_calls == after_probe);
    for (size_t n = 0; n < EPD_JD37_TONE16_IMAGE_BYTES; ++n)
        fb->jd37_tone16[n] = (uint8_t)((n + n/400*19) % 64);
    wire_capacity = 30000 * (1 + EPD_JD37_TONE16_PASSES);
    uint8_t *frames = wire_capture = malloc(wire_capacity);
    assert(frames && epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, current_epoch) == ESP_OK);
    assert(wire_length == wire_capacity && refreshes == 11 && jd37_reg_lut_reads == 10);
    static const unsigned stock[] = {1, 0, 3, 2};
    for (unsigned n = 0; n < EPD_JD37_TONE16_IMAGE_BYTES; ++n) {
        unsigned index = (n + n/400*19) % 64, family = index / 16;
        unsigned key = jd37_tone16_routes[family == 1 || family == 2][index % 16];
        for (unsigned pass = 0; pass <= EPD_JD37_TONE16_PASSES; ++pass) {
            unsigned expected = stock[family];
            if (pass) expected = key && (key-1)/3 == pass-1 ? 1 + (key-1)%3 : 0;
            unsigned actual = (frames[pass*30000 + n/4] >> (6-2*(n%4))) & 3;
            assert(actual == expected);
        }
    }
    free(frames);
    wire_capture = NULL;
    assert(!alloc_count && !mutex_depth && !s_spi_jd37_read_transport);
    /* Old cached capability cannot bypass the identity gate on a replacement panel. */
    jd37_l04_stock = false;
    fb = fb_create();
    assert(fb && (fb->jd37_tone16 = heap_caps_malloc(EPD_JD37_TONE16_IMAGE_BYTES, MALLOC_CAP_8BIT)));
    memset(fb->jd37_tone16, 0, EPD_JD37_TONE16_IMAGE_BYTES);
    assert(epd_display_fb_free_mode_epoch(fb, EPD_REFRESH_FULL, current_epoch) == ESP_ERR_NOT_SUPPORTED);
    assert(!epd_supports_jd37_tone16(EPD_PANEL_REF_JD79668_42_BWRY) && refreshes == 11 && !alloc_count);
}

static void test_jd37_tone8_image(void)
{
    const size_t bytes = EPD_JD37_TONE8_IMAGE_BYTES;
    uint8_t *indices = calloc(bytes, 1);
    assert(indices);
    epd_jd37_gray_lut_result_t steps[EPD_JD37_TONE8_PASSES];
    reset_fake(37);
    assert(epd_jd37_tone8_image(indices, bytes, current_epoch, NULL) == ESP_ERR_INVALID_ARG);
    assert(epd_jd37_tone8_image(NULL, bytes, current_epoch, steps) == ESP_ERR_INVALID_ARG);
    assert(epd_jd37_tone8_image(indices, bytes - 1, current_epoch, steps) == ESP_ERR_INVALID_SIZE);
    assert(epd_jd37_tone8_image(indices, bytes + 1, current_epoch, steps) == ESP_ERR_INVALID_SIZE);
    for (unsigned bad = 32; bad < 256; ++bad) {
        indices[bytes - 1] = (uint8_t)bad;
        assert(epd_jd37_tone8_image(indices, bytes, current_epoch, steps) == ESP_ERR_INVALID_ARG);
    }
    assert(!spi_calls && !refreshes);

    for (unsigned y = 0; y < 300; ++y)
        for (unsigned x = 0; x < 400; ++x)
            indices[400 * y + x] = (uint8_t)((9 * x + 3 * y + x / 17) % 32);

    reset_fake(34);
    assert(epd_jd37_tone8_image(indices, bytes, current_epoch, steps) == ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_tone8_image(indices, bytes, current_epoch + 1, steps) == ESP_ERR_INVALID_STATE && !spi_calls);
    jd37_expect_tone8_writes = jd37_l04_stock = jd37_linear_lut_readback = true;
    wire_capacity = 30000 * (1 + EPD_JD37_TONE8_PASSES);
    uint8_t *frames = wire_capture = malloc(wire_capacity);
    assert(frames);
    assert(epd_jd37_tone8_image(indices, bytes, current_epoch, steps) == ESP_OK);
    assert(wire_length == wire_capacity && refreshes == 6 && jd37_reg_lut_reads == 5);
    assert(data_bytes_by_cmd[0x20] == 535 * 5 && data_bytes_by_cmd[0x02] == 6);
    for (unsigned pass = 0; pass < EPD_JD37_TONE8_PASSES; ++pass)
        assert(steps[pass].write_attempted && steps[pass].readback_matched &&
               steps[pass].refresh_complete && steps[pass].refresh_ms > 0);

    const unsigned stock[] = {1, 0, 3, 2};
    /* Table/slot pair for each level of the direct and reverse drive families;
     * 0 holds, e.g. 0x32 is table 3 (one-based) slot 2. */
    const uint8_t direct[] = {0, 0x11, 0x12, 0x13, 0x21, 0x22, 0x23, 0x31};
    const uint8_t reverse[] = {0, 0x32, 0x33, 0x41, 0x42, 0x43, 0x51, 0x52};
    for (size_t i = 0; i < bytes; ++i) {
        unsigned index = indices[i], family = index / 8, level = index % 8;
        unsigned route = (family == 0 || family == 3) ? direct[level] : reverse[level];
        unsigned shift = 6 - 2 * (i % 4);
        assert(((frames[i / 4] >> shift) & 3u) == stock[family]);
        for (unsigned frame = 1; frame <= EPD_JD37_TONE8_PASSES; ++frame) {
            unsigned expected = frame == (route >> 4) ? route & 15u : 0;
            assert(((frames[frame * 30000 + i / 4] >> shift) & 3u) == expected);
        }
    }
    assert(!nvs_writes && !alloc_count && !mutex_depth);
    wire_capture = NULL;
    free(frames);
    free(indices);
}

static void test_jd37_gray_lut_image(void)
{
    const size_t size = EPD_JD37_GRAY_IMAGE_BYTES;
    uint8_t *levels = calloc(size, 1);
    uint8_t *wire = malloc(60000);
    assert(levels && wire);
    epd_jd37_gray_lut_result_t result;

    reset_fake(37);
    assert(epd_jd37_gray_lut_image(NULL, size, current_epoch, &result) == ESP_ERR_INVALID_ARG);
    assert(epd_jd37_gray_lut_image(levels, size, current_epoch, NULL) == ESP_ERR_INVALID_ARG);
    assert(epd_jd37_gray_lut_image(levels, size - 1, current_epoch, &result) == ESP_ERR_INVALID_SIZE);
    assert(epd_jd37_gray_lut_image(levels, size + 1, current_epoch, &result) == ESP_ERR_INVALID_SIZE);
    for (unsigned invalid = 13; invalid <= 15; ++invalid) {
        levels[size - 1] = invalid << 4;
        assert(epd_jd37_gray_lut_image(levels, size, current_epoch, &result) == ESP_ERR_INVALID_ARG);
        levels[size - 1] = invalid;
        assert(epd_jd37_gray_lut_image(levels, size, current_epoch, &result) == ESP_ERR_INVALID_ARG);
    }
    assert(!spi_calls && !refreshes && !result.write_attempted && !result.refresh_complete);

    for (unsigned y = 0; y < 300; ++y) {
        for (unsigned x = 0; x < 400; x += 2) {
            levels[y * 200 + x / 2] = (jd37_image_test_level(x, y) << 4) | jd37_image_test_level(x + 1, y);
        }
    }
    reset_fake(34);
    assert(epd_jd37_gray_lut_image(levels, size, current_epoch, &result) == ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(37);
    assert(epd_jd37_gray_lut_image(levels, size, current_epoch + 1, &result) == ESP_ERR_INVALID_STATE && !spi_calls);
    jd37_l04_stock = jd37_linear_lut_readback = true;
    wire_capture = wire;
    wire_capacity = 60000;
    assert(epd_jd37_gray_lut_image(levels, size, current_epoch, &result) == ESP_OK);
    assert(result.write_attempted && result.readback_matched && result.refresh_complete);
    assert(wire_length == 60000 && refreshes == 2 && complete_count == 1);
    for (unsigned y = 0; y < 300; ++y) {
        for (unsigned x = 0; x < 400; ++x) {
            size_t offset = y * 100 + x / 4;
            unsigned shift = 6 - 2 * (x % 4);
            unsigned level = jd37_image_test_level(x, y);
            unsigned stock = 1, custom = level;
            if (level == 4) {
                stock = 0; custom = 0;
            } else if (level >= 5) {
                stock = level < 9 ? 3 : 2;
                custom = (level - 5) % 4;
            }
            assert(((wire[offset] >> shift) & 3u) == stock);
            assert(((wire[30000 + offset] >> shift) & 3u) == custom);
        }
    }
    assert(!nvs_writes && !alloc_count && !mutex_depth);
    wire_capture = NULL;
    free(wire);
    free(levels);
}

static void test_id26_gray4(void)
{
    uint8_t *photo=malloc(30000), *wire=malloc(30000);
    assert(photo && wire);
    for (size_t i=0;i<30000;++i) photo[i]=(uint8_t)(i*37u+i/100u);
    static const uint8_t commands[]={0x01,0x06,0x04,0x00,0x30,0x61,0x82,0x50,
                                      0x10,0x13,0x20,0x21,0x22,0x23,0x24,0x25,0x12,0x02};
    for(int pic=0;pic<2;++pic){
        reset_fake(26); wire_capture=wire;wire_capacity=30000;
        assert(epd_id26_gray_trial(pic?photo:NULL,pic?30000:0,current_epoch)==ESP_OK);
        assert(command_count==sizeof(commands) && !memcmp(command_trace,commands,sizeof(commands)));
        assert(first_data_by_cmd[0x00][0]==0x3f && data_bytes_by_cmd[0x01]==5);
        assert(wire_length==30000 && data_bytes_by_cmd[0x10]==15000 && data_bytes_by_cmd[0x13]==15000);
        for(size_t i=0;i<120000;++i){
            unsigned expect=pic?(photo[i/4]>>(6-2*(i%4)))&3u:(i%400)/100;
            unsigned bit=7-i%8;
            unsigned actual=((wire[i/8]>>bit)&1u)*2+((wire[15000+i/8]>>bit)&1u);
            assert(actual==expect);
        }
        for(int i=0;i<6;++i) assert(data_bytes_by_cmd[0x20+i]==42);
        const uint8_t bw[]={0x99,11,1,4,4,1}, wb[]={0x99,12,4,3,1,1};
        assert(!memcmp(gray26_banks[0][2]+18,bw,6) && !memcmp(gray26_banks[0][3]+18,wb,6));
        assert(!memcmp(gray26_banks[0][5],gray26_banks[0][1],42));
        assert(!mutex_depth && !alloc_count && complete_count==1 && !s_panel_seq_done);
        assert(!s_previous_bw_valid && !s_uc8176_register_lut_active && consume_force_full_refresh_request());
        wire_capture=NULL;
        assert(panel_ensure_ready()==ESP_OK && first_data_by_cmd[0x00][1]==0x1f);
    }
    reset_fake(37);assert(epd_id26_gray_trial(NULL,0,current_epoch)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(26);assert(epd_id26_gray_trial(photo,29999,current_epoch)==ESP_ERR_INVALID_SIZE && !spi_calls);
    assert(epd_id26_gray_trial(NULL,0,current_epoch+1)==ESP_ERR_INVALID_STATE && !spi_calls);
    fail_alloc_at=1;assert(epd_id26_gray_trial(NULL,0,current_epoch)==ESP_ERR_NO_MEM && !spi_calls);
    reset_fake(26);fail_spi_at=80;assert(epd_id26_gray_trial(NULL,0,current_epoch)!=ESP_OK);
    assert(command_trace[command_count-1]==0x02 && !complete_count && !alloc_count && !mutex_depth);
    reset_fake(26);busy_mode=BUSY_IDLE;assert(epd_id26_gray_trial(NULL,0,current_epoch)==ESP_ERR_TIMEOUT);
    assert(!complete_count && !s_panel_seq_done && !alloc_count && !mutex_depth);
    free(photo);free(wire);
}

static void test_id26_gray16(void)
{
    uint8_t *photo=malloc(60000),*wire=malloc(90000);
    assert(photo && wire);
    for(size_t i=0;i<60000;++i) photo[i]=(uint8_t)(i*41+i/200);
    for(int pic=0;pic<2;++pic){
        reset_fake(26);wire_capture=wire;wire_capacity=90000;
        assert(epd_id26_gray16_trial(pic?photo:NULL,pic?60000:0,current_epoch)==ESP_OK);
        assert(wire_length==90000 && complete_count==3 && !alloc_count && !mutex_depth);
        unsigned triggers=0;
        for(size_t i=0;i<command_count;++i) triggers+=command_trace[i]==0x12;
        assert(triggers==3 && command_trace[command_count-1]==0x02);
        for(size_t i=0;i<30000;++i)assert(wire[i]==0xff);
        unsigned tones[3][4]={0};
        const unsigned bank_for_code[]={4,2,3,1}; /* BB, BW, WB, WW */
        for(unsigned pass=1;pass<3;++pass){
            for(unsigned code=0;code<4;++code){
                const uint8_t *lut=gray26_banks[pass][bank_for_code[code]];
                assert(lut[5]==1 && !lut[6] && lut[7]==1 && lut[11]==1);
                for(unsigned slot=0;slot<4;++slot){
                    unsigned drive=(lut[0]>>(6-2*slot))&3u;
                    assert(drive<=1);
                    tones[pass][code]+=drive*lut[slot+1];
                }
            }
            assert(!gray26_banks[pass][0][0] && !gray26_banks[pass][5][0]);
        }
        for(size_t pixel=0;pixel<120000;++pixel){
            unsigned gray=pic?(photo[pixel/2]>>((pixel&1)?0:4))&15u:
                (pixel/400<150?pixel%400:399-pixel%400)/25;
            unsigned frames=0,bit=7-pixel%8;
            for(unsigned pass=1;pass<3;++pass){
                const uint8_t *planes=wire+pass*30000;
                unsigned code=((planes[pixel/8]>>bit)&1u)*2+((planes[15000+pixel/8]>>bit)&1u);
                frames+=tones[pass][code];
            }
            assert(frames==15-gray);
        }
        assert(!s_panel_seq_done && !s_previous_bw_valid && consume_force_full_refresh_request());
        wire_capture=NULL;
    }
    reset_fake(26);assert(epd_id26_gray16_trial(photo,30000,current_epoch)==ESP_ERR_INVALID_SIZE && !spi_calls);
    reset_fake(26);fail_spi_at=900;assert(epd_id26_gray16_trial(NULL,0,current_epoch)!=ESP_OK);
    assert(complete_count==1 && !mutex_depth && !alloc_count && command_trace[command_count-1]==0x02);
    free(photo);free(wire);
}

static void test_id26_exposure(void)
{
    const size_t plane_bytes=15000;
    const unsigned bank_for_code[]={4,2,3,1}; /* BB, BW, WB, WW */
    const unsigned widths[]={0,1,3,4,6,7,9,10,11,13,14,15,17,20,22,24};
    uint8_t *wire=malloc(12*plane_bytes),*frame=malloc(60000);
    assert(wire && frame);
    for(size_t i=0;i<60000;++i)frame[i]=(uint8_t)(73*i+i/200);
    for(unsigned variant=0;variant<4;++variant){
        bool photo=(variant&1u)!=0;
        bool highlight=variant>=2;
        reset_fake(26);wire_capture=wire;wire_capacity=12*plane_bytes;
        esp_err_t rc;
        if(highlight && photo){
            fb_t *fb=fb_create();assert(fb);
            fb->photo_gray16=heap_caps_malloc(60000,MALLOC_CAP_8BIT);assert(fb->photo_gray16);
            memcpy(fb->photo_gray16,frame,60000);
            rc=epd_display_fb_free_mode_epoch(fb,EPD_REFRESH_FULL,current_epoch);
        }else rc=highlight?epd_id26_gray16_highlight_trial(photo?frame:NULL,photo?60000:0,current_epoch):
                          epd_id26_gray16_exposure_trial(photo?frame:NULL,photo?60000:0,current_epoch);
        assert(rc==ESP_OK);
        assert(wire_length==wire_capacity && complete_count==6 && !mutex_depth && !alloc_count);
        assert(first_data_by_cmd[0x30][0]==0x3c && first_data_by_cmd[0x30][1]==0x3a);
        for(size_t i=0;i<2*plane_bytes;++i)assert(wire[i]==0xff);
        for(size_t pixel=0;pixel<120000;++pixel){
            unsigned gray=photo?(frame[pixel/2]>>((pixel&1)?0:4))&15u:(pixel/400<150?pixel%400:399-pixel%400)/25;
            unsigned total=0,active=0;
            for(unsigned pass=1;pass<=5;++pass){
                const uint8_t *plane=wire+2*pass*plane_bytes;
                unsigned bit=7-pixel%8,code=((plane[pixel/8]>>bit)&1u)*2+((plane[plane_bytes+pixel/8]>>bit)&1u);
                const uint8_t *lut=gray26_banks[pass][bank_for_code[code]];
                unsigned drive=lut[0];active+=drive!=0;
                assert(drive==0 || drive==0x40 || drive==0x50 || drive==0x54);
                for(unsigned slot=0;slot<3;++slot)
                    if((drive>>(6-2*slot))&1u)total+=lut[slot+1];
            }
            unsigned expected=highlight && gray==14 ? 2 : widths[15-gray];
            assert(total==expected && active==(gray!=15));
        }
        wire_capture=NULL;
    }
    reset_fake(26);fail_spi_at=2500;assert(epd_id26_gray16_exposure_trial(NULL,0,current_epoch)!=ESP_OK);
    assert(complete_count<6 && !mutex_depth && !alloc_count && command_trace[command_count-1]==0x02);
    free(frame);free(wire);
}

static fb_t *gray_clock_fixture(bool digit_black, unsigned static_gray)
{
    fb_t *fb=fb_create();assert(fb);
    fb->gray_clock=true;
    fb->photo_gray16=heap_caps_malloc(60000,MALLOC_CAP_8BIT);assert(fb->photo_gray16);
    memset(fb->photo_gray16,0xff,60000);
    fb->photo_gray16[0]=(uint8_t)(static_gray*17);
    if(digit_black){
        fb->black[100*50+10]=0;
        memset(fb->photo_gray16+100*200+40,0,4);
    }
    return fb;
}

static void test_id26_clock_partial(void)
{
    reset_fake(26);
    assert(epd_display_fb_free_mode_epoch(gray_clock_fixture(false,12),EPD_REFRESH_FULL,current_epoch)==ESP_OK);
    assert(s_id26_clock_gray && complete_count==6);
    assert(epd_display_fb_free_mode_epoch(gray_clock_fixture(true,12),EPD_REFRESH_PARTIAL,current_epoch)==ESP_OK);
    assert(complete_count==7 && s_experimental_refresh_count==1 && s_id26_clock_gray[0]==0xcc);
    int tx=spi_calls;
    assert(epd_display_fb_free_mode_epoch(gray_clock_fixture(true,12),EPD_REFRESH_PARTIAL,current_epoch)==ESP_OK);
    assert(spi_calls==tx);
    assert(epd_display_fb_free_mode_epoch(gray_clock_fixture(true,11),EPD_REFRESH_PARTIAL,current_epoch)==ESP_OK);
    assert(complete_count==13 && s_id26_clock_gray[0]==0xbb);
    fb_t *overlap=gray_clock_fixture(true,11);
    overlap->black[0]=0xfe;overlap->photo_gray16[3]=0xf0;
    assert(epd_display_fb_free_mode_epoch(overlap,EPD_REFRESH_PARTIAL,current_epoch)==ESP_OK && complete_count==19);
    epd_request_full_refresh_next();
    assert(epd_display_fb_free_mode_epoch(gray_clock_fixture(false,12),EPD_REFRESH_PARTIAL,current_epoch)==ESP_OK && complete_count==25);
    fail_spi_at=spi_calls+1;
    assert(epd_display_fb_free_mode_epoch(gray_clock_fixture(true,12),EPD_REFRESH_PARTIAL,current_epoch)!=ESP_OK);
    assert(!s_id26_clock_gray && !s_previous_bw_valid && !mutex_depth);
    previous_bw_release();
}

static void test_jd37_transitions(void)
{
    uint8_t *photo=malloc(30000),*wire=malloc(60000);
    assert(photo && wire);
    for(size_t i=0;i<30000;i++)photo[i]=(uint8_t)(37*i+i/100);
    for(int scenario=0;scenario<3;scenario++){
        bool pic = scenario != 0;
        unsigned requested_hz = scenario == 2 ? 120 : 100;
        reset_fake(37);wire_capture=wire;wire_capacity=60000;
        assert(epd_jd37_gray_trial(NULL,0,current_epoch,121)==ESP_ERR_INVALID_ARG && spi_calls==0);
        assert(epd_jd37_gray_trial(NULL,30000,current_epoch,requested_hz)==ESP_ERR_INVALID_SIZE);
        assert(epd_jd37_gray_trial(NULL,0,current_epoch+1,requested_hz)==ESP_ERR_INVALID_STATE && spi_calls==0);
        assert(epd_jd37_gray_trial(pic?photo:NULL,pic?30000:0,current_epoch,requested_hz)==ESP_OK);
        assert(!mutex_depth && !alloc_count && wire_length==60000 && !s_panel_seq_done && complete_count==1);
        const uint8_t phases[]={0x04,0x10,0x12,0x02, 0x04,0x10,0x12,0x02};
        size_t phase=0;
        for(size_t k=0;k<command_count;k++){
            uint8_t cmd=command_trace[k];
            if(cmd==0x04||cmd==0x10||cmd==0x12||cmd==0x02)
                assert(phase<sizeof(phases) && cmd==phases[phase++]);
        }
        assert(phase==sizeof(phases));
        assert(first_data_count[0x30]==2 && first_data_by_cmd[0x30][0]==8);
        assert(first_data_by_cmd[0x30][1]==(requested_hz==120 ? 7 : 6));
        for(size_t i=0;i<30000;i++){
            unsigned codes=pic?photo[i]:0x55u*((i%100)/25);
            for(int shift=0;shift<8;shift+=2){
                unsigned level=(codes>>shift)&3;
                assert(((wire[i]>>shift)&3)==(level>=2));
                assert(((wire[30000+i]>>shift)&3)==(level%2));
            }
        }
        wire_capture=NULL;
        assert(panel_ensure_ready()==ESP_OK && first_data_by_cmd[0x30][2]==8);
    }
    reset_fake(37);fail_spi_at=1;
    assert(epd_jd37_gray_trial(NULL,0,current_epoch,120)!=ESP_OK && !mutex_depth && !alloc_count && !s_panel_seq_done);
    reset_fake(34);assert(epd_jd37_gray_trial(NULL,0,current_epoch,120)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
    free(photo);free(wire);
}

static void test_jd37_raw_codes(void)
{
    reset_fake(37);
    wire_capacity=30000;wire_capture=malloc(wire_capacity);assert(wire_capture);
    assert(epd_jd37_code_bars(current_epoch+1)==ESP_ERR_INVALID_STATE && !wire_length);
    assert(epd_jd37_code_bars(current_epoch)==ESP_OK && wire_length==30000);
    for(size_t i=0;i<wire_length;i++)assert(wire_capture[i]==(uint8_t)(0x55*((i%100)/25)));
    free(wire_capture);wire_capture=NULL;
    reset_fake(34);
    assert(epd_jd37_code_bars(current_epoch)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
}

static void test_gray42_lab(void)
{
    const int ids[]={0,26,27,35,36,37,38,39,40,41};
    uint8_t *photo=malloc(60000),*wire=malloc(180000);
    assert(photo && wire);
    for (size_t i=0;i<60000;i++)photo[i]=(uint8_t)(i*73+17);
    for(size_t n=0;n<sizeof(ids)/sizeof(*ids);n++){
        int id=ids[n]; reset_fake(id);
        assert(epd_gray42_trial(id,NULL,0,current_epoch)==ESP_OK);
        if(id==37)assert(data_bytes_by_cmd[0x10]==4*30000);
        else if(id==26||id==27)assert(data_bytes_by_cmd[0x13]==6*15000);
        else {
            assert(data_bytes_by_cmd[0x32]==4u*(id>=38?227:70));
            assert(data_bytes_by_cmd[0x24]>=5*15000);
        }
        assert(!alloc_count && !mutex_depth && !s_panel_seq_done);
        if(id==35 || id==40 || id==37){
            reset_fake(id);capture_gray42_ssd=id!=37;
            wire_capture=wire;wire_capacity=180000;
            assert(epd_gray42_trial(id,photo,60000,current_epoch)==ESP_OK);
            if(id==37)assert(wire_length==120000);
            else assert(wire_length>=120000); /* factory white clear precedes the four exposure masks */
            for(size_t i=0;i<120000;i++){
                unsigned input=(photo[i/2]>>(i%2?0:4))&15, code=0;
                for(unsigned pass=0;pass<4;pass++){
                    if(id==37){
                        unsigned pixel=(wire[pass*30000+i/4]>>(6-2*(i%4)))&3;
                        assert(pixel<=1);code=(code<<1)|pixel;
                    }else{
                        const uint8_t *red=wire+wire_length-120000+pass*30000;
                        assert(red[i/8]==0);
                        unsigned white=(red[15000+i/8]>>(7-i%8))&1;
                        code|=white<<pass;
                    }
                }
                assert(code==input);
            }
            wire_capture=NULL;capture_gray42_ssd=false;
        }
        reset_fake(id);assert(epd_gray42_trial(id,NULL,1,current_epoch)==ESP_ERR_INVALID_SIZE && !spi_calls);
        assert(epd_gray42_trial(id,NULL,0,current_epoch+1)!=ESP_OK && !spi_calls);
    }
    reset_fake(64);assert(epd_gray42_trial(26,NULL,0,current_epoch)!=ESP_OK && !spi_calls);
    assert(epd_gray42_trial(64,NULL,0,current_epoch)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(40);fail_spi_at=110;
    assert(epd_gray42_trial(40,NULL,0,current_epoch)!=ESP_OK && !alloc_count && !mutex_depth && !s_panel_seq_done);
    free(wire);free(photo);
}

static void test_bwr42_lab(bool single)
{
    const unsigned passes=single?7:4;
    const uint8_t black_frames[]={7,10,12,15,18,22},red_frames[]={2,4,7,11,17,23};
    esp_err_t (*trial)(epd_panel_t,const uint8_t *,size_t,unsigned)=single?epd_bwr42_trial_v2:epd_bwr42_trial;
    uint8_t *photo=malloc(60000),*wire=malloc(passes*30000);assert(photo && wire);
    for(size_t i=0;i<60000;i++)photo[i]=(uint8_t)(37*i+i/200);
    for(int p=0;p<=36;p+=36){
        for(int picture=0;picture<2;picture++){
            reset_fake(p);uint8_t luts[420]={0};
            capture_gray42_ssd=true;wire_capture=wire;wire_capacity=passes*30000;capture_bwr42_luts=luts;
            if(picture){
                fb_t fb={.width=400,.height=300,.photo_bwr=photo,.photo_bwr_panel=p,.photo_bwr_version=single?2:1};
                assert(epd_display_from_buffer(&fb)==ESP_OK);
            }else assert(trial(p,picture?photo:NULL,picture?60000:0,current_epoch)==ESP_OK);
            assert(wire_length==passes*30000 && data_bytes_by_cmd[0x32]==(passes-1)*70 && !alloc_count && !mutex_depth && !s_panel_seq_done);
            for(unsigned bit=0;bit<passes-1;bit++){
                uint8_t expected[70]={0};
                expected[7]=0x80;expected[14]=expected[21]=single?0x20:0xa0;
                expected[35]=single?black_frames[bit]:(2u<<bit);
                expected[36]=single?red_frames[bit]:(2u<<bit);
                assert(!memcmp(luts+bit*70,expected,70));
            }
            for(size_t i=0;i<120000;i++){
                unsigned sample=picture?(photo[i/2]>>(i%2?0:4))&15:(i%400)/50+(i>=60000?8:0);
                unsigned shade=sample&7,red=sample>>3,lighten=0,shift=7-i%8;
                for(unsigned pass=0;pass<passes;pass++){
                    const uint8_t *bw=wire+pass*30000;
                    unsigned b=(bw[i/8]>>shift)&1,r=(bw[15000+i/8]>>shift)&1;
                    if(!pass){
                        if(p==36)r^=1;
                        assert(b==(!shade||red) && r==(shade&&red));
                    }else{
                        assert(!b||!r);
                        if(b||r){
                            assert(shade>0 && r==red);
                            if(single){assert(pass==7-shade);lighten++;}
                            else lighten+=1u<<(pass-1);
                        }
                    }
                }
                assert(lighten==(single?(shade>0 && shade<7):(shade?7-shade:0)));
            }
            capture_bwr42_luts=NULL;wire_capture=NULL;capture_gray42_ssd=false;
        }
    }
    reset_fake(35);assert(trial(35,NULL,0,current_epoch)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(36);assert(trial(0,NULL,0,current_epoch)!=ESP_OK && !spi_calls);
    assert(trial(36,photo,59999,current_epoch)==ESP_ERR_INVALID_SIZE && !spi_calls);
    change_epoch_on_take=true;assert(trial(36,NULL,0,current_epoch)!=ESP_OK && !spi_calls);
    reset_fake(0);fail_spi_at=110;assert(trial(0,NULL,0,current_epoch)!=ESP_OK && !mutex_depth && !alloc_count && !s_panel_seq_done);
    reset_fake(0);missing_on_refresh=3;
    assert(trial(0,NULL,0,current_epoch)!=ESP_OK && !mutex_depth && !alloc_count && !s_panel_seq_done);
    free(photo);free(wire);
}

#include "jd37_retry_cases.inc"
#include "jd37_refresh_cases.inc"
#include "jd37_smart_cases.inc"
#include "panel_control_timing_cases.inc"

int main(void)
{
    test_bwr42_lab(false);
    test_bwr42_lab(true);
    test_gray42_lab();
    test_id26_gray4();
    test_id26_gray16();
    test_id26_exposure();
    test_id26_clock_partial();
    test_display_perf();
    test_bwy_diagnostic_dma_budget();
    test_all_diagnostic_memory();
    test_repair_diagnostic_memory();
    test_refresh_comparison_memory();
    test_factory_panel_defaults();
    test_atomic_panel_config();
    test_panel_config_stage();
    test_ssd1619_42_slow_refresh();
    test_image_profiles();
    test_el057tr1_reference();
    test_ed057tc1_reference();
    test_ac057tc1_reference();
    test_wf0750t8_reference();
    test_wf0750_bwr_reference();
    test_hink_e075a07_reference();
    test_hink_e0583a51_reference();
    test_hink_e0154a05_reference();
    test_hink_e037a16_reference();
    test_hink_boot_lifecycle();
    test_yms037_bwr_reference();
    test_jd37_raw_codes();
    test_jd37_mtp_reader();
    test_jd37_reg_lut_reader();
    test_jd37_gray_lut_trial();
    test_jd37_gray_lut_probe();
    test_jd37_gray_lut_linear_readback();
    test_jd37_gray_lut_image();
    test_jd37_tone8_chart();
    test_jd37_tone16_chart();
    test_jd37_tone16_framebuffer();
    test_jd37_tone16_retry();
    test_jd37_refresh_trials();
    test_jd37_smart_clock();
    test_jd37_tone8_image();
    test_jd37_transitions();
    test_e029a01_reference();
    test_circled_atc_fixes();
    test_circled_ssd_phase_sequence();
    test_circled_ssd_saved_busy();
    test_fpc_c001_reference();
    test_miaoyue_ssd1677_reference();
    test_miaoyue_ssd1677_sleep();
    test_p426010_partial();
    test_el057td1_reference();
    test_el057td1_delta_pixels();
    test_el057td1_delta_fallbacks();
    test_el057td1_delta_failures();
    test_el073tf1(EPD_PANEL_EL073TF1_E6);
    for (runtime_driver_for_test = 0; runtime_driver_for_test < AC073_DRIVER_COUNT; ++runtime_driver_for_test)
        test_ac073tc1();
    runtime_driver_for_test = AC073_DEFAULT_DRIVER;
    test_ac073_selection();
    test_ac073_transport();
    test_ac073_control_delay();
    test_packed_pattern_memory();
    test_e6_gdeh037e01_wire_format();
    test_e6_gdeh037e01_file_planes();
    test_ssd1680_266_full_refresh();
    test_huawei_a1_full_refresh();
    test_huawei_a1_202511_geometry();
    test_huawei_a0_candidate();
    test_huawei_a0_full_ram_white_clear();
    test_huawei_a0_row_map();
    test_polarity_and_name(); test_busy_recovery(); test_spi_dma(); test_public_recovery();
    test_uc_busy_receipts(); test_init_retry(); test_all_panel_callbacks(); test_experiments();
    test_repair_and_patterns(); test_transfer_fault_sweep(); test_files();
    test_bwry_file_preload();
    test_epoch_cancellation();
    test_partial_failure_recovery();
    test_panel_control_timing();
    previous_bw_release(); assert(!alloc_count && !mutex_depth);
    puts("EPD production-source fault tests passed");
    return 0;
}
