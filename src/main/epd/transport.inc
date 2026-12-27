/* Private EPD implementation: transport. Single translation unit; preserve model-specific sequences. */
static int busy_idle_effective(void)
{
    const epd_panel_desc_t *d = panel_desc();
    if (panel_is_e6_6c())
        return d->default_busy_idle; /* E6 BUSY_N is low-active; ready is high. */
    if (s_busy_idle_level == 0 || s_busy_idle_level == 1)
        return s_busy_idle_level;
    return d->default_busy_idle;
}


/* ── 延时 / SPI 底层 ──────────────────────────────────────────────── */

static inline void delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}


static void delay_ms_minimum(uint32_t ms)
{
    const int64_t deadline = esp_timer_get_time() + (int64_t)ms * 1000;
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks > 1) vTaskDelay(ticks - 1);
    /* Short control waits must not become zero ticks at CONFIG_FREERTOS_HZ=100.
     * Finish the remainder against the microsecond clock, including partial
     * first-tick wakeups. Only explicitly opted-in panels use this helper.
     * Do not use it in status-polling loops: sub-tick waits can spin entirely. */
    int64_t remaining = deadline - esp_timer_get_time();
    if (remaining > 0) esp_rom_delay_us((uint32_t)remaining);
}


static void ac073_delay_ms(uint32_t ms)
{
    delay_ms_minimum(ms);
}


static esp_err_t configure_spi_transport(bool jd37_read)
{
    const bool qc = ac073_qc_transport();
    const bool el057td1 = s_panel == EPD_PANEL_EL057TD1_BW;
    const bool miaoyue = s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW;
    if (jd37_read && !panel_is_jd79668_42()) return ESP_ERR_NOT_SUPPORTED;
    if (s_spi && s_spi_jd37_read_transport == jd37_read && s_spi_qc_transport == qc &&
        s_spi_el057td1_transport == el057td1 &&
        s_spi_miaoyue_transport == miaoyue) return ESP_OK;
    if (s_spi) {
        esp_err_t err = spi_bus_remove_device(s_spi);
        if (err != ESP_OK) return err;
        s_spi = NULL;
    }
    if (el057td1 || miaoyue) {
        /* Removing a hardware-CS device resets its pin. Reconnect CS to the
         * GPIO output before using the user reference's continuous CS framing. */
        const gpio_config_t cs = {
            .pin_bit_mask = 1ULL << PIN_EPD_CS,
            .mode = GPIO_MODE_OUTPUT,
        };
        esp_err_t err = gpio_config(&cs);
        if (err != ESP_OK) return err;
        err = gpio_set_level(PIN_EPD_CS, 1);
        if (err != ESP_OK) return err;
    }
    spi_device_interface_config_t config = {
        .clock_speed_hz = jd37_read ? 250000 : qc ? EPD_QC_SPI_HZ :
                          el057td1 ? EPD_EL057TD1_SPI_HZ :
                          miaoyue ? EPD_MIAOYUE_SPI_HZ : EPD_SPI_HZ,
        .mode = 0,
        .spics_io_num = (el057td1 || miaoyue) ? -1 : PIN_EPD_CS,
        .queue_size = 1,
        /* At 250 kHz: >=4 us setup and >=8 us hold. Pre-CS cycles require
         * half duplex. The vendor bit-banged stream has 2 us half-periods,
         * per-byte CS and a 5 us data hold, not a 2 MHz SPI clock. */
        .flags = (jd37_read || el057td1) ? SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE :
                 qc ? SPI_DEVICE_HALFDUPLEX : 0,
        .cs_ena_pretrans = qc ? 1 : 0,
        .cs_ena_posttrans = qc ? 2 : 0,
    };
    spi_device_handle_t next = NULL;
    esp_err_t err = spi_bus_add_device(EPD_SPI_HOST, &config, &next);
    if (err == ESP_OK) {
        s_spi = next;
        s_spi_qc_transport = qc;
        s_spi_el057td1_transport = el057td1;
        s_spi_miaoyue_transport = miaoyue;
        s_spi_jd37_read_transport = jd37_read;
    }
    return err;
}


static esp_err_t configure_spi_device(void)
{
    return configure_spi_transport(false);
}

static esp_err_t spi_tx(const void *data, size_t len_bytes)
{
    esp_err_t err = configure_spi_device();
    if (err != ESP_OK) return err;
    int64_t started_us = s_display_perf ? esp_timer_get_time() : 0;
    size_t sent = 0;
    const bool qc = ac073_qc_transport();
    if (qc || s_panel == EPD_PANEL_YMS037_BWR_REFERENCE) {
        /* Both adapters deassert CS after every byte. Only QC inserts a
         * fixed CS-high recovery delay at its lower SPI clock. */
        const uint8_t *bytes = data;
        for (; sent < len_bytes; ++sent) {
            spi_transaction_t one = {0};
            one.flags = SPI_TRANS_USE_TXDATA;
            one.length = 8;
            one.tx_data[0] = bytes[sent];
            err = spi_device_transmit(s_spi, &one);
            if (err != ESP_OK) break;
            if (qc) esp_rom_delay_us(2);
        }
    } else {
        spi_transaction_t t = {0};
        t.length = (uint32_t)(len_bytes * 8);
        t.tx_buffer = data;
        /* IDF's per-transaction override persists on the device. Restore the
         * EL057 write clock after its slow shared-wire register read. */
        t.override_freq_hz = s_spi_el057td1_transport ? EPD_EL057TD1_SPI_HZ : 0;
        err = spi_device_transmit(s_spi, &t);
        if (err == ESP_OK) sent = len_bytes;
    }
    if (s_display_perf) {
        s_display_perf->spi_tx_us += esp_timer_get_time() - started_us;
        s_display_perf->spi_tx_bytes += sent;
        s_display_perf->spi_tx_calls++;
    }
    return err;
}


static esp_err_t epd_cmd(uint8_t cmd)
{
    /* Also cover clear, diagnostics and direct driver refreshes that bypass
     * the ordinary framebuffer/file entry points. Only the clock recommits. */
    if (cmd == 0x12 && s_jd37_clock.valid) s_jd37_clock.valid = false;
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_DC, 0));
    EPD_TRY(spi_tx(&cmd, 1));

    return ESP_OK;

epd_fail:
    ESP_LOGE(TAG, "cmd 0x%02X failed: %s", cmd, esp_err_to_name(epd_err));
    return epd_failure(epd_err);
}


static esp_err_t epd_dat(uint8_t data)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    EPD_TRY(spi_tx(&data, 1));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t epd_bulk(const uint8_t *data, size_t len)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *bounce = NULL;

    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    /* Inline one-byte transactions do not need a DMA bounce allocation. */
    if (ac073_qc_transport()) return epd_failure(spi_tx(data, len));

    bool src_is_dma = esp_ptr_dma_capable(data);
    bounce = NULL;
    if (!src_is_dma) {
        bounce = heap_caps_malloc(EPD_FILL_CHUNK, MALLOC_CAP_DMA);
        if (!bounce) {
            ESP_LOGE(TAG, "DMA bounce alloc failed");
            return epd_failure(ESP_ERR_NO_MEM);
        }
    }

    size_t offset = 0;
    while (offset < len) {
        size_t n = (len - offset > EPD_FILL_CHUNK) ? EPD_FILL_CHUNK : (len - offset);
        const uint8_t *tx_ptr;
        if (bounce) {
            memcpy(bounce, data + offset, n);
            tx_ptr = bounce;
        } else {
            tx_ptr = data + offset;
        }
        EPD_TRY(spi_tx(tx_ptr, n));
        offset += n;
    }
    free(bounce);
    bounce = NULL;

    return ESP_OK;

epd_fail:
    free(bounce);
    return epd_failure(epd_err);
}


static esp_err_t epd_fill(uint8_t value, size_t len)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *buf = NULL;

    buf = heap_caps_malloc(EPD_FILL_CHUNK, MALLOC_CAP_DMA);
    if (!buf) {
        ESP_LOGE(TAG, "epd_fill: DMA malloc failed");
        return epd_failure(ESP_ERR_NO_MEM);
    }
    memset(buf, value, EPD_FILL_CHUNK);
    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    size_t offset = 0;
    while (offset < len) {
        size_t n = (len - offset > EPD_FILL_CHUNK) ? EPD_FILL_CHUNK : (len - offset);
        EPD_TRY(spi_tx(buf, n));
        offset += n;
    }
    free(buf);
    buf = NULL;

    return ESP_OK;

epd_fail:
    free(buf);
    return epd_failure(epd_err);
}


/* ── 复位 / BUSY ─────────────────────────────────────────────────── */

static esp_err_t epd_hw_reset(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(20);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms(40);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t epd_hw_reset_waveshare_v2(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(200);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 0));
    delay_ms_minimum(2);
    EPD_TRY(gpio_set_level(PIN_EPD_RST, 1));
    delay_ms(200);

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/**
 * 等待 BUSY 释放。idle 电平见 busy_idle_effective()。
 * UC8179：轮询前可发 0x71；SSD1619 一般直接读 GPIO。
 *
 * after_update_cmd：发完 0x20（SSD1619）/0x12（UC8179 等）刷新命令后须置 true。
 * 否则 BUSY 可能仍短暂保持“空闲”电平（上拉），会误判为已就绪（仅 ~10ms 就返回）。
 */
/* Explicit caller epoch, scoped to the task executing the synchronous display call.
 * A newer request may already own the global epoch when this task unblocks. */
static _Thread_local unsigned s_busy_request_epoch;

static esp_err_t epd_wait_ready_stage(const char *stage, bool after_update_cmd,
                                     bool require_busy_assertion)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start_us = esp_timer_get_time();
    int64_t elapsed_us;
    s_last_wait_saw_busy_phase = false;
    const bool probe_0x71 = panel_desc()->busy_probe_0x71;
    int idle = busy_idle_effective();
    int timeout_ms =
                           (after_update_cmd && (panel_is_uc8179_75_bwr() ||
                                                 panel_is_gd7965_uc8179_75_bw())
                                ? EPD_UC8179_75_BUSY_UPDATE_TIMEOUT_MS
                                : (after_update_cmd && panel_is_jd796xx()
                                ? EPD_JD796XX_BUSY_UPDATE_TIMEOUT_MS
                                : (after_update_cmd && panel_is_ssd1667_102()
                                       ? EPD_SSD1667_102_BUSY_UPDATE_TIMEOUT_MS
                                       : (after_update_cmd && panel_is_ssd2677_97()
                                              ? EPD_SSD2677_97_BUSY_UPDATE_TIMEOUT_MS
                                               : (after_update_cmd ? EPD_BUSY_UPDATE_TIMEOUT_MS
                                                                   : EPD_BUSY_TIMEOUT_MS)))));
    if (s_panel == EPD_PANEL_HUAWEI_398_A1_BWRY ||
        s_panel == EPD_PANEL_HUAWEI_398_A1_202511_BWRY)
        timeout_ms = EPD_HUAWEI_A1_BUSY_TIMEOUT_MS;
    if (after_update_cmd && (s_panel == EPD_PANEL_42_BWR ||
                             s_panel == EPD_PANEL_REF_SSD1619_42_BWR))
        timeout_ms = EPD_SSD1619_42_BWR_UPDATE_TIMEOUT_MS;
    if (after_update_cmd && (s_panel == EPD_PANEL_EL057TR1_BWR || s_panel == EPD_PANEL_ED057TC1_BWY))
        timeout_ms = EPD_EL057TR1_UPDATE_TIMEOUT_MS;
    if (after_update_cmd && s_panel == EPD_PANEL_VISIONPEAK_WF0750T8_BW)
        timeout_ms = 45000;
    if (after_update_cmd && s_panel == EPD_PANEL_VISIONPEAK_WF0750_BWR)
        timeout_ms = 90000;
    if (after_update_cmd && s_panel == EPD_PANEL_HINK_E075A07_A0_BWR)
        timeout_ms = 60000;
    if (after_update_cmd && s_panel == EPD_PANEL_HINK_E0583A51_BW)
        timeout_ms = 60000;
    if (after_update_cmd && s_panel == EPD_PANEL_FPC_C001_75_BWR)
        timeout_ms = 120000;
    if (after_update_cmd && s_panel == EPD_PANEL_YMS037_BWR_REFERENCE)
        timeout_ms = 120000; /* Conservative BWR limit, not a measured refresh time. */
    /* ATC's UC variant waits up to 50s; unissd permits 120s. A later
     * settle delay cannot compensate for aborting the BUSY wait early. */
    if (s_panel == EPD_PANEL_ATC_UC8151_29_BWR)
        timeout_ms = 50000;
    else if (after_update_cmd &&
             (s_panel == EPD_PANEL_ATC_SSD1619_16_BWR ||
              s_panel == EPD_PANEL_ATC_SSD1619_22_BWR ||
              s_panel == EPD_PANEL_ATC_SSD1619_26_BWR ||
              s_panel == EPD_PANEL_ATC_PEGHOOK_13_BWR ||
              s_panel == EPD_PANEL_HINK_SSD1619_29_BWR))
        timeout_ms = 120000;

    if (probe_0x71)
        EPD_TRY(epd_cmd(0x71));

    /* 阶段 1：等到离开空闲态（进入忙），避免刷新命令刚发出时仍读到空闲 */
    if (require_busy_assertion) {
        int phase1 = 0;
        const int phase1_max_ms = 800;
        while (gpio_get_level(PIN_EPD_BUSY) == idle && phase1 < phase1_max_ms) {
            delay_ms(20);
            phase1 += 20;
            if (probe_0x71)
                EPD_TRY(epd_cmd(0x71));
        }
        if (gpio_get_level(PIN_EPD_BUSY) == idle) {
            epd_err = ESP_ERR_TIMEOUT;
            goto epd_fail;
        }
        s_last_wait_saw_busy_phase = true;
    }

    int waited = 0;
    while (gpio_get_level(PIN_EPD_BUSY) != idle) {
        s_last_wait_saw_busy_phase = true;
        if (probe_0x71)
            EPD_TRY(epd_cmd(0x71));
        delay_ms(200);
        waited += 200;
        if (waited >= timeout_ms && gpio_get_level(PIN_EPD_BUSY) != idle) {
            epd_err = ESP_ERR_TIMEOUT;
            goto epd_fail;
        }
    }
epd_fail:
    elapsed_us = esp_timer_get_time() - start_us;
    if (s_display_perf) {
        /* Includes any SPI probe inside this wait. Private driver polling
         * remains in driver-specific logs and the overall display duration. */
        s_display_perf->ready_incl_probe_us += elapsed_us;
        s_display_perf->ready_calls++;
    }
    int level = gpio_get_level(PIN_EPD_BUSY);
    if (s_busy_request_epoch && epd_err != ESP_OK) {
        epd_busy_failure_t failure = {
            .stage = stage, .panel = s_panel, .gpio_pin = PIN_EPD_BUSY, .gpio_level = level,
            .busy_idle = idle, .saw_busy = s_last_wait_saw_busy_phase,
            .duration_ms = (uint32_t)(elapsed_us / 1000), .error = epd_err,
        };
        display_policy_record_busy_failure(s_busy_request_epoch, &failure);
    }
    ESP_LOGI(TAG, "BUSY panel=%s stage=%s GPIO%d=%d idle=%d phase=%d duration=%lld ms result=%s",
             panel_desc()->name, stage, PIN_EPD_BUSY,
             level, idle, s_last_wait_saw_busy_phase,
             (long long)(elapsed_us / 1000),
             esp_err_to_name(epd_err));
    return epd_failure(epd_err);
}


static esp_err_t epd_wait_ready(const char *stage, bool after_update_cmd)
{
    return epd_wait_ready_stage(stage, after_update_cmd, strcmp(stage, "refresh") == 0);
}


/* ── Waveshare-style helpers ───────────────────────────────────────── */

static esp_err_t cmd1(uint8_t c, uint8_t v1)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(c));
    EPD_TRY(epd_dat(v1));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t cmd2(uint8_t c, uint8_t v1, uint8_t v2)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(c));
    EPD_TRY(epd_dat(v1));
    EPD_TRY(epd_dat(v2));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t cmd3(uint8_t c, uint8_t v1, uint8_t v2, uint8_t v3)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(c));
    EPD_TRY(epd_dat(v1));
    EPD_TRY(epd_dat(v2));
    EPD_TRY(epd_dat(v3));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t cmd4(uint8_t c, uint8_t v1, uint8_t v2, uint8_t v3, uint8_t v4)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(c));
    EPD_TRY(epd_dat(v1));
    EPD_TRY(epd_dat(v2));
    EPD_TRY(epd_dat(v3));
    EPD_TRY(epd_dat(v4));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t cmd5(uint8_t c, uint8_t v1, uint8_t v2, uint8_t v3, uint8_t v4, uint8_t v5)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(epd_cmd(c));
    EPD_TRY(epd_dat(v1));
    EPD_TRY(epd_dat(v2));
    EPD_TRY(epd_dat(v3));
    EPD_TRY(epd_dat(v4));
    EPD_TRY(epd_dat(v5));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}
