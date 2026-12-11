// The main dashboard: widgets on a fine 8x6 grid (landscape) that the user arranges in edit mode.
// Sizes are in grid units: 2x1 is a compact stat tile, 4x2 a hero card.
#include "demo.h"
#include "owner_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "data.h"
#include "settings.h"
#include "ui_internal.h"

typedef enum { W_CLOCK, W_MEETING, W_PIPELINE, W_CLAUDE, W_BOTS, W_SOCIAL, W_MISSION, W_AGENDA, W_WEATHER, W_STOCKS, W_STATUS, W_WX2, W_WON, W_PORTFOLIO, W_UPNEXT, W_NUMBERS, W_TASKS, W_BIZ, W_PFBIG, W_BACK, W_LINKEDIN, W_PCAL, W_COUNT } widget_t;

typedef struct { uint8_t id, col, row, w, h; } slot_t;

static const struct { const char *name, *desc; uint8_t w, h; } CATALOG[W_COUNT] = {
    [W_CLOCK]    = { "Clock & weather", "Time, date and the sky",       4, 2 },
    [W_MEETING]  = { "Now & next",      "The next three meetings",      4, 3 },
    [W_PIPELINE] = { "Pipeline",        "HubSpot deals by stage",       4, 4 },
    [W_CLAUDE]   = { "Claude status",   "Is Claude up right now",       2, 2 },
    [W_BOTS]     = { "Bots",            "Your bots at a glance",        2, 2 },
    [W_SOCIAL]   = { "Social",          "Followers and growth",         2, 1 },
    [W_MISSION]  = { OWN_DELIVERY_NAME, "Jobs on time",                 2, 1 },
    [W_AGENDA]   = { "Agenda",          "Rest of today",                2, 4 },
    [W_WEATHER]  = { "Weather",         "Now and what's next",          2, 2 },
    [W_STOCKS]   = { "Markets",         "Indexes and your tickers",     3, 2 },
    [W_STATUS]   = { "Status",          "Claude and bots: up or not",   2, 2 },
    [W_WX2]      = { "Second place",    "Weather and time elsewhere",   2, 1 },
    [W_WON]      = { "Won deals",       "Closed in the last 30 days",   2, 1 },
    [W_PORTFOLIO] = { "Portfolio",      "Value, today, riser, faller",  4, 2 },
    [W_UPNEXT]   = { "Up next",         "The meetings after the next",  3, 2 },
    [W_NUMBERS]  = { "Numbers",         "Audience and delivery, trend", 4, 1 },
    [W_TASKS]    = { "My tasks",        "P1 to P3, tick them off",      4, 5 },
    [W_BIZ]      = { "Business",        "Pipeline, delivery, won, new", 4, 1 },
    [W_PFBIG]    = { "Portfolio, large", "Personal view only",          4, 6 },
    [W_BACK]     = { "Back to work",    "Personal view only",           2, 1 },
    [W_LINKEDIN] = { "LinkedIn, large", "Personal view only",           4, 2 },
    [W_PCAL]     = { "Personal calendar", "Personal view only",         4, 2 },
};

// A tile's name as shown: the one tile named by the owner gets a neutral name in demo mode.
static const char *tile_name(int id) { return id == W_MISSION ? demo_delivery_name() : CATALOG[id].name; }

#define COLS 8
#define ROWS 6
#define SLOTS_MAX 24
static slot_t s_slots[SLOTS_MAX];
static int s_n;
// The personal view (the right side of the switch in the top bar): a fixed arrangement, never saved.
static const slot_t PERSONAL[] = {
    // Rows here are half as tall as on the work dashboard (12 instead of 6), so tiles can be sized more finely.
#if OWN_SOURCELESS_TILES
    { W_CLOCK, 0, 0, 4, 4 }, { W_LINKEDIN, 0, 4, 4, 3 }, { W_PCAL, 0, 7, 4, 5 },
#else
    { W_CLOCK, 0, 0, 4, 4 }, { W_PCAL, 0, 4, 4, 8 },
#endif
    { W_PFBIG, 4, 0, 4, 12 } };
#define ROWS_PERSONAL 12
static int s_view;              // 0 = work, 1 = personal; always work after a restart
int dash_view(void) { return s_view; }
void dash_view_set(int v) { s_view = v ? 1 : 0; }
static lv_obj_t *s_clock_sec;
static lv_obj_t *s_clock_lbl, *s_clock_day, *s_clock_greet, *s_meeting_until, *s_clock_other, *s_clock_hilo;
static char s_hilo_long[64], s_hilo_split[64];

// ---------------------------------------------------------------- layout persistence

static void layout_default(void)
{
#if OWN_SOURCELESS_TILES
    const slot_t def[] = {
        { W_CLOCK, 0, 0, 4, 2 }, { W_MEETING, 0, 2, 4, 3 }, { W_NUMBERS, 0, 5, 4, 1 },
        { W_TASKS, 4, 0, 4, 5 }, { W_BIZ, 4, 5, 4, 1 } };
#else       // without the tiles that have no source yet: the meetings take the row of numbers
    const slot_t def[] = {
        { W_CLOCK, 0, 0, 4, 2 }, { W_MEETING, 0, 2, 4, 4 },
        { W_TASKS, 4, 0, 4, 5 }, { W_BIZ, 4, 5, 4, 1 } };
#endif
    memcpy(s_slots, def, sizeof(def));
    s_n = sizeof(def) / sizeof(def[0]);
}

static void layout_save(void);

static void layout_load(void)
{
    // "layout4" since 0.8.1: 0.8.0 saved its new tiles under the old name, and when the display went
    // back to 0.7.6 that version could not draw them. A new set of tiles gets a new name.
    char buf[256];
    if (settings_get_str("layout4", buf, sizeof(buf), "") != 0 || !buf[0]) { layout_default(); return; }
    s_n = 0;
    for (char *p = buf; *p && s_n < SLOTS_MAX;) {
        int id, c, r, w, h, used = 0;
        if (sscanf(p, "%d:%d,%d,%d,%d%n", &id, &c, &r, &w, &h, &used) != 5) break;
        if (id < W_COUNT) s_slots[s_n++] = (slot_t){ id, c, r, w, h };   // a widget that no longer exists is skipped
        p += used;
        if (*p == ';') p++;
    }
    if (!s_n) layout_default();
    // One time only (0.7.0): the dashboard moves to the "today first" layout. Several tiles changed
    // size with it, so an older arrangement would not fit; the other tiles stay under "Add a widget".
    if (!settings_get_int("lay_today", 0)) {
        layout_default();
        settings_set_int("lay_today", 1);
        layout_save();
    }
    // One time only (0.8.0): tasks take the right side; pipeline and portfolio shrink to one row.
    // The large Pipeline and Portfolio tiles stay under "Add a widget".
    if (!settings_get_int("lay_tasks", 0)) {
        layout_default();
        settings_set_int("lay_tasks", 1);
        layout_save();
    }
    // One time only: a dashboard saved before the Portfolio tile existed gets it in place of
    // Markets (same size). Markets stays available under "Add a widget".
    if (!settings_get_int("pf_tile", 0)) {
        bool has = false;
        for (int i = 0; i < s_n; i++) if (s_slots[i].id == W_PORTFOLIO) has = true;
        for (int i = 0; i < s_n && !has; i++) if (s_slots[i].id == W_STOCKS) { s_slots[i].id = W_PORTFOLIO; has = true; }
        settings_set_int("pf_tile", 1);
        layout_save();
    }
}

static void layout_save(void)
{
    char buf[256] = "";
    for (int i = 0; i < s_n; i++) {
        char item[24];
        snprintf(item, sizeof(item), "%s%d:%d,%d,%d,%d", i ? ";" : "", s_slots[i].id, s_slots[i].col,
                 s_slots[i].row, s_slots[i].w, s_slots[i].h);
        strlcat(buf, item, sizeof(buf));
    }
    settings_set_str("layout4", buf);
}

static bool has_widget(int id)
{
    for (int i = 0; i < s_n; i++) if (s_slots[i].id == id) return true;
    return false;
}

static bool place(int id)
{
    uint8_t w = CATALOG[id].w, h = CATALOG[id].h;
    for (int r = 0; r + h <= ROWS; r++)
        for (int c = 0; c + w <= COLS; c++) {
            bool free = true;
            for (int i = 0; i < s_n && free; i++) {
                slot_t *s = &s_slots[i];
                if (c < s->col + s->w && s->col < c + w && r < s->row + s->h && s->row < r + h) free = false;
            }
            if (free && s_n < SLOTS_MAX) { s_slots[s_n++] = (slot_t){ id, c, r, w, h }; return true; }
        }
    return false;
}

// ---------------------------------------------------------------- widgets

static lv_obj_t *spacer(lv_obj_t *card)
{
    lv_obj_t *s = ui_box(card, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(s, 1);
    return s;
}

static void open_cb(lv_event_t *e) { ui_show((ui_screen_t)(intptr_t)lv_event_get_user_data(e), true); }

static bool is_night(void) { return !data_get()->wx[0].is_day; }

static void open_place_cb(lv_event_t *e) { ui_weather_place((int)(intptr_t)lv_event_get_user_data(e)); ui_show(UI_SCR_WEATHER, true); }

// "Second place · 23:14 · -2°"
static void other_place_text(char *out, size_t len)
{
    const weather_t *o = &data_get()->wx[WX_PLACES > 1 ? 1 : 0];
    char hm[8];
    fmt_place_time(hm, sizeof(hm), o);
    snprintf(out, len, "%.23s \xC2\xB7 %s \xC2\xB7 %d\xC2\xB0", o->place, hm, o->temp);      // the icon says the rest
}

// The high/low line beside the clock: on one line when that fits, otherwise the sky on the first line
// and the temperatures on the second, so that it never breaks in the middle of a pair.
static void clock_fit_hilo(void)
{
    if (!s_clock_hilo) return;
    lv_obj_t *col = lv_obj_get_parent(s_clock_hilo);
    lv_label_set_long_mode(s_clock_hilo, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_clock_hilo, LV_SIZE_CONTENT);
    lv_label_set_text(s_clock_hilo, s_hilo_long);
    lv_obj_update_layout(lv_obj_get_parent(col));
    if (lv_obj_get_width(s_clock_hilo) > lv_obj_get_content_width(col)) lv_label_set_text(s_clock_hilo, s_hilo_split);
    lv_label_set_long_mode(s_clock_hilo, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_clock_hilo, lv_pct(100));
}

static void w_clock(lv_obj_t *c)
{
    const weather_t *w = &data_get()->wx[0];
    ui_tappable(c, open_place_cb, (void *)0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, 22, 0);
    lv_obj_set_style_bg_color(c, T_HERO, 0);
    lv_obj_set_style_border_color(c, T_HERO_LINE, 0);

    lv_obj_t *left = ui_box(c, LV_FLEX_FLOW_COLUMN, 0);
    ui_track(&s_clock_day, ui_eyebrow(left, T_BRAND, ""));
    ui_track(&s_clock_lbl, ui_text(left, &font_clock_120, T_INK, "--:--"));
    ui_track(&s_clock_sec, ui_text(left, &font_bold_20, T_MUTED, ""));      // seconds, small, under the minutes
    lv_obj_set_width(s_clock_sec, lv_pct(100));
    lv_obj_set_style_text_align(s_clock_sec, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_margin_top(s_clock_sec, 2, 0);
    lv_obj_set_style_pad_right(s_clock_sec, 6, 0);

    lv_obj_t *rule = lv_obj_create(c);
    lv_obj_remove_style_all(rule);
    lv_obj_set_size(rule, 1, lv_pct(70));
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(rule, T_HERO_LINE, 0);
    lv_obj_add_flag(rule, LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *col = ui_box(c, LV_FLEX_FLOW_COLUMN, 6);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_t *now = ui_box(col, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_flex_align(now, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_text(now, &font_icon_64, ui_wx_color(w->cond, is_night()), ui_wx_icon(w->cond, is_night()));
    char t[64];
    snprintf(t, sizeof(t), "%d°", w->temp);
    ui_text(now, &font_num_56, T_INK, t);
    ui_temp_units(now, w, w->temp, false);
    // The sky and the day's high and low in both units. How much room there is beside the clock depends
    // on the font and on the time shown, so clock_fit_hilo() puts it on one line or splits it cleanly.
    snprintf(s_hilo_long, sizeof(s_hilo_long), "%s · H %d° / %d° · L %d° / %d°", wx_name(w->cond), w->hi, wx_other_temp(w, w->hi), w->lo, wx_other_temp(w, w->lo));
    snprintf(s_hilo_split, sizeof(s_hilo_split), "%s\nH %d° / %d° · L %d° / %d°", wx_name(w->cond), w->hi, wx_other_temp(w, w->hi), w->lo, wx_other_temp(w, w->lo));
    ui_track(&s_clock_hilo, ui_text(col, &font_text_16, T_MUTED, s_hilo_long));
    lv_obj_t *next = ui_box(col, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_flex_align(next, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_color_t nc = w->next_alert ? T_BLUE_FG : T_MUTED;
    ui_text(next, &font_icon_20, nc, w->next_alert ? IC_UMBRELLA : ui_wx_icon(w->next_cond, is_night()));
    ui_text(next, &font_bold_20, nc, w->next);
    if (WX_PLACES > 1) {                                   // the second place, small: time and weather there
        const weather_t *o = &data_get()->wx[1];
        lv_obj_t *other = ui_box(col, LV_FLEX_FLOW_ROW, 8);
        lv_obj_set_flex_align(other, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_margin_top(other, 4, 0);
        ui_text(other, &font_icon_20, T_MUTED, ui_wx_icon(o->cond, !o->is_day));
        char line[96];
        other_place_text(line, sizeof(line));
        ui_track(&s_clock_other, ui_text(other, &font_text_16, T_MUTED, line));
    }
}

static void w_weather(lv_obj_t *c)
{
    const weather_t *w = &data_get()->wx[0];
    ui_tappable(c, open_place_cb, (void *)0);
    ui_card_header(c, IC_THERMOMETER, CHIP_WARM, "Weather", w->place);
    lv_obj_t *now = ui_box(c, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_flex_align(now, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_text(now, &font_icon_32, ui_wx_color(w->cond, is_night()), ui_wx_icon(w->cond, is_night()));
    char t[48];
    snprintf(t, sizeof(t), "%d°", w->temp);
    ui_text(now, &font_num_40, T_INK, t);
    ui_temp_units(now, w, w->temp, false);
    ui_text(c, &font_text_16, T_MUTED, wx_name(w->cond));
    spacer(c);
    lv_obj_t *next = ui_box(c, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_flex_align(next, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_color_t nc = w->next_alert ? T_BLUE_FG : T_MUTED;
    ui_text(next, &font_icon_20, nc, IC_UMBRELLA);
    ui_text(next, &font_text_18, nc, w->next);
}

static void w_stocks(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_STOCKS);
    lv_obj_t *meta = ui_card_header(c, IC_CHART_CANDLESTICK, CHIP_VIOLET, "Markets", d->market_open ? "Open" : "Closed");
    if (d->market_open) lv_obj_set_style_text_color(meta, T_GOOD, 0);
    spacer(c);
    for (int i = 0; i < d->n_quotes && i < 4; i++) {
        const quote_t *q = &d->quotes[i];
        lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 8);
        lv_obj_set_width(r, lv_pct(100));
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *n = ui_text(r, &font_text_18, T_INK, q->sym);
        lv_obj_set_width(n, 96);
        lv_obj_t *qn = ui_text(r, &font_text_16, T_FAINT, q->name);
        lv_label_set_long_mode(qn, LV_LABEL_LONG_DOT);
        lv_obj_set_height(qn, 20);
        lv_obj_set_flex_grow(qn, 1);
        char ch[16], pr[24];
        fmt_price(pr, sizeof(pr), q);
        lv_obj_t *pv = ui_text(r, &font_mono_16, T_INK, pr);
        lv_obj_set_width(pv, 104);
        lv_obj_set_style_text_align(pv, LV_TEXT_ALIGN_RIGHT, 0);
        fmt_change(ch, sizeof(ch), q->change_bp);
        bool up = q->change_bp >= 0;
        ui_text(r, &font_icon_20, up ? T_GOOD : T_BAD, up ? IC_ARROW_UP_RIGHT : IC_ARROW_DOWN_RIGHT);
        lv_obj_t *v = ui_text(r, &font_mono_16, up ? T_GOOD : T_BAD, ch);
        lv_obj_set_width(v, 72);
        lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
    }
}

static void w_status(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_STATUS);
    int ok = d->claude.state == SVC_OK;
    for (int i = 0; i < d->n_bots; i++) if (d->bots[i].state == SVC_OK) ok++;
    char meta[32];
    snprintf(meta, sizeof(meta), "%d/%d up", ok, d->n_bots + 1);
    ui_card_header(c, IC_ACTIVITY, ok == d->n_bots + 1 ? CHIP_GOOD : CHIP_WARN, "Status", meta);
    spacer(c);
    for (int i = -1; i < d->n_bots && i < 3; i++) {         // a coloured dot and the name, nothing else
        const service_t *sv = i < 0 ? &d->claude : &d->bots[i];
        lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 12);
        lv_obj_set_width(r, lv_pct(100));
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_dot(r, ui_state_color(sv->state), 12);
        lv_obj_t *n = ui_text(r, &font_text_18, T_INK, sv->name);
        lv_obj_set_flex_grow(n, 1);
        lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
        lv_obj_set_height(n, 24);
    }
}

static lv_obj_t *hline(lv_obj_t *parent)
{
    lv_obj_t *l = lv_obj_create(parent);
    lv_obj_remove_style_all(l);
    lv_obj_set_size(l, lv_pct(100), 1);
    lv_obj_set_style_bg_color(l, T_LINE, 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_EVENT_BUBBLE);
    return l;
}

static lv_obj_t *one_line(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *s)
{
    lv_obj_t *t = ui_text(parent, font, color, s);
    lv_obj_set_width(t, lv_pct(100));
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_height(t, lv_font_get_line_height(font));
    return t;
}

// "Now & next": the meeting that is next (or running) and the two after it, a row each.
static void w_meeting(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_CALENDAR);
    char meta[24] = "";
    if (d->n_meetings > 3) snprintf(meta, sizeof(meta), "+%d more", d->n_meetings - 3);
    ui_card_header(c, IC_VIDEO, CHIP_BLUE, "Now & next", meta[0] ? meta : NULL);
    lv_obj_set_style_pad_row(c, 8, 0);
    if (!d->n_meetings) {
        spacer(c);
        ui_text(c, &font_bold_24, T_INK, "Nothing else today");
        spacer(c);
        return;
    }
    for (int i = 0; i < d->n_meetings && i < 3; i++) {
        const meeting_t *m = &d->meetings[i];
        char hm[8], dur[16], until[32], sub[120];
        fmt_hm(hm, sizeof(hm), m->start);
        if (m->minutes >= 60 && m->minutes % 60 == 0) snprintf(dur, sizeof(dur), "%d h", m->minutes / 60);
        else snprintf(dur, sizeof(dur), "%d min", m->minutes);
        fmt_until(until, sizeof(until), m->start);
        if (i) hline(c);
        lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 14);
        lv_obj_set_size(r, lv_pct(100), 70);
        if (d->n_meetings >= 3) lv_obj_set_flex_grow(r, 1);     // three rows share the tile's height
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *tc = ui_box(r, LV_FLEX_FLOW_COLUMN, 4);
        lv_obj_set_width(tc, 62);
        ui_text(tc, &font_mono_16, i ? T_BRAND : T_WARM, hm);
        ui_text(tc, &font_mono_13, T_FAINT, dur);
        lv_obj_t *bar = lv_obj_create(r);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 4, 46);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        int with, mins, clash = ui_meeting_clash(d->meetings, d->n_meetings, i, &with, &mins);
        lv_obj_set_style_bg_color(bar, clash ? T_WARN : i ? T_LINE : T_WARM, 0);
        lv_obj_add_flag(bar, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_t *col = ui_box(r, LV_FLEX_FLOW_COLUMN, 2);
        lv_obj_set_flex_grow(col, 1);
        one_line(col, i ? &font_text_20 : &font_bold_24, T_INK, m->title);
        if (m->where[0] && m->who[0]) snprintf(sub, sizeof(sub), "%s · %s", m->where, m->who);
        else snprintf(sub, sizeof(sub), "%s%s", m->where, m->who);
        if (clash) ui_meeting_clash_text(sub, sizeof(sub), m, &d->meetings[with], mins, clash);
        one_line(col, &font_text_16, clash ? T_WARN : T_MUTED, sub);
        if (m->booked_new) ui_badge(r, "NEW", T_BRAND, T_BRAND_SOFT);
        if (clash) ui_badge(r, "OVERLAPS", T_WARN, T_WARN_SOFT);
        bool soon = !i && m->start - time(NULL) < 15 * 60;
        lv_obj_t *b = ui_badge(r, until, soon ? T_ON_ACCENT : i ? T_MUTED : T_INK, soon ? T_WARM : T_PANEL_HI);
        if (!i) ui_track(&s_meeting_until, lv_obj_get_child(b, 0));
    }
}

static lv_obj_t *stat_col(lv_obj_t *row, const char *label, const char *value, lv_color_t color, const char *note)
{
    lv_obj_t *col = ui_box(row, LV_FLEX_FLOW_COLUMN, 2);
    lv_obj_set_flex_grow(col, 1);
    ui_eyebrow(col, T_MUTED, label);
    lv_obj_t *r = ui_box(col, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    ui_text(r, &font_num_40, color, value);
    if (note) lv_obj_set_style_margin_bottom(ui_text(r, &font_text_16, T_MUTED, note), 8, 0);
    return col;
}

static void w_pipeline(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    const pipe_t *p = data_pipe();
    const pipe_t *other = &d->pipes[(data_pipe_index() + 1) % PIPES];
    int open = p->n_stages > 1 ? p->n_stages - 1 : p->n_stages;     // the last column is work already won
    char sub[32], money[24], note[40];
    snprintf(sub, sizeof(sub), "HubSpot · %s", p->name);
    ui_tappable(c, open_cb, (void *)UI_SCR_PIPELINE);
    ui_card_header(c, IC_SQUARE_KANBAN, CHIP_VIOLET, "Pipeline", sub);

    lv_obj_t *top = ui_box(c, LV_FLEX_FLOW_ROW, 14);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    fmt_money(money, sizeof(money), p->total);
    ui_text(top, &font_num_56, T_INK, money);
    snprintf(note, sizeof(note), "open · %d deals", p->n_open);
    lv_obj_t *nt = ui_text(top, &font_text_18, T_MUTED, note);
    lv_obj_set_style_margin_bottom(nt, 10, 0);
    lv_obj_set_flex_grow(nt, 1);
    snprintf(note, sizeof(note), "%d NEW · 7D", p->new_7d);
    lv_obj_t *nb = ui_badge(top, note, p->new_7d ? T_GOOD : T_MUTED, p->new_7d ? T_GOOD_SOFT : T_PANEL_HI);
    lv_obj_set_style_margin_bottom(nb, 12, 0);

    // One bar for the open pipeline, a piece per stage, and under it what each piece is worth.
    const lv_color_t tone[] = { T_BLUE, T_BLUE_FG, T_BRAND, T_WARM, T_WARN, T_GOOD, T_MUTED };
    lv_obj_t *bar = ui_box(c, LV_FLEX_FLOW_ROW, 3);
    lv_obj_set_size(bar, lv_pct(100), 14);
    for (int i = 0; i < open; i++) {
        lv_obj_t *seg = lv_obj_create(bar);
        lv_obj_remove_style_all(seg);
        lv_obj_set_height(seg, 14);
        lv_obj_set_style_min_width(seg, 8, 0);
        lv_obj_set_flex_grow(seg, p->total > 0 ? 1 + p->stages[i].value / (p->total / 200 + 1) : 1);
        lv_obj_set_style_radius(seg, 7, 0);
        lv_obj_set_style_bg_opa(seg, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(seg, tone[i % 7], 0);
        lv_obj_add_flag(seg, LV_OBJ_FLAG_EVENT_BUBBLE);
    }
    lv_obj_t *leg = ui_box(c, LV_FLEX_FLOW_ROW_WRAP, 18);
    lv_obj_set_width(leg, lv_pct(100));
    lv_obj_set_style_pad_row(leg, 4, 0);
    for (int i = 0; i < open; i++) {
        lv_obj_t *it = ui_box(leg, LV_FLEX_FLOW_ROW, 7);
        lv_obj_set_flex_align(it, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *dot = ui_dot(it, tone[i % 7], 9);
        lv_obj_set_style_shadow_width(dot, 0, 0);
        ui_text(it, &font_text_16, T_MUTED, p->stages[i].name);
        fmt_money(money, sizeof(money), p->stages[i].value);
        ui_text(it, &font_mono_16, T_INK, money);
    }

    spacer(c);
    hline(c);
    lv_obj_t *stats = ui_box(c, LV_FLEX_FLOW_ROW, 16);
    lv_obj_set_width(stats, lv_pct(100));
    lv_obj_set_style_margin_top(stats, 4, 0);
    if (p->n_stages > 1) {
        fmt_money(money, sizeof(money), p->stages[p->n_stages - 1].value);
        stat_col(stats, p->stages[p->n_stages - 1].name, money, T_GOOD, NULL);
    }
    fmt_money(money, sizeof(money), p->won_value);
    snprintf(note, sizeof(note), "%d deal%s", p->won_count, p->won_count == 1 ? "" : "s");
    stat_col(stats, "Won · 30 days", money, T_INK, note);
    if (PIPES > 1) {                                // the other pipeline's total, when there is one
        fmt_money(money, sizeof(money), other->total);
        snprintf(note, sizeof(note), "%s open", other->name);
        stat_col(stats, note, money, T_INK, NULL);
    }

    spacer(c);
    ui_eyebrow(c, T_FAINT, "Latest deals");
    for (int i = 0, shown = 0; i < p->n_deals && shown < 3; i++) {
        const deal_t *dl2 = &p->deals[i];
        if (dl2->stage_i >= p->n_stages - 1) continue;      // the last column is not a new deal
        shown++;
        lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 10);
        lv_obj_set_width(r, lv_pct(100));
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_dot(r, dl2->is_new ? T_WARM : T_LINE, 8);
        lv_obj_t *nm = ui_text(r, &font_text_18, T_INK, dl2->name);
        lv_obj_set_flex_grow(nm, 1);
        lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        lv_obj_set_height(nm, 24);
        if (dl2->is_new) ui_badge(r, "NEW", T_WARM, T_WARM_SOFT);
        if (dl2->amount) {
            fmt_money(money, sizeof(money), dl2->amount);
            ui_text(r, &font_mono_16, T_INK, money);
        }
    }
}

static void w_claude(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_STATUS);
    ui_card_header(c, IC_CIRCLE_CHECK, d->claude.state == SVC_OK ? CHIP_GOOD : CHIP_WARN, "Claude", NULL);
    spacer(c);
    lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_dot(r, ui_state_color(d->claude.state), 12);
    ui_text(r, &font_bold_24, T_INK, d->claude.state == SVC_OK ? "Operational" : d->claude.state == SVC_DEGRADED ? "Degraded" : "Outage");
    ui_wrap(c, &font_text_16, T_MUTED, d->claude.detail);
}

static void w_bots(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_STATUS);
    int ok = 0;
    for (int i = 0; i < d->n_bots; i++) if (d->bots[i].state == SVC_OK) ok++;
    char meta[32];
    snprintf(meta, sizeof(meta), "%d/%d up", ok, d->n_bots);
    ui_card_header(c, IC_BOT, CHIP_BLUE, "Bots", meta);
    spacer(c);
    for (int i = 0; i < d->n_bots && i < 3; i++) {
        lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 10);
        lv_obj_set_width(r, lv_pct(100));
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_dot(r, ui_state_color(d->bots[i].state), 8);
        lv_obj_t *n = ui_text(r, &font_text_16, T_INK, d->bots[i].name);
        lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(n, 1);
    }
}

// Compact 2x1 tile: icon, label, one big value with a short note, optional trend line.
static lv_obj_t *w_stat(lv_obj_t *c, const char *icon, chip_tone_t tone, const char *label, const char *value,
                        const char *note, lv_color_t note_color, const int *series, lv_color_t line)
{
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(c, 16, 0);
    lv_obj_set_style_pad_column(c, 12, 0);
    if (icon) ui_chip(c, icon, tone, 40);
    lv_obj_t *col = ui_box(c, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_style_text_letter_space(ui_eyebrow(col, T_MUTED, label), 1, 0);
    lv_obj_t *r = ui_box(col, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    ui_text(r, &font_num_40, T_INK, value);
    lv_obj_set_style_margin_bottom(ui_text(r, &font_text_16, note_color, note), 8, 0);
    if (series) ui_sparkline(c, series, 14, line, 56, 36);
    return col;
}

static void w_social(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    char v[24], sub[24];
    snprintf(v, sizeof(v), "%d,%03d", d->social_followers / 1000, d->social_followers % 1000);
    snprintf(sub, sizeof(sub), "+%d", d->social_delta_7d);
    w_stat(c, IC_USERS, CHIP_VIOLET, d->social_channel, v, sub, T_GOOD, d->social_series, T_BRAND);
}

static void w_mission(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    char v[16];
    snprintf(v, sizeof(v), "%d%%", d->mc_on_time_pct);
    w_stat(c, IC_TARGET, CHIP_WARM, demo_delivery_name(), v, "on time", T_MUTED, d->mc_series, T_WARM);
}

static void w_won(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    int count = 0, value = 0;
    for (int i = 0; i < PIPES; i++) { count += d->pipes[i].won_count; value += d->pipes[i].won_value; }
    char v[24], note[24];
    fmt_money(v, sizeof(v), value);
    snprintf(note, sizeof(note), "%d deal%s", count, count == 1 ? "" : "s");
    ui_tappable(c, open_cb, (void *)UI_SCR_PIPELINE);
    w_stat(c, IC_HANDSHAKE, CHIP_GOOD, "Won · 30 days", v, note, T_MUTED, NULL, T_GOOD);
}

static void w_wx2(lv_obj_t *c)
{
    int p = WX_PLACES > 1 ? 1 : 0;
    const weather_t *w = &data_get()->wx[p];
    char v[16], label[48], hm[8], note[48];
    snprintf(v, sizeof(v), "%d°", w->temp);
    snprintf(note, sizeof(note), "%d°%c · %s", wx_other_temp(w, w->temp), wx_other_unit(w), wx_name(w->cond));
    fmt_place_time(hm, sizeof(hm), w);
    snprintf(label, sizeof(label), "%.23s · %.7s", w->place, hm);
    ui_tappable(c, open_place_cb, (void *)(intptr_t)p);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    ui_text(c, &font_icon_32, ui_wx_color(w->cond, !w->is_day), ui_wx_icon(w->cond, !w->is_day));
    w_stat(c, NULL, CHIP_BLUE, label, v, note, T_MUTED, NULL, T_BLUE);
}

static void w_agenda(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_CALENDAR);
    ui_card_header(c, IC_LIST, CHIP_BLUE, "Agenda", NULL);
    for (int i = 0; i < d->n_meetings && i < 4; i++) {
        char hm[24];
        int with, mins, clash = ui_meeting_clash(d->meetings, d->n_meetings, i, &with, &mins);
        fmt_hm(hm, sizeof(hm), d->meetings[i].start);
        if (clash) strlcat(hm, " OVERLAPS", sizeof(hm));
        lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_COLUMN, 2);
        lv_obj_set_width(r, lv_pct(100));
        lv_obj_set_style_margin_top(r, 6, 0);
        ui_text(r, &font_mono_13, clash ? T_WARN : T_BRAND, hm);
        ui_wrap(r, &font_text_18, T_INK, d->meetings[i].title);
    }
}

// The holding that moved most today in one direction: its ticker, the move in percent and in dollars.
static void mover_box(lv_obj_t *parent, const holding_t *h, bool best)
{
    bool up = h->change_bp >= 0;
    lv_color_t fg = up ? T_GOOD : T_BAD;
    lv_obj_t *b = ui_box(parent, LV_FLEX_FLOW_COLUMN, 2);
    lv_obj_set_width(b, lv_pct(100));
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, up ? T_GOOD_SOFT : T_BAD_SOFT, 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_pad_hor(b, 12, 0);
    char pct[16], usd[32], line[40];
    long long val = (long long)(h->shares * h->price_cents);
    long long day = val - val * 10000 / (10000 + h->change_bp);
    fmt_change(pct, sizeof(pct), h->change_bp);
    fmt_usd(usd, sizeof(usd), day, false);
    snprintf(line, sizeof(line), "%s%s", day >= 0 ? "+" : "", usd);
    lv_obj_t *r1 = ui_box(b, LV_FLEX_FLOW_ROW, 6);
    lv_obj_set_width(r1, lv_pct(100));
    lv_obj_set_flex_align(r1, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *e = ui_eyebrow(r1, fg, best ? (up ? "Top riser" : "Strongest") : (up ? "Weakest" : "Top faller"));
    lv_obj_set_style_text_letter_space(e, 1, 0);
    lv_obj_set_flex_grow(e, 1);
    ui_text(r1, &font_mono_13, T_MUTED, line);
    lv_obj_t *r2 = ui_box(b, LV_FLEX_FLOW_ROW, 6);
    lv_obj_set_width(r2, lv_pct(100));
    lv_obj_set_flex_align(r2, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *s = ui_text(r2, &font_bold_20, T_INK, h->sym);
    lv_obj_set_flex_grow(s, 1);
    ui_text(r2, &font_mono_16, fg, pct);
}

static void w_portfolio(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_PORTFOLIO);
    lv_obj_set_style_pad_ver(c, 18, 0);
    lv_obj_set_style_pad_row(c, 8, 0);
    lv_obj_t *meta = ui_card_header(c, IC_CHART_LINE, CHIP_VIOLET, "Portfolio", d->market_open ? "Market open" : "Market closed");
    if (d->market_open) lv_obj_set_style_text_color(meta, T_GOOD, 0);
    bool up = d->pf_day_cents >= 0;
    char v[32], ch[16], dd[32], line[80];
    fmt_usd(v, sizeof(v), d->pf_value_cents, false);
    fmt_change(ch, sizeof(ch), d->pf_day_bp);
    fmt_usd(dd, sizeof(dd), d->pf_day_cents, false);
    lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 14);
    lv_obj_set_width(r, lv_pct(100));
    lv_obj_set_flex_grow(r, 1);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *left = ui_box(r, LV_FLEX_FLOW_COLUMN, 3);
    lv_obj_set_width(left, 214);
    ui_text(left, &font_num_40, T_INK, v);
    lv_obj_t *chg = ui_box(left, LV_FLEX_FLOW_ROW, 6);
    lv_obj_set_flex_align(chg, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_text(chg, &font_icon_20, up ? T_GOOD : T_BAD, up ? IC_ARROW_UP_RIGHT : IC_ARROW_DOWN_RIGHT);
    snprintf(line, sizeof(line), "%s%s · %s", up ? "+" : "", dd, ch);
    ui_text(chg, &font_mono_16, up ? T_GOOD : T_BAD, line);
    line[0] = 0;
    for (int i = 0, n = 0; i < d->n_quotes && n < 2; i++) {       // the two indexes, to compare the day against
        if (!d->quotes[i].is_index) continue;
        char q[16], part[40];
        fmt_change(q, sizeof(q), d->quotes[i].change_bp);
        char nm[8];
        snprintf(nm, sizeof(nm), "%s", d->quotes[i].sym);
        if (strchr(nm, ' ')) *strchr(nm, ' ') = 0;                  // "S&P 500" -> "S&P"
        snprintf(part, sizeof(part), "%s%s %s", n++ ? " · " : "", nm, q);
        strlcat(line, part, sizeof(line));
    }
    if (line[0]) one_line(left, &font_mono_13, T_MUTED, line);
    int down = 0, hi = 0, lo = 0;
    for (int i = 0; i < d->n_pf; i++) {
        if (d->pf[i].change_bp < 0) down++;
        if (d->pf[i].change_bp > d->pf[hi].change_bp) hi = i;
        if (d->pf[i].change_bp < d->pf[lo].change_bp) lo = i;
    }
    if (d->n_pf) {
        snprintf(line, sizeof(line), "%d of %d holdings down", down, d->n_pf);
        ui_text(left, &font_mono_13, T_FAINT, line);
    }

    lv_obj_t *mid = ui_box(r, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(mid, 1);
    lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_sparkline(mid, d->pf_day, PF_PTS, up ? T_GOOD : T_BAD, 148, 96);

    if (d->n_pf > 1) {
        lv_obj_t *mv = ui_box(r, LV_FLEX_FLOW_COLUMN, 8);
        lv_obj_set_size(mv, 176, lv_pct(100));
        mover_box(mv, &d->pf[hi], true);
        mover_box(mv, &d->pf[lo], false);
    }
}

// Four numbers side by side, each with its change and an arrow for the direction.
static void w_numbers(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(c, 6, 0);
    lv_obj_set_style_pad_ver(c, 12, 0);
    lv_obj_set_style_pad_column(c, 0, 0);
    for (int i = 0; i < NUMS; i++) {
        const num_t *n = &d->nums[i];
        if (i) {
            lv_obj_t *l = lv_obj_create(c);
            lv_obj_remove_style_all(l);
            lv_obj_set_size(l, 1, lv_pct(86));
            lv_obj_set_style_bg_color(l, T_LINE, 0);
            lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
        }
        lv_obj_t *col = ui_box(c, LV_FLEX_FLOW_COLUMN, 1);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_set_style_pad_hor(col, 14, 0);
        lv_obj_set_style_text_letter_space(ui_eyebrow(col, T_MUTED, n->label), 1, 0);
        char v[16], dl[24];
        if (n->pct) snprintf(v, sizeof(v), "%d%%", n->value);
        else if (n->value >= 1000) snprintf(v, sizeof(v), "%d,%03d", n->value / 1000, n->value % 1000);
        else snprintf(v, sizeof(v), "%d", n->value);
        ui_text(col, &font_num_40, T_INK, v);
        bool up = n->delta >= 0;
        lv_color_t fg = up ? T_GOOD : T_WARM;
        lv_obj_t *r = ui_box(col, LV_FLEX_FLOW_ROW, 5);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_text(r, &font_icon_20, fg, up ? IC_TRENDING_UP : IC_TRENDING_DOWN);
        snprintf(dl, sizeof(dl), "%s%d%s", up ? "+" : "", n->delta, n->pct ? " pts" : "");
        ui_text(r, &font_mono_13, fg, dl);
        ui_text(r, &font_mono_13, T_FAINT, n->note);
    }
}

// Pipeline and portfolio in one row: what is open, what is in delivery, the portfolio and its top mover.
static void biz_col(lv_obj_t *c, const char *label, const char *value, const lv_font_t *font, const char *note, lv_color_t note_color, ui_screen_t target, bool line)
{
    if (line) {
        lv_obj_t *l = lv_obj_create(c);
        lv_obj_remove_style_all(l);
        lv_obj_set_size(l, 1, lv_pct(86));
        lv_obj_set_style_bg_color(l, T_LINE, 0);
        lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
    }
    lv_obj_t *col = ui_box(c, LV_FLEX_FLOW_COLUMN, 1);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_height(col, lv_pct(100));
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_hor(col, 14, 0);
    lv_obj_set_style_radius(col, 14, 0);
    lv_obj_remove_flag(col, LV_OBJ_FLAG_EVENT_BUBBLE);
    ui_tappable(col, open_cb, (void *)target);
    lv_obj_set_style_text_letter_space(ui_eyebrow(col, T_MUTED, label), 1, 0);
    lv_obj_t *v = ui_text(col, font, T_INK, value);
    if (font != &font_num_40) lv_obj_set_style_margin_ver(v, 6, 0);
    ui_text(col, &font_mono_13, note_color, note);
}

static void w_biz(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    const pipe_t *p = data_pipe();
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(c, 6, 0);
    lv_obj_set_style_pad_ver(c, 12, 0);
    lv_obj_set_style_pad_column(c, 0, 0);
    char v[24], note[40];
    fmt_money(v, sizeof(v), p->total);
    snprintf(note, sizeof(note), "%d open · %s", p->n_open, p->name);
    biz_col(c, "Pipeline", v, &font_num_40, note, T_FAINT, UI_SCR_PIPELINE, false);
    const stage_t *last = &p->stages[p->n_stages ? p->n_stages - 1 : 0];
    fmt_money(v, sizeof(v), last->value);
    snprintf(note, sizeof(note), "%d projects", last->count);
    biz_col(c, "In delivery", v, &font_num_40, note, T_FAINT, UI_SCR_PIPELINE, true);
    fmt_money(v, sizeof(v), p->won_value);
    snprintf(note, sizeof(note), "%d deals", p->won_count);
    biz_col(c, "Won 30 d", v, &font_num_40, note, T_GOOD, UI_SCR_PIPELINE, true);
    snprintf(v, sizeof(v), "%d", p->new_7d);
    biz_col(c, "New deals", v, &font_num_40, "last 7 days", T_FAINT, UI_SCR_PIPELINE, true);
    (void)d;
}

// The personal view's main tile: portfolio value, today and 7 days, the week's line, the largest holdings.
static void w_pfbig(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_PORTFOLIO);
    lv_obj_t *meta = ui_card_header(c, IC_CHART_LINE, CHIP_BLUE, "Portfolio", d->market_open ? "Market open" : "Market closed");
    if (d->market_open) lv_obj_set_style_text_color(meta, T_GOOD, 0);
    char v[32], t[64], ch[16];
    bool dup = d->pf_day_cents >= 0, wup = d->pf_week_bp >= 0;
    fmt_usd(v, sizeof(v), d->pf_value_cents, false);
    ui_text(c, &font_num_56, T_INK, v);
    lv_obj_t *bd = ui_box(c, LV_FLEX_FLOW_ROW, 8);
    fmt_usd(v, sizeof(v), d->pf_day_cents, false);
    fmt_change(ch, sizeof(ch), d->pf_day_bp);
    snprintf(t, sizeof(t), "TODAY %s%s  %s", dup ? "+" : "", v, ch);
    ui_badge(bd, t, dup ? T_GOOD : T_BAD, dup ? T_GOOD_SOFT : T_BAD_SOFT);
    fmt_change(ch, sizeof(ch), d->pf_week_bp);
    snprintf(t, sizeof(t), "7 DAYS %s", ch);
    ui_badge(bd, t, wup ? T_GOOD : T_BAD, wup ? T_GOOD_SOFT : T_BAD_SOFT);
    lv_obj_update_layout(c);
    int w = lv_obj_get_content_width(c), room = lv_obj_get_content_height(c) - 36 - 66 - 28 - 150 - 92;
    lv_obj_t *chart = ui_chart_axes(c, d->pf_week, PF_PTS, wup ? T_GOOD : T_BAD, w, 150, (long)d->pf_week_t0, (long)d->pf_t1, true);
    lv_obj_add_flag(chart, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_remove_flag(chart, LV_OBJ_FLAG_CLICKABLE);
    // Today's best and worst holding, out of all of them (the list below shows only the largest).
    if (d->n_pf > 1) {
        int best = 0, worst = 0;
        for (int i = 1; i < d->n_pf; i++) {
            if (d->pf[i].change_bp > d->pf[best].change_bp) best = i;
            if (d->pf[i].change_bp < d->pf[worst].change_bp) worst = i;
        }
        lv_obj_t *pair = ui_box(c, LV_FLEX_FLOW_ROW, 12);
        lv_obj_set_size(pair, lv_pct(100), 80);
        for (int k = 0; k < 2; k++) {
            const holding_t *h = &d->pf[k ? worst : best];
            bool up = h->change_bp >= 0;
            lv_obj_t *b = ui_box(pair, LV_FLEX_FLOW_COLUMN, 2);
            lv_obj_set_flex_grow(b, 1);
            lv_obj_set_height(b, 80);
            lv_obj_set_style_radius(b, 16, 0);
            lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(b, up ? T_GOOD_SOFT : T_WARM_SOFT, 0);
            lv_obj_set_style_pad_hor(b, 14, 0);
            lv_obj_set_style_pad_ver(b, 10, 0);
            lv_obj_t *top = ui_box(b, LV_FLEX_FLOW_ROW, 6);
            lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            ui_text(top, &font_icon_20, up ? T_GOOD : T_WARM, up ? IC_TRENDING_UP : IC_TRENDING_DOWN);
            ui_eyebrow(top, T_MUTED, k ? "WORST TODAY" : "BEST TODAY");
            lv_obj_t *line = ui_box(b, LV_FLEX_FLOW_ROW, 10);
            lv_obj_set_width(line, lv_pct(100));
            lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_t *sy = ui_text(line, &font_bold_24, T_INK, h->sym);
            lv_obj_set_flex_grow(sy, 1);
            fmt_change(ch, sizeof(ch), h->change_bp);
            ui_text(line, &font_bold_24, up ? T_GOOD : T_WARM, ch);
        }
    }
    lv_obj_t *list = ui_box(c, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_width(list, lv_pct(100));
    for (int i = 0; i < d->n_pf && i < room / 42; i++) {
        const holding_t *h = &d->pf[i];
        lv_obj_t *r = ui_box(list, LV_FLEX_FLOW_ROW, 12);
        lv_obj_set_size(r, lv_pct(100), 42);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_border_side(r, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_width(r, 1, 0);
        lv_obj_set_style_border_color(r, T_HAIR, 0);
        lv_obj_t *sym = ui_text(r, &font_bold_20, T_INK, h->sym);
        lv_obj_set_width(sym, 78);
        lv_obj_t *nm = ui_text(r, &font_text_16, T_MUTED, h->name);
        lv_obj_set_flex_grow(nm, 1);
        lv_obj_set_height(nm, lv_font_get_line_height(&font_text_16));
        lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        fmt_change(ch, sizeof(ch), h->change_bp);
        ui_text(r, &font_mono_16, h->change_bp >= 0 ? T_GOOD : T_WARM, ch);
    }
}

// The personal view's LinkedIn tile: followers and the change on the left, the last two weeks as a
// chart with numbers and dates on the right. Kept low so the calendar underneath has more room.
static void w_linkedin(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    const num_t *n = &d->nums[0];
    lv_obj_set_style_pad_ver(c, 14, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, 20, 0);
    lv_obj_t *left = ui_box(c, LV_FLEX_FLOW_COLUMN, 2);
    lv_obj_t *head = ui_box(left, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_text(head, &font_icon_20, T_BLUE_FG, IC_USERS);
    ui_eyebrow(head, T_MUTED, "LINKEDIN FOLLOWERS");
    char v[16], dl[40];
    if (n->value >= 1000) snprintf(v, sizeof(v), "%d,%03d", n->value / 1000, n->value % 1000);
    else snprintf(v, sizeof(v), "%d", n->value);
    ui_text(left, &font_num_40, T_INK, v);
    bool up = n->delta >= 0;
    snprintf(dl, sizeof(dl), "%s%d IN %s", up ? "+" : "", n->delta, n->note);
    for (char *q = dl; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
    ui_badge(left, dl, up ? T_GOOD : T_WARM, up ? T_GOOD_SOFT : T_WARM_SOFT);
    lv_obj_update_layout(c);
    int w = lv_obj_get_content_width(c) - lv_obj_get_width(left) - 20, h = lv_obj_get_content_height(c);
    time_t now = time(NULL);
    ui_chart_count(c, d->social_series, 14, T_BLUE, w > 160 ? w : 160, h > 70 ? h : 70, (long)now - 13 * 86400L, (long)now);
}

// The personal view's calendar: the next seven days (a dot where something is on), then what comes next.
static void w_pcal(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    lv_obj_set_style_pad_ver(c, 16, 0);
    lv_obj_set_style_pad_row(c, 8, 0);
    // Each calendar has its own colour, from tokens the design already has: the dot, and the same colour for text.
    const lv_color_t dotc[PCAL_SRC] = { T_BLUE, T_WARM, T_BRAND, T_GOOD }, inkc[PCAL_SRC] = { T_BLUE_FG, T_WARM, T_BRAND, T_GOOD };
    int cals = 0;
    for (int s = 0; s < PCAL_SRC; s++) if (d->pcal_name[s][0]) cals++;
    ui_card_header(c, IC_CALENDAR, CHIP_BLUE, "Personal calendar", NULL);
    if (cals > 1) {                                         // the key to the colours, only when there is more than one calendar
        lv_obj_t *key = ui_box(c, LV_FLEX_FLOW_ROW, 14);
        lv_obj_set_width(key, lv_pct(100));
        lv_obj_set_flex_align(key, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        for (int s = 0; s < PCAL_SRC; s++) if (d->pcal_name[s][0]) {
            lv_obj_t *one = ui_box(key, LV_FLEX_FLOW_ROW, 6);
            lv_obj_set_flex_align(one, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_shadow_width(ui_dot(one, dotc[s], 8), 0, 0);
            ui_text(one, &font_mono_13, inkc[s], d->pcal_name[s]);
        }
    }
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    lt.tm_hour = lt.tm_min = lt.tm_sec = 0; lt.tm_isdst = -1;
    time_t d0 = mktime(&lt);
    lv_obj_t *strip = ui_box(c, LV_FLEX_FLOW_ROW, 6);
    lv_obj_set_width(strip, lv_pct(100));
    for (int i = 0; i < 7; i++) {
        time_t a = d0 + i * 86400 + 3 * 3600, day0 = a - 3 * 3600, day1 = day0 + 86400;
        struct tm dt;
        localtime_r(&a, &dt);
        bool on[PCAL_SRC] = { false };
        for (int k = 0; k < d->n_pcal; k++) if (d->pcal[k].start < day1 && d->pcal[k].start + (time_t)d->pcal[k].minutes * 60 > day0) on[d->pcal[k].src % PCAL_SRC] = true;
        lv_obj_t *cell = ui_box(strip, LV_FLEX_FLOW_COLUMN, 1);
        lv_obj_set_flex_grow(cell, 1);
        lv_obj_set_height(cell, 58);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_radius(cell, 12, 0);
        lv_obj_set_style_bg_color(cell, i ? T_PANEL_HI : T_BLUE_SOFT, 0);
        lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
        char wd[8], num[8];
        strftime(wd, sizeof(wd), "%a", &dt);
        snprintf(num, sizeof(num), "%d", dt.tm_mday);
        ui_eyebrow(cell, i ? T_FAINT : T_BLUE_FG, wd);
        ui_text(cell, &font_bold_20, i ? T_INK : T_BLUE_FG, num);
        lv_obj_t *dots = ui_box(cell, LV_FLEX_FLOW_ROW, 4);
        lv_obj_set_height(dots, 6);
        for (int s = 0; s < PCAL_SRC; s++) if (on[s]) lv_obj_set_style_shadow_width(ui_dot(dots, dotc[s], 6), 0, 0);
    }
    int shown = 0;
    lv_obj_update_layout(c);
    lv_area_t tile, top;                                    // as many entries as fit under the week strip
    lv_obj_get_coords(c, &tile); lv_obj_get_coords(strip, &top);
    int room = (tile.y2 - 16 - top.y2) / (lv_font_get_line_height(&font_text_18) + 8);
    if (room < 2) room = 2;
    for (int k = 0; k < d->n_pcal && shown < room; k++) {
        const meeting_t *m = &d->pcal[k];
        if (m->start + (time_t)m->minutes * 60 <= now) continue;
        time_t st = m->start < d0 ? d0 + 3 * 3600 : m->start;
        struct tm mt;
        localtime_r(&st, &mt);
        char when[40], day[16], hm[8];
        strftime(day, sizeof(day), "%a %e", &mt);
        fmt_hm(hm, sizeof(hm), m->start);
        if (m->start >= d0 && m->start < d0 + 86400) snprintf(day, sizeof(day), "Today");
        if (m->all_day && m->minutes > 1440) snprintf(when, sizeof(when), "%s \xC2\xB7 %d days", day, m->minutes / 1440);
        else snprintf(when, sizeof(when), "%s \xC2\xB7 %s", day, m->all_day ? "all day" : hm);
        lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 12);
        lv_obj_set_width(r, lv_pct(100));
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *wl = ui_text(r, &font_mono_16, inkc[m->src % PCAL_SRC], when);
        lv_obj_set_width(wl, 170);
        lv_obj_set_style_shadow_width(ui_dot(r, dotc[m->src % PCAL_SRC], 8), 0, 0);
        lv_obj_t *tl = ui_text(r, &font_text_18, T_INK, m->title);
        lv_obj_set_flex_grow(tl, 1);
        lv_obj_set_height(tl, lv_font_get_line_height(&font_text_18));
        lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT);
        shown++;
    }
    if (!shown) ui_text(c, &font_text_18, T_MUTED, "Nothing in the next 14 days");
}

static void view_work(lv_event_t *e) { s_view = 0; ui_show(UI_SCR_DASH, false); }

static void w_back(lv_obj_t *c)
{
    ui_tappable(c, view_work, NULL);
    lv_obj_set_style_pad_all(c, 16, 0);
    lv_obj_set_style_pad_row(c, 2, 0);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    ui_text(c, &font_bold_20, T_BLUE_FG, "Personal view");
    char work[20], line[96];
    demo_str("name_work", work, sizeof(work), "Work");
    snprintf(line, sizeof(line), "Back to %s after 5 min without a touch, or tap here", work);
    ui_wrap(c, &font_text_16, T_MUTED, line);
}

// When a tile's data last arrived (0 = it still shows sample data).
// The one or two meetings after the one on the "Next meeting" tile.
static void w_upnext(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    ui_tappable(c, open_cb, (void *)UI_SCR_CALENDAR);
    char meta[24] = "";
    if (d->n_meetings > 3) snprintf(meta, sizeof(meta), "+%d more", d->n_meetings - 3);
    ui_card_header(c, IC_LIST, CHIP_BLUE, "Up next", meta[0] ? meta : NULL);
    if (d->n_meetings < 2) {
        spacer(c);
        ui_text(c, &font_text_18, T_MUTED, "Nothing after that");
        spacer(c);
        return;
    }
    for (int i = 1; i < d->n_meetings && i < 3; i++) {
        const meeting_t *m = &d->meetings[i];
        char hm1[8], hm2[8], range[24], until[32];
        fmt_hm(hm1, sizeof(hm1), m->start);
        fmt_hm(hm2, sizeof(hm2), m->start + m->minutes * 60);
        snprintf(range, sizeof(range), "%s – %s", hm1, hm2);
        fmt_until(until, sizeof(until), m->start);
        spacer(c);
        lv_obj_t *top = ui_box(c, LV_FLEX_FLOW_ROW, 10);
        lv_obj_set_width(top, lv_pct(100));
        lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        int with, mins, clash = ui_meeting_clash(d->meetings, d->n_meetings, i, &with, &mins);
        lv_obj_t *t = ui_text(top, &font_mono_16, clash ? T_WARN : T_BRAND, range);
        lv_obj_set_flex_grow(t, 1);
        if (clash) ui_badge(top, "OVERLAPS", T_WARN, T_WARN_SOFT);
        ui_text(top, &font_mono_13, T_FAINT, until);
        lv_obj_t *nm = ui_text(c, &font_bold_20, T_INK, m->title);
        lv_obj_set_width(nm, lv_pct(100));
        lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        lv_obj_set_height(nm, 26);
    }
}

static time_t tile_updated(int id)
{
    const dash_data_t *d = data_get();
    switch (id) {
    case W_CLOCK: case W_WEATHER: return d->wx[0].live ? d->t_wx : 0;
    case W_WX2:       return d->wx[WX_PLACES > 1 ? 1 : 0].live ? d->t_wx : 0;
    case W_MEETING: case W_AGENDA: case W_UPNEXT: return d->cal_live ? d->t_cal : 0;
    case W_STOCKS:    return d->t_mkt;
    case W_PIPELINE: case W_WON: return d->hs_live ? d->t_hs : 0;
    case W_PORTFOLIO: return d->pf_live ? d->pf_t1 : 0;
    case W_TASKS:     return d->tasks_live ? d->t_tasks : 0;
    case W_BIZ:       return d->hs_live ? d->t_hs : 0;
    case W_PFBIG:     return d->pf_live ? d->pf_t1 : 0;
    case W_PCAL:      return d->pcal_live ? d->t_pcal : 0;
    case W_BACK:      return time(NULL);
    default:          return demo_on() ? time(NULL) - 180 : 0;      // demo mode marks nothing as a sample
    }
}

// How old a tile's data may get before it is marked: twice its slowest normal refresh, in minutes.
static int stale_after(int id)
{
    switch (id) {
    case W_CLOCK: case W_WEATHER: case W_WX2: return 60;
    case W_STOCKS: return 60;
    case W_PORTFOLIO: case W_PFBIG: return 40;
    case W_TASKS: return 10;
    case W_PCAL: return 30;
    default: return 20;
    }
}

// The tile's top-right corner, above its content: "updated 12:41" while the data is fresh, a warm
// "3 h old" once its source has stopped answering, "SAMPLE" for made-up figures. Returns true when
// the data is a day old or more, so the caller can dim the tile.
static bool tile_says_not_set_up(int id);
static bool stamp(lv_obj_t *card, int id)
{
    time_t t = tile_updated(id), now = time(NULL);
    long age = t ? (long)(now - t) / 60 : 0;
    lv_obj_t *l;
    if (!t && tile_says_not_set_up(id)) return false;                       // the tile says so itself
    if (!t) {
        l = ui_badge(card, "SAMPLE", T_MUTED, T_PANEL_HI);
        lv_obj_add_flag(l, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_align(l, LV_ALIGN_TOP_RIGHT, 2, -14);
        return false;
    }
    if (age >= stale_after(id) && now > 1600000000) {
        char s[24];
        if (age < 120) snprintf(s, sizeof(s), "%ld MIN OLD", age);
        else if (age < 48 * 60) snprintf(s, sizeof(s), "%ld H OLD", age / 60);
        else snprintf(s, sizeof(s), "%ld DAYS OLD", age / 1440);
        l = ui_badge(card, s, T_WARM, T_WARM_SOFT);
        lv_obj_add_flag(l, LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_align(l, LV_ALIGN_TOP_RIGHT, 2, -14);
        return age >= 24 * 60 && id != W_CLOCK;      // the clock itself is never old
    }
    char s[24];
    fmt_updated(s, sizeof(s), t);
    l = ui_text(card, &font_mono_13, T_FAINT, s);
    lv_obj_add_flag(l, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_style_text_opa(l, LV_OPA_70, 0);
    lv_obj_align(l, LV_ALIGN_TOP_RIGHT, 8, -17);        // into the card's padding, clear of the header row
    return false;
}

// ---------------------------------------------------------------- a tile without a connection
//
// With "Show sample data" off (setting "demo"), a tile whose source is not connected says what would
// be there and how to connect it, instead of made-up figures.
typedef enum { SRC_NONE, SRC_CAL, SRC_TASKS, SRC_HS, SRC_PF, SRC_PCAL, SRC_NOTHING } src_t;
static const struct { const char *icon; chip_tone_t tone; const char *name, *what, *how; } SRC[] = {
    [SRC_CAL]     = { IC_CALENDAR,      CHIP_BLUE,   "Calendar",          "Your next meetings show here.",              "./deskos calendar" },
    [SRC_TASKS]   = { IC_LIST,          CHIP_WARM,   "Tasks",             "Your task list from Slack shows here.",      "./deskos slack" },
    [SRC_HS]      = { IC_SQUARE_KANBAN, CHIP_VIOLET, "Sales pipeline",    "Your HubSpot deals by stage show here.",     "./deskos hubspot" },
    [SRC_PF]      = { IC_CHART_LINE,    CHIP_GOOD,   "Portfolio",         "The value of your holdings shows here.",     "owner/portfolio.txt" },
    [SRC_PCAL]    = { IC_CALENDAR,      CHIP_BLUE,   "Personal calendar", "Your private appointments show here.",       "./deskos personal-calendar" },
    [SRC_NOTHING] = { IC_ACTIVITY,      CHIP_VIOLET, NULL,                "Nothing can be connected to this tile yet.", NULL },
};

static src_t tile_source(int id)
{
    switch (id) {
    case W_MEETING: case W_AGENDA: case W_UPNEXT: return SRC_CAL;
    case W_TASKS: return SRC_TASKS;
    case W_PIPELINE: case W_WON: case W_BIZ: return SRC_HS;
    case W_PORTFOLIO: case W_PFBIG: return SRC_PF;
    case W_PCAL: return SRC_PCAL;
    case W_CLAUDE: case W_BOTS: case W_STATUS: case W_SOCIAL: case W_MISSION: case W_NUMBERS: case W_LINKEDIN: return SRC_NOTHING;
    default: return SRC_NONE;       // clock, weather, markets need no connection
    }
}

// Whether the owner has handed this source its key or link (it may still be waiting for its first answer).
bool dash_source_connected(int src)
{
    char a[8], b[8];
    if (demo_on()) return true;                     // demo mode shows every source as connected
    switch (src) {
    case SRC_CAL:   settings_get_str("cal_url", a, sizeof(a), ""); settings_get_str("g_refresh", b, sizeof(b), ""); return a[0] || b[0];
    case SRC_TASKS: settings_get_str("tk_token", a, sizeof(a), ""); settings_get_str("tk_canvas", b, sizeof(b), ""); return a[0] && b[0];
    case SRC_HS:    settings_get_str("hs_token", a, sizeof(a), ""); return a[0] != 0;
    case SRC_PF:    return data_get()->pf_live;
    case SRC_PCAL:  settings_get_str("cal2_url", a, sizeof(a), ""); return a[0] != 0;
    default:        return false;
    }
}

bool dash_demo(void) { return settings_get_int("demo", OWN_DEMO_DEFAULT) != 0; }

static int s_tile_rows = 2, s_tile_cols = 4;       // the size of the tile being built, in grid cells

static void w_setup(lv_obj_t *c, int id, src_t src)
{
    bool waiting = src != SRC_NOTHING && dash_source_connected(src);
    const char *name = SRC[src].name ? SRC[src].name : tile_name(id);
    char title[64];
    snprintf(title, sizeof(title), waiting ? "%s is connected" : src == SRC_NOTHING ? "%s" : "%s is not set up", name);
    const char *what = waiting ? "Waiting for the first answer. This can take a minute." : SRC[src].what;
    bool small = s_tile_rows < 2, narrow = s_tile_cols < 4;
    lv_obj_set_flex_flow(c, small ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, small ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, 14, 0);
    lv_obj_set_style_pad_row(c, small ? 2 : 8, 0);
    ui_chip(c, SRC[src].icon, SRC[src].tone, small ? 40 : 52);
    lv_obj_t *t = ui_box(c, LV_FLEX_FLOW_COLUMN, small ? 2 : 6);
    if (small) lv_obj_set_flex_grow(t, 1); else lv_obj_set_width(t, lv_pct(100));
    lv_obj_t *h = ui_wrap(t, small || narrow ? &font_bold_20 : &font_bold_24, T_INK, title);
    lv_obj_set_width(h, lv_pct(100));
    if (!small) lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
    if (!small || !narrow) {
        lv_obj_t *w = ui_wrap(t, &font_text_16, T_MUTED, what);
        lv_obj_set_width(w, lv_pct(100));
        if (!small) lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, 0);
    }
    if (!waiting && SRC[src].how) {
        lv_obj_t *row = ui_box(t, LV_FLEX_FLOW_ROW_WRAP, 8);
        lv_obj_set_width(row, lv_pct(100));
        lv_obj_set_flex_align(row, small ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        if (!small) lv_obj_set_style_margin_top(row, 6, 0);
        ui_text(row, &font_mono_13, T_FAINT, "ON YOUR MAC");
        ui_badge(row, SRC[src].how, T_INK, T_PANEL_HI);
    } else if (src == SRC_NOTHING && !small) {
        lv_obj_t *r = ui_text(t, &font_mono_13, T_FAINT, "REMOVE IT WITH A LONG PRESS, EDIT");
        lv_obj_set_width(r, lv_pct(100));
        lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, 0);
    }
}

// A whole page for a source that is not connected: the same message with the steps spelled out.
// NULL when the page has data to show (or sample data is wanted).
lv_obj_t *dash_setup_page(int screen)
{
    static const struct { int screen; src_t src; const char *title, *steps[3]; } P[] = {
        { UI_SCR_CALENDAR, SRC_CAL, "Calendar", {
            "Connect the display to your Mac by USB and run the command below in the tinyDeskOS folder.",
            "It asks for your calendar's private link. The link only allows reading.",
            "The link is handed to the display and kept there. It is not saved on your Mac." } },
        { UI_SCR_TASKS, SRC_TASKS, "Tasks", {
            "Connect the display to your Mac by USB and run the command below in the tinyDeskOS folder.",
            "It asks for a Slack token and the link to the canvas that holds your task list.",
            "Both are handed to the display and kept there. They are not saved on your Mac." } },
        { UI_SCR_PIPELINE, SRC_HS, "Sales pipeline", {
            "Name your pipelines and their stages in owner/config.txt, then install the update.",
            "Connect the display by USB and run the command below. It asks for a read-only HubSpot key.",
            "The key is handed to the display and kept there. It is not saved on your Mac." } },
        { UI_SCR_PORTFOLIO, SRC_PF, "Portfolio", {
            "Copy portfolio.example.txt to the file named below and enter your holdings.",
            "Run ./deskos deploy to send them to the display with the next update.",
            "Share counts stay on the display. Only the ticker symbols are sent out, to fetch prices." } },
        { UI_SCR_STATUS, SRC_NOTHING, "Status", {
            "This page will show whether your own services are up.", "There is nothing to connect it to yet.", "" } },
    };
    const dash_data_t *d = data_get();
    if (dash_demo()) return NULL;
    for (int i = 0; i < (int)(sizeof(P) / sizeof(P[0])); i++) {
        if (P[i].screen != screen) continue;
        bool live = P[i].src == SRC_CAL ? d->cal_live : P[i].src == SRC_TASKS ? d->tasks_live : P[i].src == SRC_HS ? d->hs_live :
                    P[i].src == SRC_PF ? d->pf_live : d->svc_live;
        if (live) return NULL;
        src_t src = P[i].src;
        bool waiting = src != SRC_NOTHING && dash_source_connected(src);
        lv_obj_t *body, *scr = ui_screen_new(P[i].title, waiting ? "Connected, waiting for the first answer" : src == SRC_NOTHING ? "Nothing to connect yet" : "Not set up", &body);
        lv_obj_t *c = ui_card(body);
        lv_obj_set_size(c, lv_pct(100), lv_pct(100));
        lv_obj_set_style_pad_all(c, 40, 0);
        lv_obj_set_style_pad_row(c, 14, 0);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        ui_chip(c, SRC[src].icon, SRC[src].tone, 64);
        char title[64];
        snprintf(title, sizeof(title), waiting ? "%s is connected" : src == SRC_NOTHING ? "%s has no source yet" : "%s is not set up", P[i].title);
        ui_text(c, &font_title_32, T_INK, title);
        if (waiting) {
            ui_wrap(c, &font_text_20, T_MUTED, "The display has what it needs and is asking for the first time. This can take a minute. If nothing arrives, check Settings, Data.");
            return scr;
        }
        for (int k = 0; k < 3 && P[i].steps[k][0]; k++) {
            lv_obj_t *r = ui_box(c, LV_FLEX_FLOW_ROW, 14);
            lv_obj_set_width(r, lv_pct(100));
            if (src != SRC_NOTHING) { char n[4]; snprintf(n, sizeof(n), "%d", k + 1); ui_badge(r, n, T_BRAND, T_BRAND_SOFT); }
            lv_obj_t *w = ui_wrap(r, &font_text_20, k == 2 ? T_MUTED : T_INK, P[i].steps[k]);
            lv_obj_set_flex_grow(w, 1);
        }
        if (SRC[src].how) {
            lv_obj_t *row = ui_box(c, LV_FLEX_FLOW_ROW, 12);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_margin_top(row, 10, 0);
            ui_text(row, &font_mono_16, T_FAINT, "ON YOUR MAC");
            lv_obj_t *b = ui_box(row, LV_FLEX_FLOW_ROW, 0);
            lv_obj_set_style_bg_color(b, T_PANEL_HI, 0);
            lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(b, 10, 0);
            lv_obj_set_style_pad_hor(b, 16, 0);
            lv_obj_set_style_pad_ver(b, 10, 0);
            ui_text(b, &font_mono_16, T_INK, SRC[src].how);
        }
        return scr;
    }
    return NULL;
}

static bool tile_says_not_set_up(int id) { return tile_source(id) != SRC_NONE && !dash_demo() && !tile_updated(id); }

static void build_widget(lv_obj_t *c, int id)
{
    src_t src = tile_source(id);
    if (src != SRC_NONE && !dash_demo() && !tile_updated(id)) { w_setup(c, id, src); return; }
    switch (id) {
    case W_CLOCK: w_clock(c); break;
    case W_MEETING: w_meeting(c); break;
    case W_PIPELINE: w_pipeline(c); break;
    case W_CLAUDE: w_claude(c); break;
    case W_BOTS: w_bots(c); break;
    case W_SOCIAL: w_social(c); break;
    case W_MISSION: w_mission(c); break;
    case W_AGENDA: w_agenda(c); break;
    case W_WEATHER: w_weather(c); break;
    case W_STOCKS: w_stocks(c); break;
    case W_STATUS: w_status(c); break;
    case W_WX2: w_wx2(c); break;
    case W_WON: w_won(c); break;
    case W_PORTFOLIO: w_portfolio(c); break;
    case W_UPNEXT: w_upnext(c); break;
    case W_NUMBERS: w_numbers(c); break;
    case W_TASKS: tasks_tile(c); break;
    case W_BIZ: w_biz(c); break;
    case W_PFBIG: w_pfbig(c); break;
    case W_BACK: w_back(c); break;
    case W_LINKEDIN: w_linkedin(c); break;
    case W_PCAL: w_pcal(c); break;
    }
}

// ---------------------------------------------------------------- edit mode

static void edit_done(lv_event_t *e) { layout_save(); ui_show(UI_SCR_DASH, false); }

static void edit_remove(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    memmove(&s_slots[idx], &s_slots[idx + 1], (s_n - idx - 1) * sizeof(slot_t));
    s_n--;
    layout_save();
    ui_show(UI_SCR_EDIT, false);
}

static void edit_add(lv_event_t *e)
{
    int id = (int)(intptr_t)lv_event_get_user_data(e);
    if (place(id)) { layout_save(); ui_show(UI_SCR_EDIT, false); }
    else ui_notify(NOTE_ALERT, "No room for that widget", "Remove a widget first, then add it again.", UI_SCR_EDIT);
}

static void edit_reset(lv_event_t *e) { layout_default(); layout_save(); ui_show(UI_SCR_EDIT, false); }

static void enter_edit(lv_event_t *e) { ui_show(UI_SCR_EDIT, false); }

static void edit_overlay(lv_obj_t *card, int idx)
{
    lv_obj_set_style_border_color(card, T_BRAND_DEEP, 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_border_opa(card, LV_OPA_70, 0);
    lv_obj_set_style_opa(card, LV_OPA_80, 0);
    lv_obj_t *x = ui_chip(lv_obj_get_parent(card), IC_X, CHIP_WARM, 36);
    lv_obj_add_flag(x, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(x, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_ext_click_area(x, 16);
    lv_obj_add_event_cb(x, edit_remove, LV_EVENT_CLICKED, (void *)(intptr_t)idx);
    lv_obj_align_to(x, card, LV_ALIGN_TOP_RIGHT, 8, -8);
    lv_obj_set_user_data(x, card);
}

static void edit_picker(lv_obj_t *scr)
{
    lv_obj_t *sheet = lv_obj_create(scr);
    lv_obj_remove_style_all(sheet);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_size(sheet, g_ui_w, 232);
    lv_obj_align(sheet, LV_ALIGN_BOTTOM_MID, 0, 24);  // cancel the screen's bottom padding
    lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(sheet, T_BG_2, 0);
    lv_obj_set_style_border_side(sheet, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(sheet, T_LINE, 0);
    lv_obj_set_style_border_width(sheet, 1, 0);
    lv_obj_set_style_pad_all(sheet, 24, 0);
    lv_obj_set_style_pad_row(sheet, 14, 0);
    lv_obj_set_flex_flow(sheet, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_shadow_width(sheet, 60, 0);
    lv_obj_set_style_shadow_color(sheet, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(sheet, LV_OPA_60, 0);

    lv_obj_t *head = ui_box(sheet, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_width(head, lv_pct(100));
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *t = ui_text(head, &font_bold_24, T_INK, "Add a widget");
    lv_obj_set_flex_grow(t, 1);
    lv_obj_t *reset = ui_pill_button(head, "Reset layout", false);
    ui_tappable(reset, edit_reset, NULL);
    lv_obj_t *done = ui_pill_button(head, "Done", true);
    lv_obj_add_flag(done, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(done, edit_done, LV_EVENT_CLICKED, NULL);

    lv_obj_t *row = ui_box(sheet, LV_FLEX_FLOW_ROW, 14);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_scroll_dir(row, LV_DIR_HOR);
    lv_obj_add_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF);
    int shown = 0;
    for (int id = 0; id < W_PFBIG; id++) {            // the personal view's own tiles are not offered
        if (has_widget(id)) continue;
        if (!OWN_SOURCELESS_TILES && tile_source(id) == SRC_NOTHING) continue;
        if (id == W_WX2 && WX_PLACES < 2) continue;                  // no second place to show
        lv_obj_t *c = ui_card(row);
        lv_obj_set_size(c, 260, 120);
        lv_obj_set_style_pad_all(c, 18, 0);
        ui_tappable(c, edit_add, (void *)(intptr_t)id);
        lv_obj_t *h = ui_box(c, LV_FLEX_FLOW_ROW, 10);
        lv_obj_set_flex_align(h, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_chip(h, IC_PLUS, CHIP_VIOLET, 32);
        ui_text(h, &font_bold_20, T_INK, tile_name(id));
        char size[40];
        snprintf(size, sizeof(size), "%s · %dx%d", CATALOG[id].desc, CATALOG[id].w, CATALOG[id].h);
        ui_wrap(c, &font_text_16, T_MUTED, size);
        shown++;
    }
    if (!shown) ui_text(row, &font_text_18, T_MUTED, "Every widget is on your dashboard.");
}

// ---------------------------------------------------------------- dashboard

lv_obj_t *dash_build(bool edit)
{
    layout_load();
    s_clock_lbl = s_clock_day = s_clock_greet = s_meeting_until = s_clock_other = s_clock_hilo = NULL;
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new(NULL, NULL, &body);

    static int32_t cols[COLS + 1], rows[ROWS_PERSONAL + 1];
    int nrows = s_view && !edit ? ROWS_PERSONAL : ROWS;
    for (int i = 0; i < COLS; i++) cols[i] = LV_GRID_FR(1);
    for (int i = 0; i < nrows; i++) rows[i] = LV_GRID_FR(1);
    cols[COLS] = rows[nrows] = LV_GRID_TEMPLATE_LAST;
    lv_obj_t *grid = lv_obj_create(body);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, lv_pct(100), edit ? g_ui_h - UI_BAR_H - 232 - 8 - 12 - 16 : lv_pct(100));
    lv_obj_set_grid_dsc_array(grid, cols, rows);
    lv_obj_set_style_pad_gap(grid, 12, 0);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    if (!edit && !s_view) {
        lv_obj_add_flag(grid, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(grid, enter_edit, LV_EVENT_LONG_PRESSED, NULL);
    }

    bool personal = s_view && !edit;
    const slot_t *sl = personal ? PERSONAL : s_slots;
    int n = personal ? (int)(sizeof(PERSONAL) / sizeof(PERSONAL[0])) : s_n;
    for (int i = 0; i < n; i++) {
        lv_obj_t *c = ui_card(grid);
        lv_obj_set_grid_cell(c, LV_GRID_ALIGN_STRETCH, sl[i].col, sl[i].w,
                             LV_GRID_ALIGN_STRETCH, sl[i].row, sl[i].h);
        if (edit) {
            // compact preview in edit mode: name only
            lv_obj_set_style_pad_all(c, 14, 0);
            ui_wrap(c, &font_bold_20, T_INK, tile_name(sl[i].id));
            if (sl[i].h > 1) ui_wrap(c, &font_text_16, T_MUTED, CATALOG[sl[i].id].desc);
        } else {
            s_tile_rows = sl[i].h; s_tile_cols = sl[i].w;
            build_widget(c, sl[i].id);
            if (sl[i].id != W_BACK && stamp(c, sl[i].id)) {
                // a day without an answer: the figures are history, so they step back (the tag stays readable)
                uint32_t kids = lv_obj_get_child_count(c);
                for (uint32_t k = 0; k + 1 < kids; k++) lv_obj_set_style_opa(lv_obj_get_child(c, k), LV_OPA_40, 0);
            }
            if (!personal) lv_obj_add_event_cb(c, enter_edit, LV_EVENT_LONG_PRESSED, NULL);
            ui_enter(c, 40 * i);
        }
    }
    if (edit) {
        lv_obj_update_layout(grid);
        for (int i = 0; i < s_n; i++) edit_overlay(lv_obj_get_child(grid, i), i);
        edit_picker(scr);
    }
    dash_tick();
    return scr;
}

void dash_tick(void)
{
    if (!s_clock_lbl || !s_clock_day) return;
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    char buf[40];
    strftime(buf, sizeof(buf), "%H:%M", &lt);
    bool new_time = strcmp(lv_label_get_text(s_clock_lbl), buf) != 0;
    lv_label_set_text(s_clock_lbl, buf);
    if (new_time) clock_fit_hilo();                 // a wider or narrower time changes the room beside it
    if (s_clock_sec) { snprintf(buf, sizeof(buf), "%02d s", lt.tm_sec); lv_label_set_text(s_clock_sec, buf); }
    strftime(buf, sizeof(buf), "%A · %b %e", &lt);
    for (char *p = buf; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    lv_label_set_text(s_clock_day, buf);
    if (s_clock_other) { char line[96]; other_place_text(line, sizeof(line)); lv_label_set_text(s_clock_other, line); }
    if (s_meeting_until && data_get()->n_meetings) {
        fmt_until(buf, sizeof(buf), data_get()->meetings[0].start);
        lv_label_set_text(s_meeting_until, buf);
    }
}
