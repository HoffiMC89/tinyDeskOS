#include "data.h"
#include "tk_api.h"
#include "settings.h"
#include "hs_api.h"
#include "wx_places.h"
#include "demo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

// Two sets of data: the real one, which the sources write into, and a made-up one for demo mode.
// The screens read whichever is on show; the sample generators below write into whichever s_fill names.
// The made-up one takes 24 KB, so it is only created when demo mode is first switched on, and in
// external memory: internal memory is what the display runs short of.
static dash_data_t s_real, *s_demo_p;
static dash_data_t *s_fill = &s_real;
static bool s_show_demo;
#define s_demo (*s_demo_p)
#define s_data (*s_fill)
#define FILL_DEMO (s_demo_p && s_fill == s_demo_p)

const dash_data_t *data_get(void) { return s_show_demo ? s_demo_p : &s_real; }
dash_data_t *data_mut(void) { return &s_real; }

static void meeting(int i, const char *title, const char *who, const char *where, int in_min, int minutes, bool booked)
{
    meeting_t *m = &s_data.meetings[i];
    strlcpy(m->title, title, sizeof(m->title));
    strlcpy(m->who, who, sizeof(m->who));
    strlcpy(m->where, where, sizeof(m->where));
    m->start = time(NULL) + in_min * 60;
    m->minutes = minutes;
    m->booked_new = booked;
}

static pipe_t *s_demo_pipe;
static void deal(const char *name, int stage_i, int amount, int age_min, bool is_new)
{
    deal_t *d = &s_demo_pipe->deals[s_demo_pipe->n_deals++];
    strlcpy(d->name, name, sizeof(d->name));
    d->stage_i = stage_i;
    d->amount = amount;
    d->created = time(NULL) - age_min * 60;
    d->is_new = is_new;
}

static void demo_calendar(void);

static void quote(const char *sym, const char *name, bool is_index, int cents, int bp, int seed)
{
    quote_t *q = &s_data.quotes[s_data.n_quotes++];
    strlcpy(q->sym, sym, sizeof(q->sym));
    strlcpy(q->name, name, sizeof(q->name));
    q->is_index = is_index;
    q->price_cents = cents;
    q->change_bp = bp;
    int v = 1000;
    for (int i = 0; i < 14; i++) {              // a plausible intraday shape ending at the day change
        seed = seed * 1103515245 + 12345;
        v += bp * (i + 1) / 60 + ((seed >> 16) % 9) - 4;
        q->series[i] = v;
    }
}

static void demo_personal(void);
static task_t *demo_tasks(void);
static meeting_t *cal_store_of(int demo);
static meeting_t *pcal_store_of(int demo);

void data_demo_init(void)
{
    memset(&s_data, 0, sizeof(s_data));
    s_data.demo = true;
    s_data.updated = time(NULL);

    meeting(0, "AI strategy call", "Dana Whitfield · Northwind Mfg", "Google Meet", 12, 30, true);
    meeting(1, "Pipeline review", "Grace, Phil", "Office", 95, 45, false);
    meeting(2, "Product demo", "Phil · Acme Machining", "Zoom", 210, 60, false);
    meeting(3, "1:1 Grace", "Grace Moreno", "Office", 330, 30, false);
    s_data.n_meetings = 4;
    demo_calendar();
    if (FILL_DEMO) {
        tk_demo_into(&s_data, demo_tasks());
        static const char *const who[] = { "Elena Park", "Tom Reyes", "Maya Chen" };      // names in place of "Sample ..."
        for (int i = 0, k = 0; i < s_data.n_tasks; i++) {
            task_t *t = &demo_tasks()[i];
            if (!strncmp(t->who, "Sample ", 7)) strlcpy(t->who, who[k++ % 3], sizeof(t->who));
        }
    } else tk_demo(&s_data);
    demo_personal();

    const stage_t st[] = {
        { "Discovery", 9, 186000 }, { "Strategy", 6, 142000 }, { "Proposal", 4, 118000 },
        { "Negotiation", 2, 64000 }, { "Won (30d)", 3, 71000 } };
    s_demo_pipe = &s_data.pipes[0];
    strlcpy(s_demo_pipe->name, FILL_DEMO ? "Sales" : hs_pipe_name(0), sizeof(s_demo_pipe->name));
    memcpy(s_demo_pipe->stages, st, sizeof(st));
    s_demo_pipe->n_stages = 5;
    s_demo_pipe->total = 510000;
    s_demo_pipe->n_open = 21;
    s_demo_pipe->new_7d = 3;
    s_demo_pipe->won_count = 3;
    s_demo_pipe->won_value = 71000;
    deal("Northwind Manufacturing", 0, 24000, 8, true);
    deal("Acme Machining", 2, 38500, 190, false);
    deal("Harbor Logistics", 1, 18000, 1440, false);
    deal("Bluefin Dental Group", 3, 31000, 2900, false);
    deal("Sunrise Plastics", 0, 15000, 3100, false);
    deal("Coastal Freight", 1, 27500, 4300, false);
    deal("Keystone Tooling", 2, 42000, 5000, false);
    deal("Palmetto Roofing", 0, 12000, 6100, false);
    deal("Atlas Fabrication", 4, 36000, 7200, false);
    deal("Gulf Stream HVAC", 3, 33000, 8000, false);
#if PIPES > 1
    s_data.pipes[1] = s_data.pipes[0];
    strlcpy(s_data.pipes[1].name, FILL_DEMO ? "Partners" : hs_pipe_name(1), sizeof(s_data.pipes[1].name));
#endif

    s_data.claude = (service_t){ "Claude", SVC_OK, "All systems operational" };
    char work[20];                                     // sample: a bot named after the work view
    demo_str("name_work", work, sizeof(work), "Work");
    s_data.bots[0] = (service_t){ "", SVC_OK, "Replied 4 min ago" };
    snprintf(s_data.bots[0].name, sizeof(s_data.bots[0].name), "%s Slack bot", work);
    s_data.bots[1] = (service_t){ "Lead router", SVC_OK, "Last run 09:00" };
    s_data.bots[2] = (service_t){ "Research panel", SVC_DEGRADED, "Slow responses" };
    s_data.n_bots = 3;

    strlcpy(s_data.social_channel, "LinkedIn", sizeof(s_data.social_channel));
    s_data.social_followers = 4812;
    s_data.social_delta_7d = 137;
    const int fol[14] = { 4630, 4641, 4650, 4662, 4668, 4675, 4690, 4702, 4720, 4741, 4755, 4770, 4795, 4812 };
    memcpy(s_data.social_series, fol, sizeof(fol));

    weather_t *w = &s_data.wx[0];
    strlcpy(w->place, FILL_DEMO ? DEMO_PLACE_HOME : WX_PLACE[0].name, sizeof(w->place));
    w->unit = WX_PLACE[0].unit;
    w->temp = 26; w->feels = 27; w->hi = 28; w->lo = 22;
    w->cond = WX_PARTLY;
    w->wind = 9; w->humidity = 68;
    strlcpy(w->next, "Rain in 50 min", sizeof(w->next));
    w->next_cond = WX_RAIN;
    w->next_alert = true;
    const struct { int t; wx_t c; int p; } hrs[8] = {
        { 26, WX_PARTLY, 20 }, { 25, WX_RAIN, 80 }, { 24, WX_STORM, 90 }, { 23, WX_RAIN, 60 },
        { 23, WX_CLOUDY, 30 }, { 23, WX_CLOUDY, 15 }, { 22, WX_CLEAR, 5 }, { 22, WX_CLEAR, 0 } };
    time_t top = time(NULL) / 3600 * 3600;
    for (int i = 0; i < 8; i++) w->hours[i] = (wx_hour_t){ top + i * 3600, hrs[i].t, hrs[i].c, hrs[i].p };
    struct tm lt;
    time_t now = time(NULL);
    localtime_r(&now, &lt);
    { struct tm g; gmtime_r(&now, &g); g.tm_isdst = lt.tm_isdst; w->utc_offset = (int)difftime(now, mktime(&g)); }
    lt.tm_sec = 0;
    lt.tm_hour = 7; lt.tm_min = 5;   w->sunrise = mktime(&lt);
    lt.tm_hour = 17; lt.tm_min = 32; w->sunset = mktime(&lt);
    w->is_day = now >= w->sunrise && now < w->sunset;
    data_demo_radar(w);
    for (int p = 1; p < WX_PLACES; p++) {
        s_data.wx[p] = *w;
        weather_t *o = &s_data.wx[p];
        strlcpy(o->place, FILL_DEMO ? DEMO_PLACE_AWAY : WX_PLACE[p].name, sizeof(o->place));
        o->unit = WX_PLACE[p].unit;
        o->temp = 3; o->feels = 0; o->hi = 5; o->lo = -1; o->cond = WX_CLOUDY;
        strlcpy(o->next, "Snow in 2 h 10", sizeof(o->next));
        o->next_cond = WX_SNOW;
        o->utc_offset = 3600;
    }

    quote("S&P 500", "S&P 500 index", true, 598740, 42, 7);
    quote("NASDAQ", "Nasdaq Composite", true, 1967310, 71, 11);
    quote("HUBS", "HubSpot", false, 71285, 184, 3);
    quote("NVDA", "NVIDIA", false, 14218, -96, 5);
    quote("MSFT", "Microsoft", false, 44306, 35, 9);
    quote("GOOGL", "Alphabet", false, 17452, -22, 13);
    s_data.market_open = true;
    strlcpy(s_data.market_note, "Closes in 2 h 14 min", sizeof(s_data.market_note));

    {   // a sample portfolio
        static const struct { const char *sym, *name; double sh; int cents, bp, wbp, seed; } H[] = {
            { "VOO", "Vanguard S&P 500 ETF", 42.5, 54830, 38, 142, 3 }, { "NVDA", "NVIDIA", 85, 14218, -96, 310, 5 },
            { "AAPL", "Apple", 60, 24310, 55, -80, 9 }, { "MSFT", "Microsoft", 18, 44306, 35, 95, 11 },
            { "HUBS", "HubSpot", 6.25, 71285, 184, 420, 7 }, { "TSLA", "Tesla", 9, 35120, -210, -560, 13 } };
        long long total = 0, day = 0, week = 0;
        for (int i = 0; i < 6; i++) {
            holding_t *h = &s_data.pf[s_data.n_pf++];
            strlcpy(h->sym, H[i].sym, sizeof(h->sym));
            strlcpy(h->name, H[i].name, sizeof(h->name));
            h->shares = H[i].sh; h->price_cents = H[i].cents; h->change_bp = H[i].bp; h->week_bp = H[i].wbp;
            int seed = H[i].seed, v = 1000;
            for (int k = 0; k < 14; k++) { seed = seed * 1103515245 + 12345; v += H[i].wbp * (k + 1) / 150 + ((seed >> 16) % 11) - 5; h->week[k] = v; }
            long long val = (long long)(h->shares * h->price_cents);
            total += val; day += val * h->change_bp / 10000; week += val * h->week_bp / 10000;
        }
        s_data.pf_value_cents = total; s_data.pf_day_cents = day;
        s_data.pf_day_bp = (int)(day * 10000 / (total - day));
        s_data.pf_week_bp = (int)(week * 10000 / (total - week));
        int seed = 21, base = (int)((total - day) / 100), wbase = (int)((total - week) / 100);
        for (int k = 0; k < PF_PTS; k++) {
            seed = seed * 1103515245 + 12345;
            s_data.pf_day[k] = base + (int)(day / 100) * (k + 1) / PF_PTS + ((seed >> 16) % 61) - 30;
            s_data.pf_week[k] = wbase + (int)(week / 100) * (k + 1) / PF_PTS + ((seed >> 8) % 181) - 90;
        }
        s_data.pf_day[PF_PTS - 1] = s_data.pf_week[PF_PTS - 1] = (int)(total / 100);
        s_data.pf_t1 = time(NULL); s_data.pf_day_t0 = s_data.pf_t1 - 6 * 3600; s_data.pf_week_t0 = s_data.pf_t1 - 7 * 86400;
    }

    s_data.mc_on_time_pct = 94;
    s_data.mc_jobs_open = 27;
    const int mc[14] = { 88, 90, 87, 91, 92, 90, 93, 94, 92, 95, 93, 94, 96, 94 };
    memcpy(s_data.mc_series, mc, sizeof(mc));
    s_data.nums[0] = (num_t){ "LinkedIn", 4812, false, 137, "30 days" };
    s_data.nums[1] = (num_t){ "YouTube", 1204, false, 38, "30 days" };
    s_data.nums[2] = (num_t){ "Newsletter", 2960, false, -12, "30 days" };
    s_data.nums[3] = (num_t){ "On time", 94, true, 2, "jobs" };
}

// ---------------------------------------------------------------- demo mode

static task_t *demo_tasks(void)
{
    static task_t *store;
#ifdef ESP_PLATFORM
    if (!store) store = heap_caps_calloc(TASKS_MAX, sizeof(task_t), MALLOC_CAP_SPIRAM);
#else
    if (!store) store = calloc(TASKS_MAX, sizeof(task_t));
#endif
    return store;
}

// The demo set counts as live and fresh, so no tile marks it as a sample or as old.
static void demo_stamp(void)
{
    time_t now = time(NULL);
    s_demo.demo = false;
    s_demo.cal_live = s_demo.pcal_live = s_demo.hs_live = s_demo.tasks_live = s_demo.pf_live = s_demo.svc_live = true;
    for (int p = 0; p < WX_PLACES; p++) s_demo.wx[p].live = true;
    s_demo.t_wx = now - 4 * 60; s_demo.t_mkt = now - 3 * 60; s_demo.t_cal = now - 2 * 60; s_demo.t_hs = now - 5 * 60;
    s_demo.t_tasks = now - 60; s_demo.t_pcal = now - 6 * 60; s_demo.pf_t1 = now - 2 * 60;
    s_demo.updated = now;
}

// Builds the made-up set afresh (its meetings are counted from now) and puts it on show, or takes it off.
// Returns false when there is no memory for it; then nothing changes.
bool data_demo_show(bool on)
{
    if (on) {
#ifdef ESP_PLATFORM
        if (!s_demo_p) s_demo_p = heap_caps_calloc(1, sizeof(dash_data_t), MALLOC_CAP_SPIRAM);
#else
        if (!s_demo_p) s_demo_p = calloc(1, sizeof(dash_data_t));
#endif
        if (!s_demo_p || !demo_tasks() || !cal_store_of(1) || !pcal_store_of(1)) return false;
        s_fill = s_demo_p;
        data_demo_init();
        s_fill = &s_real;
        demo_stamp();
    }
    s_show_demo = on && s_demo_p;
    s_real.rev++;
    if (s_demo_p) s_demo.rev = s_real.rev;
    return true;
}

// A tick on a made-up task: on screen only.
void data_demo_toggle_task(int index)
{
    if (!s_show_demo || index < 0 || index >= s_demo.n_tasks) return;
    task_t *t = &demo_tasks()[index];
    t->done = !t->done;
    s_demo.rev++;
}

// Once a minute while it is on show: keep the demo set looking freshly updated.
void data_demo_tick(void)
{
    if (!s_show_demo) return;
    int rev = s_demo.rev;
    demo_stamp();
    s_demo.rev = rev;
}

int data_pipe_index(void)
{
    int i = settings_get_int("hs_pipe", 0);
    return i < 0 || i >= PIPES ? 0 : i;
}

const pipe_t *data_pipe(void) { return &data_get()->pipes[data_pipe_index()]; }

void fmt_money(char *out, int len, int usd)
{
    if (usd < 1000) { snprintf(out, len, "$%d", usd < 0 ? 0 : usd); return; }
    if (usd >= 1000000) snprintf(out, len, "$%d.%dM", usd / 1000000, (usd % 1000000) / 100000);
    else if (usd >= 10000) snprintf(out, len, "$%dk", (usd + 500) / 1000);
    else snprintf(out, len, "$%d,%03d", usd / 1000, usd % 1000);
}

void fmt_hm(char *out, int len, time_t when)
{
    struct tm t;
    localtime_r(&when, &t);
    strftime(out, len, "%H:%M", &t);
}

void fmt_until(char *out, int len, time_t when)
{
    long d = (long)(when - time(NULL));
    if (d <= 60) snprintf(out, len, "now");
    else if (d < 3600) snprintf(out, len, "in %ld min", d / 60);
    else if (d < 6 * 3600) snprintf(out, len, "in %ld h %02ld min", d / 3600, (d % 3600) / 60);
    else {
        struct tm a, b;
        time_t now = time(NULL);
        localtime_r(&now, &a); localtime_r(&when, &b);
        if (a.tm_yday == b.tm_yday) { char hm[8]; fmt_hm(hm, sizeof(hm), when); snprintf(out, len, "at %s", hm); }
        else strftime(out, len, "%a %H:%M", &b);                          // another day: "Mon 09:00"
    }
}

const char *wx_name(wx_t c)
{
    static const char *n[] = { "Clear", "Partly cloudy", "Cloudy", "Rain", "Thunderstorm", "Snow", "Fog" };
    return n[c];
}

bool data_is_daytime(void)
{
    time_t now = time(NULL);
    const weather_t *w = &data_get()->wx[0];
    if (w->sunrise && w->sunset) return now >= w->sunrise && now < w->sunset;
    struct tm lt;
    localtime_r(&now, &lt);
    return lt.tm_hour >= 7 && lt.tm_hour < 19;
}

void fmt_price(char *out, int len, const quote_t *q)
{
    int whole = q->price_cents / 100, frac = q->price_cents % 100;
    const char *cur = q->is_index ? "" : "$";
    if (whole >= 1000) snprintf(out, len, "%s%d,%03d.%02d", cur, whole / 1000, whole % 1000, frac);
    else snprintf(out, len, "%s%d.%02d", cur, whole, frac);
}

void fmt_change(char *out, int len, int bp)
{
    int a = bp < 0 ? -bp : bp;
    snprintf(out, len, "%c%d.%02d%%", bp < 0 ? '-' : '+', a / 100, a % 100);
}

void fmt_place_time(char *out, int len, const weather_t *w)
{
    time_t t = time(NULL) + w->utc_offset;
    struct tm g;
    gmtime_r(&t, &g);
    strftime(out, len, "%H:%M", &g);
}

// A diagonal rain band that drifts across the map: sample data for previews.
void data_demo_radar(weather_t *w)
{
    w->radar_any = true;
    for (int f = 0; f < RADAR_FRAMES; f++)
        for (int r = 0; r < RADAR_ROWS; r++)
            for (int c = 0; c < RADAR_COLS; c++) {
                int d = c + r - (f + 1);            // distance from the band's centre line
                int lvl = d < -3 || d > 2 ? 0 : d == -1 || d == 0 ? 3 + ((r * 7 + c * 3) % 2) : d == -2 || d == 1 ? 2 : 1;
                if ((r * 5 + c * 11 + f) % 7 == 0 && lvl) lvl--;
                w->radar[f][r][c] = (uint8_t)lvl;
            }
}

int wx_other_temp(const weather_t *w, int v)
{
    (void)w;                                // temperatures are always held in Celsius; the other unit is Fahrenheit
    float o = v * 9.0f / 5.0f + 32;
    return (int)(o < 0 ? o - 0.5f : o + 0.5f);
}

char wx_other_unit(const weather_t *w) { (void)w; return 'F'; }

void fmt_ago(char *out, int len, time_t when)
{
    long d = (long)(time(NULL) - when);
    if (d < 60) snprintf(out, len, "now");
    else if (d < 3600) snprintf(out, len, "%ld min", d / 60);
    else if (d < 86400) snprintf(out, len, "%ld h", d / 3600);
    else { struct tm t; localtime_r(&when, &t); strftime(out, len, "%a", &t); }
}

static meeting_t *pcal_store_of(int demo)          // 0: the real one, 1: demo mode's own
{
    static meeting_t *store[2];
#ifdef ESP_PLATFORM
    if (!store[demo]) store[demo] = heap_caps_calloc(PCAL_MAX, sizeof(meeting_t), MALLOC_CAP_SPIRAM);
#else
    if (!store[demo]) store[demo] = calloc(PCAL_MAX, sizeof(meeting_t));
#endif
    return store[demo];
}
meeting_t *data_pcal_store(void) { return pcal_store_of(0); }

// Sample entries for the personal calendar until its link is connected.
static void demo_personal(void)
{
    meeting_t *p = pcal_store_of(FILL_DEMO);
    if (!p) return;
    struct tm lt; time_t now = time(NULL); localtime_r(&now, &lt);
    lt.tm_hour = lt.tm_min = lt.tm_sec = 0; lt.tm_isdst = -1;
    time_t d0 = mktime(&lt);
    static const struct { int day, min, len; bool all; uint8_t src; const char *t; } S[] = {
        { 0, 19 * 60, 90, false, 3, "Sample: padel" }, { 1, 16 * 60, 60, false, 2, "Sample: school concert" },
        { 1, 18 * 60 + 30, 120, false, 0, "Sample: dinner" }, { 3, 9 * 60, 60, false, 1, "Sample: dentist" },
        { 4, 15 * 60 + 30, 45, false, 2, "Sample: swimming lesson" }, { 5, 0, 2 * 1440, true, 1, "Sample: weekend trip" },
        { 5, 10 * 60, 120, false, 3, "Sample: long run" }, { 8, 17 * 60, 90, false, 3, "Sample: padel" },
        { 10, 12 * 60 + 30, 60, false, 0, "Sample: lunch with a friend" } };
    static char me[20];                                // the first sample calendar carries the personal view's name
    demo_str("name_me", me, sizeof(me), "Me");
    const char *const NAME[PCAL_SRC] = { me, "Family", "Kids", "Sport" };
    const int n = sizeof(S) / sizeof(S[0]);
    memset(p, 0, sizeof(meeting_t) * n);
    for (int i = 0; i < n; i++) {
        strlcpy(p[i].title, S[i].t + (FILL_DEMO && !strncmp(S[i].t, "Sample: ", 8) ? 8 : 0), sizeof(p[i].title));   // demo mode: no "Sample:" in front
        p[i].start = d0 + S[i].day * 86400 + S[i].min * 60; p[i].minutes = S[i].len; p[i].all_day = S[i].all;
        p[i].src = S[i].src;
    }
    for (int k = 0; k < PCAL_SRC; k++) strlcpy(s_data.pcal_name[k], NAME[k], sizeof(s_data.pcal_name[k]));
    s_data.pcal = p; s_data.n_pcal = n;
}

static meeting_t *cal_store_of(int demo)          // 0: the real one, 1: demo mode's own
{
    static meeting_t *store[2];
#ifdef ESP_PLATFORM
    if (!store[demo]) store[demo] = heap_caps_calloc(CAL_MAX, sizeof(meeting_t), MALLOC_CAP_SPIRAM);
#else
    if (!store[demo]) store[demo] = calloc(CAL_MAX, sizeof(meeting_t));
#endif
    return store[demo];
}
meeting_t *data_cal_store(void) { return cal_store_of(0); }

void data_cal_range(time_t now, time_t *from, time_t *to)
{
    struct tm t;
    localtime_r(&now, &t);
    t.tm_mday -= (t.tm_wday + 6) % 7 + 7;       // back to this week's Monday, then one more week
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    t.tm_isdst = -1;
    *from = mktime(&t);
    t.tm_mday += 28;
    t.tm_isdst = -1;
    *to = mktime(&t);
}

int data_cal_upcoming(const meeting_t *cal, int n, time_t now, meeting_t *out, int max)
{
    int k = 0;
    for (int i = 0; i < n && k < max; i++)
        if (cal[i].start + cal[i].minutes * 60 > now && cal[i].start < now + 18 * 3600) out[k++] = cal[i];
    if (k) return k;
    // Nothing in the next 18 hours (a weekend, say): show the next day that has meetings instead.
    for (int i = 0; i < n && k < max; i++) {
        if (cal[i].start <= now) continue;
        if (k && cal[i].start - out[0].start > 16 * 3600) break;        // only that one day
        if (cal[i].start - now > 5 * 86400) break;
        out[k++] = cal[i];
    }
    return k;
}

// Sample calendar for previews and until a calendar is connected: a plausible three weeks.
static void demo_calendar(void)
{
    static const struct { int hm; int minutes; const char *title, *who, *where, *desc; } T[] = {
        { 900, 30, "Team stand-up", "Grace, Phil, Maya", "Google Meet", "" },
        { 1000, 45, "Pipeline review", "Grace, Phil", "Office", "Walk through open deals by stage. Bring the list of proposals that are waiting on a reply." },
        { 1100, 30, "AI strategy call", "Dana Whitfield", "Google Meet", "Agenda: where AI fits on the shop floor, two pilot ideas, and next steps. Dana sends her questions beforehand." },
        { 1130, 60, "Product demo", "Phil, Acme Machining +2", "Zoom", "Live demo of job tracking for the Acme team. Show the on-time report." },
        { 1300, 30, "1:1 Grace", "Grace Moreno", "Office", "" },
        { 1400, 45, "Proposal walkthrough", "Harbor Logistics", "Google Meet", "Go through scope and pricing page by page." },
        { 1500, 30, "Research results", "Maya Chen", "Office", "" },
        { 1530, 60, "Customer review, second site", "Jonas, Petra", "Teams", "Look back at the pilot project and plan the next quarter." },
        { 1630, 30, "Week wrap-up", "Grace, Phil, Maya", "Office", "" },
    };
    meeting_t *c = cal_store_of(FILL_DEMO);
    time_t from, to;
    data_cal_range(time(NULL), &from, &to);
    int n = 0;
    for (int day = 0; day < 28; day++) {
        struct tm t;
        localtime_r(&from, &t);
        t.tm_mday += day; t.tm_isdst = -1;
        time_t d0 = mktime(&t);
        localtime_r(&d0, &t);
        if (t.tm_wday == 0 || t.tm_wday == 6) continue;
        for (int i = 0; i < (int)(sizeof(T) / sizeof(T[0])) && n < CAL_MAX; i++) {
            if ((day * 7 + i * 3) % 5 >= 2 + (t.tm_wday == 5)) continue;      // a different mix each day, lighter Fridays
            meeting_t *m = &c[n++];
            memset(m, 0, sizeof(*m));
            strlcpy(m->title, T[i].title, sizeof(m->title));
            strlcpy(m->who, T[i].who, sizeof(m->who));
            strlcpy(m->where, T[i].where, sizeof(m->where));
            strlcpy(m->people, T[i].who, sizeof(m->people));
            strlcpy(m->desc, T[i].desc, sizeof(m->desc));
            struct tm s = t;
            s.tm_hour = T[i].hm / 100; s.tm_min = T[i].hm % 100; s.tm_sec = 0; s.tm_isdst = -1;
            m->start = mktime(&s);
            m->minutes = T[i].minutes;
        }
    }
    s_data.cal = c;
    s_data.n_cal = n;
}

void fmt_usd(char *out, int len, long long cents, bool with_cents)
{
    bool neg = cents < 0;
    if (neg) cents = -cents;
    long long d = cents / 100;
    char num[32];
    if (d >= 1000000) snprintf(num, sizeof(num), "%lld,%03lld,%03lld", d / 1000000, d / 1000 % 1000, d % 1000);
    else if (d >= 1000) snprintf(num, sizeof(num), "%lld,%03lld", d / 1000, d % 1000);
    else snprintf(num, sizeof(num), "%lld", d);
    if (with_cents) snprintf(out, len, "%s$%s.%02d", neg ? "-" : "", num, (int)(cents % 100));
    else snprintf(out, len, "%s$%s", neg ? "-" : "", num);
}

void fmt_updated(char *out, int len, time_t t)
{
    if (!t) { snprintf(out, len, "sample data"); return; }
    char hm[8];
    fmt_hm(hm, sizeof(hm), t);
    snprintf(out, len, "updated %s", hm);
}
