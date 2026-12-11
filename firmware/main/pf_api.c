#include "pf_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "pf_config.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define BIG_ALLOC(n, size) heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM)
#else
#define BIG_ALLOC(n, size) calloc(n, size)
#endif

#define N_HOLD ((int)(sizeof(PF_HOLD) / sizeof(PF_HOLD[0])))
#define N_BUY  ((int)(sizeof(PF_BUY) / sizeof(PF_BUY[0])) - 1)
#define PTS_MAX 180            // 7 days of hourly prices (crypto trades around the clock)
#define DAYS_MAX 70            // 3 months of daily prices

typedef struct { time_t t; float p; } pt_t;
// last: the newest price, including before- and after-hours trading (what a broker app shows).
// reg: the last regular-session price and when (reg_t); prev: the regular close before that.
typedef struct { int n; float last, reg, prev; time_t reg_t; char name[24]; pt_t pts[PTS_MAX]; } hist_t;
typedef struct { int n; pt_t pts[DAYS_MAX]; } daily_t;
static hist_t *s_hist;        // [PF_MAX]
static daily_t *s_daily;      // [N_BUY]

int pf_count(void) { return N_HOLD < PF_MAX ? N_HOLD : PF_MAX; }
int pf_buy_count(void) { return N_BUY; }

void pf_url(char *out, size_t len, int i)
{
    snprintf(out, len, "https://query1.finance.yahoo.com/v8/finance/chart/%s?interval=1h&range=7d&includePrePost=true", PF_HOLD[i].sym);
}

void pf_buy_url(char *out, size_t len, int k)
{
    snprintf(out, len, "https://query1.finance.yahoo.com/v8/finance/chart/%s?interval=1d&range=3mo", PF_BUY[k].sym);
}

// Reads the timestamp/close pairs of a chart reply into `out`; returns how many. Optionally the
// latest price and the short name.
static int read_chart(const char *json, pt_t *out, int max, float *last, char *name, size_t name_len, float *prev, time_t *reg_t)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *res = cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetObjectItem(root, "chart"), "result"), 0);
    const cJSON *meta = cJSON_GetObjectItem(res, "meta");
    const cJSON *price = cJSON_GetObjectItem(meta, "regularMarketPrice");
    const cJSON *ts = cJSON_GetObjectItem(res, "timestamp");
    const cJSON *cl = cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetObjectItem(res, "indicators"), "quote"), 0), "close");
    int n = 0;
    if (cJSON_IsNumber(price) && price->valuedouble > 0) {
        int total = cJSON_GetArraySize(ts), skip = total > max ? total - max : 0, idx = 0;
        const cJSON *t = ts ? ts->child : NULL, *c = cl ? cl->child : NULL;
        for (; t && c; t = t->next, c = c->next, idx++) {
            if (idx < skip || !cJSON_IsNumber(c) || !cJSON_IsNumber(t) || n >= max) continue;
            out[n].t = (time_t)t->valuedouble;
            out[n++].p = (float)c->valuedouble;
        }
        if (last) *last = (float)price->valuedouble;
        const cJSON *pc = cJSON_GetObjectItem(meta, "previousClose"), *rt = cJSON_GetObjectItem(meta, "regularMarketTime");
        if (prev) *prev = cJSON_IsNumber(pc) ? (float)pc->valuedouble : 0;
        if (reg_t) *reg_t = cJSON_IsNumber(rt) ? (time_t)rt->valuedouble : 0;
        const cJSON *nm = cJSON_GetObjectItem(meta, "shortName");
        if (name && cJSON_IsString(nm)) strlcpy(name, nm->valuestring, name_len);
    } else {
        n = -1;
    }
    cJSON_Delete(root);
    return n;
}

bool pf_feed(int i, const char *json)
{
    if (!s_hist) s_hist = BIG_ALLOC(PF_MAX, sizeof(hist_t));
    if (!s_hist || i < 0 || i >= pf_count()) return false;
    static pt_t tmp[PTS_MAX];
    float reg = 0, prev = 0;
    time_t reg_t = 0;
    char name[24] = "";
    int n = read_chart(json, tmp, PTS_MAX, &reg, name, sizeof(name), &prev, &reg_t);
    if (n < 0) return false;
    hist_t *h = &s_hist[i];
    memcpy(h->pts, tmp, sizeof(pt_t) * n);
    h->n = n;
    h->reg = reg; h->prev = prev; h->reg_t = reg_t;
    // After the regular session the newest bar is an after-hours (or pre-market) trade: use it.
    h->last = n && tmp[n - 1].t > reg_t ? tmp[n - 1].p : reg;
    if (name[0]) strlcpy(h->name, name, sizeof(h->name));
    return true;
}

bool pf_buy_feed(int k, const char *json)
{
    if (!s_daily && N_BUY) s_daily = BIG_ALLOC(N_BUY, sizeof(daily_t));
    if (!s_daily || k < 0 || k >= N_BUY) return false;
    static pt_t tmp[DAYS_MAX];
    int n = read_chart(json, tmp, DAYS_MAX, NULL, NULL, 0, NULL, NULL);
    if (n < 0) return false;
    memcpy(s_daily[k].pts, tmp, sizeof(pt_t) * n);
    s_daily[k].n = n;
    return true;
}

static long days_civil(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return (long)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static long local_day(time_t t)                         // days since 1970 of the local date
{
    struct tm lt;
    localtime_r(&t, &lt);
    return days_civil(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
}

static float price_at(const hist_t *h, time_t t)         // the last known price at or before t
{
    float p = h->n ? h->pts[0].p : h->last;
    for (int i = 0; i < h->n && h->pts[i].t <= t; i++) p = h->pts[i].p;
    return p;
}

// Shares bought by recurring purchases since the file's as-of date, for holding i.
// Each purchase adds dollars / that day's closing price (today's: the latest price).
static double bought_shares(int i, time_t now)
{
    double add = 0;
    long asof = days_civil(PF_ASOF_Y, PF_ASOF_M, PF_ASOF_D), today = local_day(now);
    for (int k = 0; k < N_BUY; k++) {
        if (strcmp(PF_BUY[k].sym, PF_HOLD[i].sym) != 0) continue;
        long d = days_civil(PF_BUY[k].y, PF_BUY[k].m, PF_BUY[k].d);
        for (int step = 0; d <= today && step < 400; step++) {
            if (d > asof) {
                float px = 0;
                // the first trading day on or after the purchase date (daily bars are stamped 14:30 UTC)
                for (int j = 0; s_daily && j < s_daily[k].n; j++)
                    if ((long)(s_daily[k].pts[j].t / 86400) >= d) { px = s_daily[k].pts[j].p; break; }
                if (px <= 0 && d == today && s_hist[i].n && local_day(s_hist[i].pts[s_hist[i].n - 1].t) == today) px = s_hist[i].last;
                if (px > 0) add += PF_BUY[k].usd / px;
            }
            if (PF_BUY[k].freq == 'M') {
                int mm = PF_BUY[k].m + step + 1, yy = PF_BUY[k].y + (mm - 1) / 12;
                d = days_civil(yy, (mm - 1) % 12 + 1, PF_BUY[k].d);
            } else {
                d += PF_BUY[k].freq == 'D' ? 1 : PF_BUY[k].freq == 'W' ? 7 : 14;
            }
        }
    }
    return add;
}

bool pf_compute(dash_data_t *d, time_t now)
{
    if (!s_hist) return false;
    int n = pf_count(), have = 0;
    for (int i = 0; i < n; i++) if (s_hist[i].last > 0) have++;
    if (have < n) return false;                           // wait until every holding has a price

    long today = local_day(now);
    struct tm lt;
    localtime_r(&now, &lt);
    lt.tm_hour = lt.tm_min = lt.tm_sec = 0;
    lt.tm_isdst = -1;
    time_t midnight = mktime(&lt), day_t0 = midnight, week_t0 = now - 7 * 86400;

    static double shares[PF_MAX], base[PF_MAX];           // base: each holding's price at the start of today
    double total = PF_CASH, total_base = PF_CASH, total_week = PF_CASH;
    d->n_pf = 0;
    for (int i = 0; i < n; i++) {
        const hist_t *h = &s_hist[i];
        shares[i] = PF_HOLD[i].shares + bought_shares(i, now);
        bool crypto = strstr(PF_HOLD[i].sym, "-USD") != NULL;
        if (crypto) {
            base[i] = price_at(h, midnight);              // crypto: since midnight
        } else {
            // Stocks: on a trading day, since the previous regular close; on any later day (evening
            // counts as the same day, weekends and mornings before the open do not), since the last one.
            base[i] = local_day(h->reg_t) == today && h->prev > 0 ? h->prev : h->reg;
            for (int j = 0; j < h->n; j++)
                if (local_day(h->pts[j].t) == today) { if (day_t0 == midnight || h->pts[j].t - 1800 < day_t0) day_t0 = h->pts[j].t - 1800; break; }
        }
        float week0 = price_at(h, week_t0);
        total += shares[i] * h->last;
        total_base += shares[i] * base[i];
        total_week += shares[i] * week0;

        holding_t *o = &d->pf[d->n_pf++];
        memset(o, 0, sizeof(*o));
        strlcpy(o->sym, PF_HOLD[i].sym, sizeof(o->sym));
        char *dash = strstr(o->sym, "-USD");
        if (dash) *dash = 0;
        strlcpy(o->name, h->name[0] ? h->name : PF_HOLD[i].sym, sizeof(o->name));
        o->shares = shares[i];
        o->price_cents = (int)(h->last * 100 + 0.5f);
        o->change_bp = base[i] > 0 ? (int)((h->last - base[i]) / base[i] * 10000) : 0;
        o->week_bp = week0 > 0 ? (int)((h->last - week0) / week0 * 10000) : 0;
        for (int k = 0; k < 14; k++) o->week[k] = (int)(price_at(h, week_t0 + (time_t)(k + 1) * 7 * 86400 / 14) * 100);
        o->week[13] = o->price_cents;
    }
    // totals over time, with today's share counts throughout (so the lines show the market, not deposits)
    for (int k = 0; k < PF_PTS; k++) {
        time_t td = day_t0 + (now - day_t0) * k / (PF_PTS - 1), tw = week_t0 + (time_t)(k + 1) * 7 * 86400 / PF_PTS;
        double vd = PF_CASH, vw = PF_CASH;
        for (int i = 0; i < n; i++) {
            const hist_t *h = &s_hist[i];
            vd += shares[i] * (k == PF_PTS - 1 ? h->last : price_at(h, td));
            vw += shares[i] * (k == PF_PTS - 1 ? h->last : price_at(h, tw));
        }
        d->pf_day[k] = (int)(vd + 0.5);
        d->pf_week[k] = (int)(vw + 0.5);
    }
    d->pf_day_t0 = day_t0; d->pf_week_t0 = week_t0; d->pf_t1 = now;
    d->pf_value_cents = (long long)(total * 100 + 0.5);
    d->pf_day_cents = (long long)((total - total_base) * 100 + (total >= total_base ? 0.5 : -0.5));
    d->pf_day_bp = total_base > 0 ? (int)((total - total_base) / total_base * 10000) : 0;
    d->pf_week_bp = total_week > 0 ? (int)((total - total_week) / total_week * 10000) : 0;
    d->pf_live = !PF_SAMPLE;
    // largest position first
    for (int a = 1; a < d->n_pf; a++)
        for (int b = a; b > 0 && d->pf[b].shares * d->pf[b].price_cents > d->pf[b - 1].shares * d->pf[b - 1].price_cents; b--) {
            holding_t t = d->pf[b]; d->pf[b] = d->pf[b - 1]; d->pf[b - 1] = t;
        }
    return true;
}

#ifdef ESP_PLATFORM
#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"

// One round of this source; returns the milliseconds until the next one. Called by the data task.
int pf_step(void)
{
    static char url[160];
    static dash_data_t *scratch;
    static int cycle;
    if (!net_time_is_set()) { return 3000; }
    int ok = 0;
    for (int i = 0; i < pf_count(); i++) {
        bool got = false;
        for (int attempt = 0; attempt < 3 && !got; attempt++) {     // a failed request is tried again
            pf_url(url, sizeof(url), i);
            char *body = net_http_get("query1.finance.yahoo.com", url, 48 * 1024);
            got = body && pf_feed(i, body);
            free(body);
            vTaskDelay(pdMS_TO_TICKS(got ? 250 : 2000));           // one ticker at a time, gently
        }
        if (got) ok++;
    }
    if (cycle % 18 == 0) {                          // daily prices for the recurring buys: every few hours
        for (int k = 0; k < pf_buy_count(); k++) {
            pf_buy_url(url, sizeof(url), k);
            char *body = net_http_get("query1.finance.yahoo.com", url, 48 * 1024);
            if (body) pf_buy_feed(k, body);
            free(body);
            vTaskDelay(pdMS_TO_TICKS(250));
        }
    }
    if (!scratch) scratch = heap_caps_calloc(1, sizeof(dash_data_t), MALLOC_CAP_SPIRAM);
    if (scratch && pf_compute(scratch, time(NULL)) && board_lvgl_lock(2000)) {
        dash_data_t *d = data_mut();
        memcpy(d->pf, scratch->pf, sizeof(d->pf));
        d->n_pf = scratch->n_pf;
        d->pf_value_cents = scratch->pf_value_cents; d->pf_day_cents = scratch->pf_day_cents;
        d->pf_day_bp = scratch->pf_day_bp; d->pf_week_bp = scratch->pf_week_bp;
        memcpy(d->pf_day, scratch->pf_day, sizeof(d->pf_day));
        memcpy(d->pf_week, scratch->pf_week, sizeof(d->pf_week));
        d->pf_day_t0 = scratch->pf_day_t0; d->pf_week_t0 = scratch->pf_week_t0; d->pf_t1 = scratch->pf_t1;
        d->pf_live = scratch->pf_live;
        d->rev++;
        board_lvgl_unlock();
        ESP_LOGI("pf", "portfolio updated: %d of %d prices", ok, pf_count());   // no values in the log
    } else {
        ESP_LOGW("pf", "portfolio not updated: %d of %d prices", ok, pf_count());
        return 60 * 1000;                       // incomplete: try the whole round again in a minute
    }
    cycle++;
    return (data_get()->market_open ? 10 : 20) * 60 * 1000;

}

#endif
