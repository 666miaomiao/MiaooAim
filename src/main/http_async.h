#pragma once

#include "esp_http_server.h"
#include <stdbool.h>

void http_async_note_reboot(bool scheduled);

typedef enum {
    HTTP_ASYNC_FILE = 0,
    HTTP_ASYNC_SLOW,
    HTTP_ASYNC_CONFIG,
} http_async_kind_t;

typedef esp_err_t (*http_async_handler_t)(httpd_req_t *req);

/* Call from the registered URI handler after its authentication/admission checks.
 * ESP_OK means the worker owns an async request copy, not that the operation has
 * completed. The callback keeps the existing response contract and may read the
 * copied request's headers and body. It must return normally, without freeing
 * the request, closing its fd, or deleting the worker task.
 *
 * FILE: at most two workers, 8 KiB stack each. SLOW: at most one, 16 KiB stack.
 * CONFIG: at most one worker, 8 KiB stack, for local configuration commits
 * without TLS. Its separate slot permits saving while SLOW refreshes.
 * There is no waiting queue. Rejection sends 503 and returns an error so HTTPD
 * closes the original connection without trying to reuse an unread body.
 *
 * Accepted non-GET/body requests send Connection: close; after the callback the
 * transport is shut down before completing the SDK async request. This avoids
 * an unconsumed POST body becoming another request. Successful bodyless GETs
 * can retain keep-alive. Business callbacks retain their own power leases.
 */
esp_err_t http_async_dispatch(httpd_req_t *req, http_async_handler_t handler,
                              http_async_kind_t kind);
