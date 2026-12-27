#pragma once
#include "content_store.h"
#include "esp_http_server.h"
esp_err_t content_http_get(httpd_req_t *req, content_domain_t domain);
esp_err_t content_http_post(httpd_req_t *req, content_domain_t domain);
