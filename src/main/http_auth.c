#include "http_internal.h"
#include "nvs_utils.h"
#include "mbedtls/base64.h"
#include "cJSON.h"
#include "esp_log.h"
#include "device_identity.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

static const char *TAG = "http_auth";
#define AUTH_NVS_NS "http_auth"
#define AUTH_NVS_USER "user"
#define AUTH_NVS_PASS "pass"
typedef struct {
    char user[32];
    char pass[64];
} http_auth_record_t;
static http_auth_record_t s_auth;
static bool s_auth_load_failed;

static bool auth_record_valid(const http_auth_record_t *record)
{
    return memchr(record->user, '\0', sizeof(record->user)) &&
           memchr(record->pass, '\0', sizeof(record->pass)) &&
           ((record->user[0] == '\0') == (record->pass[0] == '\0'));
}

void http_auth_load_from_nvs(void)
{
    http_auth_record_t next = {0};
    esp_err_t err = nvs_config_load(AUTH_NVS_NS, &next, sizeof(next));
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_handle_t h;
        err = nvs_open(AUTH_NVS_NS, NVS_READONLY, &h);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            err = ESP_OK; /* A new device has no authentication namespace yet. */
        } else if (err == ESP_OK) {
            size_t lu = sizeof(next.user), lp = sizeof(next.pass);
            esp_err_t user_err = nvs_get_str(h, AUTH_NVS_USER, next.user, &lu);
            esp_err_t pass_err = nvs_get_str(h, AUTH_NVS_PASS, next.pass, &lp);
            nvs_close(h);
            if (user_err == ESP_ERR_NVS_NOT_FOUND && pass_err == ESP_ERR_NVS_NOT_FOUND)
                err = ESP_OK;
            else if (user_err != ESP_OK) err = user_err;
            else err = pass_err;
        }
    }
    if (err != ESP_OK || !auth_record_valid(&next)) {
        s_auth_load_failed = true;
        ESP_LOGE(TAG, "Authentication storage unreadable; access denied, data retained");
        return;
    }
    s_auth = next;
    s_auth_load_failed = false;
}

bool http_request_host_valid(httpd_req_t *req, char *host, size_t capacity)
{
    if (httpd_req_get_hdr_value_str(req, "Host", host, capacity) != ESP_OK) return false;
    struct sockaddr_storage local = {0}; socklen_t length = sizeof(local);
    if (getsockname(httpd_req_to_sockfd(req), (struct sockaddr *)&local, &length) != 0) return false;
    char address[64];
    unsigned local_port;
    if (local.ss_family == AF_INET && length >= sizeof(struct sockaddr_in)) {
        const struct sockaddr_in *v4 = (const struct sockaddr_in *)&local;
        local_port = ntohs(v4->sin_port);
        if (!inet_ntop(AF_INET, &v4->sin_addr, address, sizeof(address))) return false;
    }
#if defined(AF_INET6) && AF_INET6 != AF_UNSPEC
    else if (local.ss_family == AF_INET6 && length >= sizeof(struct sockaddr_in6)) {
        const struct sockaddr_in6 *v6 = (const struct sockaddr_in6 *)&local;
        local_port = ntohs(v6->sin6_port);
        /* The IDF dual-stack listener can report IPv4 clients as mapped IPv6. */
        if (IN6_IS_ADDR_V4MAPPED(&v6->sin6_addr)) {
            struct in_addr mapped;
            memcpy(&mapped, &v6->sin6_addr.s6_addr[12], sizeof(mapped));
            if (!inet_ntop(AF_INET, &mapped, address, sizeof(address))) return false;
        } else if (!inet_ntop(AF_INET6, &v6->sin6_addr, address, sizeof(address))) return false;
    }
#endif
    else return false;
    char name[100];
    if (!host[0] || strlen(host) >= sizeof(name)) return false;
    snprintf(name, sizeof(name), "%s", host);
    char *hostname = name, *port_text = NULL;
    bool ipv6_literal = name[0] == '[';
    if (ipv6_literal) {
        char *end = strchr(name, ']');
        if (!end || end == name + 1) return false;
        if (end[1]) {
            if (end[1] != ':') return false;
            port_text = end + 2;
        }
        *end = 0;
        hostname++;
    } else {
        char *colon = strchr(name, ':');
        if (colon) { *colon = 0; port_text = colon + 1; }
    }
    unsigned port = 80;
    if (port_text) {
        if (!*port_text || strlen(port_text) > 5) return false;
        port = 0;
        for (const char *p = port_text; *p; p++) {
            if (*p < '0' || *p > '9') return false;
            port = port * 10 + (unsigned)(*p - '0');
        }
    }
    if (port != local_port) return false;
    if (ipv6_literal) {
#if defined(AF_INET6) && AF_INET6 != AF_UNSPEC
        struct in6_addr candidate;
        const struct sockaddr_in6 *v6 = (const struct sockaddr_in6 *)&local;
        return local.ss_family == AF_INET6 && inet_pton(AF_INET6, hostname, &candidate) == 1 &&
               !memcmp(&candidate, &v6->sin6_addr, sizeof(candidate));
#else
        return false;
#endif
    }
    for (char *p = hostname; *p; p++) *p = (char)tolower((unsigned char)*p);
    char mdns[80];
    snprintf(mdns, sizeof(mdns), "%s.local", device_identity_get_mdns_hostname());
    return !strcmp(hostname, address) || !strcmp(hostname, mdns);
}


bool http_auth_is_enabled(void)
{
    return s_auth_load_failed || s_auth.user[0] != '\0';
}

static bool http_origin_allowed(httpd_req_t *req, const char *host)
{
    if (!req || req->method == HTTP_GET || !httpd_req_get_hdr_value_len(req, "Origin")) return true;
    char origin[120], expected[120];
    if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) != ESP_OK) return false;
    snprintf(expected, sizeof(expected), "http://%s", host);
    return strcmp(origin, expected) == 0;
}

static bool allow_user_request(httpd_req_t *req)
{
    if (req->method == HTTP_GET) return true;
    http_note_user_activity(req);
    return true;
}

bool http_check_basic_auth(httpd_req_t *req)
{
    char host[100];
    if (!req || !http_request_host_valid(req, host, sizeof(host)) || !http_origin_allowed(req, host)) {
        httpd_resp_set_status(req, "403 Forbidden");
        httpd_resp_sendstr(req, "请从本设备的 IP 或 mDNS 页面操作");
        return false;
    }
    if (s_auth_load_failed) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        httpd_resp_sendstr(req, "认证配置读取失败，请检查设备存储");
        return false;
    }
    if (!http_auth_is_enabled()) return allow_user_request(req);
    char hdr[160] = {0};
    if (httpd_req_get_hdr_value_str(req, "Authorization", hdr, sizeof(hdr)) != ESP_OK ||
        strncmp(hdr, "Basic ", 6) != 0) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"EPD\"");
        httpd_resp_send(req, "Unauthorized", HTTPD_RESP_USE_STRLEN);
        return false;
    }
    char expected[128];
    snprintf(expected, sizeof(expected), "%s:%s", s_auth.user, s_auth.pass);
    unsigned char encoded[192];
    size_t olen = 0;
    if (mbedtls_base64_encode(encoded, sizeof(encoded) - 1, &olen,
                             (const unsigned char *)expected, strlen(expected)) != 0) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Auth encoding failed");
        return false;
    }
    encoded[olen] = '\0';
    if (strcmp(hdr + 6, (const char *)encoded) != 0) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"EPD\"");
        httpd_resp_send(req, "Wrong credentials", HTTPD_RESP_USE_STRLEN);
        return false;
    }
    return allow_user_request(req);
}

esp_err_t auth_config_get_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    cJSON *root = cJSON_CreateObject();
    char *str = NULL;
    if (root && cJSON_AddBoolToObject(root, "enabled", http_auth_is_enabled()) &&
        cJSON_AddStringToObject(root, "user", s_auth.user)) str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!str) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON 内存不足");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, str, HTTPD_RESP_USE_STRLEN);
    free(str);
    return ESP_OK;
}

esp_err_t auth_config_post_handler(httpd_req_t *req)
{
    if (!http_check_basic_auth(req)) return ESP_OK;
    char buf[640]; /* Includes JSON escapes for the complete UTF-8 credential. */
    if (!http_read_request_body(req, buf, sizeof(buf), "请求体错误")) return ESP_OK;
    cJSON *root = cJSON_Parse(buf);
    const char *user = cJSON_IsObject(root) ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "user")) : NULL;
    const char *pass = cJSON_IsObject(root) ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "pass")) : NULL;
    http_auth_record_t next = {0};
    if (!user || !pass || strlen(user) >= sizeof(next.user) || strlen(pass) >= sizeof(next.pass) ||
        ((user[0] == '\0') != (pass[0] == '\0'))) {
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "用户名和密码需同时填写或同时留空，且不能超过31/63字节");
        return ESP_OK;
    }
    memcpy(next.user, user, strlen(user) + 1);
    memcpy(next.pass, pass, strlen(pass) + 1);
    cJSON_Delete(root);
    esp_err_t err = nvs_config_lock();
    if (err == ESP_OK) {
        // One complete record prevents a new username being paired with an old password.
        err = nvs_config_save(AUTH_NVS_NS, &next, sizeof(next));
        if (err == ESP_OK) { s_auth = next; s_auth_load_failed = false; }
        nvs_config_unlock();
    }
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "凭据未保存，原配置保留");
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}
