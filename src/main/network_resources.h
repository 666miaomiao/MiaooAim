#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

/* HTTPD uses three additional sockets internally. Reserve space for outbound
 * HTTPS and network services instead of letting browser keep-alives fill lwIP. */
#define MSP_HTTP_MAX_OPEN_SOCKETS 7
#define MSP_HTTP_INTERNAL_SOCKETS 3
#define MSP_NON_HTTP_SOCKET_RESERVE 8

typedef struct {
    bool initialized;
    unsigned socket_limit;
    uint32_t psram_allocations;
    uint32_t internal_fallbacks;
    uint32_t allocation_failures;
} network_resource_stats_t;

/* Call at app_main entry, before Wi-Fi, TLS clients, or their worker tasks. */
esp_err_t network_resources_init(void);
network_resource_stats_t network_resources_stats(void);
