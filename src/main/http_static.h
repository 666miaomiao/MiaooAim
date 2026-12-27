#pragma once

#include <stdint.h>
#include "esp_http_server.h"

/* Serve immutable resources with representation-specific validators. Generated
 * asset spans address gzip payloads. Other spans contain identity bytes.
 * The caller owns the stored data for the duration of the response. */
esp_err_t http_static_send(httpd_req_t *req, const uint8_t *stored_start,
                           const uint8_t *stored_end, const char *mime,
                           const char *cache_policy);
