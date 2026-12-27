#pragma once
#include "esp_http_server.h"

/* No application secrets, arbitrary log strings, or core dump content. */
void device_diagnostics_init(void);
void device_diagnostics_note_disconnect(unsigned reason);
esp_err_t device_diagnostics_get(httpd_req_t *req);
