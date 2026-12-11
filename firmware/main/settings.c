#include "settings.h"

#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"

#define NS "deskos"
#define MAX_KEYS 128

// Every setting is read from flash once, at start, and kept in memory. Reading one used to open
// the flash each time, which stops both processor cores for a moment, and the screen alone asked
// about a dozen times a second.
//
// Saving goes through one small task of its own. A task whose stack is in external memory must
// never touch the flash itself (the system stops with an error if it does), so no other task
// reads or writes flash through this file after start-up.
typedef struct { char key[16]; uint8_t kind; int32_t num; char *str; } entry_t;    // kind 0 free, 1 number, 2 text
static const char *TAG = "settings";
static entry_t *s_e;
static SemaphoreHandle_t s_lock, s_write_lock, s_done;
static TaskHandle_t s_writer;
static struct { const char *key, *str; int32_t num; bool is_str; esp_err_t err; } s_req;

static entry_t *find(const char *key, bool create)
{
    entry_t *free_slot = NULL;
    for (int i = 0; i < MAX_KEYS; i++) {
        if (s_e[i].kind && strncmp(s_e[i].key, key, sizeof(s_e[i].key)) == 0) return &s_e[i];
        if (!s_e[i].kind && !free_slot) free_slot = &s_e[i];
    }
    if (!create || !free_slot) return NULL;
    strlcpy(free_slot->key, key, sizeof(free_slot->key));
    return free_slot;
}

static void put_num(const char *key, int32_t v)
{
    entry_t *e = find(key, true);
    if (!e) { ESP_LOGE(TAG, "no room to remember %s", key); return; }
    free(e->str);
    e->str = NULL;
    e->kind = 1;
    e->num = v;
}

static void put_str(const char *key, const char *v)
{
    entry_t *e = find(key, true);
    if (!e) { ESP_LOGE(TAG, "no room to remember %s", key); return; }
    char *copy = strdup(v);
    if (!copy) return;
    free(e->str);
    e->str = copy;
    e->kind = 2;
}

static void load_all(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return;       // nothing saved yet
    nvs_iterator_t it = NULL;
    int n = 0;
    for (esp_err_t r = nvs_entry_find(NVS_DEFAULT_PART_NAME, NS, NVS_TYPE_ANY, &it); r == ESP_OK; r = nvs_entry_next(&it)) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);
        if (info.type == NVS_TYPE_STR) {
            size_t len = 0;
            if (nvs_get_str(h, info.key, NULL, &len) != ESP_OK || !len) continue;
            char *buf = malloc(len);
            if (buf && nvs_get_str(h, info.key, buf, &len) == ESP_OK) { put_str(info.key, buf); n++; }
            free(buf);
        } else if (info.type == NVS_TYPE_I32) {
            int32_t v;
            if (nvs_get_i32(h, info.key, &v) == ESP_OK) { put_num(info.key, v); n++; }
        }
    }
    nvs_release_iterator(it);
    nvs_close(h);
    ESP_LOGI(TAG, "%d settings loaded", n);
}

static void writer(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        nvs_handle_t h;
        esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
        if (err == ESP_OK) {
            err = s_req.is_str ? nvs_set_str(h, s_req.key, s_req.str) : nvs_set_i32(h, s_req.key, s_req.num);
            if (err == ESP_OK) err = nvs_commit(h);
            nvs_close(h);
        }
        s_req.err = err;
        xSemaphoreGive(s_done);
    }
}

esp_err_t settings_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) return err;
    s_e = heap_caps_calloc(MAX_KEYS, sizeof(entry_t), MALLOC_CAP_SPIRAM);
    if (!s_e) s_e = calloc(MAX_KEYS, sizeof(entry_t));
    s_lock = xSemaphoreCreateMutex();
    s_write_lock = xSemaphoreCreateMutex();
    s_done = xSemaphoreCreateBinary();
    if (!s_e || !s_lock || !s_write_lock || !s_done) return ESP_ERR_NO_MEM;
    load_all();
    // Stack in internal memory on purpose: this is the one task that writes to flash.
    return xTaskCreate(writer, "settings", 4096, NULL, 4, &s_writer) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t settings_get_str(const char *key, char *out, size_t len, const char *def)
{
    esp_err_t err = ESP_ERR_NOT_FOUND;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const entry_t *e = find(key, false);
    if (e && e->kind == 2 && strlen(e->str) < len) { strlcpy(out, e->str, len); err = ESP_OK; }
    xSemaphoreGive(s_lock);
    if (err != ESP_OK) strlcpy(out, def ? def : "", len);
    return err;
}

int settings_get_int(const char *key, int def)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const entry_t *e = find(key, false);
    int v = e && e->kind == 1 ? (int)e->num : def;
    xSemaphoreGive(s_lock);
    return v;
}

static esp_err_t save(const char *key, const char *str, int32_t num, bool is_str)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);              // readers see the new value straight away
    if (is_str) put_str(key, str); else put_num(key, num);
    xSemaphoreGive(s_lock);
    xSemaphoreTake(s_write_lock, portMAX_DELAY);        // one save at a time
    s_req.key = key; s_req.str = str; s_req.num = num; s_req.is_str = is_str;
    xTaskNotifyGive(s_writer);
    xSemaphoreTake(s_done, portMAX_DELAY);              // as before: saved when this returns
    esp_err_t err = s_req.err;
    xSemaphoreGive(s_write_lock);
    return err;
}

esp_err_t settings_set_str(const char *key, const char *value) { return save(key, value, 0, true); }
esp_err_t settings_set_int(const char *key, int value) { return save(key, NULL, value, false); }
