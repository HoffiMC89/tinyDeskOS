#include "hs_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "owner_config.h"

// Which HubSpot pipelines are shown, and how their many stages fold into five columns. The last
// column is work already won and under way; the ones before it are the open pipeline.
typedef struct { const char *name; const char *ids[5]; } group_t;
typedef struct { const char *name; const char *id; group_t groups[5]; } pipe_cfg_t;

// The pipelines and their columns are this display's own: they come from the config file.
static const pipe_cfg_t PIPE[PIPES] = {
    OWN_PIPES
};
const char *hs_pipe_name(int pipe) { return PIPE[pipe >= 0 && pipe < PIPES ? pipe : 0].name; }

#define GROUPS 5
#define PER_GROUP (PIPE_DEALS / GROUPS)     // newest deals kept per column

void hs_body(char *out, size_t len, int pipe, int kind, const char *after, time_t now)
{
    const pipe_cfg_t *c = &PIPE[pipe];
    int n = snprintf(out, len, "{\"filterGroups\":[{\"filters\":[{\"propertyName\":\"pipeline\",\"operator\":\"EQ\",\"value\":\"%s\"},", c->id);
    if (kind == 0) {
        n += snprintf(out + n, len - n, "{\"propertyName\":\"dealstage\",\"operator\":\"IN\",\"values\":[");
        bool first = true;
        for (int g = 0; g < GROUPS; g++)
            for (int k = 0; k < 5 && c->groups[g].ids[k]; k++, first = false)
                n += snprintf(out + n, len - n, "%s\"%s\"", first ? "" : ",", c->groups[g].ids[k]);
        n += snprintf(out + n, len - n, "]}]}],\"properties\":[\"dealname\",\"amount\",\"amount_in_home_currency\",\"dealstage\",\"createdate\"],"
                                        "\"sorts\":[{\"propertyName\":\"createdate\",\"direction\":\"DESCENDING\"}],");
    } else {
        n += snprintf(out + n, len - n, "{\"propertyName\":\"hs_is_closed_won\",\"operator\":\"EQ\",\"value\":\"true\"},"
                                        "{\"propertyName\":\"closedate\",\"operator\":\"GTE\",\"value\":\"%lld000\"}]}],"
                                        "\"properties\":[\"amount\",\"amount_in_home_currency\"],", (long long)now - 30LL * 86400);
    }
    if (after && after[0]) n += snprintf(out + n, len - n, "\"after\":\"%s\",", after);
    snprintf(out + n, len - n, "\"limit\":200}");
}

void hs_begin(pipe_t *p, int pipe)
{
    memset(p, 0, sizeof(*p));
    snprintf(p->name, sizeof(p->name), "%s", PIPE[pipe].name);
    p->n_stages = GROUPS;
    for (int g = 0; g < GROUPS; g++) snprintf(p->stages[g].name, sizeof(p->stages[g].name), "%s", PIPE[pipe].groups[g].name);
}

static int group_of(int pipe, const char *stage)
{
    for (int g = 0; g < GROUPS; g++)
        for (int k = 0; k < 5 && PIPE[pipe].groups[g].ids[k]; k++)
            if (strcmp(PIPE[pipe].groups[g].ids[k], stage) == 0) return g;
    return -1;
}

static const char *prop(const cJSON *props, const char *key)
{
    const cJSON *v = cJSON_GetObjectItem(props, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}

// The deal's value in the company's currency, whole dollars (0 when none was entered).
static int amount_of(const cJSON *props)
{
    const char *a = prop(props, "amount_in_home_currency");
    if (!a[0]) a = prop(props, "amount");
    double v = atof(a);
    return v > 0 && v < 2e9 ? (int)(v + 0.5) : 0;
}

// "2026-12-05T17:50:57.072Z" (or milliseconds since 1970) to a time.
static time_t when_of(const char *s)
{
    int y, mo, d, h, mi, se;
    if (sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) == 6) {
        y -= mo <= 2;                       // days since 1970 (civil calendar)
        int era = y / 400, yoe = y - era * 400, doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        long days = era * 146097L + (yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468L;
        return (time_t)days * 86400 + h * 3600 + mi * 60 + se;
    }
    return (time_t)(atoll(s) / 1000);
}

// Deal names here often start with the owner's initials ("MJ | Acme", "DH / MJ | Acme"); the
// company is what matters on a small card. Also undoes the few HTML entities HubSpot can leave in.
static void clean_name(char *out, size_t len, const char *in)
{
    const char *bar = strstr(in, " | ");
    if (bar && bar - in <= 10) in = bar + 3;
    size_t n = 0;
    while (*in && n + 1 < len) {
        if (!strncmp(in, "&amp;", 5)) { out[n++] = '&'; in += 5; }
        else if (!strncmp(in, "&#39;", 5)) { out[n++] = '\''; in += 5; }
        else if (!strncmp(in, "&quot;", 6)) { out[n++] = '"'; in += 6; }
        else out[n++] = *in++;
    }
    while (n && (out[n - 1] & 0xC0) == 0x80) n--;                     // never end inside a UTF-8 character
    if (n && (out[n - 1] & 0x80) && *in) n--;
    out[n] = 0;
}

int hs_feed(pipe_t *p, int pipe, const char *json, time_t now, char *after, size_t after_len)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *results = cJSON_GetObjectItem(root, "results");
    if (after_len) after[0] = 0;
    if (!cJSON_IsArray(results)) { cJSON_Delete(root); return -1; }
    int n = 0, kept[GROUPS] = { 0 };
    for (int i = 0; i < p->n_deals; i++) kept[p->deals[i].stage_i]++;
    for (const cJSON *r = results->child; r; r = r->next, n++) {
        const cJSON *props = cJSON_GetObjectItem(r, "properties");
        int g = group_of(pipe, prop(props, "dealstage"));
        if (g < 0) continue;
        int amount = amount_of(props);
        time_t created = when_of(prop(props, "createdate"));
        bool is_new = created > now - 7 * 86400;
        p->stages[g].count++;
        p->stages[g].value += amount;
        if (g < GROUPS - 1) { p->total += amount; p->n_open++; p->new_7d += is_new; }
        if (kept[g] >= PER_GROUP || p->n_deals >= PIPE_DEALS) continue;
        kept[g]++;
        deal_t *d = &p->deals[p->n_deals++];
        clean_name(d->name, sizeof(d->name), prop(props, "dealname"));
        d->stage_i = g;
        d->amount = amount;
        d->created = created;
        d->is_new = is_new && g < GROUPS - 1;
    }
    const cJSON *next = cJSON_GetObjectItem(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "paging"), "next"), "after");
    if (cJSON_IsString(next) && after_len) snprintf(after, after_len, "%s", next->valuestring);
    cJSON_Delete(root);
    return n;
}

bool hs_feed_won(pipe_t *p, const char *json)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *results = cJSON_GetObjectItem(root, "results"), *total = cJSON_GetObjectItem(root, "total");
    bool ok = cJSON_IsArray(results);
    if (ok) {
        int n = 0;
        for (const cJSON *r = results->child; r; r = r->next, n++) p->won_value += amount_of(cJSON_GetObjectItem(r, "properties"));
        p->won_count = cJSON_IsNumber(total) && total->valueint > n ? total->valueint : n;
    }
    cJSON_Delete(root);
    return ok;
}

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "board.h"
#include "net.h"
#include "settings.h"
#include "ui.h"

static const char *TAG = "hubspot";

// Reads one pipeline into `p`. Returns the HTTP status of the last request (200 = all read).
static int read_pipe(pipe_t *p, int pipe, const char *token, time_t now)
{
    static char body[1400];
    char after[16] = "";
    int status = 0;
    hs_begin(p, pipe);
    for (int page = 0; page < 4; page++) {              // at most 800 deals in the stages shown
        hs_body(body, sizeof(body), pipe, 0, after, now);
        char *reply = net_http(HS_HOST, "POST", HS_URL, token, body, 400 * 1024, &status);
        int n = reply && status == 200 ? hs_feed(p, pipe, reply, now, after, sizeof(after)) : -1;
        free(reply);
        if (n < 0) return status == 200 ? -1 : status;
        if (!after[0]) break;
    }
    hs_body(body, sizeof(body), pipe, 1, "", now);
    char *reply = net_http(HS_HOST, "POST", HS_URL, token, body, 200 * 1024, &status);
    bool ok = reply && status == 200 && hs_feed_won(p, reply);
    free(reply);
    return ok ? 200 : status == 200 ? -1 : status;
}

// One round of this source; returns the milliseconds until the next one. Called by the data task.
int hs_step(void)
{
    static char token[160];
    static pipe_t *got;
    static time_t newest[PIPES];            // creation time of the newest deal already seen
    static bool first = true;
    static int misses;
    if (!got) got = heap_caps_calloc(PIPES, sizeof(pipe_t), MALLOC_CAP_SPIRAM);
    settings_get_str("hs_token", token, sizeof(token), "");
    if (!token[0] || !got) { return 30000; }   // not connected: sample data stays
    if (!net_time_is_set()) { return 3000; }
    time_t now = time(NULL);
    int status = 200;
    for (int i = 0; i < PIPES && status == 200; i++) status = read_pipe(&got[i], i, token, now);
    if (status == 200 && board_lvgl_lock(2000)) {
        dash_data_t *d = data_mut();
        memcpy(d->pipes, got, sizeof(pipe_t) * PIPES);
        d->hs_live = true;
        d->t_hs = time(NULL);
        d->rev++;
        for (int i = 0; i < PIPES; i++) {
            const deal_t *top = NULL;                // deals arrive newest first
            for (int k = 0; k < got[i].n_deals && !top; k++) if (got[i].deals[k].stage_i < got[i].n_stages - 1) top = &got[i].deals[k];
            if (top && !first && top->created > newest[i] && settings_get_int("n_deal", 1)) {
                char line[48];
                snprintf(line, sizeof(line), "New in %s · %s", got[i].name, got[i].stages[top->stage_i].name);
                ui_notify(NOTE_DEAL, top->name, line, UI_SCR_PIPELINE);
            }
            if (top && top->created > newest[i]) newest[i] = top->created;
        }
        board_lvgl_unlock();
        first = false;
        ESP_LOGI(TAG, "pipelines read: %d and %d open deals", got[0].n_open, got[1].n_open);
    } else if (status != 200) {
        ESP_LOGW(TAG, "pipelines not read (HTTP %d)", status);
        if (status != 401 && status != 403 && ++misses <= 3) { return 30 * 1000; }
    }
    misses = 0;
    return 10 * 60 * 1000;

}

#endif
