#include "mkt_api.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "cJSON.h"
#include "owner_config.h"

static const struct { const char *yahoo; const char *sym; const char *name; bool is_index; } MKT_SYMBOLS[] = { OWN_MARKETS };   // from the config file
#define MKT_N ((int)(sizeof(MKT_SYMBOLS) / sizeof(MKT_SYMBOLS[0])))

int mkt_count(void) { return MKT_N < DATA_MAX ? MKT_N : DATA_MAX; }

void mkt_url(char *out, size_t len, int i)
{
    snprintf(out, len, "https://query1.finance.yahoo.com/v8/finance/chart/%s?interval=30m&range=1d", MKT_SYMBOLS[i].yahoo);
}

static double jnum(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItem(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}

bool mkt_parse(const char *json, int i, quote_t *q, bool *open, char *note, size_t note_len)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *res = cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "chart"), "result"), 0);
    const cJSON *meta = cJSON_GetObjectItem(res, "meta");
    double price = jnum(meta, "regularMarketPrice"), prev = jnum(meta, "chartPreviousClose");
    if (price <= 0 || prev <= 0) { cJSON_Delete(root); return false; }

    memset(q, 0, sizeof(*q));
    strlcpy(q->sym, MKT_SYMBOLS[i].sym, sizeof(q->sym));
    strlcpy(q->name, MKT_SYMBOLS[i].name, sizeof(q->name));
    q->is_index = MKT_SYMBOLS[i].is_index;
    q->price_cents = (int)(price * 100 + 0.5);
    double ch = (price - prev) / prev * 10000;
    q->change_bp = (int)(ch < 0 ? ch - 0.5 : ch + 0.5);

    // Intraday closes (some are null), resampled to the 14 points the sparkline draws.
    double pts[64];
    int n = 0;
    pts[n++] = prev;
    const cJSON *closes = cJSON_GetObjectItem(cJSON_GetArrayItem(
        cJSON_GetObjectItem(cJSON_GetObjectItem(res, "indicators"), "quote"), 0), "close");
    const cJSON *c;
    cJSON_ArrayForEach(c, closes) if (cJSON_IsNumber(c) && n < 63) pts[n++] = c->valuedouble;
    pts[n++] = price;
    for (int k = 0; k < 14; k++) q->series[k] = (int)(pts[k * (n - 1) / 13] * 100);

    const cJSON *reg = cJSON_GetObjectItem(cJSON_GetObjectItem(meta, "currentTradingPeriod"), "regular");
    long start = (long)jnum(reg, "start"), end = (long)jnum(reg, "end"), now = (long)time(NULL);
    *open = now >= start && now < end;
    long left = *open ? end - now : start - now;
    if (*open) snprintf(note, note_len, "Closes in %ld h %02ld min", left / 3600, (left % 3600) / 60);
    else if (left > 0 && left < 12 * 3600) snprintf(note, note_len, "Opens in %ld h %02ld min", left / 3600, (left % 3600) / 60);
    else snprintf(note, note_len, "Market closed");
    cJSON_Delete(root);
    return true;
}

#ifdef ESP_PLATFORM
#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"

// One round of this source; returns the milliseconds until the next one. Called by the data task.
int mkt_step(void)
{
    char url[128], note[32];
    static quote_t got[DATA_MAX];
    bool open = false, any_open = false;
    int ok = 0;
    for (int i = 0; i < mkt_count(); i++) {
        mkt_url(url, sizeof(url), i);
        char *body = net_http_get("query1.finance.yahoo.com", url, 64 * 1024);
        if (body && mkt_parse(body, i, &got[ok], &open, note, sizeof(note))) { ok++; any_open |= open; }
        free(body);
    }
    if (ok && board_lvgl_lock(2000)) {
        dash_data_t *d = data_mut();
        memcpy(d->quotes, got, sizeof(got[0]) * ok);
        d->n_quotes = ok;
        d->market_open = any_open;
        strlcpy(d->market_note, note, sizeof(d->market_note));
        d->t_mkt = time(NULL);
        d->rev++;
        board_lvgl_unlock();
        ESP_LOGI("mkt", "%d quotes, %s", ok, note);
    } else if (!ok) {
        ESP_LOGW("mkt", "no quotes");
    }
    return (any_open ? 5 : 30) * 60 * 1000;

}

#endif
