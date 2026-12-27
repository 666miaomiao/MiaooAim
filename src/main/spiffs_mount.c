#include "spiffs_mount.h"
#include "gallery_store.h"
#include "http_receive.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_spiffs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "spiffs";
static bool s_spiffs_mounted;

static esp_vfs_spiffs_conf_t spiffs_conf(void)
{
    esp_vfs_spiffs_conf_t conf = {
        .base_path = "/spiffs",
        .partition_label = "spiffs",
        .max_files = 16,
        .format_if_mount_failed = false,
    };
    return conf;
}

bool spiffs_mount_is_mounted(void)
{
    return s_spiffs_mounted;
}

/* ESP-IDF looks up a named partition using ANY subtype. Inspect that same
 * partition and require an unambiguous erased state before allowing a format.
 * A blank first sector alone could also indicate interrupted writes. */
static bool user_partition_is_erased(void)
{
    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spiffs");
    if (!part || part->subtype != ESP_PARTITION_SUBTYPE_DATA_SPIFFS ||
        part->encrypted || part->readonly || !part->size || !part->erase_size ||
        part->address % part->erase_size || part->size % part->erase_size)
        return false;

    enum { BLOCK_BYTES = 4096 };
    uint8_t *block = malloc(BLOCK_BYTES);
    if (!block) return false;

    bool erased = false;
    for (size_t offset = 0; offset < part->size; offset += BLOCK_BYTES) {
        size_t len = part->size - offset;
        if (len > BLOCK_BYTES) len = BLOCK_BYTES;
        esp_err_t err = esp_partition_read_raw(part, offset, block, len);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Cannot verify blank user partition at %u: %s",
                     (unsigned)offset, esp_err_to_name(err));
            goto done;
        }
        for (size_t i = 0; i < len; ++i)
            if (block[i] != 0xff) goto done;
        if ((offset + len) % (256 * 1024) == 0) vTaskDelay(1);
    }
    erased = true;
done:
    free(block);
    return erased;
}

static esp_err_t mount_user_files(bool initialize_blank)
{
    if (s_spiffs_mounted)
        return ESP_OK;

    s_spiffs_mounted = false;

    esp_vfs_spiffs_conf_t conf = spiffs_conf();

    esp_err_t ret = esp_vfs_spiffs_register(&conf);
    if (ret == ESP_FAIL && initialize_blank && user_partition_is_erased()) {
        ESP_LOGI(TAG, "Blank user SPIFFS verified; initializing on first boot");
        conf.format_if_mount_failed = true;
        ret = esp_vfs_spiffs_register(&conf);
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS mount failed; keeping user data intact: %s", esp_err_to_name(ret));
        return ret;
    }
    s_spiffs_mounted = true;

    size_t total = 0;
    size_t used = 0;
    ret = esp_spiffs_info(conf.partition_label, &total, &used);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "SPIFFS mounted: total=%u, used=%u", (unsigned)total, (unsigned)used);
    }

    struct stat st;
    if (stat("/spiffs/images", &st) != 0) {
        mkdir("/spiffs/images", 0755);
    }
    if (!http_receive_recover_upload(conf.base_path, "/spiffs/upload.jpg"))
        ESP_LOGW(TAG, "Upload cache recovery deferred until the next upload");
    esp_err_t gallery_err = gallery_store_init();
    if (gallery_err != ESP_OK)
        ESP_LOGW(TAG, "Gallery write recovery unavailable; files preserved: %s", esp_err_to_name(gallery_err));
    return ESP_OK;
}

esp_err_t spiffs_mount_init(void)
{
    return mount_user_files(true);
}

esp_err_t spiffs_mount_retry(void)
{
    if (s_spiffs_mounted)
        return ESP_OK;

    esp_vfs_spiffs_unregister(spiffs_conf().partition_label);
    return mount_user_files(false);
}

esp_err_t spiffs_mount_format_and_mount(void)
{
    esp_vfs_spiffs_conf_t conf = spiffs_conf();

    if (s_spiffs_mounted) {
        esp_vfs_spiffs_unregister(conf.partition_label);
        s_spiffs_mounted = false;
    } else {
        esp_vfs_spiffs_unregister(conf.partition_label);
    }

    ESP_LOGW(TAG, "Formatting SPIFFS by explicit user request");
    esp_err_t ret = esp_spiffs_format(conf.partition_label);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS format failed: %s", esp_err_to_name(ret));
        return ret;
    }

    return mount_user_files(false);
}
