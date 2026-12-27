#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#ifndef ESP_ERR_NOT_FOUND
#define ESP_ERR_NOT_FOUND 0x105
#endif

enum { ESP_PARTITION_TYPE_DATA = 1, ESP_PARTITION_SUBTYPE_ANY = 0xff,
       ESP_PARTITION_SUBTYPE_DATA_SPIFFS = 0x82 };
typedef struct {
    unsigned subtype;
    uint32_t address, size, erase_size;
    bool encrypted, readonly;
} esp_partition_t;
const esp_partition_t *esp_partition_find_first(unsigned type, unsigned subtype, const char *label);
esp_err_t esp_partition_read_raw(const esp_partition_t *p, size_t offset, void *dst, size_t len);
