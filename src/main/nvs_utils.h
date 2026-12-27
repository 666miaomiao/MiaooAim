#pragma once

#include "nvs.h"

/**
 * Configuration persistence is synchronous. Serialize save/publication with
 * nvs_config_lock(), and avoid unnecessary writes at the configuration owner.
 * Call nvs_utils_init() once at startup.
 */

#define NVS_THROTTLE_MS 5000

esp_err_t nvs_utils_init(void);

/**
 * Legacy compatibility wrapper for nvs_commit(). Commits synchronously and
 * propagates failures; the caller may immediately close its handle.
 */
esp_err_t nvs_throttled_commit(nvs_handle_t handle);

/**
 * Legacy sleep hook. No deferred commits or borrowed handles remain.
 */
void nvs_flush_all(void);

/* Serialize config persistence AND publication; never hold a portMUX over flash. */
esp_err_t nvs_config_lock(void);
void nvs_config_unlock(void);
/* config_v1 is a single, complete record. Only NOT_FOUND permits legacy reads. */
esp_err_t nvs_config_load(const char *ns, void *out, size_t size);
esp_err_t nvs_config_save(const char *ns, const void *config, size_t size);
esp_err_t nvs_record_load(const char *ns, const char *key, void *out, size_t size);
esp_err_t nvs_record_save(const char *ns, const char *key, const void *record, size_t size);
