#include "http_static.h"

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <zlib.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#define ETAG_PREFIX "\"sha256-"
enum { SHA256_DIGEST_BYTES = 32, ETAG_CAPACITY = sizeof(ETAG_PREFIX) + 2 * SHA256_DIGEST_BYTES + 1 };

typedef struct {
    const uint8_t *gzip;
    size_t gzip_size;
    size_t raw_size;
    uint8_t identity_digest[SHA256_DIGEST_BYTES];
    uint8_t gzip_digest[SHA256_DIGEST_BYTES];
} http_static_asset_t;

/* Angle brackets allow a build-directory generated header to take precedence. */
#include <http_static_generated.inc>

static bool is_ows(char c) { return c == ' ' || c == '\t'; }

static bool token_equals(const char *start, size_t length, const char *expected)
{
    if (length != strlen(expected)) return false;
    for (size_t i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)start[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != (unsigned char)expected[i]) return false;
    }
    return true;
}

static int quality(const char *start, const char *end)
{
    while (start < end && is_ows(*start)) ++start;
    while (end > start && is_ows(end[-1])) --end;
    if (start == end || (*start != '0' && *start != '1')) return -1;
    int result = (*start++ - '0') * 1000;
    if (start == end) return result;
    if (*start++ != '.' || end - start > 3) return -1;
    int place = 100;
    for (; start < end; ++start, place /= 10) {
        if (*start < '0' || *start > '9' || (result >= 1000 && *start != '0')) return -1;
        result += (*start - '0') * place;
    }
    return result;
}

/* Parse only supported codings; malformed entries are not silently accepted. */
static void encoding_quality(const char *header, int *gzip_q, int *identity_q)
{
    int gzip = -1, identity = -1, wildcard = -1;
    for (const char *cursor = header; *cursor;) {
        const char *end = strchr(cursor, ',');
        if (!end) end = cursor + strlen(cursor);
        while (cursor < end && is_ows(*cursor)) ++cursor;
        const char *token_end = cursor;
        while (token_end < end && *token_end != ';' && !is_ows(*token_end)) ++token_end;
        const char *parameter = token_end;
        while (parameter < end && is_ows(*parameter)) ++parameter;
        int q = 1000;
        if (parameter < end) {
            if (*parameter++ != ';') q = 0;
            else {
                while (parameter < end && is_ows(*parameter)) ++parameter;
                if (parameter == end || (*parameter != 'q' && *parameter != 'Q')) q = 0;
                else {
                    ++parameter;
                    while (parameter < end && is_ows(*parameter)) ++parameter;
                    if (parameter == end || *parameter++ != '=') q = 0;
                    else { q = quality(parameter, end); if (q < 0) q = 0; }
                }
            }
        }
        int *selected = token_equals(cursor, (size_t)(token_end - cursor), "gzip") ? &gzip :
                        token_equals(cursor, (size_t)(token_end - cursor), "identity") ? &identity :
                        token_equals(cursor, (size_t)(token_end - cursor), "*") ? &wildcard : NULL;
        /* Repeated conflicting weights are conservatively resolved downward. */
        if (selected && (*selected < 0 || q < *selected)) *selected = q;
        cursor = *end ? end + 1 : end;
    }
    *gzip_q = gzip >= 0 ? gzip : wildcard >= 0 ? wildcard : 0;
    *identity_q = identity >= 0 ? identity : wildcard == 0 ? 0 : 1000;
}

/* Store the binary digests in flash and keep the same wire ETags. */
static void format_etag(char out[ETAG_CAPACITY], const uint8_t digest[SHA256_DIGEST_BYTES])
{
    static const char hex[] = "0123456789abcdef";
    memcpy(out, ETAG_PREFIX, sizeof(ETAG_PREFIX) - 1);
    char *p = out + sizeof(ETAG_PREFIX) - 1;
    for (size_t i = 0; i < SHA256_DIGEST_BYTES; ++i) {
        *p++ = hex[digest[i] >> 4];
        *p++ = hex[digest[i] & 15];
    }
    *p++ = '"';
    *p = '\0';
}

static bool etag_matches(const char *header, const char *etag)
{
    const char *cursor = header, *end = header + strlen(header);
    while (cursor < end && is_ows(*cursor)) ++cursor;
    while (end > cursor && is_ows(end[-1])) --end;
    if (end - cursor == 1 && *cursor == '*') return true;
    bool matched = false;
    while (cursor < end) {
        if (end - cursor >= 2 && cursor[0] == 'W' && cursor[1] == '/') cursor += 2;
        if (cursor == end || *cursor != '"') return false;
        const char *start = cursor++;
        while (cursor < end && *cursor != '"') {
            unsigned char c = (unsigned char)*cursor++;
            if (c < 0x21 || c == 0x7f) return false;
        }
        if (cursor == end) return false;
        ++cursor;
        if ((size_t)(cursor - start) == strlen(etag) && !memcmp(start, etag, (size_t)(cursor - start))) matched = true;
        while (cursor < end && is_ows(*cursor)) ++cursor;
        if (cursor == end) return matched;
        if (*cursor++ != ',') return false;
        while (cursor < end && is_ows(*cursor)) ++cursor;
        if (cursor == end) return false;
    }
    return false;
}

static esp_err_t read_header(httpd_req_t *req, const char *name, char *out, size_t capacity)
{
    out[0] = 0;
    size_t size = httpd_req_get_hdr_value_len(req, name);
    if (size >= capacity) return ESP_ERR_INVALID_SIZE;
    if (!size) return ESP_OK;
    esp_err_t err = httpd_req_get_hdr_value_str(req, name, out, capacity);
    if (err != ESP_OK) return err;
    for (const unsigned char *p = (const unsigned char *)out; *p; ++p)
        if ((*p < 32 && *p != '\t') || *p == 127) return ESP_ERR_INVALID_ARG;
    return ESP_OK;
}

static esp_err_t empty_response(httpd_req_t *req, const char *status)
{
    esp_err_t err = httpd_resp_set_status(req, status);
    if (err != ESP_OK) return err;
    return httpd_resp_send(req, NULL, 0);
}

enum { HTTP_INFLATE_CHUNK = 4096 };

static voidpf stream_alloc(voidpf opaque, uInt count, uInt size)
{
    (void)opaque;
#ifdef ESP_PLATFORM
    return heap_caps_calloc_prefer(count, size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
#else
    return calloc(count, size);
#endif
}

static void stream_free(voidpf opaque, voidpf ptr)
{
    (void)opaque;
#ifdef ESP_PLATFORM
    heap_caps_free(ptr);
#else
    free(ptr);
#endif
}

/* The HTTP server closes the client if the handler returns an error. Never
 * finish a partial identity reply as if it were a complete file. */
static esp_err_t send_identity(httpd_req_t *req, const http_static_asset_t *asset)
{
    uint8_t *buffer = stream_alloc(NULL, 1, HTTP_INFLATE_CHUNK);
    if (!buffer) return ESP_ERR_NO_MEM;
    z_stream stream = {0};
    stream.zalloc = stream_alloc;
    stream.zfree = stream_free;
    int status = inflateInit2(&stream, 16 + MAX_WBITS);
    if (status != Z_OK) {
        stream_free(NULL, buffer);
        return status == Z_MEM_ERROR ? ESP_ERR_NO_MEM : ESP_FAIL;
    }

    stream.next_in = (Bytef *)asset->gzip;
    stream.avail_in = (uInt)asset->gzip_size;
    esp_err_t err = ESP_OK;
    while (err == ESP_OK) {
        stream.next_out = buffer;
        stream.avail_out = HTTP_INFLATE_CHUNK;
        status = inflate(&stream, Z_NO_FLUSH);
        if (status != Z_OK && status != Z_STREAM_END) {
            err = status == Z_MEM_ERROR ? ESP_ERR_NO_MEM : ESP_FAIL;
            break;
        }
        if (stream.total_out > asset->raw_size ||
            (status == Z_STREAM_END && (stream.total_out != asset->raw_size || stream.avail_in))) {
            err = ESP_FAIL;
            break;
        }
        size_t produced = HTTP_INFLATE_CHUNK - stream.avail_out;
        if (produced) err = httpd_resp_send_chunk(req, (const char *)buffer, (ssize_t)produced);
        if (status == Z_STREAM_END) break;
    }

    inflateEnd(&stream);
    stream_free(NULL, buffer);
    if (err != ESP_OK) return err;
    return httpd_resp_send_chunk(req, NULL, 0);
}

esp_err_t http_static_send(httpd_req_t *req, const uint8_t *stored_start,
                           const uint8_t *stored_end, const char *mime,
                           const char *cache_policy)
{
    if (!req || !stored_start || !stored_end || !mime || !cache_policy ||
        (uintptr_t)stored_end < (uintptr_t)stored_start ||
        (uintptr_t)stored_end - (uintptr_t)stored_start > INT_MAX) return ESP_ERR_INVALID_ARG;
    const size_t stored_size = (uintptr_t)stored_end - (uintptr_t)stored_start;
    const http_static_asset_t *asset = NULL;
    for (size_t i = 0; i < sizeof(s_http_static_assets) / sizeof(s_http_static_assets[0]); ++i) {
        if (s_http_static_assets[i].gzip == stored_start) {
            asset = &s_http_static_assets[i];
            if (asset->gzip_size != stored_size) return ESP_ERR_INVALID_SIZE;
            break;
        }
    }

    char accepted[256], condition[768];
    esp_err_t err = read_header(req, "Accept-Encoding", accepted, sizeof(accepted));
    if (err == ESP_OK) err = read_header(req, "If-None-Match", condition, sizeof(condition));
    if (err != ESP_OK) return empty_response(req, err == ESP_ERR_INVALID_SIZE ?
        "431 Request Header Fields Too Large" : "400 Bad Request");
    int gzip_q, identity_q;
    encoding_quality(accepted, &gzip_q, &identity_q);
    bool compressed = asset && gzip_q > 0 && gzip_q >= identity_q;
    if (!compressed && identity_q == 0) return empty_response(req, "406 Not Acceptable");

    char etag[ETAG_CAPACITY];
    if (asset) format_etag(etag, compressed ? asset->gzip_digest : asset->identity_digest);
    err = httpd_resp_set_type(req, mime);
    if (err == ESP_OK) err = httpd_resp_set_hdr(req, "Cache-Control", asset ? cache_policy : "no-store");
    if (err == ESP_OK) err = httpd_resp_set_hdr(req, "Vary", "Accept-Encoding");
    if (err == ESP_OK && asset) err = httpd_resp_set_hdr(req, "ETag", etag);
    if (err != ESP_OK) return err;
    if (asset && etag_matches(condition, etag)) return empty_response(req, "304 Not Modified");
    if (compressed) {
        err = httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
        if (err != ESP_OK) return err;
    }
    if (asset && !compressed) return send_identity(req, asset);
    return httpd_resp_send(req, (const char *)stored_start, (ssize_t)stored_size);
}
