/* Private EPD implementation: runtime. Single translation unit; preserve model-specific sequences. */
typedef enum {
    JD37_FINGERPRINT_UNCHECKED,
    JD37_FINGERPRINT_RETRY,
    JD37_FINGERPRINT_MATCH,
    JD37_FINGERPRINT_MISMATCH,
} jd37_fingerprint_t;

enum { JD37_FINGERPRINT_RETRY_US = 30 * 1000 * 1000 };
static _Atomic(jd37_fingerprint_t) s_jd37_fingerprint;
/* Accessed only while the display mutex is held. */
static int64_t s_jd37_retry_after_us;
static void jd37_probe_tone16_locked(void);
static esp_err_t jd37_display_tone16_image(const uint8_t *indices, unsigned epoch);

bool epd_supports_jd37_tone16(epd_panel_t panel)
{
    return panel == EPD_PANEL_REF_JD79668_42_BWRY && s_panel == panel && s_epd_ready &&
           busy_idle_effective() == 1 &&
           atomic_load(&s_jd37_fingerprint) == JD37_FINGERPRINT_MATCH;
}

esp_err_t epd_set_panel(epd_panel_t panel)
{
    panel = panel_normalize(panel);
    if (!panel_valid(panel))
        return ESP_ERR_INVALID_ARG;

    if (s_epd_mutex)
        xSemaphoreTake(s_epd_mutex, portMAX_DELAY);

    int saved_busy = s_busy_idle_level >= 0 ? s_busy_idle_level : s_specs[panel].default_busy_idle;
    esp_err_t saved = epd_write_config_record(panel, saved_busy, NULL);
    if (saved != ESP_OK) {
        if (s_epd_mutex) xSemaphoreGive(s_epd_mutex);
        return saved;
    }

    bool changed = s_panel != panel;
    if (changed) {
        atomic_store(&s_jd37_fingerprint, JD37_FINGERPRINT_UNCHECKED);
        s_jd37_retry_after_us = 0;
        fb_release_reserved_planes();
        previous_bw_release();
        memset(&s_ac073_diag, 0, sizeof(s_ac073_diag));
        s_ac073_diag_active = false;
        s_uc8176_register_lut_active = false;
        s_uc8179_register_lut_active = false;
        s_panel_seq_done = false;
        ESP_LOGW(TAG, "Panel changed to %s, will re-init on next display",
                 s_specs[panel].name);
    }

    s_panel = panel;
    if (changed && s_epd_mutex && s_epd_ready && panel_is_jd79668_42() &&
        busy_idle_effective() == 1)
        jd37_probe_tone16_locked();

    if (s_epd_mutex)
        xSemaphoreGive(s_epd_mutex);

    ESP_LOGI(TAG, "Panel -> %s (%dx%d)", s_specs[panel].name,
             s_specs[panel].w, s_specs[panel].h);
    return ESP_OK;
}


int epd_busy_idle_level(void)
{
    return busy_idle_effective();
}


static esp_err_t ref_send_tres(void)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    EPD_TRY(cmd4(0x61, (uint8_t)(d->w >> 8), (uint8_t)d->w,
         (uint8_t)(d->h >> 8), (uint8_t)d->h));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static bool epd_find_dirty_rect(const uint8_t *old_data,
                                const uint8_t *new_data,
                                epd_dirty_rect_t *rect)
{
    const int rb = epd_width() / 8;
    const int height = epd_height();
    int min_xb = rb;
    int max_xb = -1;
    int min_y = height;
    int max_y = -1;

    for (int y = 0; y < height; y++) {
        const size_t row = (size_t)y * (size_t)rb;
        for (int xb = 0; xb < rb; xb++) {
            if (old_data[row + (size_t)xb] == new_data[row + (size_t)xb])
                continue;
            if (xb < min_xb) min_xb = xb;
            if (xb > max_xb) max_xb = xb;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
        }
    }

    if (max_xb < min_xb || max_y < min_y)
        return false;

    rect->x = min_xb * 8;
    rect->y = min_y;
    rect->w = (max_xb - min_xb + 1) * 8;
    rect->h = max_y - min_y + 1;
    return true;
}


/* ── 完整初始化（每面板一次；换面板或 NVS 覆盖后需重跑） ───────────── */

static esp_err_t panel_run_full_init(void)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(panel_desc()->init());
    s_uc8176_register_lut_active = false;
    s_uc8179_register_lut_active = false;
    s_panel_seq_done = true;

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static bool consume_force_full_refresh_request(void)
{
    return atomic_exchange(&s_force_full_refresh_next, false);
}


static void prepare_for_forced_full_refresh(void)
{
    previous_bw_invalidate();
    /* The supplied TD1 sample retains power between complete image jobs.
     * Its three cleaning/content frames already constitute a full update.
     * Error recovery and panel changes still invalidate initialization. */
    if (s_panel != EPD_PANEL_EL057TD1_BW &&
        s_panel != EPD_PANEL_MIAOYUE_GDEY0426T82_BW)
        s_panel_seq_done = false;
}


void epd_request_full_refresh_next(void)
{
    atomic_store(&s_force_full_refresh_next, true);
}


static esp_err_t panel_ensure_ready(void)
{
    esp_err_t epd_err = ESP_OK;
    /* A failed first fingerprint must not block stock output. Retry here
     * under the display mutex, then reinitialize stock mode after the reset.
     * Limit repeated read failures while ordinary clock/pages keep updating. */
    if (s_epd_ready && panel_is_jd79668_42() && busy_idle_effective() == 1 &&
        atomic_load(&s_jd37_fingerprint) == JD37_FINGERPRINT_RETRY &&
        esp_timer_get_time() >= s_jd37_retry_after_us) {
        jd37_probe_tone16_locked();
        s_jd37_retry_after_us = esp_timer_get_time() + JD37_FINGERPRINT_RETRY_US;
    }
    if (!s_panel_seq_done)
        EPD_TRY(panel_run_full_init());

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


/** 调用方已持有 s_epd_mutex */
static esp_err_t epd_clear_to_white_locked(void)
{
    esp_err_t epd_err = ESP_OK;
    int pb = epd_plane_bytes();
    EPD_TRY(panel_ensure_ready());
    EPD_TRY(panel_fill_bw_red(0xFF, 0x00, pb));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}

/* ID61 uses its normal OTP waveform, including BUSY verification, power-off
 * and deep sleep for each pass. A new epoch may cancel the remaining passes. */
static esp_err_t hink_e0583_clean_pass_locked(uint8_t fill, const unsigned *epoch)
{
    if (epoch && !display_policy_epoch_is_current(*epoch)) return ESP_ERR_INVALID_STATE;
    esp_err_t err=panel_fill_bw_red(fill,0,epd_plane_bytes());
    if (err!=ESP_OK) return err;
    return epoch && !display_policy_epoch_is_current(*epoch) ? ESP_ERR_INVALID_STATE : ESP_OK;
}

static esp_err_t condition_content_locked(epd_refresh_mode_t requested, const unsigned *epoch)
{
    if (s_panel!=EPD_PANEL_HINK_E0583A51_BW || requested!=EPD_REFRESH_FULL) return ESP_OK;
    ESP_LOGI(TAG,"ID61 cleaning full refresh: black -> white -> content");
    esp_err_t err=hink_e0583_clean_pass_locked(0x00,epoch);
    return err==ESP_OK ? hink_e0583_clean_pass_locked(0xff,epoch) : err;
}


bool epd_is_ready(void)
{
    return s_epd_ready;
}


bool epd_wait_idle(uint32_t timeout_ms)
{
    if (!s_epd_mutex || !s_epd_ready)
        return false;
    if (xSemaphoreTake(s_epd_mutex, pdMS_TO_TICKS(timeout_ms)) != pdTRUE)
        return false;
    xSemaphoreGive(s_epd_mutex);
    return true;
}


esp_err_t epd_prepare_sleep(void)
{
    if (s_panel != EPD_PANEL_MIAOYUE_GDEY0426T82_BW) return ESP_OK;
    if (!s_epd_mutex || !s_epd_ready || xSemaphoreTake(s_epd_mutex, 0) != pdTRUE)
        return ESP_ERR_INVALID_STATE;
    esp_err_t err = s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW
                        ? miaoyue_ssd1677_sleep() : ESP_OK;
    xSemaphoreGive(s_epd_mutex);
    return err;
}

static bool fb_matches_current_panel(const fb_t *fb)
{
    return fb &&
           fb->width == epd_width() &&
           fb->height == epd_height() &&
           fb->plane_bytes == epd_plane_bytes() &&
           fb->row_bytes == epd_width() / 8;
}


/* ── 对外 API ─────────────────────────────────────────────────────── */

esp_err_t epd_init(void)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;

    if (!s_epd_mutex) {
        s_epd_mutex = xSemaphoreCreateMutex();
        if (!s_epd_mutex)
            return ESP_ERR_NO_MEM;
    }
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    epd_locked = true;
    s_epd_ready = false;
    atomic_store(&s_jd37_fingerprint, JD37_FINGERPRINT_UNCHECKED);
    s_jd37_retry_after_us = 0;
    s_panel_seq_done = false;
    previous_bw_release();
    s_uc8176_register_lut_active = false;
    s_uc8179_register_lut_active = false;

    gpio_config_t out = {
        .pin_bit_mask = (1ULL << PIN_EPD_DC) | (1ULL << PIN_EPD_CS) | (1ULL << PIN_EPD_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    EPD_TRY(gpio_config(&out));

    gpio_config_t in = {
        .pin_bit_mask = (1ULL << PIN_EPD_BUSY),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = 1,
    };
    EPD_TRY(gpio_config(&in));

    spi_bus_config_t buscfg = {
        .sclk_io_num = PIN_EPD_SCK,
        .mosi_io_num = PIN_EPD_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = EPD_SPI_MAX_TX,
    };
    if (!s_spi_bus_initialized) {
        EPD_TRY(spi_bus_initialize(EPD_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));
        s_spi_bus_initialized = true;
    }

#if EPD_HAS_ROTATION_42
    /* HTTP may already be accepting panel edits. Load both orientation
     * snapshots before a newer commit can publish its pending direction. */
    EPD_TRY(nvs_config_lock());
#endif
    nvs_load_panel();
#if EPD_HAS_ROTATION_42
    nvs_config_unlock();
#endif
    EPD_TRY(s_panel_config_error);
    EPD_TRY(configure_spi_device());
    if (panel_is_jd79668_42() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "JD79668 4.2 datasheet uses BUSY_N idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle_locked(1);
    }
    if (panel_is_ssd2677_97() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "SSD2677 9.7 reference flow uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle_locked(1);
    }
    if (panel_is_uc8253_37() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "GDEY037T03 UC8253 uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle_locked(1);
    }
    if (panel_is_uc8179_75_bwr() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "GDEY075Z08 UC8179 uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle_locked(1);
    }
    if (panel_is_gd7965_uc8179_75_bw() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "GD7965/UC8179 7.5 BW candidate uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle_locked(1);
    }
    if (panel_is_ws426_bw() && busy_idle_effective() != 0) {
        ESP_LOGW(TAG, "P426010 4.26 BW uses BUSY idle-low; restoring busy_idle -> 0");
        epd_migrate_busy_idle_locked(0);
    }
    if (s_panel == EPD_PANEL_REF_UC8159_75_LOW_BW && busy_idle_effective() != 0) {
        ESP_LOGW(TAG, "UC8159 7.5 low-resolution BW hardware uses BUSY idle-low; restoring busy_idle -> 0");
        epd_migrate_busy_idle_locked(0);
    }
    if (panel_is_visionpeak_wf0750() && busy_idle_effective() != 1) {
        ESP_LOGW(TAG, "WF0750T8 reference uses BUSY idle-high; restoring busy_idle -> 1");
        epd_migrate_busy_idle_locked(1);
    }
    if (s_panel == EPD_PANEL_HINK_E075A07_A0_BWR && busy_idle_effective() != 0) {
        ESP_LOGW(TAG, "HINK-E075A07-A0 uses BUSY idle-low; restoring busy_idle -> 0");
        epd_migrate_busy_idle_locked(0);
    }

    ESP_LOGI(TAG, "EPD start: ID%d %s %dx%d, BUSY GPIO%d idle_level=%d model_default=%d",
             (int)s_panel, s_specs[s_panel].name, epd_width(), epd_height(), PIN_EPD_BUSY,
             busy_idle_effective(), s_specs[s_panel].default_busy_idle);

    if (panel_is_jd79668_42() && busy_idle_effective() == 1)
        jd37_probe_tone16_locked();
    EPD_TRY(panel_run_full_init());
    if (panel_is_e6_6c()) {
        ESP_LOGI(TAG, "E6: skip startup white clear; first full content refresh overwrites panel");
    } else if (panel_is_jd796xx()) {
        ESP_LOGI(TAG, "JD796xx: skip startup white clear; first full content refresh overwrites panel");
    } else if (panel_is_ssd1667_102()) {
        ESP_LOGI(TAG, "SSD1667 10.2: skip startup white clear; first full content refresh overwrites panel");
    } else if (panel_is_ssd2677_97()) {
        ESP_LOGI(TAG, "SSD2677 9.7: skip startup white clear; first full content refresh overwrites panel");
    } else if (panel_is_uc8253_37()) {
        ESP_LOGI(TAG, "GDEY037T03 UC8253: skip startup white clear; first full content refresh overwrites panel");
    } else if (panel_is_uc8179_75_bwr()) {
        ESP_LOGI(TAG, "GDEY075Z08 UC8179: skip startup white clear; first full content refresh overwrites panel");
    } else if (panel_is_gd7965_uc8179_75_bw()) {
        ESP_LOGI(TAG, "GD7965/UC8179 7.5 BW candidate: skip startup white clear; welcome/IP page is the first full refresh");
    } else if (panel_is_visionpeak_ei0583_bw()) {
        ESP_LOGI(TAG, "Vision Peak EI0583T5PCZ: skip startup white clear; welcome/IP page is the first full refresh");
    } else if (panel_is_visionpeak_wf0750()) {
        ESP_LOGI(TAG, "WF0750T8 reference: first content frame supplies the full refresh");
    } else if (s_panel == EPD_PANEL_HINK_E075A07_A0_BWR) {
        ESP_LOGI(TAG, "HINK-E075A07-A0: first content frame supplies the full refresh");
    } else if (s_panel == EPD_PANEL_HINK_E0583A51_BW) {
        ESP_LOGI(TAG, "HINK-E0583A51: first content frame supplies the full refresh");
    } else if (s_panel == EPD_PANEL_FPC_C001_75_BWR) {
        ESP_LOGI(TAG, "FPC-C001 BWR candidate: first content frame supplies the full refresh");
    } else if (s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW) {
        ESP_LOGI(TAG, "Miaoyue SSD1677: first content frame establishes the full-refresh baseline");
    } else if (s_panel == EPD_PANEL_HINK_E037A16_BW ||
               s_panel == EPD_PANEL_HINK_E0154A05_BW) {
        ESP_LOGI(TAG, "HINK reference: first content frame supplies the full refresh");
    } else if (s_panel == EPD_PANEL_YMS037_BWR_REFERENCE) {
        ESP_LOGI(TAG, "YMS037 BWR reference: first content frame supplies the full refresh");
    } else if (s_panel == EPD_PANEL_E029A01_BW) {
        ESP_LOGI(TAG, "E029A01 BW reference: first content frame supplies the full refresh");
    } else if (s_panel == EPD_PANEL_EL057TD1_BW) {
        ESP_LOGI(TAG, "EL057TD1: first image supplies the reference cleaning/content sequence");
    } else if (s_panel == EPD_PANEL_EL057TR1_BWR) {
        ESP_LOGI(TAG, "EL057TR1 reference: first content frame supplies the full refresh");
    } else if (s_panel == EPD_PANEL_ED057TC1_BWY) {
        ESP_LOGW(TAG, "ED057TC1 experimental: skip startup clear; validate white/black/yellow bars first");
    } else if (panel_is_ws426_bw()) {
        ESP_LOGI(TAG, "P426010 4.26 BW: skip startup white clear; welcome/IP page is the first full refresh");
    } else if (panel_is_ssd16xx_213_bw()) {
        ESP_LOGI(TAG, "SSD16xx 2.13 128x250: skip startup white clear; welcome/IP page is the first full refresh");
    } else if (panel_is_42_400x300()) {
        ESP_LOGI(TAG, "4.2 400x300: skip startup white clear; welcome/IP page is the first full refresh");
    } else {
        EPD_TRY(epd_clear_to_white_locked());
    }

    s_epd_ready = true;
    xSemaphoreGive(s_epd_mutex);
    epd_locked = false;

    return ESP_OK;

epd_fail:
    ESP_LOGE(TAG, "EPD init failed: %s", esp_err_to_name(epd_err));
    epd_failure(epd_err);
    if (epd_locked) xSemaphoreGive(s_epd_mutex);
    return epd_err;
}


static esp_err_t epd_clear_screen_internal(const unsigned *epoch)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;

    if (!s_epd_mutex || !s_epd_ready)
        return ESP_ERR_INVALID_STATE;

    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    epd_locked = true;
    if (epoch && !display_policy_epoch_is_current(*epoch)) {
        xSemaphoreGive(s_epd_mutex);
        return ESP_ERR_INVALID_STATE;
    }
    ac073_diag_begin();
    bool force_full = consume_force_full_refresh_request();
    if (force_full || s_uc8176_register_lut_active ||
        s_uc8179_register_lut_active)
        prepare_for_forced_full_refresh();
    if (s_panel == EPD_PANEL_REF_UC8176_42_BW)
        previous_bw_invalidate();
    if (s_panel == EPD_PANEL_HUAWEI_398_A0_BWRY)
        EPD_TRY(huawei_398_a0_full_ram_display(false));
    else if (s_panel == EPD_PANEL_HINK_E0583A51_BW) {
        EPD_TRY(hink_e0583_clean_pass_locked(0x00,epoch));
        EPD_TRY(hink_e0583_clean_pass_locked(0xff,epoch));
        power_mgr_note_epd_refresh_complete();
    }
    else
        EPD_TRY(epd_clear_to_white_locked());
    xSemaphoreGive(s_epd_mutex);
    epd_locked = false;
    return ESP_OK;

epd_fail:
    epd_failure(epd_err);
    if (epd_locked) ac073_diag_finish(epd_err);
    if (epd_locked) xSemaphoreGive(s_epd_mutex);
    return epd_err;
}


esp_err_t epd_clear_screen(void)
{
    return epd_clear_screen_internal(NULL);
}


esp_err_t epd_clear_screen_epoch(unsigned epoch)
{
    unsigned previous = s_busy_request_epoch;
    s_busy_request_epoch = epoch;
    esp_err_t result = epd_clear_screen_internal(&epoch);
    s_busy_request_epoch = previous;
    return result;
}


static epd_refresh_mode_t resolve_refresh_mode(epd_refresh_mode_t requested,
                                               bool force_full,
                                               const fb_t *fb,
                                               const char **fallback_reason)
{
    *fallback_reason = NULL;
    if (requested < EPD_REFRESH_FULL || requested > EPD_REFRESH_PARTIAL) {
        *fallback_reason = "invalid-request";
        return EPD_REFRESH_FULL;
    }
    if (force_full) {
        *fallback_reason = "forced-full";
        return EPD_REFRESH_FULL;
    }

    epd_refresh_mode_t actual = requested;
    if (requested == EPD_REFRESH_PARTIAL &&
        !epd_refresh_mode_supported(EPD_REFRESH_PARTIAL)) {
        if (epd_refresh_mode_supported(EPD_REFRESH_FAST)) {
            actual = EPD_REFRESH_FAST;
            *fallback_reason = "partial-unsupported";
        } else {
            actual = EPD_REFRESH_FULL;
            *fallback_reason = "mode-unsupported";
        }
    } else if (requested == EPD_REFRESH_FAST &&
               !epd_refresh_mode_supported(EPD_REFRESH_FAST)) {
        actual = EPD_REFRESH_FULL;
        *fallback_reason = "mode-unsupported";
    }

    if (actual == EPD_REFRESH_FULL)
        return actual;
    if (panel_is_ws426_bw()) {
        if (!s_panel_seq_done || !previous_bw_matches_current_panel()) {
            *fallback_reason = "previous-frame-unavailable";
            return EPD_REFRESH_FULL;
        }
        if (!fb || !fb->black) {
            *fallback_reason = "framebuffer-required";
            return EPD_REFRESH_FULL;
        }
        epd_dirty_rect_t dirty;
        if (!epd_find_dirty_rect(s_previous_bw, fb->black, &dirty))
            return EPD_REFRESH_PARTIAL;
        if (dirty.w * dirty.h > epd_width() * epd_height() / 2) {
            *fallback_reason = "partial-area-large";
            return EPD_REFRESH_FULL;
        }
        if (s_ws426_partial_count >= WS426_PARTIAL_REFRESH_LIMIT) {
            *fallback_reason = "maintenance-full";
            return EPD_REFRESH_FULL;
        }
        return EPD_REFRESH_PARTIAL;
    }
    if (s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW) {
        if (!s_panel_seq_done || !s_miaoyue_ssd1677_baseline_valid) {
            *fallback_reason = "controller-baseline-unavailable";
            return EPD_REFRESH_FULL;
        }
        if (!fb || !fb->black) {
            *fallback_reason = "framebuffer-required";
            return EPD_REFRESH_FULL;
        }
        /* Preserve the source driver's caller-owned refresh policy. No
         * reader page-count preference or extra fixed cadence is imported. */
        return actual;
    }
    if (s_panel == EPD_PANEL_EL057TD1_BW) {
        if (!s_panel_seq_done || !s_el057td1_powered) {
            *fallback_reason = "controller-uninitialized";
            return EPD_REFRESH_FULL;
        }
        if (!previous_bw_matches_current_panel()) {
            *fallback_reason = "previous-frame-unavailable";
            return EPD_REFRESH_FULL;
        }
        if (!fb || !fb->black) {
            *fallback_reason = "framebuffer-required";
            return EPD_REFRESH_FULL;
        }
        const unsigned changed = el057td1_changed_pixels(fb->black);
        /* No-op frames never consume the cleaning quota. */
        if (!changed) return EPD_REFRESH_PARTIAL;
        if (changed > EL057TD1_DELTA_MAX_PIXELS) {
            *fallback_reason = "delta-area-large";
            return EPD_REFRESH_FULL;
        }
        if (s_experimental_refresh_count >= EL057TD1_DELTA_LIMIT) {
            *fallback_reason = "maintenance-full";
            return EPD_REFRESH_FULL;
        }
        return EPD_REFRESH_PARTIAL;
    }
    if (panel_is_uc8253_37()) {
        if (!previous_bw_matches_current_panel()) {
            *fallback_reason = "previous-frame-unavailable";
            return EPD_REFRESH_FULL;
        }
        if (actual == EPD_REFRESH_PARTIAL &&
            s_uc8253_partial_refresh_count >= UC8253_PARTIAL_REFRESH_LIMIT) {
            *fallback_reason = "maintenance-full";
            return EPD_REFRESH_FULL;
        }
        return actual;
    }
    if (panel_is_uc8179_75_bwr()) {
        if (!s_panel_seq_done) {
            *fallback_reason = "controller-uninitialized";
            return EPD_REFRESH_FULL;
        }
        if (!previous_bw_matches_current_panel()) {
            *fallback_reason = "previous-frame-unavailable";
            return EPD_REFRESH_FULL;
        }
        if (!s_uc8179_red_signature_valid || !fb) {
            *fallback_reason = "red-baseline-unavailable";
            return EPD_REFRESH_FULL;
        }
        if (plane_signature(fb->red, epd_plane_bytes(), 0x00) !=
            s_uc8179_red_signature) {
            *fallback_reason = "red-plane-changed";
            return EPD_REFRESH_FULL;
        }
        epd_dirty_rect_t dirty;
        if (epd_find_dirty_rect(s_previous_bw, fb->black, &dirty) &&
            !plane_region_is_clear(fb->red, &dirty)) {
            *fallback_reason = "partial-window-overlaps-red";
            return EPD_REFRESH_FULL;
        }
        if (s_uc8179_partial_refresh_count >= UC8179_75_PARTIAL_REFRESH_LIMIT) {
            *fallback_reason = "maintenance-full";
            return EPD_REFRESH_FULL;
        }
        return actual;
    }
    if (s_panel != EPD_PANEL_REF_UC8176_42_BW) {
        *fallback_reason = "driver-not-enabled";
        return EPD_REFRESH_FULL;
    }
    if (!s_panel_seq_done) {
        *fallback_reason = "controller-uninitialized";
        return EPD_REFRESH_FULL;
    }
    if (!previous_bw_matches_current_panel()) {
        *fallback_reason = "previous-frame-unavailable";
        return EPD_REFRESH_FULL;
    }
    if (s_experimental_refresh_count >= UC8176_EXPERIMENTAL_REFRESH_LIMIT) {
        *fallback_reason = "maintenance-full";
        return EPD_REFRESH_FULL;
    }
    return actual;
}


static esp_err_t display_framebuffer_locked(const fb_t *fb,
                                            epd_refresh_mode_t requested,
                                            bool force_full,
                                            bool *did_refresh)
{
    esp_err_t epd_err = ESP_OK;
    const char *fallback_reason = NULL;
    epd_refresh_mode_t actual = resolve_refresh_mode(requested, force_full, fb,
                                                     &fallback_reason);
    unsigned refresh_count = panel_is_uc8253_37()
                                 ? s_uc8253_partial_refresh_count
                                 : (panel_is_uc8179_75_bwr()
                                        ? s_uc8179_partial_refresh_count
                                        : s_experimental_refresh_count);
    unsigned refresh_limit = panel_is_uc8253_37()
                                 ? UC8253_PARTIAL_REFRESH_LIMIT
                                 : (panel_is_uc8179_75_bwr()
                                        ? UC8179_75_PARTIAL_REFRESH_LIMIT
                                        : UC8176_EXPERIMENTAL_REFRESH_LIMIT);
    if (panel_is_ws426_bw()) {
        refresh_count = s_ws426_partial_count;
        refresh_limit = WS426_PARTIAL_REFRESH_LIMIT;
    }
    if (s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW) {
        ESP_LOGI(TAG, "refresh plan: panel=%s requested=%s actual=%s fallback=%s caps=0x%02X policy=caller",
                 panel_desc()->name, epd_refresh_mode_name(requested),
                 epd_refresh_mode_name(actual), fallback_reason ? fallback_reason : "none",
                 (unsigned)epd_refresh_capabilities());
    } else ESP_LOGI(TAG,
             "refresh plan: panel=%s requested=%s actual=%s fallback=%s caps=0x%02X count=%u/%u",
             panel_desc()->name, epd_refresh_mode_name(requested),
             epd_refresh_mode_name(actual),
             fallback_reason ? fallback_reason : "none",
             (unsigned)epd_refresh_capabilities(),
             refresh_count, refresh_limit);

    if (actual != EPD_REFRESH_FULL && s_panel == EPD_PANEL_MIAOYUE_GDEY0426T82_BW)
        return miaoyue_ssd1677_display_fast(fb->black, did_refresh);
    if (actual == EPD_REFRESH_PARTIAL && panel_is_ws426_bw())
        return ws426_display_partial(fb->black, did_refresh);
    if (actual == EPD_REFRESH_PARTIAL && s_panel == EPD_PANEL_EL057TD1_BW)
        return el057td1_display_delta(fb->black, did_refresh);
    if (actual != EPD_REFRESH_FULL && panel_is_uc8179_75_bwr())
        { EPD_TRY(uc8179_75_display_partial(fb->black, did_refresh)); return ESP_OK; };
    if (actual != EPD_REFRESH_FULL && !panel_is_uc8253_37())
        { EPD_TRY(uc8176_display_experimental(fb->black, actual, did_refresh)); return ESP_OK; };

    if (force_full || s_uc8176_register_lut_active ||
        s_uc8179_register_lut_active)
        prepare_for_forced_full_refresh();
    if (s_panel == EPD_PANEL_REF_UC8176_42_BW)
        previous_bw_invalidate();
    if (panel_is_uc8253_37() && actual != EPD_REFRESH_FULL) {
        EPD_TRY(uc8253_init_mode(actual));
        s_panel_seq_done = true;
    } else {
        EPD_TRY(panel_ensure_ready());
    }

    const int pb = epd_plane_bytes();
    if (s_panel == EPD_PANEL_ED057TC1_BWY) {
        EPD_TRY(panel_write_uc8159_interleaved(fb->black, fb->yellow, 0xFF, 0));
        EPD_TRY(panel_desc()->refresh());
    } else if (panel_is_e6_6c()) {
        if (s_panel == EPD_PANEL_AC057TC1_7C)
            EPD_TRY(panel_write_ac057tc1(fb->black, fb->red, fb->yellow, fb->blue,
                                       fb->green, fb->orange, 0xFF, 0));
        else if (s_panel == EPD_PANEL_AC073TC1_7C)
            EPD_TRY(panel_write_ac073tc1(fb->black, fb->red, fb->yellow, fb->blue,
                                       fb->green, fb->orange, 0xFF, 0));
        else if (epd_panel_uses_el073tf1_encoding(s_panel))
            EPD_TRY(panel_write_el073tf1(fb->black, fb->red, fb->yellow,
                                       fb->blue, fb->green, 0xFF, 0));
        else if (panel_desc()->data_mode == EPD_CMD_DATA_E6_GDEH037E01_4BPP)
            EPD_TRY(panel_write_e6_gdeh037e01_4bpp(fb->black, fb->red, fb->yellow,
                                                   fb->blue, fb->green,
                                                   0xFF, 0x00, 0x00, 0x00, 0x00));
        else
            EPD_TRY(panel_write_e6_37_6c(fb->black, fb->red, fb->yellow, fb->blue, fb->green,
                                 0xFF, 0x00, 0x00, 0x00, 0x00));
        EPD_TRY(panel_desc()->refresh());
    } else if (panel_uses_bwry_2bpp() && epd_has_yellow()) {
        if (panel_desc()->data_mode == EPD_CMD_DATA_SSD2677_2BPP)
            EPD_TRY(panel_write_ssd2677_2bpp(fb->black, fb->red, fb->yellow,
                                     0xFF, 0x00, 0x00));
        else
            EPD_TRY(panel_write_jd796xx_2bpp(fb->black, fb->red, fb->yellow,
                                     0xFF, 0x00, 0x00));
        EPD_TRY(panel_desc()->refresh());
    } else {
        EPD_TRY(panel_write_bw_red_data(fb->black, fb->red, pb));
        EPD_TRY(panel_desc()->refresh());
    }

    if (panel_is_uc8253_37()) {
        if (previous_bw_store(fb->black, pb)) {
            if (actual == EPD_REFRESH_PARTIAL)
                s_uc8253_partial_refresh_count++;
            else if (actual == EPD_REFRESH_FULL)
                s_uc8253_partial_refresh_count = 0;
        } else {
            previous_bw_invalidate();
        }
    }
    if (panel_is_uc8179_75_bwr()) {
        if (previous_bw_store(fb->black, pb)) {
            s_uc8179_red_signature = plane_signature(fb->red, pb, 0x00);
            s_uc8179_red_signature_valid = true;
            s_uc8179_partial_refresh_count = 0;
            ESP_LOGI(TAG, "GDEY075Z08 UC8179 full baseline: BW partial cache ready");
        } else {
            previous_bw_invalidate();
        }
    }
    if (s_panel == EPD_PANEL_REF_UC8176_42_BW || panel_is_ws426_bw()) {
        (void)previous_bw_store(fb->black, pb);
        s_experimental_refresh_count = 0;
        if (panel_is_ws426_bw()) s_ws426_partial_count = 0;
    }
    *did_refresh = true;
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static void display_perf_lock(epd_display_perf_t *perf)
{
    const int64_t waiting_us = esp_timer_get_time();
    xSemaphoreTake(s_epd_mutex, portMAX_DELAY);
    perf->lock_wait_us = esp_timer_get_time() - waiting_us;
    perf->locked = true;
    perf->panel = s_panel;
    s_display_perf = perf;
}

static void display_perf_unlock(void)
{
    s_display_perf = NULL;
    xSemaphoreGive(s_epd_mutex);
}

static void display_perf_log(const epd_display_perf_t *perf, const char *source,
                             epd_refresh_mode_t mode, esp_err_t result)
{
    ESP_LOGI(TAG, "EPD timing source=%s panel=%d requested=%s result=%s refreshed=%u lock_acquired=%u "
             "lock_wait_us=%lld spi_tx_us=%lld spi_tx_bytes=%lu spi_tx_calls=%u "
             "ready_incl_probe_us=%lld ready_calls=%u total_us=%lld",
             source, perf->locked ? (int)perf->panel : -1,
             epd_refresh_mode_name(mode), esp_err_to_name(result),
             (unsigned)perf->refreshed, (unsigned)perf->locked, (long long)perf->lock_wait_us,
             (long long)perf->spi_tx_us, (unsigned long)perf->spi_tx_bytes, perf->spi_tx_calls,
             (long long)perf->ready_incl_probe_us, perf->ready_calls,
             (long long)(esp_timer_get_time() - perf->started_us));
}

static esp_err_t jd37_clock_locked(const fb_t *fb, unsigned epoch, bool tick, bool *did_refresh);

static esp_err_t display_buffer_work(fb_t *fb, epd_refresh_mode_t mode,
                                     bool destroy_fb, const unsigned *epoch,
                                     epd_display_perf_t *perf)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;

    if (!fb)
        return ESP_ERR_INVALID_ARG;
    if (!s_epd_mutex || !s_epd_ready) {
        if (destroy_fb)
            fb_destroy(fb);
        return ESP_ERR_INVALID_STATE;
    }

    display_perf_lock(perf);
    epd_locked = true;
    if (epoch && !display_policy_epoch_is_current(*epoch)) {
        if (destroy_fb)
            fb_destroy(fb);
        display_perf_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    if (!fb_matches_current_panel(fb)) {
        ESP_LOGE(TAG, "fb/panel mismatch: fb=%dx%d/%d current=%dx%d/%d",
                 fb->width, fb->height, fb->plane_bytes,
                 epd_width(), epd_height(), epd_plane_bytes());
        display_perf_unlock();
        epd_locked = false;
        if (destroy_fb)
            fb_destroy(fb);
        return ESP_ERR_INVALID_SIZE;
    }

    bool did_refresh = false;
    ac073_diag_begin();
    bool force_full = consume_force_full_refresh_request();
    esp_err_t err;
    EPD_TRY(condition_content_locked(mode,epoch));
    if (destroy_fb && epoch && *epoch && epd_jd37_smart_enabled() &&
        epd_supports_jd37_tone16(s_panel) && fb->width == 400 && fb->height == 300 &&
        fb->row_bytes == 50 && fb->plane_bytes == 15000 && fb->jd37_clock_x == 274 &&
        (fb->jd37_clock_y == 18 || fb->jd37_clock_y == 43) &&
        (mode == EPD_REFRESH_FULL || mode == EPD_REFRESH_CLOCK_TICK)) {
        EPD_TRY(err = jd37_clock_locked(fb, *epoch, !force_full && mode == EPD_REFRESH_CLOCK_TICK,
                                        &did_refresh));
    } else {
        jd37_forget_clock();
        if (mode == EPD_REFRESH_CLOCK_TICK) mode = EPD_REFRESH_FULL;
        EPD_TRY(err = display_framebuffer_locked(fb, mode, force_full, &did_refresh));
    }
    if (destroy_fb)
        fb_destroy(fb);
    if (err == ESP_OK && did_refresh)
        power_mgr_note_epd_refresh_complete();
    perf->refreshed = did_refresh;
    display_perf_unlock();
    epd_locked = false;

    if (err == ESP_OK)
        ESP_LOGI(TAG, "display from buffer requested=%s refreshed=%d",
                 epd_refresh_mode_name(mode), did_refresh ? 1 : 0);
    return err;

epd_fail:
    if (destroy_fb) fb_destroy(fb);
    epd_failure(epd_err);
    if (epd_locked) ac073_diag_finish(epd_err);
    if (epd_locked) display_perf_unlock();
    return epd_err;
}


static esp_err_t id26_clock_refresh(fb_t *fb, epd_refresh_mode_t mode, unsigned epoch);

static esp_err_t display_buffer_native(fb_t *fb, epd_refresh_mode_t mode,
                                       bool destroy_fb, const unsigned *epoch)
{
    if (fb && fb->jd37_tone16) {
        unsigned expected = epoch ? *epoch : display_policy_display_epoch();
        esp_err_t err = fb->width == 400 && fb->height == 300
            ? jd37_display_tone16_image(fb->jd37_tone16, expected) : ESP_ERR_INVALID_SIZE;
        if (destroy_fb) fb_destroy(fb);
        return err;
    }
    if (fb && fb->photo_bwr) {
        unsigned expected=epoch?*epoch:display_policy_display_epoch();
        esp_err_t err=ESP_ERR_INVALID_SIZE;
        unsigned version=fb->photo_bwr_version;
        if (fb->width==400 && fb->height==300) {
            if (version==1) err=epd_bwr42_trial(fb->photo_bwr_panel,fb->photo_bwr,60000,expected);
            else if (version==2) err=epd_bwr42_trial_v2(fb->photo_bwr_panel,fb->photo_bwr,60000,expected);
            else err=ESP_ERR_NOT_SUPPORTED;
        }
        if (destroy_fb) fb_destroy(fb);
        ESP_LOGI(TAG,"SSD1619 tricolor photo V%u: %s",version,esp_err_to_name(err));
        return err;
    }
    if (fb && fb->photo_gray16) {
        /* The optical driver owns the display mutex and verifies the active panel
         * and epoch at every pass. Do not acquire that mutex a second time. */
        esp_err_t err = ESP_ERR_INVALID_SIZE;
        unsigned expected = epoch ? *epoch : display_policy_display_epoch();
        if (fb->gray61_photo_version) {
            if (fb->width==648 && fb->height==480) {
                if(fb->gray61_photo_version==3)err=epd_hink_portrait_photo(fb->photo_gray16,155520,expected);
                else if(fb->gray61_photo_version==2)err=epd_hink_gray16_trial_v2(fb->photo_gray16,155520,expected);
            }
        } else if (fb->width == 400 && fb->height == 300) {
            if (fb->gray_clock && destroy_fb)
                err = id26_clock_refresh(fb, mode, expected);
            else
                err = epd_id26_gray16_highlight_trial(fb->photo_gray16, 60000, expected);
        }
        ESP_LOGI(TAG,"%s: result=%s",fb->gray61_photo_version==3?"ID61 low-grain portrait":fb->gray61_photo_version?"ID61 framebuffer gray16-v2":"ID26 framebuffer gray16-v3",
                 esp_err_to_name(err));
        if (destroy_fb) fb_destroy(fb);
        return err;
    }
    epd_display_perf_t perf = {.started_us = esp_timer_get_time()};
    esp_err_t result = display_buffer_work(fb, mode, destroy_fb, epoch, &perf);
    display_perf_log(&perf, "buffer", mode, result);
    return result;
}


#if EPD_HAS_ROTATION_42
/* 400x300 has no row padding. Reverse pixel order, never the bits of a shade. */
static inline uint8_t reverse_pixel_groups(uint8_t b, unsigned bits)
{
    if (bits == 8) return b;
    if (bits == 1) b = (uint8_t)(((b & 0x55u) << 1) | ((b & 0xaau) >> 1));
    if (bits <= 2) b = (uint8_t)(((b & 0x33u) << 2) | ((b & 0xccu) >> 2));
    return (uint8_t)((b << 4) | (b >> 4));
}

static void rotate_plane_180(uint8_t *plane, size_t bytes, unsigned bits)
{
    if (!plane) return;
    for (size_t i = 0; i < bytes / 2; ++i) {
        size_t j = bytes - 1 - i;
        uint8_t first = plane[i];
        plane[i] = reverse_pixel_groups(plane[j], bits);
        plane[j] = reverse_pixel_groups(first, bits);
    }
}

/* The manual gray-card upload bypasses the normal framebuffer API. */
void epd_orient_gray_frame(uint8_t *frame, size_t bytes)
{
    if (epd_rotation() != 180) return;
    if (bytes == 30000 || bytes == 60000) rotate_plane_180(frame, bytes, bytes == 30000 ? 2 : 4);
}

static esp_err_t display_inverted(fb_t *fb, epd_refresh_mode_t mode, bool owned,
                                  const unsigned *epoch)
{
    if (!fb_matches_current_panel(fb) || fb->width != 400 || fb->height != 300) {
        if (owned) fb_destroy(fb);
        return ESP_ERR_INVALID_SIZE;
    }
    /* Private buffers can be transformed in place. The borrowed API must
     * leave the caller's planes untouched, even when the driver fails. */
    fb_t view = *fb;
    fb_t *dst = owned ? fb : &view;
    uint8_t **planes[] = {&dst->black, &dst->red, &dst->yellow,
                          &dst->photo_gray16, &dst->photo_bwr, &dst->jd37_tone16};
    const uint8_t bpp[] = {1, 1, 1, 4, 4, 8};
    size_t storage = 0;
    for (unsigned i = 0; i < sizeof(bpp); ++i)
        if (*planes[i]) storage += (size_t)fb->plane_bytes * bpp[i];
    uint8_t *copy = NULL;
    if (!owned && storage) {
        copy = heap_caps_malloc(storage, MALLOC_CAP_8BIT);
        if (!copy) return ESP_ERR_NO_MEM;
    }
    size_t off = 0;
    for (unsigned i = 0; i < sizeof(bpp); ++i) {
        if (!*planes[i]) continue;
        size_t len = (size_t)fb->plane_bytes * bpp[i];
        if (!owned) {
            memcpy(copy + off, *planes[i], len);
            *planes[i] = copy + off;
            off += len;
        }
        rotate_plane_180(*planes[i], len, bpp[i]);
    }
    esp_err_t result = display_buffer_native(dst, mode, owned, epoch);
    free(copy);
    return result;
}
#endif

static esp_err_t display_buffer_common(fb_t *fb, epd_refresh_mode_t mode,
                                       bool destroy_fb, const unsigned *epoch)
{
#if EPD_HAS_ROTATION_42
    if (fb && epd_rotation() == 180)
        return display_inverted(fb, mode, destroy_fb, epoch);
#endif
    return display_buffer_native(fb, mode, destroy_fb, epoch);
}

static esp_err_t display_file_work(const char *path, epd_refresh_mode_t mode,
                                   const unsigned *epoch, epd_display_perf_t *perf)
{
    esp_err_t epd_err = ESP_OK;
    bool epd_locked = false;
    fb_t *fb = NULL;
    FILE *f = NULL;

    if (!path)
        return ESP_ERR_INVALID_ARG;
    if (!s_epd_mutex || !s_epd_ready)
        return ESP_ERR_INVALID_STATE;

    if (panel_is_e6_6c() || panel_is_ws426_bw() ||
        s_panel == EPD_PANEL_REF_UC8176_42_BW || panel_is_uc8253_37() ||
        panel_is_uc8179_75_bwr()) {
        int64_t t0 = esp_timer_get_time();
        fb = fb_create();
        if (!fb)
            return ESP_ERR_NO_MEM;
        esp_err_t err = fb_import(fb, path);
        if (err != ESP_OK) {
            fb_destroy(fb);
            fb = NULL;
            return err;
        }
        /* The consuming API releases fb even on failure. */
        err = display_buffer_work(fb, mode, true, epoch, perf);
        fb = NULL;
        ESP_LOGI(TAG, "framebuffer display from %s finished in %lld ms: %s",
                 path, (long long)((esp_timer_get_time() - t0) / 1000LL),
                 esp_err_to_name(err));
        return err;
    }

    int pb = epd_plane_bytes();
    f = fopen(path, "rb");
    if (!f) {
        ESP_LOGE(TAG, "open %s failed", path);
        return ESP_FAIL;
    }

    struct stat st;
    bool have_size = (stat(path, &st) == 0);
    if (have_size && st.st_size < pb) {
        ESP_LOGE(TAG, "file too small: %ld / %u", (long)st.st_size, (unsigned)pb);
        fclose(f);
        f = NULL;
        return ESP_ERR_INVALID_SIZE;
    }
    bool has_red_file = have_size && st.st_size >= (off_t)pb * 2;
    bool has_yellow_file = have_size && st.st_size >= (off_t)pb * 3;
    if (s_panel == EPD_PANEL_ED057TC1_BWY) {
        if (!have_size || st.st_size > (off_t)pb * 3 || st.st_size % pb) {
            fclose(f); return ESP_ERR_INVALID_SIZE;
        }
        has_yellow_file = st.st_size >= (off_t)pb * 2;
    }
    bool has_blue_file = have_size && st.st_size >= (off_t)pb * 4;
    bool has_green_file = have_size && st.st_size >= (off_t)pb * 5;
    if (epd_has_red() && !has_red_file)
        ESP_LOGW(TAG, "red plane missing, zero fill");
    if (epd_has_yellow() && !has_yellow_file)
        ESP_LOGW(TAG, "yellow plane missing, zero fill");

    display_perf_lock(perf);
    epd_locked = true;
    if (epoch && !display_policy_epoch_is_current(*epoch)) {
        fclose(f);
        display_perf_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    if (pb != epd_plane_bytes()) {
        ESP_LOGE(TAG, "file/panel mismatch: file plane=%d current=%d",
                 pb, epd_plane_bytes());
        display_perf_unlock();
        epd_locked = false;
        fclose(f);
        f = NULL;
        return ESP_ERR_INVALID_SIZE;
    }

    ac073_diag_begin();
    jd37_forget_clock();
    bool force_full = consume_force_full_refresh_request();
    const char *fallback_reason = NULL;
    epd_refresh_mode_t actual = resolve_refresh_mode(mode, force_full, NULL,
                                                     &fallback_reason);
    if (actual != EPD_REFRESH_FULL) {
        actual = EPD_REFRESH_FULL;
        fallback_reason = "streaming-file-full-only";
    }
    ESP_LOGI(TAG, "refresh plan: panel=%s requested=%s actual=%s fallback=%s caps=0x%02X",
             panel_desc()->name, epd_refresh_mode_name(mode),
             epd_refresh_mode_name(actual),
             fallback_reason ? fallback_reason : "none",
             (unsigned)epd_refresh_capabilities());

    if (force_full)
        prepare_for_forced_full_refresh();
    EPD_TRY(condition_content_locked(mode,epoch));
    EPD_TRY(panel_ensure_ready());
    esp_err_t ret;
    EPD_TRY(ret = panel_write_bw_red_file(f, pb, has_red_file, has_yellow_file,
                                            has_blue_file, has_green_file));
    if (ret == ESP_OK)
        power_mgr_note_epd_refresh_complete();
    perf->refreshed = ret == ESP_OK;
    display_perf_unlock();
    epd_locked = false;
    fclose(f);
    f = NULL;
    if (ret != ESP_OK)
        return ret;

    ESP_LOGI(TAG, "display from %s", path);
    return ESP_OK;

epd_fail:
    fb_destroy(fb);
    if (f) fclose(f);
    epd_failure(epd_err);
    if (epd_locked) ac073_diag_finish(epd_err);
    if (epd_locked) display_perf_unlock();
    return epd_err;
}


static esp_err_t display_file_common(const char *path, epd_refresh_mode_t mode,
                                     const unsigned *epoch)
{
#if EPD_HAS_ROTATION_42
    if (epd_rotation() == 180) {
        if (!path) return ESP_ERR_INVALID_ARG;
        if (!s_epd_mutex || !s_epd_ready) return ESP_ERR_INVALID_STATE;
        fb_t *fb = fb_create();
        if (!fb) return ESP_ERR_NO_MEM;
        esp_err_t err = fb_import(fb, path);
        if (err != ESP_OK) { fb_destroy(fb); return err; }
        return display_buffer_common(fb, mode, true, epoch);
    }
#endif
    epd_display_perf_t perf = {.started_us = esp_timer_get_time()};
    esp_err_t result = display_file_work(path, mode, epoch, &perf);
    display_perf_log(&perf, "file", mode, result);
    return result;
}


esp_err_t epd_display_from_file(const char *path)
{
    return epd_display_from_file_mode(path, EPD_REFRESH_FULL);
}


esp_err_t epd_display_from_file_mode(const char *path, epd_refresh_mode_t mode)
{
    return display_file_common(path, mode, NULL);
}


esp_err_t epd_display_from_file_mode_epoch(const char *path, epd_refresh_mode_t mode,
                                         unsigned epoch)
{
    unsigned previous = s_busy_request_epoch;
    s_busy_request_epoch = epoch;
    esp_err_t result = display_file_common(path, mode, &epoch);
    s_busy_request_epoch = previous;
    return result;
}


esp_err_t epd_display_from_buffer_mode(const fb_t *fb, epd_refresh_mode_t mode)
{
    return display_buffer_common((fb_t *)fb, mode, false, NULL);
}


esp_err_t epd_display_from_buffer(const fb_t *fb)
{
    return epd_display_from_buffer_mode(fb, EPD_REFRESH_FULL);
}


esp_err_t epd_display_fb_free_mode(fb_t *fb, epd_refresh_mode_t mode)
{
    return display_buffer_common(fb, mode, true, NULL);
}


esp_err_t epd_display_fb_free_mode_epoch(fb_t *fb, epd_refresh_mode_t mode,
                                       unsigned epoch)
{
    unsigned previous = s_busy_request_epoch;
    s_busy_request_epoch = epoch;
    esp_err_t result = display_buffer_common(fb, mode, true, &epoch);
    s_busy_request_epoch = previous;
    return result;
}


esp_err_t epd_display_fb_free(fb_t *fb)
{
    return epd_display_fb_free_mode(fb, EPD_REFRESH_FULL);
}
