#include "tasks.h"
#include "whats_new.h"
#include "updater.h"

#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mdns.h"
#include "net.h"
#include "settings.h"
#include "board.h"
#include "focus_log.h"
#include "meet_log.h"
#include "ui.h"

static const char *TAG = "updater";

#define CHECK_PERIOD_MS   30000
#define HEALTHY_AFTER_MS  60000   // a new firmware must run this long before it is kept

static char s_status[64] = "idle";
static char s_hub[64];

const char *updater_status(void) { return s_status; }

static void set_status(const char *s)
{
    strlcpy(s_status, s, sizeof(s_status));
    ESP_LOGI(TAG, "%s", s);
}

static void host_of(const char *hub, char *out, size_t len)
{
    strlcpy(out, hub, len);
    char *colon = strchr(out, ':');
    if (colon) *colon = 0;
}

// GET a small JSON document. Returns a malloc'd, NUL-terminated buffer or NULL.
static char *http_get_small(const char *url, int max)
{
    char host[64];
    host_of(s_hub, host, sizeof(host));
    netlog_add(host, "GET");

    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 4000, .method = HTTP_METHOD_GET };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    char *buf = NULL;
    if (esp_http_client_open(c, 0) != ESP_OK) goto out;
    int len = esp_http_client_fetch_headers(c);
    if (esp_http_client_get_status_code(c) != 200 || len > max) goto out;
    if (len <= 0) len = max;
    buf = calloc(1, len + 1);
    if (!buf) goto out;
    int got = 0, r;
    while (got < len && (r = esp_http_client_read(c, buf + got, len - got)) > 0) got += r;
    buf[got] = 0;
out:
    esp_http_client_cleanup(c);
    return buf;
}

// A short name for one particular build: the start of its fingerprint, as 16 hex digits.
static void build_id(const esp_app_desc_t *d, char out[17])
{
    for (int i = 0; i < 8; i++) snprintf(out + 2 * i, 3, "%02x", d->app_elf_sha256[i]);
}

static void remember_bad_version(void)
{
    const esp_partition_t *bad = esp_ota_get_last_invalid_partition();
    esp_app_desc_t d;
    if (bad && esp_ota_get_partition_description(bad, &d) == ESP_OK) {
        // Refused from now on is this one build, not its version number: a corrected build may
        // carry the same number.
        char id[17];
        build_id(&d, id);
        settings_set_str("ota_bad", d.version);
        settings_set_str("ota_badb", id);
        ESP_LOGW(TAG, "firmware %s (build %s) was rolled back; that build will not be installed again", d.version, id);
    }
}

void updater_confirm_now(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(running, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        set_status("new firmware confirmed");
    }
}

static void confirm_if_pending(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(running, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
        set_status("checking new firmware...");
        vTaskDelay(pdMS_TO_TICKS(HEALTHY_AFTER_MS));
        if (net_is_connected()) {
            updater_confirm_now();
            char line[240];
            whats_new_text(line, sizeof(line), esp_app_get_description()->version);
            if (board_lvgl_lock(2000)) {
                ui_notify(NOTE_ALERT, "Update installed", line, UI_SCR_SETTINGS);
                board_lvgl_unlock();
            }
        } else {
            set_status("new firmware has no Wi-Fi, rolling back");
            esp_ota_mark_app_invalid_rollback_and_reboot();
        }
    }
}

// The Mac offers appearance settings (names, theme, the owner's logo) under an id. Taken once per id,
// and only these keys: nothing else can be changed this way.
static void look_fetch(const char *id)
{
    extern volatile bool g_look_dirty;
    static const char *const TEXT[] = { "brand", "name_work", "name_me", "logo_a", "logo_b" }, *const NUM[] = { "look", "logo", "logo_w" };
    char url[160];
    snprintf(url, sizeof(url), "http://%s/deskos/look.txt", s_hub);
    char *body = http_get_small(url, 9000);
    if (!body) return;
    int n = 0;
    for (char *line = body, *end; line && *line; line = end) {
        end = strchr(line, '\n');
        if (end) *end++ = 0;
        char *v = strchr(line, ' ');
        if (!v) continue;
        *v++ = 0;
        for (int i = 0; i < 5; i++) if (!strcmp(line, TEXT[i])) { settings_set_str(line, strcmp(v, "-") ? v : ""); n++; }
        for (int i = 0; i < 3; i++) if (!strcmp(line, NUM[i])) { settings_set_int(line, atoi(v)); n++; }
    }
    free(body);
    if (!n) return;
    settings_set_str("look_id", id);
    g_look_dirty = true;
    ESP_LOGI(TAG, "appearance: %d settings taken from the Mac", n);     // no values in the log
}

static void try_update(void)
{
    // The question also tells the Mac which version is running here and whether it has been kept,
    // so `deskos deploy` can say for certain that an update arrived, plus three touch counters
    // (taps seen, chip faults, chip restarts) for `deskos status`. Nothing else is sent.
    char url[320], bad0[32], badb[20], mine[17], look_id[20];
    settings_get_str("look_id", look_id, sizeof(look_id), "");
    build_id(esp_app_get_description(), mine);
    settings_get_str("ota_badb", badb, sizeof(badb), "");
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_ota_img_states_t st = ESP_OTA_IMG_VALID;
    esp_ota_get_state_partition(run, &st);
    settings_get_str("ota_bad", bad0, sizeof(bad0), "");
    unsigned taps, faults, restarts;                 // touch health: taps seen, chip faults, chip restarts
    board_touch_stats(&taps, &faults, &restarts);
    snprintf(url, sizeof(url), "http://%s/deskos/manifest.json?v=%s&s=%s&bad=%s&b=%s&bb=%s&t=%u.%u.%u&l=%s", s_hub,
             esp_app_get_description()->version, st == ESP_OTA_IMG_PENDING_VERIFY ? "testing" : "kept", bad0, mine, badb,
             taps, faults, restarts, look_id);
    // The Mac usually isn't serving; don't log a connection error every 30 s.
    static const char *quiet[] = { "esp-tls", "transport_base", "HTTP_CLIENT" };
    for (int i = 0; i < 3; i++) esp_log_level_set(quiet[i], ESP_LOG_NONE);
    char *body = http_get_small(url, 4096);
    for (int i = 0; i < 3; i++) esp_log_level_set(quiet[i], ESP_LOG_WARN);
    if (!body) return;  // Mac not serving: the normal case

    cJSON *root = cJSON_Parse(body);
    free(body);
    // `deskos focus-export` is running on the Mac and asks for the record of focus sessions.
    const char *want = cJSON_GetStringValue(cJSON_GetObjectItem(root, "want"));
    if (want && !strcmp(want, "focus")) { focus_log_send(s_hub); meet_log_send(s_hub); }
    const char *look = cJSON_GetStringValue(cJSON_GetObjectItem(root, "look"));
    if (look && look[0] && strlen(look) < sizeof(look_id) && strcmp(look, look_id)) look_fetch(look);
    cJSON *fw = cJSON_GetObjectItem(root, "firmware");
    const char *ver = cJSON_GetStringValue(cJSON_GetObjectItem(fw, "version"));
    const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(fw, "path"));
    const esp_app_desc_t *me = esp_app_get_description();
    char bad[32];
    settings_get_str("ota_bad", bad, sizeof(bad), "");

    // With a build name in the offer: take any build that is neither the one running nor the one
    // that failed here. Without one (an older Mac tool): go by the version number as before.
    const char *build = cJSON_GetStringValue(cJSON_GetObjectItem(fw, "build"));
    bool wanted = build && build[0] ? strcmp(build, mine) != 0 && strcmp(build, badb) != 0
                                    : ver && strcmp(ver, me->version) != 0 && strcmp(ver, bad) != 0;
    if (ver && path && path[0] == '/' && wanted) {
        char status[64];
        snprintf(status, sizeof(status), "downloading %s...", ver);
        set_status(status);
        snprintf(url, sizeof(url), "http://%s%s", s_hub, path);

        char host[64];
        host_of(s_hub, host, sizeof(host));
        netlog_add(host, "GET");
        esp_http_client_config_t http = { .url = url, .timeout_ms = 10000, .keep_alive_enable = true };
        esp_https_ota_config_t ota = { .http_config = &http };
        // esp_https_ota writes to the idle slot and, because signed apps are required,
        // rejects the image unless its signature verifies.
        // Data downloads wait while the update comes in: competing with them (the calendar file
        // above all) made updates over Wi-Fi time out and start over.
        net_http_pause();
        esp_err_t err = esp_https_ota(&ota);
        net_http_resume();
        if (err == ESP_OK) {
            set_status("update installed, restarting");
            cJSON_Delete(root);
            vTaskDelay(pdMS_TO_TICKS(500));
            esp_restart();
        }
        snprintf(status, sizeof(status), "update %s rejected (%s)", ver, esp_err_to_name(err));
        set_status(status);
    }
    cJSON_Delete(root);
}

static void updater_task(void *arg)
{
    remember_bad_version();
    net_wait_connected(portMAX_DELAY);
    confirm_if_pending();
    set_status("up to date");
    try_update();           // straight away, so the Mac hears that the new version has been kept
    for (;;) {
        if (net_is_connected()) try_update();
        vTaskDelay(pdMS_TO_TICKS(CHECK_PERIOD_MS));
    }
}

esp_err_t updater_start(void)
{
    settings_get_str("hub", s_hub, sizeof(s_hub), "deskos-hub.local:8787");
    mdns_init();  // lets "*.local" hub names resolve; the device does not advertise any service
    return task_start("updater", updater_task, 8192, 3, -1, false) ? ESP_OK : ESP_FAIL;
}
