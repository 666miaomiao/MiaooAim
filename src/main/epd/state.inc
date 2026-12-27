/* Private EPD implementation: state. Single translation unit; preserve model-specific sequences. */
typedef struct {
    int64_t started_us;
    int64_t lock_wait_us;
    int64_t spi_tx_us;
    int64_t ready_incl_probe_us;
    size_t spi_tx_bytes;
    unsigned spi_tx_calls;
    unsigned ready_calls;
    epd_panel_t panel;
    bool locked;
    bool refreshed;
} epd_display_perf_t;

/* Runtime installs a request-local sample only while holding s_epd_mutex.
 * Initialization and test-pattern operations outside a display own no sample. */
static epd_display_perf_t *s_display_perf;
/* Owned 4-bpp baseline for the clock, always accessed under the EPD mutex. */
static uint8_t *s_id26_clock_gray;

static void forget_id26_clock(void)
{
    free(s_id26_clock_gray);
    s_id26_clock_gray = NULL;
}

/* Packed 2bpp clock base, PSRAM-only, valid until another DRF. */
static struct {
    uint8_t *pixels;
    unsigned y, count;
    bool valid;
} s_jd37_clock;

static void jd37_forget_clock(void)
{
    if (!s_jd37_clock.pixels) return;
    free(s_jd37_clock.pixels);
    memset(&s_jd37_clock, 0, sizeof(s_jd37_clock));
}

static void previous_bw_invalidate(void)
{
    jd37_forget_clock();
    forget_id26_clock();
    s_previous_bw_valid = false;
    s_miaoyue_ssd1677_baseline_valid = false;
    s_ws426_partial_active = false;
    s_ws426_partial_count = 0;
    s_experimental_refresh_count = 0;
    s_uc8179_partial_refresh_count = 0;
    s_uc8253_partial_refresh_count = 0;
    s_uc8179_red_signature_valid = false;
}


/* All callers hold the display mutex. No bus traffic is safe after an error. */
static esp_err_t epd_failure(esp_err_t err)
{
    if (err != ESP_OK) {
        previous_bw_invalidate();
        s_panel_seq_done = false;
        atomic_store(&s_force_full_refresh_next, true);
    }
    return err;
}
static void previous_bw_release(void)
{
    free(s_previous_bw);
    s_previous_bw = NULL;
    s_previous_bw_bytes = 0;
    s_previous_bw_panel = EPD_PANEL_COUNT;
    previous_bw_invalidate();
}


static bool previous_bw_store(const uint8_t *data, int bytes)
{
    forget_id26_clock();
    if (!data || bytes <= 0)
        return false;

    if (!s_previous_bw || s_previous_bw_bytes != bytes ||
        s_previous_bw_panel != s_panel) {
        previous_bw_release();
        s_previous_bw = heap_caps_malloc((size_t)bytes,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_previous_bw)
            s_previous_bw = heap_caps_malloc((size_t)bytes, MALLOC_CAP_8BIT);
        if (!s_previous_bw) {
            ESP_LOGW(TAG, "previous-frame cache allocation failed: %d bytes", bytes);
            return false;
        }
        s_previous_bw_bytes = bytes;
        s_previous_bw_panel = s_panel;
    }

    memcpy(s_previous_bw, data, (size_t)bytes);
    s_previous_bw_valid = true;
    return true;
}


static bool previous_bw_fill(uint8_t value, int bytes)
{
    forget_id26_clock();
    if (bytes <= 0)
        return false;

    if (!s_previous_bw || s_previous_bw_bytes != bytes ||
        s_previous_bw_panel != s_panel) {
        previous_bw_release();
        s_previous_bw = heap_caps_malloc((size_t)bytes,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_previous_bw)
            s_previous_bw = heap_caps_malloc((size_t)bytes, MALLOC_CAP_8BIT);
        if (!s_previous_bw) {
            ESP_LOGW(TAG, "previous-frame cache allocation failed: %d bytes", bytes);
            return false;
        }
        s_previous_bw_bytes = bytes;
        s_previous_bw_panel = s_panel;
    }

    memset(s_previous_bw, value, (size_t)bytes);
    s_previous_bw_valid = true;
    return true;
}


static bool previous_bw_matches_current_panel(void)
{
    return s_previous_bw_valid && s_previous_bw &&
           s_previous_bw_panel == s_panel &&
           s_previous_bw_bytes == epd_plane_bytes();
}


static uint64_t plane_signature(const uint8_t *data, int bytes, uint8_t fill)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (int i = 0; i < bytes; i++) {
        hash ^= data ? data[i] : fill;
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}
