#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

typedef struct {
    unsigned count;
    size_t total_bytes, free_bytes;
    bool available;
} gallery_store_info_t;

typedef struct {
    char name[64];
    size_t bytes;
    time_t stored_at; /* Publication order, not a date to display. */
} gallery_list_entry_t;

typedef struct { uint32_t id; } gallery_upload_ticket_t;

/* Call after SPIFFS mount. A failed/corrupt journal disables writes, not reads. */
esp_err_t gallery_store_init(void);
esp_err_t gallery_store_get_info(gallery_store_info_t *out);
/* Newest first. The caller owns *items (free); info is optional. */
esp_err_t gallery_store_list_images(gallery_list_entry_t **items, size_t *count,
                                    gallery_store_info_t *info);
/* Pure predicate shared by listing/counting/slideshow. Never obtains a lock. */
bool gallery_store_is_published_name(const char *name);
/* Reserve a count slot before touching upload/display state. No mutex is kept
 * across HTTP receive or rendering. commit never overwrites an existing name. */
esp_err_t gallery_store_upload_begin(size_t bytes, const char *name,
                                    gallery_upload_ticket_t *ticket,
                                    const char **error_code);
esp_err_t gallery_store_upload_commit(gallery_upload_ticket_t *ticket,
                                     const char *temporary, const char *name,
                                     const char **error_code);
void gallery_store_upload_end(gallery_upload_ticket_t *ticket);
esp_err_t gallery_store_delete(const char *name, const char **error_code);
