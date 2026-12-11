#include "tk_api.h"
#include "demo.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "net.h"
#include "settings.h"

// ---------------------------------------------------------------- reading Slack's reply

// Unescapes the JSON string that follows "content":" in place and returns it.
char *tk_content(char *reply)
{
    if (!reply || !strstr(reply, "\"ok\":true")) return NULL;
    char *s = strstr(reply, "\"content\":\"");
    if (!s) return NULL;
    s += 11;
    char *w = s;
    for (char *r = s; *r && *r != '"'; r++) {
        if (*r != '\\') { *w++ = *r; continue; }
        r++;
        if (!*r) break;
        if (*r == 'n') *w++ = '\n';
        else if (*r == 't') *w++ = ' ';
        else if (*r == 'r') ;
        else if (*r == 'u') {
            unsigned cp = 0;
            if (sscanf(r + 1, "%4x", &cp) != 1) break;
            r += 4;
            if (cp >= 0xD800 && cp <= 0xDFFF) continue;                // half of an emoji: not shown anyway
            if (cp < 0x80) *w++ = (char)cp;
            else if (cp < 0x800) { *w++ = (char)(0xC0 | (cp >> 6)); *w++ = (char)(0x80 | (cp & 0x3F)); }
            else { *w++ = (char)(0xE0 | (cp >> 12)); *w++ = (char)(0x80 | ((cp >> 6) & 0x3F)); *w++ = (char)(0x80 | (cp & 0x3F)); }
        } else *w++ = *r;                                              // \" \\ \/
    }
    *w = 0;
    return s;
}

// ---------------------------------------------------------------- canvas text -> tasks

// Copies markdown as plain text the display's fonts can draw: links become their text, emphasis
// marks and emoji codes go, typographic quotes and arrows become plain ones.
static void clean(char *dst, size_t cap, const char *s, const char *e)
{
    size_t n = 0;
#define PUT(c) do { if (n + 1 < cap && !((c) == ' ' && (!n || dst[n - 1] == ' '))) dst[n++] = (c); } while (0)
    while (s < e) {
        unsigned char c = (unsigned char)*s;
        if (c == '[') {                                                // [text](url) -> text
            const char *close = memchr(s, ']', e - s);
            if (close && close + 1 < e && close[1] == '(') {
                const char *end = memchr(close, ')', e - close);
                if (end) {
                    char inner[160];
                    clean(inner, sizeof(inner), s + 1, close);
                    for (char *p = inner; *p; p++) PUT(*p);
                    s = end + 1;
                    continue;
                }
            }
        }
        if (c == '*' || c == '`' || (c == '~' && s + 1 < e && s[1] == '~')) { s += c == '~' ? 2 : 1; continue; }
        if (c == ':' && (!n || dst[n - 1] == ' ') && s + 2 < e && islower((unsigned char)s[1])) {   // :emoji_code:
            const char *q = s + 1;
            while (q < e && (islower((unsigned char)*q) || *q == '_')) q++;
            if (q < e && *q == ':' && q - s > 2) { s = q + 1; continue; }
        }
        if (c < 0x80) { PUT(c < 0x20 ? ' ' : (char)c); s++; continue; }
        unsigned cp = 0;
        int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (s + len > e) break;
        if (len == 2) cp = ((c & 0x1F) << 6) | (s[1] & 0x3F);
        else if (len == 3) cp = ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        if (cp == 0xA0) PUT(' ');
        else if ((cp >= 0xA1 && cp <= 0xFF) || cp == 0x2013 || cp == 0x2014 || cp == 0x2026) { if (n + len < cap) { memcpy(dst + n, s, len); n += len; } }
        else if (cp == 0x2018 || cp == 0x2019) PUT('\'');
        else if (cp == 0x201C || cp == 0x201D) PUT('"');
        else if (cp == 0x2192) { PUT('-'); PUT('>'); }
        else if (cp == 0x2022) { if (n + 2 < cap) { dst[n++] = (char)0xC2; dst[n++] = (char)0xB7; } }
        s += len;
    }
#undef PUT
    while (n && dst[n - 1] == ' ') n--;
    dst[n] = 0;
}

static void add_src(char *src, size_t cap, const char *tag, size_t len)
{
    static const struct { const char *tag, *name; } MAP[] = {
        { "SL-TAG", "Slack" }, { "SL", "Slack" }, { "GM", "Gmail" }, { "GR", "Granola" }, { "FF", "Fireflies" }, { "CAL", "Calendar" } };
    for (size_t i = 0; i < sizeof(MAP) / sizeof(MAP[0]); i++) {
        if (strlen(MAP[i].tag) != len || strncmp(MAP[i].tag, tag, len) || strstr(src, MAP[i].name)) continue;
        if (src[0]) strlcat(src, " \xC2\xB7 ", cap);
        strlcat(src, MAP[i].name, cap);
        return;
    }
}

static bool has_word(const char *s, const char *word)
{
    size_t n = strlen(word);
    for (; *s; s++) if (!strncasecmp(s, word, n)) return true;
    return false;
}

// One checklist line: "Area · Task · due · people · [TAGS] [link](url) `context note`".
static void parse_line(const char *p, const char *e, task_t *t)
{
    const char *b1 = memchr(p, '`', e - p), *b2 = NULL, *head_end = e;
    if (b1) for (const char *q = e - 1; q > b1; q--) if (*q == '`') { b2 = q; break; }
    if (b1 && b2) { clean(t->note, sizeof(t->note), b1 + 1, b2); head_end = b1; }

    char head[1200];
    size_t n = 0;
    for (const char *s = p; s < head_end && n + 1 < sizeof(head); s++) {
        if (*s == '[') {
            const char *close = memchr(s, ']', head_end - s);
            if (close) {
                bool tag = close > s + 1;
                for (const char *q = s + 1; q < close; q++) if (!isupper((unsigned char)*q) && *q != '-') tag = false;
                bool link = close + 1 < head_end && close[1] == '(';
                if (tag && !link) { add_src(t->src, sizeof(t->src), s + 1, close - s - 1); s = close; continue; }
                const char *end = link ? memchr(close, ')', head_end - close) : NULL;
                if (end) { s = end; continue; }                        // the link back to the source
            }
        }
        head[n++] = *s;
    }
    head[n] = 0;

    char *f[12];
    int nf = 0;
    for (char *s = head; s && nf < 12;) {
        f[nf++] = s;
        char *sep = strstr(s, " \xC2\xB7 ");
        if (sep) { *sep = 0; s = sep + 4; } else s = NULL;
    }
    for (int i = 0; i < nf; i++) {                                     // trim
        while (*f[i] == ' ') f[i]++;
        char *end = f[i] + strlen(f[i]);
        while (end > f[i] && (end[-1] == ' ' || (end[-1] == (char)0xB7 && end - 2 >= f[i] && end[-2] == (char)0xC2))) end -= end[-1] == ' ' ? 1 : 2;
        *end = 0;
    }
    while (nf > 1 && !f[nf - 1][0]) nf--;
    int t0 = nf > 1 ? 1 : 0, t1 = nf >= 4 ? nf - 3 : nf >= 2 ? 1 : 0;   // the title's fields
    if (nf > 1) clean(t->area, sizeof(t->area), f[0], f[0] + strlen(f[0]));
    if (nf >= 4) clean(t->who, sizeof(t->who), f[nf - 1], f[nf - 1] + strlen(f[nf - 1]));
    if (nf >= 3) { const char *d = f[nf >= 4 ? nf - 2 : 2]; clean(t->due, sizeof(t->due), d, d + strlen(d)); }
    char title[400] = "";
    for (int i = t0; i <= t1; i++) { if (i > t0) strlcat(title, " \xC2\xB7 ", sizeof(title)); strlcat(title, f[i], sizeof(title)); }
    clean(t->title, sizeof(t->title), title, title + strlen(title));
    t->urgent = has_word(t->due, "today") || has_word(t->due, "overdue");
    uint32_t h = 2166136261u;
    for (const char *s = t->area; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    for (const char *s = t->title; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    t->key = h ? h : 1;
}

int tk_parse(const char *md, task_t *out, int max)
{
    int n = 0, prio = 0;
    for (const char *p = md; p && *p && n < max;) {
        const char *e = strchr(p, '\n');
        if (!e) e = p + strlen(p);
        if (p[0] == '#') {                                             // only the lists under "# P1" to "# P4"
            const char *h = p;
            while (*h == '#') h++;
            while (*h == ' ') h++;
            prio = (h[0] == 'P' && h[1] >= '1' && h[1] <= '4' && !isalnum((unsigned char)h[2])) ? h[1] - '0' : h - p == 2 ? 0 : prio;
        } else if (prio && e - p > 6 && (p[0] == '*' || p[0] == '-') && p[1] == ' ' && p[2] == '[' && p[4] == ']' && p[5] == ' ') {
            task_t *t = &out[n];
            memset(t, 0, sizeof(*t));
            t->prio = (uint8_t)prio;
            t->done = p[3] == 'x' || p[3] == 'X';
            t->off = (uint32_t)(p - md);
            t->len = (uint32_t)(e - p);
            parse_line(p + 6, e, t);
            if (t->title[0]) n++;
        }
        p = *e ? e + 1 : e;
    }
    return n;
}

void tk_snippet(const task_t *t, char *out, size_t len)
{
    const char *best = t->title;
    size_t best_n = 0;
    for (const char *s = t->title; *s;) {
        const char *q = s;
        while (*q && (isalnum((unsigned char)*q) || *q == ' ' || *q == '-' || *q == ',' || *q == '.')) q++;
        if ((size_t)(q - s) > best_n) { best = s; best_n = q - s; }
        s = *q ? q + 1 : q;
    }
    while (best_n && *best == ' ') { best++; best_n--; }
    if (best_n > 60) best_n = 60;
    while (best_n && best[best_n - 1] == ' ') best_n--;
    if (best_n >= len) best_n = len - 1;
    memcpy(out, best, best_n);
    out[best_n] = 0;
}

bool tk_line_json(const char *md, const task_t *t, bool done, char *out, size_t len)
{
    const char *l = md + t->off;
    if (t->len < 7 || l[2] != '[' || l[4] != ']') return false;
    size_t n = 0;
    for (uint32_t i = 0; i < t->len; i++) {
        unsigned char c = i == 3 ? (done ? 'x' : ' ') : (unsigned char)l[i];
        if (n + 8 >= len) return false;
        if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = (char)c; }
        else if (c < 0x20) n += snprintf(out + n, 7, "\\u%04x", c);
        else out[n++] = (char)c;
    }
    out[n] = 0;
    return true;
}

// ---------------------------------------------------------------- the tasks on screen

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define BIG_CALLOC(n, size) heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM)
#else
#define BIG_CALLOC(n, size) calloc(n, size)
#endif

task_t *tk_store(void)
{
    static task_t *s;
    if (!s) s = BIG_CALLOC(TASKS_MAX, sizeof(task_t));
    return s;
}

// Ticks made here that the canvas does not show yet. Kept over a restart.
#define PEND_MAX 8
static struct { uint32_t key; bool want; uint8_t tries; } s_pend[PEND_MAX];
static int s_np = -1;

static void pend_load(void)
{
    if (s_np >= 0) return;
    char buf[160];
    s_np = 0;
    settings_get_str("tk_pend", buf, sizeof(buf), "");
    for (char *p = buf; *p && s_np < PEND_MAX;) {
        unsigned key; int want, used = 0;
        if (sscanf(p, "%x:%d;%n", &key, &want, &used) != 2 || !used) break;
        s_pend[s_np].key = key; s_pend[s_np].want = want; s_pend[s_np++].tries = 0;
        p += used;
    }
}

static void pend_save(void)
{
    char buf[160] = "";
    for (int i = 0; i < s_np; i++) { char one[16]; snprintf(one, sizeof(one), "%x:%d;", (unsigned)s_pend[i].key, s_pend[i].want); strlcat(buf, one, sizeof(buf)); }
    settings_set_str("tk_pend", buf);
}

static int pend_find(uint32_t key) { for (int i = 0; i < s_np; i++) if (s_pend[i].key == key) return i; return -1; }
static void pend_drop(int i) { memmove(&s_pend[i], &s_pend[i + 1], sizeof(s_pend[0]) * (--s_np - i)); }

bool tk_can_write(void) { char v[4]; settings_get_str("tk_write", v, sizeof(v), "0"); return v[0] == '1'; }

void tk_show(const task_t *got, int n)
{
    task_t *s = tk_store();
    dash_data_t *d = data_mut();
    if (!s) return;
    pend_load();
    if (n > TASKS_MAX) n = TASKS_MAX;
    if (got != s) memcpy(s, got, sizeof(task_t) * n);
    bool changed = false;
    for (int k = s_np - 1; k >= 0; k--) {
        int at = -1;
        for (int i = 0; i < n; i++) if (s[i].key == s_pend[k].key) at = i;
        if (at < 0 || s[at].done == s_pend[k].want) { pend_drop(k); changed = true; }    // gone, or the canvas agrees now
        else { s[at].done = s_pend[k].want; s[at].wait = true; }
    }
    if (changed) pend_save();
    d->tasks = s;
    d->n_tasks = n;
    d->rev++;
}

void tk_toggle(int index)
{
    if (demo_on()) {                                // demo mode: tick the made-up task on screen, write nothing anywhere
        data_demo_toggle_task(index);
        return;
    }
    dash_data_t *d = data_mut();
    task_t *s = tk_store();
    if (!s || index < 0 || index >= d->n_tasks) return;
    pend_load();
    task_t *t = &s[index];
    t->done = !t->done;
    int k = pend_find(t->key);
    if (k >= 0) { pend_drop(k); t->wait = false; }                     // back to what the canvas says
    else {
        if (s_np == PEND_MAX) pend_drop(0);
        s_pend[s_np].key = t->key; s_pend[s_np].want = t->done; s_pend[s_np++].tries = 0;
        t->wait = true;
    }
    if (d->tasks_live) { pend_save(); if (tk_can_write()) net_refresh_one(NET_SRC_TASKS); }
}

int tk_open_count(int prio, int *urgent)
{
    const dash_data_t *d = data_get();
    int n = 0, u = 0;
    for (int i = 0; i < d->n_tasks; i++) if (d->tasks[i].prio == prio && !d->tasks[i].done) { n++; u += d->tasks[i].urgent; }
    if (urgent) *urgent = u;
    return n;
}

void tk_demo(dash_data_t *d) { tk_demo_into(d, tk_store()); }

void tk_demo_into(dash_data_t *d, task_t *s)
{
    static const struct { int prio; const char *area, *title, *due, *who, *src, *note; } S[] = {
        { 1, "Sales", "Send the revised proposal to Northwind Manufacturing", "today", "Dana Whitfield", "Gmail",
          "Dana asked for the two-phase option with a fixed price for phase one. She needs it before her board meets on Thursday." },
        { 1, "Finance", "Approve the December contractor invoices", "today", "Grace", "Slack", "Four invoices are waiting. Two are above the usual limit and need a second look." },
        { 1, "Team", "Give feedback on the product demo script", "this week", "Phil", "Granola", "Phil wants the opening shortened and one real customer example added." },
        { 1, "Legal", "Review the updated master services agreement", "this week", "Sample counsel", "Gmail", "Changes are in sections 4 and 9. The liability cap moved." },
        { 1, "Ops", "Pick the date for the January planning day", "this week", "Grace, Phil", "Slack", "Three dates are proposed. The room is free on two of them." },
        { 1, "Sales", "Call Acme Machining about the pilot extension", "next week", "Sample contact", "Fireflies", "They asked for two more months at the pilot price." },
        { 2, "Marketing", "Outline the Q1 webinar series", "next week", "Sample colleague", "Slack", "Three topics, one a month. Speakers are not confirmed." },
        { 2, "Product", "Decide on the dashboard export format", "next week", "Phil", "Granola", "PDF or spreadsheet. Customers asked for both." },
        { 3, "Admin", "Renew the design tool subscription", "open", "", "Gmail", "Renews automatically on the 20th." },
    };
    if (!s) return;
    int n = sizeof(S) / sizeof(S[0]);
    memset(s, 0, sizeof(task_t) * n);
    for (int i = 0; i < n; i++) {
        task_t *t = &s[i];
        t->prio = (uint8_t)S[i].prio; t->key = 100 + i;
        strlcpy(t->area, S[i].area, sizeof(t->area)); strlcpy(t->title, S[i].title, sizeof(t->title));
        strlcpy(t->due, S[i].due, sizeof(t->due)); strlcpy(t->who, S[i].who, sizeof(t->who));
        strlcpy(t->src, S[i].src, sizeof(t->src)); strlcpy(t->note, S[i].note, sizeof(t->note));
        t->urgent = !strcmp(S[i].due, "today");
    }
    d->tasks = s; d->n_tasks = n; d->tasks_live = false; d->t_tasks = 0;
}

// ---------------------------------------------------------------- device: read, and tick in Slack

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "board.h"
#include "ui.h"

static const char *TAG = "tasks";
#define TK_API "https://slack.com/api/"

// The id of the one canvas section that holds `text`; false unless Slack names exactly one.
static bool lookup(const char *token, const char *canvas, const char *text, char *id, size_t len)
{
    char body[240];
    int status = 0;
    snprintf(body, sizeof(body), "{\"canvas_id\":\"%s\",\"criteria\":{\"contains_text\":\"%s\"}}", canvas, text);
    char *reply = net_http(TK_HOST, "POST", TK_API "canvases.sections.lookup", token, body, 16 * 1024, &status);
    bool ok = false;
    const char *first = reply && status == 200 && strstr(reply, "\"ok\":true") ? strstr(reply, "\"id\":\"") : NULL;
    if (first && !strstr(first + 6, "\"id\":\"")) {
        const char *end = strchr(first + 6, '"');
        if (end && (size_t)(end - first - 6) < len) { memcpy(id, first + 6, end - first - 6); id[end - first - 6] = 0; ok = true; }
    }
    free(reply);
    return ok;
}

// Ticks (or clears) one checklist item in the canvas. It only writes when Slack points at that item
// alone: the item and its neighbour in the list must have different ids, otherwise the id stands for
// the whole list and replacing it would wipe the other tasks.
static bool write_one(const char *token, const char *canvas, const char *md, const task_t *got, int n, int i, bool done)
{
    int nb = i > 0 && got[i - 1].prio == got[i].prio ? i - 1 : i + 1 < n && got[i + 1].prio == got[i].prio ? i + 1 : -1;
    char mine[64], other[64], id[64], id2[64];
    if (nb < 0) return false;
    tk_snippet(&got[i], mine, sizeof(mine));
    tk_snippet(&got[nb], other, sizeof(other));
    if (strlen(mine) < 8 || strlen(other) < 8 || !strcmp(mine, other)) return false;
    if (!lookup(token, canvas, mine, id, sizeof(id)) || !lookup(token, canvas, other, id2, sizeof(id2)) || !strcmp(id, id2)) {
        ESP_LOGW(TAG, "tick not written: Slack did not point at one item");
        return false;
    }
    size_t cap = got[i].len * 2 + 400;
    char *body = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM);
    if (!body) return false;
    int at = snprintf(body, cap, "{\"canvas_id\":\"%s\",\"changes\":[{\"operation\":\"replace\",\"section_id\":\"%s\","
                                 "\"document_content\":{\"type\":\"markdown\",\"markdown\":\"", canvas, id);
    bool ok = tk_line_json(md, &got[i], done, body + at, cap - at - 16);
    if (ok) {
        strlcat(body, "\\n\"}}]}", cap);
        int status = 0;
        char *reply = net_http(TK_HOST, "POST", TK_API "canvases.edit", token, body, 4096, &status);
        ok = reply && status == 200 && strstr(reply, "\"ok\":true");
        if (!ok) ESP_LOGW(TAG, "tick refused by Slack (HTTP %d)", status);
        free(reply);
    }
    free(body);
    return ok;
}

int tk_step(void)
{
    static char token[160], canvas[24];
    static task_t *got;
    static int misses;
    if (!got) got = heap_caps_calloc(TASKS_MAX, sizeof(task_t), MALLOC_CAP_SPIRAM);
    settings_get_str("tk_token", token, sizeof(token), "");
    settings_get_str("tk_canvas", canvas, sizeof(canvas), "");
    if (!token[0] || !canvas[0] || !got) return 30000;                 // not connected: sample tasks stay
    char body[64];
    int status = 0;
    snprintf(body, sizeof(body), "{\"canvas_id\":\"%s\"}", canvas);
    char *reply = net_http(TK_HOST, "POST", TK_API "canvases.getContent", token, body, 900 * 1024, &status);
    char *md = status == 200 ? tk_content(reply) : NULL;
    if (!md) {
        ESP_LOGW(TAG, "canvas not read (HTTP %d)", status);
        free(reply);
        if (++misses <= 3) return 30 * 1000;
        misses = 0;
        return 5 * 60 * 1000;
    }
    misses = 0;
    int n = tk_parse(md, got, TASKS_MAX);

    struct { uint32_t key; bool want; } todo[PEND_MAX];
    int n_todo = 0, left = 0;
    if (tk_can_write() && board_lvgl_lock(2000)) {
        pend_load();
        for (int k = 0; k < s_np; k++) todo[n_todo].key = s_pend[k].key, todo[n_todo++].want = s_pend[k].want;
        board_lvgl_unlock();
    }
    for (int k = 0; k < n_todo; k++) {
        int at = -1;
        for (int i = 0; i < n; i++) if (got[i].key == todo[k].key) at = i;
        if (at < 0 || got[at].done == todo[k].want) continue;
        bool ok = write_one(token, canvas, md, got, n, at, todo[k].want);
        if (ok) got[at].done = todo[k].want;                           // tk_show() then sees the canvas agree
        else if (board_lvgl_lock(2000)) {
            int p = pend_find(todo[k].key);
            if (p >= 0 && ++s_pend[p].tries >= 3) {                    // give up: show the canvas's state again
                pend_drop(p);
                pend_save();
                ui_notify(NOTE_ALERT, "Not ticked in Slack", got[at].title, UI_SCR_TASKS);
            } else left++;
            board_lvgl_unlock();
        }
    }
    free(reply);
    if (board_lvgl_lock(2000)) {
        tk_show(got, n);
        data_mut()->tasks_live = true;
        data_mut()->t_tasks = time(NULL);
        board_lvgl_unlock();
    }
    ESP_LOGI(TAG, "canvas read: %d tasks", n);
    return left ? 20 * 1000 : 5 * 60 * 1000;
}

#endif
