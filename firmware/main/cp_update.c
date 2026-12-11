// Keeps the ESP32-C6 Wi-Fi co-processor on the esp-hosted firmware tinyDeskOS was built against.
// The C6 image (built from source in ../coprocessor) sits in the "c6fw" flash partition.
// If the running C6 firmware has an older major version, it is streamed to the C6 over SDIO;
// the C6 writes it to its idle OTA slot, so a failed transfer leaves the old firmware running.
#include "cp_update.h"

#include <inttypes.h>
#include <string.h>
#include "eh_host_cp_ota.h"
#include "eh_host_sys.h"
#include "esp_app_format.h"
#include "esp_hosted_host_fw_ver.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "settings.h"

static const char *TAG = "cp_update";
#define CHUNK_WANT 1024
#define CHUNK (CHUNK_WANT < EH_HOST_CP_OTA_CHUNK_MAX ? CHUNK_WANT : EH_HOST_CP_OTA_CHUNK_MAX)
#define MAX_ATTEMPTS 3

static char s_version[24] = "?";

const char *cp_update_version(void) { return s_version; }

// Size of an ESP app image: header, segments, 16-byte padding, checksum, optional SHA-256.
static size_t image_size(const esp_partition_t *p)
{
    esp_image_header_t h;
    if (esp_partition_read(p, 0, &h, sizeof(h)) != ESP_OK || h.magic != ESP_IMAGE_HEADER_MAGIC) return 0;
    size_t off = sizeof(h);
    for (int i = 0; i < h.segment_count; i++) {
        esp_image_segment_header_t s;
        if (esp_partition_read(p, off, &s, sizeof(s)) != ESP_OK) return 0;
        off += sizeof(s) + s.data_len;
        if (off > p->size) return 0;
    }
    off += (16 - (off % 16)) % 16;
    off += 1;  // checksum
    if (h.hash_appended == 1) {
        off += (16 - (off % 16)) % 16;
        off += 32;
    }
    return off <= p->size ? off : 0;
}

void cp_update_check(void)
{
    eh_host_coprocessor_fwver_t cp = { 0 };
    esp_err_t err = ESP_FAIL;
    for (int i = 0; i < 20 && err != ESP_OK; i++) {  // the SDIO link comes up shortly after boot
        err = eh_host_sys_get_cp_fw_version(&cp);
        if (err != ESP_OK) vTaskDelay(pdMS_TO_TICKS(250));
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "could not read the Wi-Fi chip's firmware version");
        return;
    }
    snprintf(s_version, sizeof(s_version), "%" PRIu32 ".%" PRIu32 ".%" PRIu32, cp.major1, cp.minor1, cp.patch1);
    ESP_LOGI(TAG, "Wi-Fi chip firmware %s, tinyDeskOS expects %d.x", s_version, ESP_HOSTED_VERSION_MAJOR_1);
    if (cp.major1 >= ESP_HOSTED_VERSION_MAJOR_1) {
        settings_set_int("cp_tries", 0);
        return;
    }

    int tries = settings_get_int("cp_tries", 0);
    if (tries >= MAX_ATTEMPTS) {
        ESP_LOGE(TAG, "Wi-Fi chip update failed %d times; not trying again", tries);
        return;
    }
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "c6fw");
    size_t size = p ? image_size(p) : 0;
    if (!size) {
        ESP_LOGW(TAG, "no Wi-Fi chip firmware in the c6fw partition");
        return;
    }
    settings_set_int("cp_tries", tries + 1);
    ESP_LOGW(TAG, "updating Wi-Fi chip firmware (%u bytes), attempt %d", (unsigned)size, tries + 1);

    ESP_LOGI(TAG, "chunk size %d", (int)CHUNK);
    esp_err_t e = eh_host_cp_ota_begin();
    if (e != ESP_OK) { ESP_LOGE(TAG, "OTA begin failed: %s (0x%x)", esp_err_to_name(e), e); return; }
    static uint8_t buf[CHUNK];
    for (size_t off = 0; off < size; off += CHUNK) {
        size_t n = size - off > CHUNK ? CHUNK : size - off;
        if (esp_partition_read(p, off, buf, n) != ESP_OK) { ESP_LOGE(TAG, "flash read failed"); eh_host_cp_ota_end(); return; }
        e = eh_host_cp_ota_write(buf, n);
        if (e != ESP_OK) {
            ESP_LOGE(TAG, "OTA write failed at %u: %s (0x%x)", (unsigned)off, esp_err_to_name(e), e);
            eh_host_cp_ota_end();
            return;
        }
        if ((off / CHUNK) % 100 == 0) ESP_LOGI(TAG, "  %u%%", (unsigned)(off * 100 / size));
    }
    e = eh_host_cp_ota_end();
    if (e != ESP_OK) { ESP_LOGE(TAG, "OTA end failed (image rejected): %s (0x%x)", esp_err_to_name(e), e); return; }
    if (cp.major1 > 2 || (cp.major1 == 2 && cp.minor1 > 5)) eh_host_cp_ota_activate();

    ESP_LOGW(TAG, "Wi-Fi chip updated; restarting to reconnect");
    // Wait past the C6's own restart so its rollback check passes, then resync by restarting.
    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();
}
