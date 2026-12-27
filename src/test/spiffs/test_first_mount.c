/* Execute the production mount policy with a fault-injectable partition. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_partition.h"
#include "esp_spiffs.h"

esp_err_t esp_vfs_spiffs_unregister(const char *label);
esp_err_t esp_spiffs_format(const char *label);

/* Never perform file operations on a real /spiffs directory. */
#define stat(path, buf) ((void)(buf), 0)
#define mkdir(path, mode) ((void)0)
#include "../../main/spiffs_mount.c"
#undef stat
#undef mkdir

static esp_partition_t part;
static int attempts, automatic, manual, mounted_hooks, first_result, second_result;
static size_t bytes_read, nonblank_at, fault_at;
static bool partition_missing;

static void reset(void)
{
    s_spiffs_mounted = false;
    part = (esp_partition_t){.subtype=ESP_PARTITION_SUBTYPE_DATA_SPIFFS,
        .address=0xc20000, .size=0x3e0000, .erase_size=4096};
    attempts = automatic = manual = mounted_hooks = 0;
    bytes_read = 0;
    nonblank_at = fault_at = SIZE_MAX;
    first_result = ESP_FAIL;
    second_result = ESP_OK;
    partition_missing = false;
}

const esp_partition_t *esp_partition_find_first(unsigned type, unsigned subtype, const char *label)
{
    assert(type == ESP_PARTITION_TYPE_DATA && subtype == ESP_PARTITION_SUBTYPE_ANY);
    assert(!strcmp(label, "spiffs"));
    return partition_missing ? NULL : &part;
}

esp_err_t esp_partition_read_raw(const esp_partition_t *p, size_t offset, void *dst, size_t len)
{
    assert(p == &part && offset == bytes_read && len && len <= 4096 && offset + len <= p->size);
    bytes_read += len;
    if (fault_at >= offset && fault_at < bytes_read) return ESP_FAIL;
    memset(dst, 0xff, len);
    if (nonblank_at >= offset && nonblank_at < bytes_read)
        ((uint8_t *)dst)[nonblank_at - offset] = 0xfe;
    return ESP_OK;
}

esp_err_t esp_vfs_spiffs_register(const esp_vfs_spiffs_conf_t *conf)
{
    assert(!strcmp(conf->partition_label, "spiffs") && !strcmp(conf->base_path, "/spiffs"));
    if (conf->format_if_mount_failed) {
        assert(attempts == 1 && bytes_read == part.size && !manual);
        ++automatic;
    }
    return ++attempts == 1 ? first_result : second_result;
}
esp_err_t esp_spiffs_format(const char *label)
{
    assert(!strcmp(label, "spiffs"));
    ++manual;
    return ESP_OK;
}
esp_err_t esp_vfs_spiffs_unregister(const char *label) { return ESP_OK; }
esp_err_t esp_spiffs_info(const char *label, size_t *total, size_t *used) { return ESP_OK; }
esp_err_t gallery_store_init(void) { ++mounted_hooks; return ESP_OK; }
bool http_receive_recover_upload(const char *dir, const char *dest) { return true; }
void fake_log(const char *tag, const char *format, ...) {}
const char *esp_err_to_name(esp_err_t err) { return "fake"; }
void vTaskDelay(TickType_t ticks) { assert(ticks == 1); }

static void check_preserved(void)
{
    assert(spiffs_mount_init() == first_result);
    assert(!spiffs_mount_is_mounted() && !automatic && !manual && !mounted_hooks && attempts == 1);
}

int main(void)
{
    reset();
    first_result = ESP_OK;
    assert(spiffs_mount_init() == ESP_OK && spiffs_mount_init() == ESP_OK);
    assert(!bytes_read && !automatic && !manual && attempts == 1 && mounted_hooks == 1);

    reset();
    assert(spiffs_mount_init() == ESP_OK && spiffs_mount_is_mounted());
    assert(bytes_read == part.size && attempts == 2 && automatic == 1 && !manual && mounted_hooks == 1);
    assert(spiffs_mount_retry() == ESP_OK && attempts == 2);

    const size_t offsets[] = {0, 4096, part.size / 2, part.size - 1};
    for (size_t i = 0; i < sizeof(offsets)/sizeof(offsets[0]); ++i) {
        reset(); nonblank_at = offsets[i]; check_preserved();
        reset(); fault_at = offsets[i]; check_preserved();
    }
    reset(); partition_missing = true; check_preserved();
    reset(); part.subtype = 2; check_preserved();
    reset(); part.size = 0; check_preserved();
    reset(); part.size--; check_preserved();
    reset(); part.address++; check_preserved();
    reset(); part.erase_size = 0; check_preserved();
    reset(); part.readonly = true; check_preserved();
    reset(); part.encrypted = true; check_preserved();
    reset(); first_result = ESP_ERR_NO_MEM; check_preserved(); assert(!bytes_read);
    reset(); first_result = ESP_ERR_INVALID_STATE; check_preserved(); assert(!bytes_read);
    reset(); first_result = ESP_ERR_NOT_FOUND; check_preserved(); assert(!bytes_read);
    reset(); second_result = ESP_FAIL;
    assert(spiffs_mount_init() == ESP_FAIL && !spiffs_mount_is_mounted());
    assert(attempts == 2 && automatic == 1 && !manual && !mounted_hooks);
    reset(); assert(spiffs_mount_retry() == ESP_FAIL && !automatic && !manual && !bytes_read);
    reset(); first_result = ESP_OK;
    assert(spiffs_mount_format_and_mount() == ESP_OK && manual == 1 && !automatic);
    puts("PASS first boot, complete erased scan, data and read faults, no automatic erase on manual retry");
}
