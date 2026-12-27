#include "nvs_utils.h"

#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "nvs_util";

static SemaphoreHandle_t s_lock;

esp_err_t nvs_config_lock(void)
{
    if (!s_lock) return ESP_ERR_INVALID_STATE;
    return xSemaphoreTake(s_lock, portMAX_DELAY) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

void nvs_config_unlock(void)
{
    xSemaphoreGive(s_lock);
}

esp_err_t nvs_record_load(const char *ns, const char *key, void *out, size_t size)
{
    if (!ns || !key || !out || !size) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open(ns, NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    size_t length = 0;
    err = nvs_get_blob(h, key, NULL, &length);
    if (err == ESP_OK && length != size) err = ESP_ERR_INVALID_SIZE;
    /* A failed read must not partially overwrite the caller's defaults. */
    void *record = err == ESP_OK ? malloc(size) : NULL;
    if (err == ESP_OK && !record) err = ESP_ERR_NO_MEM;
    if (err == ESP_OK) err = nvs_get_blob(h, key, record, &length);
    if (err == ESP_OK && length != size) err = ESP_ERR_INVALID_SIZE;
    if (err == ESP_OK) memcpy(out, record, size);
    free(record);
    nvs_close(h);
    return err;
}

esp_err_t nvs_record_save(const char *ns, const char *key, const void *config, size_t size)
{
    if (!ns || !key || !config || !size) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open(ns, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, key, config, size);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t nvs_config_load(const char *ns, void *out, size_t size)
{
    return nvs_record_load(ns, "config_v1", out, size);
}

esp_err_t nvs_config_save(const char *ns, const void *config, size_t size)
{
    return nvs_record_save(ns, "config_v1", config, size);
}

esp_err_t nvs_utils_init(void)
{
    if (s_lock) return ESP_OK;
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "NVS config mutex ready; writes commit synchronously");
    return ESP_OK;
}

esp_err_t nvs_throttled_commit(nvs_handle_t handle)
{
    /* Compatibility entry: a caller-owned handle may be closed immediately.
     * Deferring it would retain an invalid handle and lose commit failures. */
    return nvs_commit(handle);
}

void nvs_flush_all(void)
{
    /* All writers commit before returning; there are no borrowed pending handles. */
}
