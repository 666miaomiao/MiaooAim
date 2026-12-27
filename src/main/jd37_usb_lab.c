/* Physical USB-Serial/JTAG entry for the pinned ID37 lab procedures. */

#include "jd37_usb_lab.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "display_policy.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "epd.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "power_mgr.h"

enum {
    LAB_PROTOCOL = 1,
    LAB_COMMAND_BYTES = 40,
    LAB_RX_BYTES = 2048,
    LAB_TX_BYTES = 2048,
    LAB_TX_WAIT_MS = 1000,
    LAB_READ_WAIT_MS = 250,
    LAB_OPERATION_MS = 180000,
    LAB_IMAGE_WINDOW = 512,
    LAB_STACK_BYTES = 5120,
    LAB_CAPTURE_BASE64_BYTES = ((EPD_JD37_REG_LUT_READ_BYTES + 2) / 3) * 4,
    LAB_CAPTURE_FRAME_BYTES = LAB_CAPTURE_BASE64_BYTES + 160,
};

static const char *json_bool(bool value)
{
    return value ? "true" : "false";
}

static bool send_frame(const char *frame)
{
    size_t size = strlen(frame);
    return usb_serial_jtag_write_bytes(frame, size, pdMS_TO_TICKS(LAB_TX_WAIT_MS)) == (int)size;
}

static void send_status(const char *event)
{
    const esp_app_desc_t *app = esp_app_get_description();
    char frame[224];
    int count = snprintf(frame, sizeof(frame),
                         "\n@JD37 {\"event\":\"%s\",\"protocol\":%u,\"panel\":%d,\"ready\":%s,"
                         "\"build_date\":\"%.15s\",\"build_time\":\"%.15s\"}\n",
                         event, (unsigned)LAB_PROTOCOL, (int)epd_get_panel(),
                         json_bool(epd_is_ready()), app->date, app->time);
    if (count > 0 && (size_t)count < sizeof(frame)) send_frame(frame);
}

static void send_result(const char *command, esp_err_t err,
                        const epd_jd37_gray_lut_result_t *draw)
{
    char frame[256];
    int count;
    if (draw) {
        count = snprintf(frame, sizeof(frame),
                         "\n@JD37 {\"event\":\"result\",\"command\":\"%s\",\"err\":\"%s\","
                         "\"write_attempted\":%s,\"readback_matched\":%s,\"refresh_complete\":%s,"
                         "\"refresh_ms\":%lu}\n",
                         command, esp_err_to_name(err), json_bool(draw->write_attempted),
                         json_bool(draw->readback_matched), json_bool(draw->refresh_complete),
                         (unsigned long)draw->refresh_ms);
    } else {
        count = snprintf(frame, sizeof(frame),
                         "\n@JD37 {\"event\":\"result\",\"command\":\"%s\",\"err\":\"%s\"}\n",
                         command, esp_err_to_name(err));
    }
    if (count > 0 && (size_t)count < sizeof(frame)) send_frame(frame);
}

_Static_assert(EPD_JD37_TONE8_PASSES <= EPD_JD37_TONE16_PASSES, "USB lab stage capacity");

static void send_tone_result(const char *command, esp_err_t err, const epd_jd37_gray_lut_result_t *stages,
                             unsigned stage_count)
{
    unsigned attempted = 0, matched = 0, completed = 0;
    char times[EPD_JD37_TONE16_PASSES * 12 + 1] = {0};
    size_t pos = 0;
    for (unsigned i = 0; i < stage_count; ++i) {
        attempted += stages[i].write_attempted;
        matched += stages[i].readback_matched;
        completed += stages[i].refresh_complete;
        int len = snprintf(times + pos, sizeof(times) - pos, "%s%lu", i ? "," : "",
                           (unsigned long)stages[i].refresh_ms);
        if (len < 0 || (size_t)len >= sizeof(times) - pos) return;
        pos += (size_t)len;
    }
    char frame[288];
    int len = snprintf(frame, sizeof(frame),
                       "\n@JD37 {\"event\":\"result\",\"command\":\"%s\",\"err\":\"%s\","
                       "\"stage_count\":%u,\"attempted\":%u,\"matched\":%u,\"completed\":%u,\"refresh_ms\":[%s]}\n",
                       command, esp_err_to_name(err), stage_count, attempted, matched, completed, times);
    if (len > 0 && (size_t)len < sizeof(frame)) send_frame(frame);
}

static bool send_capture(const char *name, const epd_jd37_lut_probe_stage_t *stage)
{
    char frame[LAB_CAPTURE_FRAME_BYTES];
    int count = snprintf(frame, sizeof(frame),
                         "\n@JD37 {\"event\":\"capture\",\"stage\":\"%s\",\"captured\":%s,"
                         "\"body_matched\":%s,\"length\":%u",
                         name, json_bool(stage->captured), json_bool(stage->body_matched),
                         stage->captured ? (unsigned)sizeof(stage->bytes) : 0u);
    if (count <= 0 || (size_t)count >= sizeof(frame)) return false;

    size_t offset = (size_t)count;
    if (stage->captured) {
        static const char prefix[] = ",\"base64\":\"";
        if (sizeof(frame) - offset < sizeof(prefix) - 1 + LAB_CAPTURE_BASE64_BYTES + 4) return false;
        memcpy(frame + offset, prefix, sizeof(prefix) - 1);
        offset += sizeof(prefix) - 1;
        size_t encoded = 0;
        if (mbedtls_base64_encode((unsigned char *)frame + offset, sizeof(frame) - offset - 3,
                                  &encoded, stage->bytes, sizeof(stage->bytes)) != 0 ||
            encoded != LAB_CAPTURE_BASE64_BYTES) return false;
        offset += encoded;
        frame[offset++] = '"';
    }
    if (sizeof(frame) - offset < 3) return false;
    memcpy(frame + offset, "}\n", 3);
    return send_frame(frame);
}

typedef struct {
    const char *command;
    size_t bytes;
    unsigned max_code;
} lab_image_format_t;

static const lab_image_format_t image_format = {"IMAGE", EPD_JD37_GRAY_IMAGE_BYTES, EPD_JD37_IMAGE_MAX_CODE};
static const lab_image_format_t image8_format = {"IMAGE8", EPD_JD37_TONE8_IMAGE_BYTES, EPD_JD37_TONE8_MAX_CODE};

static bool image_ack(const lab_image_format_t *format, const char *event, uint32_t crc)
{
    char reply[144];
    snprintf(reply, sizeof(reply),
             "\n@JD37 {\"event\":\"%s\",\"command\":\"%s\",\"length\":%u,\"crc32\":\"%08lx\",\"window\":%u,\"max_code\":%u}\n",
             event, format->command, (unsigned)format->bytes, (unsigned long)crc,
             (unsigned)LAB_IMAGE_WINDOW, format->max_code);
    return send_frame(reply);
}

/* One task owns this buffer. If a transfer ends early, bytes already read
 * after its LF remain available to the ordinary command parser. */
static int read_input_byte(void)
{
    static uint8_t block[128];
    static unsigned position, length;
    if (position == length) {
        int n = usb_serial_jtag_read_bytes(block, sizeof(block), pdMS_TO_TICKS(LAB_READ_WAIT_MS));
        if (n <= 0) return n < 0 ? -2 : -1;
        position = 0;
        length = (unsigned)n;
    }
    return block[position++];
}

static esp_err_t receive_image(const lab_image_format_t *format, uint8_t *image, uint32_t expected_crc)
{
    /* Hexadecimal image bytes terminated by LF. */
    const size_t digits = 2u * format->bytes;
    size_t offset = 0;
    const int64_t deadline = esp_timer_get_time() + (format == &image8_format ? 90000000 : 45000000);
    if (!image_ack(format, "receive", expected_crc)) return ESP_ERR_TIMEOUT;
    while (offset <= digits) {
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
        int byte = read_input_byte();
        if (byte == -1) continue;
        if (byte < 0) return ESP_FAIL;
        if (offset == digits) {
            if (byte != '\n') return ESP_ERR_INVALID_SIZE;
        } else {
            uint8_t level;
            if (byte >= 'a' && byte <= 'f') byte -= 'a' - 'A';
            if (byte >= '0' && byte <= '9') level = (uint8_t)(byte - '0');
            else if (byte >= 'A' && byte <= 'F') level = (uint8_t)(10 + byte - 'A');
            else return ESP_ERR_INVALID_ARG;
            if (format == &image_format && level > format->max_code) return ESP_ERR_INVALID_ARG;
            if ((offset & 1u) == 0) image[offset / 2] = level << 4;
            else {
                image[offset / 2] |= level;
                if (format == &image8_format && image[offset / 2] > format->max_code)
                    return ESP_ERR_INVALID_ARG;
            }
        }
        ++offset;
        /* The IDF USB RX ISR can drop packets when its ring fills. Grant new
         * credit only after consuming the complete preceding window. */
        if (offset < digits && offset % (2u * LAB_IMAGE_WINDOW) == 0) {
            char frame[80];
            snprintf(frame, sizeof(frame), "\n@JD37 {\"event\":\"window\",\"command\":\"%s\",\"offset\":%u}\n",
                     format->command, (unsigned)(offset / 2));
            if (!send_frame(frame)) return ESP_ERR_TIMEOUT;
        }
    }
    if (esp_rom_crc32_le(0, image, format->bytes) != expected_crc)
        return ESP_ERR_INVALID_CRC;
    return image_ack(format, "received", expected_crc) ? ESP_OK : ESP_ERR_TIMEOUT;
}

static void run_trial(const char *command, uint32_t crc, const lab_image_format_t *format)
{
    bool probe_requested = strcmp(command, "PROBE") == 0;
    bool chart16_requested = strcmp(command, "TONES16") == 0;
    unsigned stage_count = 0;
    if (chart16_requested) stage_count = EPD_JD37_TONE16_PASSES;
    else if (strcmp(command, "TONES8") == 0 || format == &image8_format) stage_count = EPD_JD37_TONE8_PASSES;
    epd_jd37_gray_lut_result_t tones[EPD_JD37_TONE16_PASSES] = {0};
    epd_jd37_gray_lut_result_t draw_result = {0};
    epd_jd37_gray_lut_result_t *result = (probe_requested || stage_count) ? NULL : &draw_result;
    if (!epd_is_ready()) {
        send_result(command, ESP_ERR_INVALID_STATE, result);
        return;
    }
    if (epd_get_panel() != EPD_PANEL_REF_JD79668_42_BWRY || epd_width() != 400 || epd_height() != 300) {
        send_result(command, ESP_ERR_NOT_SUPPORTED, result);
        return;
    }
    epd_jd37_lut_probe_t *probe = probe_requested ? calloc(1, sizeof(*probe)) : NULL;
    uint8_t *image = format ? heap_caps_malloc_prefer(format->bytes, 2,
                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT) : NULL;
    if ((probe_requested && !probe) || (format && !image)) {
        send_result(command, ESP_ERR_NO_MEM, result);
        return;
    }

    display_request_token_t token;
    uint32_t lease = power_mgr_operation_begin(LAB_OPERATION_MS);
    esp_err_t err = lease ? ESP_OK : ESP_ERR_INVALID_STATE;
    if (err == ESP_OK && image) err = receive_image(format, image, crc);
    if (err == ESP_OK && !display_policy_try_begin_request(DISPLAY_POLICY_KEEP_MODE,
                                                            display_policy_display_epoch(),
                                                            EPD_REFRESH_FULL, &token))
        err = ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        char begin[64];
        snprintf(begin, sizeof(begin), "\n@JD37 {\"event\":\"begin\",\"command\":\"%s\"}\n", command);
        if (!send_frame(begin)) {
            err = ESP_ERR_TIMEOUT;
        } else if (format == &image8_format) {
            err = epd_jd37_tone8_image(image, format->bytes, token.epoch, tones);
        } else if (image) {
            err = epd_jd37_gray_lut_image(image, EPD_JD37_GRAY_IMAGE_BYTES, token.epoch, result);
        } else if (chart16_requested) {
            err = epd_jd37_tone16_chart(token.epoch, tones);
        } else if (stage_count) {
            err = epd_jd37_tone8_chart(token.epoch, tones);
        } else if (probe) {
            err = epd_jd37_gray_lut_probe(token.epoch, probe);
        } else {
            err = epd_jd37_gray_lut_trial(token.epoch, result);
        }
        if (!display_policy_finish_request(&token, err, !probe_requested || token.previous_manual))
            err = ESP_ERR_INVALID_STATE;
    }
    if (probe && (!send_capture("stock", &probe->stock) ||
                  !send_capture("standby", &probe->standby) ||
                  !send_capture("powered", &probe->powered))) {
        err = ESP_ERR_TIMEOUT;
    }
    if (stage_count) send_tone_result(command, err, tones, stage_count);
    else send_result(command, err, result);
    free(probe);
    free(image);
    power_mgr_operation_end(lease);
}

static void start_image(const lab_image_format_t *format, const char *parameters)
{
    char expected_size[16];
    size_t prefix_len = (size_t)snprintf(expected_size, sizeof(expected_size), "%u ", (unsigned)format->bytes);
    if (prefix_len >= sizeof(expected_size) || strncmp(parameters, expected_size, prefix_len) != 0) {
        send_result(format->command, ESP_ERR_INVALID_SIZE, NULL);
        return;
    }
    const char *hex = parameters + prefix_len;
    if (strlen(hex) != 8 || strspn(hex, "0123456789abcdefABCDEF") != 8) {
        send_result(format->command, ESP_ERR_INVALID_ARG, NULL);
        return;
    }
    run_trial(format->command, (uint32_t)strtoul(hex, NULL, 16), format);
}

static void usb_lab_task(void *arg)
{
    (void)arg;
    char command[LAB_COMMAND_BYTES];
    unsigned length = 0;
    bool discard = false;
    send_status("ready");

    for (;;) {
        int byte = read_input_byte();
        if (byte < 0) continue;
        if (byte == '\n' || byte == '\r') {
            /* IMAGE switches immediately to payload input. Consume its full
             * line terminator before the receive acknowledgement. */
            if (byte == '\r' && !discard && length >= 10 && !memcmp(command, "JD37 IMAGE", 10))
                continue;
            if (!discard && length) {
                command[length] = '\0';
                if (strcmp(command, "JD37 STATUS") == 0) {
                    power_mgr_reset_activity();
                    send_status("status");
                } else if (strcmp(command, "JD37 PROBE") == 0) {
                    run_trial("PROBE", 0, NULL);
                } else if (strcmp(command, "JD37 DRAW") == 0) {
                    run_trial("DRAW", 0, NULL);
                } else if (strcmp(command, "JD37 TONES8") == 0) {
                    run_trial("TONES8", 0, NULL);
                } else if (strcmp(command, "JD37 TONES16") == 0) {
                    run_trial("TONES16", 0, NULL);
                } else if (strncmp(command, "JD37 IMAGE ", 11) == 0) {
                    start_image(&image_format, command + 11);
                } else if (strncmp(command, "JD37 IMAGE8 ", 12) == 0) {
                    start_image(&image8_format, command + 12);
                }
            }
            length = 0;
            discard = false;
        } else if (!discard) {
            if (byte < 0x20 || byte > 0x7e || length >= sizeof(command) - 1) discard = true;
            else command[length++] = (char)byte;
        }
    }
}

esp_err_t jd37_usb_lab_start(void)
{
    /* This task owns the RX ring. Leave a pre-existing driver owner's console intact. */
    if (usb_serial_jtag_is_driver_installed()) return ESP_ERR_INVALID_STATE;
    usb_serial_jtag_driver_config_t config = {
        .rx_buffer_size = LAB_RX_BYTES,
        .tx_buffer_size = LAB_TX_BYTES,
    };
    esp_err_t err = usb_serial_jtag_driver_install(&config);
    if (err != ESP_OK) return err;

    /* Keep stdout/stderr routed to USB through the same serialized TX ring. */
    usb_serial_jtag_vfs_use_driver();
    if (xTaskCreate(usb_lab_task, "jd37_usb_lab", LAB_STACK_BYTES, NULL, 2, NULL) == pdPASS)
        return ESP_OK;

    usb_serial_jtag_vfs_use_nonblocking();
    (void)usb_serial_jtag_driver_uninstall();
    return ESP_ERR_NO_MEM;
}
