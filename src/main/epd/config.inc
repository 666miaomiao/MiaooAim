/* Private EPD implementation: config. Single translation unit; preserve model-specific sequences. */
typedef struct {
    uint8_t version, panel, busy_idle, ac073_driver, ac057_driver;
    uint8_t reserved[3];
} epd_config_record_t;
static _Atomic esp_err_t s_panel_config_error;
#if EPD_HAS_ROTATION_42
/* config_v1 stays eight bytes. The old firmware zero-initialized the reserved bytes. */
static _Atomic uint8_t s_upside_down, s_pending_inverted;
int epd_rotation(void)
{
    return epd_panel_supports_rotation(s_panel) && atomic_load(&s_upside_down) ? 180 : 0;
}
int epd_pending_rotation(void) { return 180 * atomic_load(&s_pending_inverted); }
#endif

static esp_err_t epd_read_config_record_checked(epd_config_record_t *out, bool *malformed)
{
    if (malformed) *malformed = false;
    nvs_handle_t h;
    esp_err_t err = nvs_open("epd", NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    size_t length = 0;
    err = nvs_get_blob(h, "config_v1", NULL, &length);
    if (err == ESP_OK && (length == 0 || length > sizeof(*out))) err = ESP_ERR_INVALID_SIZE;
    epd_config_record_t record = {0};
    if (err == ESP_OK) err = nvs_get_blob(h, "config_v1", &record, &length);
#if defined(MSP_EDITION_42) && MSP_EDITION_42
    /* Legacy scalar settings have no v1 record. An incompatible stored ID
     * must block display startup too, without writing a default over it. */
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        uint8_t id;
        esp_err_t old = nvs_get_u8(h, "panel", &id);
        if (old == ESP_OK && !panel_valid((epd_panel_t)id)) {
            err = ESP_ERR_INVALID_STATE;
            if (malformed) {
                /* Retain the unrelated driver choices on explicit recovery. */
                record.version = 1;
                record.panel = id;
                record.ac073_driver = AC073_DEFAULT_DRIVER;
                record.ac057_driver = AC057_WAVESHARE;
                esp_err_t a = nvs_get_u8(h, "ac073_driver", &record.ac073_driver);
                esp_err_t b = nvs_get_u8(h, "ac057_driver", &record.ac057_driver);
                if (a != ESP_OK && a != ESP_ERR_NVS_NOT_FOUND) err = a;
                else if (b != ESP_OK && b != ESP_ERR_NVS_NOT_FOUND) err = b;
                else {
                    if (record.ac073_driver < AC073_DRIVER_COUNT && record.ac057_driver < AC057_DRIVER_COUNT)
                        *out = record;
                    *malformed = true;
                }
            }
        } else if (old != ESP_OK && old != ESP_ERR_NVS_NOT_FOUND) err = old;
    }
#endif
    nvs_close(h);
    if (err != ESP_OK) return err;

    /* An explicit recovery can replace malformed v1 or a readable record
     * with a blank version byte. Preserve other versions and I/O failures. */
    if (record.version != 1) {
        if (malformed && (record.version == 0 || record.version == UINT8_MAX))
            *malformed = true;
        return ESP_ERR_INVALID_STATE;
    }
    if (length != sizeof(record) ||
        record.busy_idle > 1 || record.ac073_driver >= AC073_DRIVER_COUNT || record.ac057_driver >= AC057_DRIVER_COUNT) {
        if (malformed) *malformed = true;
        return length != sizeof(record) ? ESP_ERR_INVALID_SIZE : ESP_ERR_INVALID_STATE;
    }
    if (!panel_valid((epd_panel_t)record.panel)) {
        if (malformed) {
            *malformed = true;
            *out = record; /* Preserve valid driver preferences on re-selection. */
        }
        return ESP_ERR_INVALID_STATE;
    }
    *out = record;
    return ESP_OK;
}

static esp_err_t epd_read_config_record(epd_config_record_t *out)
{
    return epd_read_config_record_checked(out, NULL);
}

bool epd_panel_config_can_recover(void)
{
    epd_config_record_t unused;
    bool malformed;
    epd_read_config_record_checked(&unused, &malformed);
    return malformed;
}

bool epd_panel_config_boot_blocked(void)
{
    return atomic_load(&s_panel_config_error) != ESP_OK;
}

int epd_panel_config_busy_idle(epd_panel_t panel, int idle)
{
    panel = panel_normalize(panel);
    if ((idle == 0 || idle == 1) && epd_panel_has_full_color(panel))
        return epd_panel_default_busy_idle(panel);
    return idle;
}

static int ac057_driver_index(const char *id)
{
    if (id) for (int i=0; i<AC057_DRIVER_COUNT; ++i)
        if (!strcmp(id,ac057_driver_ids[i])) return i;
    return -1;
}


const char *epd_ac057_driver_id(void)
{
    return ac057_driver_ids[atomic_load(&s_ac057_driver)];
}


bool epd_ac057_driver_valid(const char *id)
{
    return ac057_driver_index(id) >= 0;
}


esp_err_t epd_get_saved_ac057_driver(const char **id)
{
    if (!id) return ESP_ERR_INVALID_ARG;
    epd_config_record_t record;
    esp_err_t record_err = epd_read_config_record(&record);
    if (record_err == ESP_OK) { *id = ac057_driver_ids[record.ac057_driver]; return ESP_OK; }
    if (record_err != ESP_ERR_NVS_NOT_FOUND) return record_err;
    uint8_t saved = AC057_WAVESHARE;
    nvs_handle_t h;
    esp_err_t err = nvs_open("epd", NVS_READONLY, &h);
    if (err == ESP_OK) {
        err = nvs_get_u8(h, "ac057_driver", &saved);
        nvs_close(h);
        if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return err;
        if (err == ESP_ERR_NVS_NOT_FOUND) saved = AC057_WAVESHARE;
    } else if (err != ESP_ERR_NVS_NOT_FOUND) return err;
    if (saved >= AC057_DRIVER_COUNT) saved = AC057_WAVESHARE;
    *id = ac057_driver_ids[saved];
    return ESP_OK;
}


static int ac073_driver_index(const char *id)
{
    if (id) for (int i = 0; i < AC073_DRIVER_COUNT; ++i)
        if (!strcmp(id, ac073_driver_ids[i])) return i;
    return -1;
}


const char *epd_ac073_driver_id(void)
{
    return ac073_driver_ids[atomic_load(&s_ac073_driver)];
}


bool epd_ac073_driver_experimental(void)
{
    return atomic_load(&s_ac073_driver) != AC073_WAVESHARE;
}


static bool ac073_qc_transport(void)
{
    return s_panel == EPD_PANEL_AC073TC1_7C && atomic_load(&s_ac073_driver) == AC073_QC;
}


const char *epd_ac073_transport_id(void)
{
    return ac073_qc_transport() ? "qc-byte-spi-v1" : "row-spi-2mhz-v1";
}


unsigned epd_ac073_spi_hz(void)
{
    return ac073_qc_transport() ? EPD_QC_SPI_HZ : EPD_SPI_HZ;
}


bool epd_ac073_driver_valid(const char *id)
{
    return ac073_driver_index(id) >= 0;
}


esp_err_t epd_get_saved_ac073_driver(const char **id)
{
    if (!id) return ESP_ERR_INVALID_ARG;
    epd_config_record_t record;
    esp_err_t record_err = epd_read_config_record(&record);
    if (record_err == ESP_OK) { *id = ac073_driver_ids[record.ac073_driver]; return ESP_OK; }
    if (record_err != ESP_ERR_NVS_NOT_FOUND) return record_err;
    uint8_t saved = AC073_DEFAULT_DRIVER;
    nvs_handle_t h;
    esp_err_t err = nvs_open("epd", NVS_READONLY, &h);
    if (err == ESP_OK) {
        err = nvs_get_u8(h, "ac073_driver", &saved);
        nvs_close(h);
        if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return err;
        if (err == ESP_ERR_NVS_NOT_FOUND) saved = AC073_DEFAULT_DRIVER;
    } else if (err != ESP_ERR_NVS_NOT_FOUND) return err;
    if (saved >= AC073_DRIVER_COUNT) saved = AC073_DEFAULT_DRIVER;
    *id = ac073_driver_ids[saved];
    return ESP_OK;
}


/* Caller owns the NVS config mutex; reads and commit form one transaction. */
static esp_err_t epd_store_config_record_unlocked(epd_panel_t panel, int busy_idle,
                                                   const char *driver, bool recover, int degrees)
{
    epd_config_record_t next = {.version=1, .panel=(uint8_t)panel,
        .busy_idle=(uint8_t)epd_panel_config_busy_idle(panel, busy_idle),
        .ac073_driver=AC073_DEFAULT_DRIVER, .ac057_driver=AC057_WAVESHARE};
    epd_config_record_t previous = {0};
    bool malformed;
    esp_err_t record_err = epd_read_config_record_checked(&previous, &malformed);
    if (recover) {
        if (!malformed)
            return record_err == ESP_OK || record_err == ESP_ERR_NVS_NOT_FOUND ? ESP_ERR_INVALID_STATE : record_err;
        next.ac073_driver = previous.version == 1 ? previous.ac073_driver : (uint8_t)atomic_load(&s_ac073_driver);
        next.ac057_driver = previous.version == 1 ? previous.ac057_driver : (uint8_t)atomic_load(&s_ac057_driver);
    } else if (record_err == ESP_OK) {
        next.ac073_driver = previous.ac073_driver;
        next.ac057_driver = previous.ac057_driver;
    } else if (record_err == ESP_ERR_NVS_NOT_FOUND) {
        const char *saved;
        esp_err_t err = epd_get_saved_ac073_driver(&saved);
        if (err != ESP_OK) return err;
        next.ac073_driver = (uint8_t)ac073_driver_index(saved);
        err = epd_get_saved_ac057_driver(&saved);
        if (err != ESP_OK) return err;
        next.ac057_driver = (uint8_t)ac057_driver_index(saved);
    } else return record_err;
    memcpy(next.reserved, previous.reserved, sizeof(next.reserved));
#if EPD_HAS_ROTATION_42
    if (degrees >= 0) next.reserved[0] = (uint8_t)(degrees == 180);
    if (!epd_panel_supports_rotation(panel) || next.reserved[0] > 1)
        next.reserved[0] = 0;
#else
    (void)degrees;
#endif
    if (driver) {
        if (panel == EPD_PANEL_AC057TC1_7C) next.ac057_driver = (uint8_t)ac057_driver_index(driver);
        else next.ac073_driver = (uint8_t)ac073_driver_index(driver);
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open("epd", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, "config_v1", &next, sizeof(next));
    if (err == ESP_OK) err = nvs_commit(h);
#if EPD_HAS_ROTATION_42
    if (err == ESP_OK) atomic_store(&s_pending_inverted, next.reserved[0]);
#endif
    nvs_close(h);
    return err;
}

static esp_err_t epd_write_config_record_unlocked(epd_panel_t panel, int busy_idle, const char *driver)
{
    return epd_store_config_record_unlocked(panel, busy_idle, driver, false, -1);
}

/* All EPD writers share this lock. Display users acquire display -> config;
 * staging and explicit recovery never acquire the display mutex. */
static esp_err_t epd_write_config_record(epd_panel_t panel, int busy_idle, const char *driver)
{
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    err = epd_write_config_record_unlocked(panel, busy_idle, driver);
    nvs_config_unlock();
    return err;
}

esp_err_t epd_save_panel_config(epd_panel_t panel, int busy_idle)
{
    return epd_save_panel_config_with_driver(panel, busy_idle, NULL);
}


esp_err_t epd_save_panel_config_with_driver(epd_panel_t panel, int busy_idle,
                                            const char *driver)
{
    panel = panel_normalize(panel);
    if (!panel_valid(panel) || (busy_idle != 0 && busy_idle != 1)) return ESP_ERR_INVALID_ARG;
    int selection = panel == EPD_PANEL_AC057TC1_7C ? ac057_driver_index(driver) : ac073_driver_index(driver);
    if (driver && ((!epd_panel_has_seven_color(panel)) || selection < 0)) return ESP_ERR_INVALID_ARG;
    if (s_epd_mutex && xSemaphoreTake(s_epd_mutex, 0) != pdTRUE) return ESP_ERR_INVALID_STATE;
    esp_err_t err = epd_stage_panel_config_with_driver(panel, busy_idle, driver);
    if (s_epd_mutex) xSemaphoreGive(s_epd_mutex);
    return err;
}

esp_err_t epd_stage_panel_config_with_driver(epd_panel_t panel, int busy_idle,
                                             const char *driver)
{
    panel = panel_normalize(panel);
    if (!panel_valid(panel))
        return ESP_ERR_INVALID_ARG;
    if (busy_idle != 0 && busy_idle != 1)
        return ESP_ERR_INVALID_ARG;
    int selection = panel == EPD_PANEL_AC057TC1_7C ? ac057_driver_index(driver) : ac073_driver_index(driver);
    if (driver && ((!epd_panel_has_seven_color(panel)) || selection < 0))
        return ESP_ERR_INVALID_ARG;
    esp_err_t e = epd_write_config_record(panel, busy_idle, driver);
    if (e == ESP_OK)
        ESP_LOGI(TAG, "Panel config saved for next boot: %s, busy_idle=%d, driver=%s",
                 s_specs[panel].name, epd_panel_config_busy_idle(panel, busy_idle), driver ? driver : "unchanged");
    return e;
}

esp_err_t epd_recover_panel_config_with_driver(epd_panel_t panel, int busy_idle, const char *driver)
{
    panel = panel_normalize(panel);
    if (!panel_valid(panel) || (busy_idle != 0 && busy_idle != 1)) return ESP_ERR_INVALID_ARG;
    if (driver && !(panel == EPD_PANEL_AC057TC1_7C ? epd_ac057_driver_valid(driver) :
                    panel == EPD_PANEL_AC073TC1_7C && epd_ac073_driver_valid(driver)))
        return ESP_ERR_INVALID_ARG;

    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    err = epd_store_config_record_unlocked(panel, busy_idle, driver, true, -1);
    nvs_config_unlock();
    return err;
}

#if EPD_HAS_ROTATION_42
esp_err_t epd_stage_panel_rotation(epd_panel_t panel, int idle, int degrees)
{
    panel = panel_normalize(panel);
    if (!panel_valid(panel) || !epd_panel_supports_rotation(panel) || (idle != 0 && idle != 1) ||
        (degrees != 0 && degrees != 180)) return ESP_ERR_INVALID_ARG;
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    err = epd_store_config_record_unlocked(panel, idle, NULL, false, degrees);
    nvs_config_unlock();
    return err;
}
#endif

bool epd_lock_for_config_restart(void)
{
    if (s_epd_mutex && xSemaphoreTake(s_epd_mutex, portMAX_DELAY) != pdTRUE) return false;
    /* Wait for both physical refresh and any pending commit. Retain both locks
     * until the caller immediately restarts, so no writer can race the reset. */
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) {
        if (s_epd_mutex) xSemaphoreGive(s_epd_mutex);
        ESP_LOGE(TAG, "Cannot lock panel config before restart: %s", esp_err_to_name(err));
        return false;
    }
    epd_panel_t pending_panel;
    int pending_busy;
    const char *pending_driver;
    err = epd_get_saved_panel_config(&pending_panel, &pending_busy);
    if (err == ESP_OK) err = pending_panel == EPD_PANEL_AC057TC1_7C
        ? epd_get_saved_ac057_driver(&pending_driver) : epd_get_saved_ac073_driver(&pending_driver);
    bool needed = err == ESP_OK &&
        (
#if EPD_HAS_ROTATION_42
         epd_rotation() != epd_pending_rotation() ||
#endif
         epd_panel_config_boot_blocked() || pending_panel != s_panel || pending_busy != busy_idle_effective() ||
         (pending_panel == EPD_PANEL_AC073TC1_7C && strcmp(pending_driver, epd_ac073_driver_id())) ||
         (pending_panel == EPD_PANEL_AC057TC1_7C && strcmp(pending_driver, epd_ac057_driver_id())));
    if (!needed) {
        nvs_config_unlock();
        if (s_epd_mutex) xSemaphoreGive(s_epd_mutex);
        if (err != ESP_OK) ESP_LOGE(TAG, "Cannot recheck panel config before restart: %s", esp_err_to_name(err));
        return false;
    }
    s_epd_ready = false;
    return true;
}


esp_err_t epd_get_saved_panel_config(epd_panel_t *panel, int *busy_idle)
{
    if (!panel && !busy_idle)
        return ESP_ERR_INVALID_ARG;

    epd_config_record_t record;
    esp_err_t record_err = epd_read_config_record(&record);
    if (record_err == ESP_OK) {
        if (panel) *panel = panel_normalize((epd_panel_t)record.panel);
        if (busy_idle) *busy_idle = epd_panel_config_busy_idle((epd_panel_t)record.panel, record.busy_idle);
        return ESP_OK;
    }
    if (record_err != ESP_ERR_NVS_NOT_FOUND) return record_err;

    epd_panel_t saved_panel = s_panel;
    int saved_busy = busy_idle_effective();

    nvs_handle_t h;
    esp_err_t e = nvs_open("epd", NVS_READONLY, &h);
    if (e == ESP_OK) {
        uint8_t v;
        e = nvs_get_u8(h, "panel", &v);
        if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND) { nvs_close(h); return e; }
        if (e == ESP_OK && panel_valid((epd_panel_t)v)) {
            saved_panel = panel_normalize((epd_panel_t)v);
            saved_busy = s_specs[saved_panel].default_busy_idle;
        }
        uint8_t bi;
        e = nvs_get_u8(h, "busy_idle", &bi);
        if (e != ESP_OK && e != ESP_ERR_NVS_NOT_FOUND) { nvs_close(h); return e; }
        if (e == ESP_OK && bi <= 1)
            saved_busy = (int)bi;
        nvs_close(h);
    } else if (e != ESP_ERR_NVS_NOT_FOUND) {
        return e;
    }

    if (panel)
        *panel = saved_panel;
    if (busy_idle)
        *busy_idle = epd_panel_config_busy_idle(saved_panel, saved_busy);
    return ESP_OK;
}


esp_err_t epd_set_busy_idle(int level)
{
    if (level != 0 && level != 1)
        return ESP_ERR_INVALID_ARG;

    esp_err_t e = epd_save_panel_config(s_panel, level);
    if (e == ESP_OK) {
        s_busy_idle_level = epd_panel_config_busy_idle(s_panel, level);
        ESP_LOGI(TAG, "busy_idle -> %d (0=idle low, 1=idle high)", s_busy_idle_level);
    }
    return e;
}


static void nvs_load_panel_record(void)
{
    epd_config_record_t record;
    esp_err_t record_err = epd_read_config_record(&record);
    s_panel_config_error = record_err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : record_err;
#if EPD_HAS_ROTATION_42
    uint8_t inverted = record_err == ESP_OK && record.reserved[0] == 1 &&
                       epd_panel_supports_rotation((epd_panel_t)record.panel);
    atomic_store(&s_upside_down, inverted);
    atomic_store(&s_pending_inverted, inverted);
#endif
    if (record_err == ESP_OK) {
        s_panel = panel_normalize((epd_panel_t)record.panel);
        s_busy_idle_level = epd_panel_config_busy_idle(s_panel, record.busy_idle);
        atomic_store(&s_ac073_driver, record.ac073_driver);
        atomic_store(&s_ac057_driver, record.ac057_driver);
        return;
    }
    if (s_panel_config_error != ESP_OK) {
        epd_panel_t fallback = (epd_panel_t)CONFIG_MIAOOAIM_DEFAULT_PANEL_ID;
        s_panel = panel_valid(fallback) ? panel_normalize(fallback) : EPD_PANEL_42_BWR;
        s_busy_idle_level = CONFIG_MIAOOAIM_DEFAULT_BUSY_IDLE;
        atomic_store(&s_ac073_driver, AC073_DEFAULT_DRIVER);
        atomic_store(&s_ac057_driver, AC057_WAVESHARE);
        ESP_LOGE(TAG, "Screen config unreadable; display initialization blocked until config is recovered");
        return;
    }
    const char *driver = ac073_driver_ids[AC073_DEFAULT_DRIVER];
    esp_err_t driver_err = epd_get_saved_ac073_driver(&driver);
    if (driver_err != ESP_OK)
        ESP_LOGW(TAG, "Cannot read saved AC073 driver: %s; using build default", esp_err_to_name(driver_err));
    atomic_store(&s_ac073_driver, ac073_driver_index(driver));
    epd_panel_t default_panel = (epd_panel_t)CONFIG_MIAOOAIM_DEFAULT_PANEL_ID;
    s_panel = panel_valid(default_panel) ? panel_normalize(default_panel) : EPD_PANEL_42_BWR;
    s_busy_idle_level = CONFIG_MIAOOAIM_DEFAULT_BUSY_IDLE;
    if (s_busy_idle_level != 0 && s_busy_idle_level != 1)
        s_busy_idle_level = -1;
    nvs_handle_t h;
    if (nvs_open("epd", NVS_READONLY, &h) == ESP_OK) {
        uint8_t v;
        if (nvs_get_u8(h, "panel", &v) == ESP_OK) {
            if (panel_valid((epd_panel_t)v)) {
                s_panel = panel_normalize((epd_panel_t)v);
                s_busy_idle_level = -1;
            } else {
                ESP_LOGW(TAG, "Saved panel id %u is no longer supported; using default panel", (unsigned)v);
            }
        }
        uint8_t bi;
        if (nvs_get_u8(h, "busy_idle", &bi) == ESP_OK && bi <= 1)
            s_busy_idle_level = (int)bi;
        nvs_close(h);
    }
    if (s_panel == EPD_PANEL_AC057TC1_7C) {
        const char *ac057 = ac057_driver_ids[AC057_WAVESHARE];
        esp_err_t err = epd_get_saved_ac057_driver(&ac057);
        if (err != ESP_OK)
            ESP_LOGW(TAG, "Cannot read saved AC057 driver: %s; using baseline", esp_err_to_name(err));
        atomic_store(&s_ac057_driver, ac057_driver_index(ac057));
    }
}


/* Independent preference. Never rewrite the selected panel, polarity or
 * driver when changing refresh policy. Missing/invalid keys default off. */
static _Atomic bool s_jd37_smart;

bool epd_jd37_smart_enabled(void)
{
    return panel_is_jd79668_42() && atomic_load(&s_jd37_smart);
}

static void nvs_load_panel(void)
{
    nvs_load_panel_record();
    uint8_t saved = 0;
    nvs_handle_t h;
    if (panel_is_jd79668_42() && !epd_panel_config_boot_blocked() &&
        nvs_open("epd", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, "jd37_smart", &saved) != ESP_OK) saved = 0;
        nvs_close(h);
    }
    atomic_store(&s_jd37_smart, saved == 1);
}

esp_err_t epd_set_jd37_smart(bool enabled)
{
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    epd_panel_t pending;
    int idle;
    if (epd_panel_config_boot_blocked() || !epd_supports_jd37_tone16(s_panel)) {
        err = ESP_ERR_NOT_SUPPORTED;
        goto done;
    }
    err = epd_get_saved_panel_config(&pending, &idle);
    if (err != ESP_OK) goto done;
    if (pending != s_panel || idle != busy_idle_effective()) {
        err = ESP_ERR_INVALID_STATE;
        goto done;
    }
    if (enabled == atomic_load(&s_jd37_smart)) goto done;
    nvs_handle_t h;
    err = nvs_open("epd", NVS_READWRITE, &h);
    if (err != ESP_OK) goto done;
    err = nvs_set_u8(h, "jd37_smart", enabled ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) {
        atomic_store(&s_jd37_smart, enabled);
        epd_request_full_refresh_next();
    }
done:
    nvs_config_unlock();
    return err;
}

/* Startup may overlap a web save. Only migrate the configuration that produced
 * the running startup snapshot; a newly staged panel/polarity remains pending. */
static esp_err_t epd_persist_busy_migration(int level)
{
    const epd_panel_t starting_panel = s_panel;
    const int starting_busy = busy_idle_effective();
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    epd_panel_t pending_panel;
    int pending_busy;
    err = epd_get_saved_panel_config(&pending_panel, &pending_busy);
    if (err == ESP_OK && pending_panel == starting_panel && pending_busy == starting_busy) {
        err = epd_write_config_record_unlocked(starting_panel, level, NULL);
    } else if (err == ESP_OK) {
        ESP_LOGI(TAG, "Startup BUSY migration preserves newer pending configuration");
    }
    nvs_config_unlock();
    return err;
}

static void epd_migrate_busy_idle(int level)
{
    bool locked = !s_epd_mutex || xSemaphoreTake(s_epd_mutex, 0) == pdTRUE;
    esp_err_t err = locked ? epd_persist_busy_migration(level) : ESP_ERR_INVALID_STATE;
    if (locked && s_epd_mutex) xSemaphoreGive(s_epd_mutex);
    /* Preserve the established required startup polarity even if persistence
     * fails or the user has already saved a different next-boot choice. */
    s_busy_idle_level = level;
    if (err != ESP_OK)
        ESP_LOGW(TAG, "Using required BUSY polarity; migration was not persisted: %s", esp_err_to_name(err));
}

static void epd_migrate_busy_idle_locked(int level)
{
    esp_err_t err = epd_persist_busy_migration(level);
    s_busy_idle_level = level;
    if (err != ESP_OK) ESP_LOGW(TAG, "Required BUSY polarity applied; persistence failed: %s", esp_err_to_name(err));
}

void epd_load_panel_from_nvs(void)
{
    nvs_load_panel();
    if (s_panel_config_error != ESP_OK) return;
    if (s_panel == EPD_PANEL_REF_JD79665_75_BWRY && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "JD79665 reference flow uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle(1);
    }
    if (panel_is_jd79668_42() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "JD79668 4.2 datasheet uses BUSY_N idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle(1);
    }
    if (s_panel == EPD_PANEL_REF_SSD2677_97_BWRY && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "SSD2677 9.7 reference flow uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle(1);
    }
    if (panel_is_uc8253_37() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "GDEY037T03 UC8253 uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle(1);
    }
    if (panel_is_uc8179_75_bwr() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "GDEY075Z08 UC8179 uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle(1);
    }
    if (panel_is_gd7965_uc8179_75_bw() && busy_idle_effective() == 0) {
        ESP_LOGW(TAG, "GD7965/UC8179 7.5 BW candidate uses BUSY idle-high; migrating busy_idle -> 1");
        epd_migrate_busy_idle(1);
    }
    if (panel_is_ws426_bw() && busy_idle_effective() != 0) {
        ESP_LOGW(TAG, "P426010 4.26 BW uses BUSY idle-low; restoring busy_idle -> 0");
        epd_migrate_busy_idle(0);
    }
    /* ID47/50 defaults are adapter-specific. Keep explicit saved polarity;
     * missing settings already use the established defaults in nvs_load. */
    if (s_panel == EPD_PANEL_REF_UC8159_75_LOW_BW && busy_idle_effective() != 0) {
        ESP_LOGW(TAG, "UC8159 7.5 low-resolution BW hardware uses BUSY idle-low; restoring busy_idle -> 0");
        epd_migrate_busy_idle(0);
    }
    if (s_panel == EPD_PANEL_42_BWR && busy_idle_effective() == 1) {
        ESP_LOGW(TAG, "4.2 SSD1619 init needs BUSY idle-low on this board; migrating busy_idle -> 0");
        epd_migrate_busy_idle(0);
    }
}
