#include "meet_log.h"
#include "demo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "net.h"

// 64 KB of the "storage" area, right after the 256 KB of focus sessions: a 16-byte heading, then one
// line per meeting written into erased flash, never rewritten. Room for 5,400 meetings.
#define BASE      (256 * 1024)
#define AREA      (64 * 1024)
#define HEAD      "DESKOS-MEET-1\0\0"
#define HEAD_LEN  16
#define KEEP_MAX  1024

_Static_assert(sizeof(meet_rec_t) == 12, "a meeting line is 12 bytes");

static const char *TAG = "meetlog";
static const esp_partition_t *s_part;
static meet_rec_t *s_rec;
static int s_n;
static uint32_t s_next;
static meet_rec_t s_wait[8];
static volatile int s_wait_n;
static esp_timer_handle_t s_timer;

// Demo mode: made-up answers stand in for the record, and nothing is added to the real one.
static meet_rec_t s_demo_rec[24];
static int s_demo_n;
static bool s_demo;
void meet_log_demo(bool on) { if (on) s_demo_n = demo_meet_records(s_demo_rec, 24); s_demo = on; }

int meet_log_count(void) { return s_demo ? s_demo_n : s_n; }
const meet_rec_t *meet_log_at(int i) { return s_demo ? &s_demo_rec[i] : &s_rec[i]; }
bool meet_log_is_sample(void) { return false; }

static void keep(const meet_rec_t *r)
{
    if (!s_rec) return;
    if (s_n == KEEP_MAX) { memmove(s_rec, s_rec + 1, sizeof(meet_rec_t) * (KEEP_MAX - 1)); s_n--; }
    s_rec[s_n++] = *r;
}

void meet_log_init(void)
{
    s_rec = heap_caps_calloc(KEEP_MAX, sizeof(meet_rec_t), MALLOC_CAP_SPIRAM);
    if (!s_rec) { ESP_LOGE(TAG, "no memory for the meeting list"); return; }
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "storage");
    if (!s_part || s_part->size < BASE + AREA) { ESP_LOGW(TAG, "no storage area: kept until the next restart only"); s_part = NULL; return; }
    char head[HEAD_LEN];
    if (esp_partition_read(s_part, BASE, head, HEAD_LEN) != ESP_OK) { s_part = NULL; return; }
    if (memcmp(head, HEAD, HEAD_LEN) != 0) {            // first start with this record: prepare its area once
        if (esp_partition_erase_range(s_part, BASE, AREA) != ESP_OK || esp_partition_write(s_part, BASE, HEAD, HEAD_LEN) != ESP_OK) {
            ESP_LOGE(TAG, "the storage area could not be prepared"); s_part = NULL; return;
        }
        ESP_LOGI(TAG, "storage area prepared for the meeting record");
    }
    static meet_rec_t page[256];
    s_next = HEAD_LEN;
    for (bool end = false; !end && s_next + sizeof(page) <= AREA; ) {
        if (esp_partition_read(s_part, BASE + s_next, page, sizeof(page)) != ESP_OK) break;
        for (int i = 0; i < 256; i++) {
            if (page[i].mark != 0xA5) { end = true; break; }
            keep(&page[i]);
            s_next += sizeof(meet_rec_t);
        }
    }
    ESP_LOGI(TAG, "%d meetings on record", s_n);
}

// Runs in the timer task, whose stack is in internal memory: only such a task may write to flash.
static void flush(void *arg)
{
    while (s_wait_n > 0 && s_part) {
        if (s_next + sizeof(meet_rec_t) > AREA) { ESP_LOGW(TAG, "the meeting record is full"); s_wait_n = 0; break; }
        esp_err_t err = esp_partition_write(s_part, BASE + s_next, &s_wait[0], sizeof(meet_rec_t));
        if (err != ESP_OK) { ESP_LOGE(TAG, "a line could not be saved (%s)", esp_err_to_name(err)); break; }
        s_next += sizeof(meet_rec_t);
        if (board_lvgl_lock(1000)) {
            memmove(s_wait, s_wait + 1, sizeof(s_wait[0]) * (s_wait_n - 1));
            s_wait_n--;
            board_lvgl_unlock();
        } else break;
    }
}

static const char *word(int v) { return v == MEET_ACKED ? "acknowledged" : v == MEET_EXPIRED ? "expired" : "not shown"; }

void meet_log_add(const meet_rec_t *in)
{
    if (s_demo) { if (s_demo_n < 24) s_demo_rec[s_demo_n++] = *in; return; }    // shown in demo mode, not kept
    meet_rec_t r = *in;
    r.spare[0] = r.spare[1] = 0;
    r.mark = 0xA5;
    keep(&r);
    ESP_LOGI(TAG, "meeting warnings: five-minute %s, countdown %s (%d s before the start)", word(r.head), word(r.count), r.count == MEET_ACKED ? r.count_s : 0);
    if (!s_part || s_wait_n >= (int)(sizeof(s_wait) / sizeof(s_wait[0]))) return;
    s_wait[s_wait_n++] = r;
    if (!s_timer) {
        const esp_timer_create_args_t a = { .callback = flush, .name = "meetlog" };
        if (esp_timer_create(&a, &s_timer) != ESP_OK) return;
    }
    esp_timer_stop(s_timer);
    esp_timer_start_once(s_timer, 200 * 1000);
}

void meet_log_send(const char *hub)
{
    if (!s_part) return;
    int lines = (int)((s_next - HEAD_LEN) / sizeof(meet_rec_t));
    size_t cap = 96 + (size_t)lines * 72;
    char *csv = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!csv) return;
    size_t len = (size_t)snprintf(csv, cap, "date,meeting_start,five_min_warning,warning_answered_after_s,countdown,countdown_answered_s_before_start,on_time\n");
    for (int i = 0; i < lines && len + 72 < cap; i++) {
        meet_rec_t r;
        if (esp_partition_read(s_part, BASE + HEAD_LEN + (uint32_t)i * sizeof(r), &r, sizeof(r)) != ESP_OK || r.mark != 0xA5) break;
        time_t t = r.start; struct tm lt; char when[24], a[8] = "", b[8] = "";
        localtime_r(&t, &lt);
        strftime(when, sizeof(when), "%Y-%m-%d,%H:%M", &lt);
        if (r.head == MEET_ACKED) snprintf(a, sizeof(a), "%u", r.head_s);
        if (r.count == MEET_ACKED) snprintf(b, sizeof(b), "%d", r.count_s);
        len += (size_t)snprintf(csv + len, cap - len, "%s,%s,%s,%s,%s,%s\n", when, word(r.head), a, word(r.count), b,
                                r.count != MEET_ACKED ? "" : r.count_s >= 0 ? "yes" : "no");
    }
    char url[128], host[64];
    snprintf(url, sizeof(url), "http://%s/deskos/meetings", hub);
    strlcpy(host, hub, sizeof(host));
    char *colon = strchr(host, ':');
    if (colon) *colon = 0;
    netlog_add(host, "POST");
    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 6000, .method = HTTP_METHOD_POST };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    esp_http_client_set_header(c, "Content-Type", "text/csv");
    esp_http_client_set_post_field(c, csv, (int)len);
    esp_err_t err = esp_http_client_perform(c);
    ESP_LOGI(TAG, "%d meetings sent to the Mac: %s", lines, err == ESP_OK ? "ok" : esp_err_to_name(err));
    esp_http_client_cleanup(c);
    free(csv);
}
