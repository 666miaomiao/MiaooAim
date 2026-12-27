#include "network_resources.h"
#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "mbedtls/platform.h"
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#if !defined(CONFIG_MBEDTLS_CUSTOM_MEM_ALLOC) || !CONFIG_MBEDTLS_CUSTOM_MEM_ALLOC
#error "MSP requires CONFIG_MBEDTLS_CUSTOM_MEM_ALLOC for its bounded TLS allocation policy"
#endif
_Static_assert(CONFIG_LWIP_MAX_SOCKETS >= MSP_HTTP_MAX_OPEN_SOCKETS +
               MSP_HTTP_INTERNAL_SOCKETS + MSP_NON_HTTP_SOCKET_RESERVE,
               "lwIP socket budget must leave capacity for outbound connections");

static atomic_bool s_initialized;
static atomic_uint s_psram_allocations, s_internal_fallbacks, s_allocation_failures;

static void *tls_calloc(size_t count, size_t size)
{
    if (!count || !size) return NULL;
    if (count > SIZE_MAX / size) {
        atomic_fetch_add(&s_allocation_failures, 1);
        return NULL;
    }
    void *memory = heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory) {
        atomic_fetch_add(&s_psram_allocations, 1);
        return memory;
    }
    /* Keep small/no-PSRAM boards usable; never return uninitialized memory. */
    memory = heap_caps_calloc(count, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (memory) atomic_fetch_add(&s_internal_fallbacks, 1);
    else atomic_fetch_add(&s_allocation_failures, 1);
    return memory;
}

static void tls_free(void *memory)
{
    /* Compatible with both capability heaps and earlier libc allocations. */
    heap_caps_free(memory);
}

esp_err_t network_resources_init(void)
{
    if (atomic_load(&s_initialized)) return ESP_OK;
    if (mbedtls_platform_set_calloc_free(tls_calloc, tls_free) != 0) return ESP_FAIL;
    atomic_store(&s_initialized, true);
    ESP_LOGI("network_resources", "TLS memory: PSRAM preferred, internal fallback; sockets=%u, HTTP clients=%u, non-HTTP budget=%u",
             (unsigned)CONFIG_LWIP_MAX_SOCKETS, (unsigned)MSP_HTTP_MAX_OPEN_SOCKETS,
             (unsigned)(CONFIG_LWIP_MAX_SOCKETS - MSP_HTTP_MAX_OPEN_SOCKETS - MSP_HTTP_INTERNAL_SOCKETS));
    return ESP_OK;
}

network_resource_stats_t network_resources_stats(void)
{
    return (network_resource_stats_t){
        .initialized = atomic_load(&s_initialized),
        .socket_limit = CONFIG_LWIP_MAX_SOCKETS,
        .psram_allocations = atomic_load(&s_psram_allocations),
        .internal_fallbacks = atomic_load(&s_internal_fallbacks),
        .allocation_failures = atomic_load(&s_allocation_failures),
    };
}
