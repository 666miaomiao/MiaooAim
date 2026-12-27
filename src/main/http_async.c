#include "http_async.h"
#include "http_receive.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <stdbool.h>
#include <stdlib.h>

#define HTTP_ASYNC_FILE_LIMIT 2
#define HTTP_ASYNC_SLOW_LIMIT 1
#define HTTP_ASYNC_CONFIG_LIMIT 1
#define HTTP_ASYNC_FILE_STACK (8 * 1024)
#define HTTP_ASYNC_SLOW_STACK (16 * 1024)
#define HTTP_ASYNC_CONFIG_STACK (8 * 1024)

static const char *TAG = "http_async";
static portMUX_TYPE s_slots_mux = portMUX_INITIALIZER_UNLOCKED;
static unsigned s_file_active;
static unsigned s_slow_active;
static unsigned s_config_active;
static unsigned s_pending_reboots;
void http_async_note_reboot(bool scheduled)
{
    portENTER_CRITICAL(&s_slots_mux);
    if (scheduled) ++s_pending_reboots;
    else if (s_pending_reboots) --s_pending_reboots;
    portEXIT_CRITICAL(&s_slots_mux);
}

typedef struct {
    httpd_req_t *req;
    http_async_handler_t handler;
    http_async_kind_t kind;
    bool close_after;
} http_async_work_t;

static bool reserve_slot(http_async_kind_t kind)
{
    bool available;
    portENTER_CRITICAL(&s_slots_mux);
    unsigned *active = kind == HTTP_ASYNC_FILE ? &s_file_active : kind == HTTP_ASYNC_CONFIG ? &s_config_active : &s_slow_active;
    unsigned limit = kind == HTTP_ASYNC_FILE ? HTTP_ASYNC_FILE_LIMIT : kind == HTTP_ASYNC_CONFIG ? HTTP_ASYNC_CONFIG_LIMIT : HTTP_ASYNC_SLOW_LIMIT;
    available = *active < limit;
    if (available) ++*active;
    portEXIT_CRITICAL(&s_slots_mux);
    return available;
}

static void release_slot(http_async_kind_t kind)
{
    portENTER_CRITICAL(&s_slots_mux);
    unsigned *active = kind == HTTP_ASYNC_FILE ? &s_file_active : kind == HTTP_ASYNC_CONFIG ? &s_config_active : &s_slow_active;
    if (*active) --*active;
    portEXIT_CRITICAL(&s_slots_mux);
}

static esp_err_t reject_request(httpd_req_t *req)
{
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Retry-After", "1");
    httpd_resp_set_hdr(req, "Connection", "close");
    (void)httpd_resp_sendstr(req, "{\"ok\":false,\"error\":\"设备正在处理其他请求，请稍后重试\"}");
    /* This runs in the original URI-handler context. An error propagates from
     * httpd_uri -> httpd_req_new -> httpd_sess_process and closes the session;
     * it does not run httpd_req_delete's unread-body purge. */
    return ESP_FAIL;
}

static void complete_request(httpd_req_t *req)
{
    /* In IDF 5.5.4, complete frees the copy before notifying the HTTPD task.
     * A failed notification is still completed ownership: never retry/free it. */
    if (httpd_req_async_handler_complete(req) != ESP_OK)
        ESP_LOGW(TAG, "Async request completed but server notification failed");
}

static void request_worker(void *argument)
{
    http_async_work_t *work = argument;
    if (work->close_after)
        httpd_resp_set_hdr(work->req, "Connection", "close");

    esp_err_t result = work->handler(work->req);
    if (result != ESP_OK || work->close_after)
        http_receive_abort(work->req);
    complete_request(work->req);
    release_slot(work->kind);
    free(work);
    vTaskDelete(NULL);
}

esp_err_t http_async_dispatch(httpd_req_t *req, http_async_handler_t handler,
                              http_async_kind_t kind)
{
    if (!req || !handler || (kind != HTTP_ASYNC_FILE && kind != HTTP_ASYNC_SLOW && kind != HTTP_ASYNC_CONFIG))
        return ESP_ERR_INVALID_ARG;
    if (!reserve_slot(kind)) return reject_request(req);

    http_async_work_t *work = malloc(sizeof(*work));
    if (!work) {
        release_slot(kind);
        return reject_request(req);
    }
    *work = (http_async_work_t){
        .handler = handler,
        .kind = kind,
        .close_after = req->method != HTTP_GET || req->content_len != 0,
    };
    if (httpd_req_async_handler_begin(req, &work->req) != ESP_OK) {
        free(work);
        release_slot(kind);
        return reject_request(req);
    }

    const char *name = kind == HTTP_ASYNC_FILE ? "http_file" : kind == HTTP_ASYNC_CONFIG ? "http_config" : "http_slow";
    uint32_t stack = kind == HTTP_ASYNC_FILE ? HTTP_ASYNC_FILE_STACK : kind == HTTP_ASYNC_CONFIG ? HTTP_ASYNC_CONFIG_STACK : HTTP_ASYNC_SLOW_STACK;
    if (xTaskCreate(request_worker, name, stack, work, tskIDLE_PRIORITY + 4, NULL) != pdPASS) {
        (void)reject_request(work->req);
        complete_request(work->req);
        free(work);
        release_slot(kind);
        /* Still in the original handler: propagate failure to close its fd. */
        return ESP_FAIL;
    }
    /* The worker may already have freed work; do not access it after creation. */
    return ESP_OK;
}
