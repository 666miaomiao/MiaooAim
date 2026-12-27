#include "cpu_freq_config.h"

#include <stdbool.h>
#include <stdint.h>
#include "esp_clk_tree.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "nvs_utils.h"

#define CPU_NVS_NS "system"
#define CPU_NVS_KEY "cpu_mhz_v1"
#define CPU_DEFAULT_MHZ 160

static const char *TAG = "cpu_freq";

static bool valid_mhz(int mhz)
{
    return mhz == 80 || mhz == 160 || mhz == 240;
}

static esp_err_t saved_mhz(int *mhz)
{
    uint8_t saved = 0;
    esp_err_t err = nvs_record_load(CPU_NVS_NS, CPU_NVS_KEY, &saved, sizeof(saved));
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        *mhz = CPU_DEFAULT_MHZ;
        return ESP_OK;
    }
    if (err == ESP_ERR_INVALID_SIZE || err == ESP_ERR_NVS_INVALID_LENGTH ||
        err == ESP_ERR_NVS_TYPE_MISMATCH ||
        (err == ESP_OK && !valid_mhz(saved))) {
        ESP_LOGW(TAG, "Invalid saved CPU frequency, using %d MHz", CPU_DEFAULT_MHZ);
        *mhz = CPU_DEFAULT_MHZ;
        return ESP_OK;
    }
    if (err == ESP_OK) *mhz = saved;
    return err;
}

static esp_err_t active_mhz(int *mhz)
{
    uint32_t hz = 0;
    esp_err_t err = esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_CPU, ESP_CLK_TREE_SRC_FREQ_PRECISION_EXACT, &hz);
    if (err != ESP_OK) return err;
    if (hz % 1000000u != 0 || !valid_mhz((int)(hz / 1000000u))) return ESP_ERR_INVALID_STATE;
    *mhz = (int)(hz / 1000000u);
    return ESP_OK;
}

static esp_err_t apply_mhz(int mhz)
{
    const esp_pm_config_t cfg = {.max_freq_mhz = mhz, .min_freq_mhz = mhz, .light_sleep_enable = false};
    esp_err_t err = esp_pm_configure(&cfg);
    if (err != ESP_OK) return err;
    int actual = 0;
    err = active_mhz(&actual);
    return err == ESP_OK && actual != mhz ? ESP_ERR_INVALID_STATE : err;
}

esp_err_t cpu_freq_init(void)
{
    // Load before network/display tasks start, as on each wake from deep sleep.
    int mhz = CPU_DEFAULT_MHZ;
    esp_err_t load_err = saved_mhz(&mhz);
    esp_err_t err = apply_mhz(mhz);
    if (err != ESP_OK && mhz != CPU_DEFAULT_MHZ) {
        ESP_LOGW(TAG, "Cannot apply saved %d MHz: %s", mhz, esp_err_to_name(err));
        err = apply_mhz(CPU_DEFAULT_MHZ);
    } else if (err == ESP_OK) {
        ESP_LOGI(TAG, "CPU running at %d MHz", mhz);
    }
    return err == ESP_OK ? load_err : err;
}

esp_err_t cpu_freq_get(cpu_freq_state_t *state)
{
    if (!state) return ESP_ERR_INVALID_ARG;
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;
    err = saved_mhz(&state->saved_mhz);
    if (err == ESP_OK) err = active_mhz(&state->active_mhz);
    nvs_config_unlock();
    return err;
}

esp_err_t cpu_freq_set(int mhz, cpu_freq_state_t *state)
{
    if (!state || !valid_mhz(mhz)) return ESP_ERR_INVALID_ARG;
    esp_err_t err = nvs_config_lock();
    if (err != ESP_OK) return err;

    int previous_active = 0, previous_saved = 0;
    err = saved_mhz(&previous_saved);
    if (err == ESP_OK) err = active_mhz(&previous_active);
    if (err == ESP_OK) {
        const bool change = mhz != previous_active;
        if (change) err = apply_mhz(mhz);
        if (err == ESP_OK && mhz != previous_saved) {
            const uint8_t value = (uint8_t)mhz;
            err = nvs_record_save(CPU_NVS_NS, CPU_NVS_KEY, &value, sizeof(value));
        }
        if (err == ESP_OK) {
            *state = (cpu_freq_state_t){.active_mhz = mhz, .saved_mhz = mhz};
            if (change) ESP_LOGI(TAG, "CPU running at %d MHz", mhz);
        } else if (change) {
            esp_err_t rollback = apply_mhz(previous_active);
            if (rollback != ESP_OK)
                ESP_LOGE(TAG, "CPU frequency rollback failed: %s", esp_err_to_name(rollback));
        }
    }
    nvs_config_unlock();
    return err;
}
