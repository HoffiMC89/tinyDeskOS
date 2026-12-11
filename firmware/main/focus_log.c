#include "focus_log.h"
#include "demo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "net.h"
#include "settings.h"

// The first 256 KB of the "storage" area: a 16-byte heading, then one line per session, written one
// after the other into erased flash. Nothing is ever rewritten. Room for 21,000 sessions.
#define AREA      (256 * 1024)
#define HEAD      "DESKOS-FOCUS-1\0"
#define HEAD_LEN  16
#define KEEP_MAX  4096              // sessions held in memory for the statistics (the newest ones)

_Static_assert(sizeof(focus_rec_t) == 12, "a session line is 12 bytes");

static const char *TAG = "focus";
static const esp_partition_t *s_part;
static focus_rec_t *s_rec;
static int s_n;
static uint32_t s_next;             // where the next line goes in the area
static uint32_t s_saved;            // lines of s_rec already in flash, counted from s_first_off
static focus_rec_t s_wait[8];       // finished sessions on their way to flash
static volatile int s_wait_n;
static esp_timer_handle_t s_timer;

// The area words seen so far, in the order they first came up: a session line stores the position.
// Kept as one setting ("f_areas", one word per line), so the numbers stay the same over restarts.
static char s_area[FOCUS_AREAS][24];
static int s_areas;

static void areas_load(void)
{
    static char all[FOCUS_AREAS * 25];
    settings_get_str("f_areas", all, sizeof(all), "");
    for (char *p = all; *p && s_areas < FOCUS_AREAS; ) {
        size_t n = strcspn(p, "\n");
        if (n) snprintf(s_area[s_areas++], sizeof(s_area[0]), "%.*s", (int)n, p);
        p += n + (p[n] == '\n');
    }
}

// Demo mode: made-up sessions stand in for the record, and nothing is added to the real one.
static focus_rec_t s_demo_rec[32];
static int s_demo_n;
static bool s_demo;
void focus_log_demo(bool on) { if (on) s_demo_n = demo_focus_records(s_demo_rec, 32); s_demo = on; }

const char *focus_area_name(int id) { return s_demo ? demo_area_name(id) : id > 0 && id <= s_areas ? s_area[id - 1] : ""; }

int focus_area_id(const char *name)
{
    if (s_demo) return demo_area_id(name);          // the owner's list of area words is left alone
    char w[24];
    int n = 0;
    for (const char *p = name ? name : ""; *p && n < (int)sizeof(w) - 1; p++) if (*p != ',' && *p != '"' && *p != '\n' && *p != '\r') w[n++] = *p;
    while (n && w[n - 1] == ' ') n--;
    w[n] = 0;
    if (!n) return 0;
    for (int i = 0; i < s_areas; i++) if (!strcasecmp(s_area[i], w)) return i + 1;
    if (s_areas == FOCUS_AREAS) return 0;
    strlcpy(s_area[s_areas++], w, sizeof(s_area[0]));
    static char all[FOCUS_AREAS * 25];
    all[0] = 0;
    for (int i = 0; i < s_areas; i++) { strlcat(all, s_area[i], sizeof(all)); strlcat(all, "\n", sizeof(all)); }
    settings_set_str("f_areas", all);
    return s_areas;
}

int focus_log_count(void) { return s_demo ? s_demo_n : s_n; }
const focus_rec_t *focus_log_at(int i) { return s_demo ? &s_demo_rec[i] : &s_rec[i]; }
bool focus_log_is_sample(void) { return false; }

void focus_log_init(void)
{
    areas_load();
    s_rec = heap_caps_calloc(KEEP_MAX, sizeof(focus_rec_t), MALLOC_CAP_SPIRAM);
    if (!s_rec) { ESP_LOGE(TAG, "no memory for the session list"); return; }
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "storage");
    if (!s_part || s_part->size < AREA) { ESP_LOGW(TAG, "no storage area: sessions are kept until the next restart only"); s_part = NULL; return; }
    char head[HEAD_LEN];
    if (esp_partition_read(s_part, 0, head, HEAD_LEN) != ESP_OK) { s_part = NULL; return; }
    if (memcmp(head, HEAD, HEAD_LEN) != 0) {            // first start with focus mode: prepare the area once
        if (esp_partition_erase_range(s_part, 0, AREA) != ESP_OK || esp_partition_write(s_part, 0, HEAD, HEAD_LEN) != ESP_OK) {
            ESP_LOGE(TAG, "the storage area could not be prepared"); s_part = NULL; return;
        }
        ESP_LOGI(TAG, "storage area prepared for the session log");
    }
    static focus_rec_t page[256];
    s_next = HEAD_LEN;
    for (bool end = false; !end && s_next + sizeof(page) <= AREA; ) {
        if (esp_partition_read(s_part, s_next, page, sizeof(page)) != ESP_OK) break;
        for (int i = 0; i < 256; i++) {
            if (page[i].mark != 0xA5) { end = true; break; }
            if (s_n == KEEP_MAX) { memmove(s_rec, s_rec + 1, sizeof(focus_rec_t) * (KEEP_MAX - 1)); s_n--; }
            s_rec[s_n++] = page[i];
            s_next += sizeof(focus_rec_t);
        }
    }
    ESP_LOGI(TAG, "%d focus sessions on record", s_n);
}

// Runs in the timer task, whose stack is in internal memory: only such a task may write to flash.
static void flush(void *arg)
{
    while (s_wait_n > 0 && s_part) {
        if (s_next + sizeof(focus_rec_t) > AREA) { ESP_LOGW(TAG, "the session log is full"); s_wait_n = 0; break; }
        esp_err_t err = esp_partition_write(s_part, s_next, &s_wait[0], sizeof(focus_rec_t));
        if (err != ESP_OK) { ESP_LOGE(TAG, "a session could not be saved (%s)", esp_err_to_name(err)); break; }
        s_next += sizeof(focus_rec_t);
        if (board_lvgl_lock(1000)) {                    // the list is filled under the screen's lock
            memmove(s_wait, s_wait + 1, sizeof(s_wait[0]) * (s_wait_n - 1));
            s_wait_n--;
            board_lvgl_unlock();
        } else break;
    }
}

// Called from the screen (its lock is held).
void focus_log_add(time_t start, int planned, int actual, int end, int pauses, int area)
{
    if (s_demo) {                                   // a session run in demo mode shows up there and is not kept
        if (s_demo_n < 32) s_demo_rec[s_demo_n++] = (focus_rec_t){ (uint32_t)start, (uint16_t)planned, (uint16_t)actual, (uint8_t)end, (uint8_t)pauses, (uint8_t)area, 0xA5 };
        return;
    }
    focus_rec_t r = { (uint32_t)start, (uint16_t)planned, (uint16_t)actual, (uint8_t)end, (uint8_t)pauses, (uint8_t)area, 0xA5 };
    if (s_rec) {
        if (s_n == KEEP_MAX) { memmove(s_rec, s_rec + 1, sizeof(focus_rec_t) * (KEEP_MAX - 1)); s_n--; }
        s_rec[s_n++] = r;
    }
    ESP_LOGI(TAG, "session over: %d of %d min, %s, %d pause(s)", actual, planned,
             end == FOCUS_END_FINISHED ? "finished" : end == FOCUS_END_EARLY ? "ended early" : "cut by a meeting", pauses);
    if (!s_part || s_wait_n >= (int)(sizeof(s_wait) / sizeof(s_wait[0]))) return;
    s_wait[s_wait_n++] = r;
    if (!s_timer) {
        const esp_timer_create_args_t a = { .callback = flush, .name = "focuslog" };
        if (esp_timer_create(&a, &s_timer) != ESP_OK) return;
    }
    esp_timer_stop(s_timer);
    esp_timer_start_once(s_timer, 200 * 1000);
}

// Every stored session as CSV to the owner's Mac, which asked for it. Read straight from flash so
// sessions older than the ones in memory are included. Called from the update task.
void focus_log_send(const char *hub)
{
    if (!s_part) return;
    int lines = (int)((s_next - HEAD_LEN) / sizeof(focus_rec_t));
    size_t cap = 64 + (size_t)lines * 76;
    char *csv = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!csv) return;
    size_t len = (size_t)snprintf(csv, cap, "date,start,planned_min,actual_min,ended,pauses,area\n");
    for (int i = 0; i < lines && len + 76 < cap; i++) {
        focus_rec_t r;
        if (esp_partition_read(s_part, HEAD_LEN + (uint32_t)i * sizeof(r), &r, sizeof(r)) != ESP_OK || r.mark != 0xA5) break;
        time_t t = r.start; struct tm lt; char when[24];
        localtime_r(&t, &lt);
        strftime(when, sizeof(when), "%Y-%m-%d,%H:%M", &lt);
        len += (size_t)snprintf(csv + len, cap - len, "%s,%u,%u,%s,%u,%s\n", when, r.planned, r.actual,
                                r.end == FOCUS_END_FINISHED ? "finished" : r.end == FOCUS_END_EARLY ? "early" : "meeting", r.pauses, focus_area_name(r.area));
    }
    char url[128], host[64];
    snprintf(url, sizeof(url), "http://%s/deskos/focus", hub);
    strlcpy(host, hub, sizeof(host));
    char *colon = strchr(host, ':');
    if (colon) *colon = 0;
    netlog_add(host, "POST");
    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 6000, .method = HTTP_METHOD_POST };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    esp_http_client_set_header(c, "Content-Type", "text/csv");
    esp_http_client_set_post_field(c, csv, (int)len);
    esp_err_t err = esp_http_client_perform(c);
    ESP_LOGI(TAG, "%d sessions sent to the Mac: %s", lines, err == ESP_OK ? "ok" : esp_err_to_name(err));
    esp_http_client_cleanup(c);
    free(csv);
}
