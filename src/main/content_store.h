#pragma once
#include "cJSON.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>

typedef enum { CONTENT_TODO, CONTENT_COUNTDOWN, CONTENT_DOMAIN_COUNT } content_domain_t;
#define CONTENT_ERR_CONFLICT ((esp_err_t)0x7801)
#define CONTENT_ERR_REVISION_REQUIRED ((esp_err_t)0x7802)
#define CONTENT_ERR_NOT_FOUND ((esp_err_t)0x7803)
#define CONTENT_ERR_STORAGE_UNCERTAIN ((esp_err_t)0x7804)
#define CONTENT_RESULT_LIMIT 8192

/* Versioned records are authoritative. Only a missing record permits migration. */
esp_err_t content_store_init(content_domain_t domain);
esp_err_t content_store_config(content_domain_t domain, void *out, size_t size);
esp_err_t content_store_snapshot(content_domain_t domain, cJSON **out);
/* Web replacement requires revision and IDs for all existing rows. */
esp_err_t content_store_replace(content_domain_t domain, const cJSON *input,
                                cJSON **out, const char **error_code);
const char *content_domain_name(content_domain_t domain);
