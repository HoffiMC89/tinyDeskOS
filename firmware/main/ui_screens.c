// Detail screens opened from widgets, plus settings and the notification centre.
#include "demo.h"
#include "owner_config.h"
#include "project.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "cp_update.h"
#include "data.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "net.h"
#include "settings.h"
#include "ui_internal.h"
#include "updater.h"
#include "camera.h"
#include "guard.h"

static lv_obj_t *row_box(lv_obj_t *p, int gap)
{
    lv_obj_t *r = ui_box(p, LV_FLEX_FLOW_ROW, gap);
    lv_obj_set_width(r, lv_pct(100));
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return r;
}

static lv_obj_t *scroll_col(lv_obj_t *body)
{
    lv_obj_t *col = ui_box(body, LV_FLEX_FLOW_COLUMN, UI_GAP);
    lv_obj_set_size(col, lv_pct(100), lv_pct(100));
    lv_obj_add_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(col, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
    return col;
}

// ---------------------------------------------------------------- calendar

static struct { int mode; int day; int week; } s_cal;   // mode 0 = day, 1 = five days; offsets from today / this week

static time_t cal_day_start(int offset)                  // local midnight, `offset` days from today
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    t.tm_mday += offset;
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    t.tm_isdst = -1;
    return mktime(&t);
}

static int cal_monday_offset(void)                       // days from today to the Monday shown as "this week"
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    return t.tm_wday == 0 ? 1 : t.tm_wday == 6 ? 2 : 1 - t.tm_wday;   // at the weekend, look at the week ahead
}

// Meetings that start on the day `offset` days from today. Returns the count; *first is the index of the first.
static int cal_on_day(int offset, int *first)
{
    const dash_data_t *d = data_get();
    time_t a = cal_day_start(offset), b = cal_day_start(offset + 1);
    int n = 0;
    for (int i = 0; i < d->n_cal; i++) {
        if (d->cal[i].start < a || d->cal[i].start >= b) continue;
        if (!n++ && first) *first = i;
    }
    return n;
}

// The day the calendar opens on: today, except at a weekend with nothing on, when it is Monday.
static int cal_home_day(void)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    if ((t.tm_wday == 0 || t.tm_wday == 6) && cal_on_day(0, NULL) == 0) return t.tm_wday == 0 ? 1 : 2;
    return 0;
}

static void cal_go(lv_event_t *e)
{
    intptr_t v = (intptr_t)lv_event_get_user_data(e);
    int kind = (int)(v >> 8), arg = (int)(int8_t)(v & 0xFF);
    if (kind == 0) s_cal.mode = arg;                                  // switch view
    else if (kind == 1) { s_cal.mode = 0; s_cal.day = arg; }          // open a day
    else if (kind == 2) {                                             // step back or forward
        if (s_cal.mode == 0) { s_cal.day += arg; if (s_cal.day < -10) s_cal.day = -10; if (s_cal.day > 16) s_cal.day = 16; }
        else { s_cal.week += arg; if (s_cal.week < -1) s_cal.week = -1; if (s_cal.week > 1) s_cal.week = 1; }
    } else { s_cal.day = cal_home_day(); s_cal.week = 0; }            // back to today
    ui_show(UI_SCR_CALENDAR, false);
}
#define CAL_ARG(kind, arg) ((void *)(intptr_t)(((kind) << 8) | ((arg) & 0xFF)))

// Details of one meeting, as a sheet over the calendar. Tap outside it or "Close" to dismiss.
static lv_obj_t *s_cal_sheet;

static void cal_sheet_close(lv_event_t *e) { if (s_cal_sheet) lv_obj_delete(s_cal_sheet); }

static void cal_open_meeting(lv_event_t *e)
{
    const dash_data_t *d = data_get();
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= d->n_cal) return;
    const meeting_t *m = &d->cal[i];
    if (s_cal_sheet) lv_obj_delete(s_cal_sheet);

    lv_obj_t *dim = lv_obj_create(lv_layer_top());
    ui_track(&s_cal_sheet, dim);
    lv_obj_remove_style_all(dim);
    lv_obj_set_size(dim, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(dim, LV_OPA_60, 0);
    lv_obj_set_style_bg_color(dim, lv_color_black(), 0);
    lv_obj_add_flag(dim, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(dim, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(dim, cal_sheet_close, LV_EVENT_CLICKED, NULL);

    lv_obj_t *c = ui_card(dim);
    lv_obj_set_size(c, g_ui_landscape ? 760 : lv_pct(90), LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(c, lv_pct(86), 0);
    lv_obj_center(c);
    lv_obj_set_style_pad_all(c, 28, 0);
    lv_obj_set_style_pad_row(c, 10, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);     // taps on the card do not close it
    lv_obj_remove_flag(c, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_scroll_dir(c, LV_DIR_VER);

    char day[40], hm1[8], hm2[8], when[96];
    struct tm lt;
    time_t st = m->start;
    localtime_r(&st, &lt);
    strftime(day, sizeof(day), "%A, %B %e", &lt);
    fmt_hm(hm1, sizeof(hm1), m->start);
    fmt_hm(hm2, sizeof(hm2), m->start + m->minutes * 60);
    snprintf(when, sizeof(when), "%s · %s – %s · %d min", day, hm1, hm2, m->minutes);
    ui_eyebrow(c, T_BRAND, when);
    lv_obj_t *t = ui_wrap(c, &font_title_32, T_INK, m->title);
    lv_obj_set_width(t, lv_pct(100));
    if (m->where[0]) {
        lv_obj_t *wr = row_box(c, 10);
        ui_text(wr, &font_icon_20, T_MUTED, IC_MAP_PIN);
        lv_obj_t *wl = ui_wrap(wr, &font_text_18, T_INK, m->where);
        lv_obj_set_flex_grow(wl, 1);
    }
    lv_obj_t *pr = row_box(c, 10);
    lv_obj_set_flex_align(pr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    ui_text(pr, &font_icon_20, T_MUTED, IC_USERS);
    lv_obj_t *pl = ui_wrap(pr, &font_text_18, T_INK, m->people[0] ? m->people : m->who);
    lv_obj_set_flex_grow(pl, 1);
    if (m->desc[0]) {
        char text[sizeof(m->desc) + 8];
        snprintf(text, sizeof(text), "%s%s", m->desc, strlen(m->desc) >= sizeof(m->desc) - 2 ? "…" : "");
        lv_obj_t *dl = ui_wrap(c, &font_text_18, T_MUTED, text);
        lv_obj_set_width(dl, lv_pct(100));
        lv_obj_set_style_margin_top(dl, 6, 0);
    }
    lv_obj_t *foot = row_box(c, 10);
    lv_obj_set_style_margin_top(foot, 10, 0);
    lv_obj_set_flex_align(foot, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *ok = ui_pill_button(foot, "Close", true);
    lv_obj_set_style_pad_hor(ok, 36, 0);
    ui_tappable(ok, cal_sheet_close, NULL);
}

static time_t s_cal_refresh_at, s_cal_seen;       // when Refresh was tapped; which calendar download is on screen
static lv_obj_t *s_cal_col;                       // the day's scrolling list
static int s_cal_keep_y = -1, s_cal_mark = -1;    // scroll position to keep; which meeting is marked as next

static void cal_refresh(lv_event_t *e)
{
    net_refresh_one(NET_SRC_CALENDAR);
    s_cal_refresh_at = time(NULL);
    s_cal_keep_y = s_cal_col ? lv_obj_get_scroll_y(s_cal_col) : -1;
    ui_show(UI_SCR_CALENDAR, false);
}

static void cal_toolbar(lv_obj_t *body, const char *label)
{
    lv_obj_t *bar = row_box(body, 10);
    ui_tappable(ui_pill_button(bar, "Day", s_cal.mode == 0), cal_go, CAL_ARG(0, 0));
    ui_tappable(ui_pill_button(bar, "5 days", s_cal.mode == 1), cal_go, CAL_ARG(0, 1));
    lv_obj_t *l = ui_text(bar, &font_bold_24, T_INK, label);
    lv_obj_set_flex_grow(l, 1);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *prev = ui_chip(bar, IC_CHEVRON_LEFT, CHIP_VIOLET, 44);
    ui_tappable(prev, cal_go, CAL_ARG(2, -1));
    ui_tappable(ui_pill_button(bar, "Today", false), cal_go, CAL_ARG(3, 0));
    lv_obj_t *next = ui_chip(bar, IC_CHEVRON_RIGHT, CHIP_VIOLET, 44);
    ui_tappable(next, cal_go, CAL_ARG(2, 1));
    ui_tappable(ui_chip(bar, IC_ROTATE_CW, CHIP_BLUE, 44), cal_refresh, NULL);   // fetch the calendar again now
}

// A block with nobody else invited (Focus time, Lunch, a reminder) is background: it never counts as a clash.
static bool cal_solo(const meeting_t *m) { return !strcmp(m->who, "Just you"); }

// Which other meetings in `c[0..n)` run at the same time as meeting `i`? Returns how many;
// `*with` is the one sharing the most time and `*mins` how long that is.
int ui_meeting_clash(const meeting_t *c, int n, int i, int *with, int *mins)
{
    const meeting_t *m = &c[i];
    int count = 0;
    *with = -1; *mins = 0;
    if (cal_solo(m)) return 0;
    for (int j = 0; j < n; j++) {
        if (j == i || cal_solo(&c[j])) continue;
        time_t a = m->start > c[j].start ? m->start : c[j].start;
        time_t e1 = m->start + m->minutes * 60, e2 = c[j].start + c[j].minutes * 60, b = e1 < e2 ? e1 : e2;
        if (b <= a) continue;
        count++;
        if ((int)((b - a) / 60) > *mins) { *mins = (int)((b - a) / 60); *with = j; }
    }
    return count;
}

// "15 min overlap with <title> +1 more", or "Same time as <title>".
void ui_meeting_clash_text(char *out, size_t len, const meeting_t *m, const meeting_t *o, int mins, int count)
{
    char more[24] = "";
    if (count > 1) snprintf(more, sizeof(more), " +%d more", count - 1);
    if (o->start == m->start && o->minutes == m->minutes) snprintf(out, len, "Same time as %.60s%s", o->title, more);
    else snprintf(out, len, "%d min overlap with %.60s%s", mins, o->title, more);   // minutes first: they survive a cut-off line
}

static int cal_clash(int first, int n, int i, int *with, int *mins)
{
    int k = ui_meeting_clash(data_get()->cal + first, n, i - first, with, mins);
    if (*with >= 0) *with += first;
    return k;
}

static void cal_day_view(lv_obj_t *body)
{
    const dash_data_t *d = data_get();
    time_t day = cal_day_start(s_cal.day), now = time(NULL);
    struct tm lt;
    localtime_r(&day, &lt);
    char label[48];
    strftime(label, sizeof(label), "%A, %B %e", &lt);
    cal_toolbar(body, label);

    lv_obj_t *r = ui_box(body, g_ui_landscape ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN, UI_GAP);
    lv_obj_set_width(r, lv_pct(100));
    lv_obj_set_flex_grow(r, 1);

    lv_obj_t *col = ui_box(r, LV_FLEX_FLOW_COLUMN, 10);
    lv_obj_set_flex_grow(col, 5);
    if (g_ui_landscape) lv_obj_set_height(col, lv_pct(100)); else lv_obj_set_width(col, lv_pct(100));
    lv_obj_add_flag(col, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(col, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_OFF);
    ui_track(&s_cal_col, col);
    lv_obj_t *focus = NULL;
    s_cal_mark = -1;
    int first = 0, n = cal_on_day(s_cal.day, &first);
    bool marked = false;
    if (!n) {
        lv_obj_t *c = ui_card(col);
        lv_obj_set_width(c, lv_pct(100));
        ui_text(c, &font_bold_24, T_INK, "No meetings");
        ui_text(c, &font_text_18, T_MUTED, "Nothing on the calendar for this day.");
    }
    lv_obj_t *pair = NULL;                               // two meetings that start together share a row
    bool pair_open = false;
    for (int i = first; i < first + n; i++) {
        const meeting_t *m = &d->cal[i];
        bool over = m->start + m->minutes * 60 <= now, next = !over && !marked;
        if (next) marked = true;
        int with, mins, with2, mins2, clash = cal_clash(first, n, i, &with, &mins);
        bool half = pair_open;
        if (pair_open) pair_open = false;
        else if (clash && i + 1 < first + n && d->cal[i + 1].start == m->start && cal_clash(first, n, i + 1, &with2, &mins2)) {
            pair = ui_box(col, LV_FLEX_FLOW_ROW, 10);
            lv_obj_set_size(pair, lv_pct(100), LV_SIZE_CONTENT);
            pair_open = half = true;
        }
        lv_obj_t *c = ui_card(half ? pair : col);
        lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
        if (half) { lv_obj_set_width(c, 10); lv_obj_set_flex_grow(c, 1); }
        if (clash && !next) lv_obj_set_style_border_color(c, T_WARN, 0);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(c, 18, 0);
        lv_obj_set_style_pad_ver(c, 14, 0);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        if (next) { lv_obj_set_style_border_color(c, T_BRAND_DEEP, 0); focus = half ? pair : c; s_cal_mark = i; }
        if (over) lv_obj_set_style_text_opa(c, LV_OPA_50, 0);      // dim past meetings (text only: no layer needed)
        char hm1[8], hm2[8];
        fmt_hm(hm1, sizeof(hm1), m->start);
        fmt_hm(hm2, sizeof(hm2), m->start + m->minutes * 60);
        lv_obj_t *t = ui_box(c, LV_FLEX_FLOW_COLUMN, 0);
        lv_obj_set_width(t, 104);                       // wide enough for "20:00" in this font
        ui_text(t, &font_title_32, next ? T_BRAND : T_INK, hm1);
        ui_text(t, &font_mono_13, T_FAINT, hm2);
        lv_obj_t *bar = lv_obj_create(c);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 4, 48);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, clash ? T_WARN : next ? T_BRAND : T_LINE, 0);
        lv_obj_t *info = ui_box(c, LV_FLEX_FLOW_COLUMN, 2);
        lv_obj_set_flex_grow(info, 1);
        lv_obj_t *ti = ui_text(info, &font_bold_20, T_INK, m->title);
        lv_obj_set_size(ti, lv_pct(100), lv_font_get_line_height(&font_bold_20));
        lv_label_set_long_mode(ti, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_t *wh = ui_text(info, &font_text_16, T_MUTED, m->who);
        lv_obj_set_size(wh, lv_pct(100), lv_font_get_line_height(&font_text_16));
        lv_label_set_long_mode(wh, LV_LABEL_LONG_MODE_DOTS);
        if (clash) {                                    // what it runs into, and for how long
            char line[112];
            if (half) snprintf(line, sizeof(line), clash > 1 ? "Double-booked +%d more" : "Double-booked", clash - 1);
            else ui_meeting_clash_text(line, sizeof(line), m, &d->cal[with], mins, clash);
            lv_obj_t *ov = ui_text(info, &font_text_16, T_WARN, line);
            lv_obj_set_size(ov, lv_pct(100), lv_font_get_line_height(&font_text_16));
            lv_label_set_long_mode(ov, LV_LABEL_LONG_MODE_DOTS);
        } else if (m->desc[0]) {                        // the first words of the description
            lv_obj_t *ds = ui_text(info, &font_text_16, T_FAINT, m->desc);
            lv_obj_set_size(ds, lv_pct(100), lv_font_get_line_height(&font_text_16));
            lv_label_set_long_mode(ds, LV_LABEL_LONG_MODE_DOTS);
        }
        ui_tappable(c, cal_open_meeting, (void *)(intptr_t)i);
        if (m->booked_new) ui_badge(c, "NEW", T_BRAND, T_BRAND_SOFT);
        if (clash && !half) ui_badge(c, "OVERLAPS", T_WARN, T_WARN_SOFT);
        if (m->where[0] && !half) {
            char w[20];
            snprintf(w, sizeof(w), "%.18s", m->where);
            ui_badge(c, w, T_MUTED, T_PANEL_HI);
        }
    }

    // Today the list follows the clock: the current or next meeting sits a little above the middle,
    // so the last one or two stay in view above it and the next few below. A position the user has
    // just scrolled to (or another day's) is kept instead.
    lv_obj_update_layout(col);
    if (s_cal_keep_y >= 0) lv_obj_scroll_to_y(col, s_cal_keep_y, LV_ANIM_OFF);
    else if (s_cal.day == 0 && n) {
        if (!focus) focus = lv_obj_get_child(col, -1);          // the day is over: show its end
        int y = lv_obj_get_y(focus) + lv_obj_get_scroll_y(col) + lv_obj_get_height(focus) / 2 - lv_obj_get_height(col) * 2 / 5;
        int max = lv_obj_get_scroll_y(col) + lv_obj_get_scroll_bottom(col);
        lv_obj_scroll_to_y(col, y < 0 ? 0 : y > max ? max : y, LV_ANIM_OFF);
    }
    s_cal_keep_y = -1;

    // Looking ahead: the next four days at a glance.
    lv_obj_t *ahead = ui_card(r);
    lv_obj_set_flex_grow(ahead, 3);
    if (g_ui_landscape) lv_obj_set_height(ahead, lv_pct(100)); else lv_obj_set_width(ahead, lv_pct(100));
    lv_obj_set_style_pad_row(ahead, 10, 0);
    ui_eyebrow(ahead, T_FAINT, "Coming up");
    for (int k = 1, shown = 0; shown < 4 && k < 9; k++) {
        time_t t0 = cal_day_start(s_cal.day + k);
        struct tm dt;
        localtime_r(&t0, &dt);
        if (dt.tm_wday == 0 || dt.tm_wday == 6) continue;
        shown++;
        int f = 0, cnt = cal_on_day(s_cal.day + k, &f);
        char dl[24], line[96], hm[8];
        strftime(dl, sizeof(dl), "%a %e", &dt);
        lv_obj_t *row = ui_box(ahead, LV_FLEX_FLOW_COLUMN, 2);
        lv_obj_set_width(row, lv_pct(100));
        lv_obj_t *head = row_box(row, 8);
        lv_obj_t *dn = ui_text(head, &font_bold_20, T_INK, dl);
        lv_obj_set_flex_grow(dn, 1);
        snprintf(line, sizeof(line), cnt == 1 ? "1 meeting" : "%d meetings", cnt);
        ui_text(head, &font_mono_13, cnt ? T_BRAND : T_FAINT, cnt ? line : "free");
        if (cnt) {
            fmt_hm(hm, sizeof(hm), d->cal[f].start);
            snprintf(line, sizeof(line), "%s  %.60s", hm, d->cal[f].title);
            lv_obj_t *fl = ui_text(row, &font_text_16, T_MUTED, line);
            lv_obj_set_size(fl, lv_pct(100), lv_font_get_line_height(&font_text_16));
            lv_label_set_long_mode(fl, LV_LABEL_LONG_MODE_DOTS);
        }
        ui_tappable(row, cal_go, CAL_ARG(1, s_cal.day + k));
    }
}

static void cal_week_view(lv_obj_t *body)
{
    const dash_data_t *d = data_get();
    int mon = cal_monday_offset() + s_cal.week * 7;
    time_t a = cal_day_start(mon), b = cal_day_start(mon + 4), now = time(NULL);
    struct tm ta, tb;
    localtime_r(&a, &ta); localtime_r(&b, &tb);
    char l1[24], l2[24], label[96];
    strftime(l1, sizeof(l1), "%b %e", &ta);
    strftime(l2, sizeof(l2), ta.tm_mon == tb.tm_mon ? "%e" : "%b %e", &tb);
    snprintf(label, sizeof(label), "%s – %s · %s", l1, l2[0] == ' ' ? l2 + 1 : l2, s_cal.week < 0 ? "last week" : s_cal.week > 0 ? "next week" : "this week");
    cal_toolbar(body, label);

    lv_obj_t *r = ui_box(body, LV_FLEX_FLOW_ROW, 10);
    lv_obj_set_width(r, lv_pct(100));
    lv_obj_set_flex_grow(r, 1);
    for (int k = 0; k < 5; k++) {
        time_t t0 = cal_day_start(mon + k);
        struct tm dt;
        localtime_r(&t0, &dt);
        bool today = mon + k == 0;
        lv_obj_t *c = ui_card(r);
        lv_obj_set_flex_grow(c, 1);
        lv_obj_set_height(c, lv_pct(100));
        lv_obj_set_style_pad_all(c, 12, 0);
        lv_obj_set_style_pad_row(c, 8, 0);
        if (today) { lv_obj_set_style_bg_color(c, T_HERO, 0); lv_obj_set_style_border_color(c, T_HERO_LINE, 0); }
        lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(c, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_OFF);
        char dn[8], dd[16];
        strftime(dn, sizeof(dn), "%a", &dt);
        snprintf(dd, sizeof(dd), "%d", dt.tm_mday);
        lv_obj_t *head = row_box(c, 8);
        ui_tappable(head, cal_go, CAL_ARG(1, mon + k));             // the day's heading opens the day view
        ui_eyebrow(head, today ? T_BRAND : T_FAINT, dn);
        ui_text(head, &font_bold_24, today ? T_BRAND : T_INK, dd);
        int first = 0, n = cal_on_day(mon + k, &first);
        if (!n) ui_text(c, &font_text_16, T_FAINT, "Free");
        for (int i = first; i < first + n; i++) {
            const meeting_t *m = &d->cal[i];
            bool over = m->start + m->minutes * 60 <= now;
            lv_obj_t *e = ui_box(c, LV_FLEX_FLOW_COLUMN, 0);
            lv_obj_set_width(e, lv_pct(100));
            lv_obj_set_style_pad_left(e, 8, 0);
            lv_obj_set_style_border_side(e, LV_BORDER_SIDE_LEFT, 0);
            lv_obj_set_style_border_width(e, 3, 0);
            lv_obj_set_style_border_color(e, over ? T_LINE : T_BRAND, 0);
            if (over) lv_obj_set_style_text_opa(e, LV_OPA_50, 0);
            ui_tappable(e, cal_open_meeting, (void *)(intptr_t)i);
            char hm[8];
            fmt_hm(hm, sizeof(hm), m->start);
            ui_text(e, &font_mono_13, over ? T_FAINT : T_BRAND, hm);
            lv_obj_t *ti = ui_text(e, &font_text_16, T_INK, m->title);
            lv_obj_set_size(ti, lv_pct(100), lv_font_get_line_height(&font_text_16) * 2);
            lv_label_set_long_mode(ti, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_t *wh = ui_text(e, &font_mono_13, T_FAINT, m->who);
            lv_obj_set_size(wh, lv_pct(100), lv_font_get_line_height(&font_mono_13));
            lv_label_set_long_mode(wh, LV_LABEL_LONG_MODE_DOTS);
        }
    }
}

lv_obj_t *calendar_build(void)
{
    lv_obj_t *body;
    char sub[64], upd[24];
    fmt_updated(upd, sizeof(upd), data_get()->cal_live ? data_get()->t_cal : 0);
    bool busy = s_cal_refresh_at && data_get()->t_cal < s_cal_refresh_at && time(NULL) - s_cal_refresh_at < 30;
    snprintf(sub, sizeof(sub), "%s · %s", data_get()->cal_live ? "Your calendar, read-only" : "Calendar", busy ? "refreshing…" : upd);
    s_cal_seen = data_get()->t_cal;
    lv_obj_t *scr = ui_screen_new("Calendar", sub, &body);
    if (!g_ui_no_enter) { s_cal.day = cal_home_day(); s_cal.week = 0; }   // opened afresh (not a tap inside it)
    if (s_cal.mode == 0) cal_day_view(body); else cal_week_view(body);
    return scr;
}

// Once a second while the calendar is open: redraw when a new download arrived, when a refresh
// gave up, or when the next meeting changed, so the day view keeps following the clock.
void calendar_tick(void)
{
    time_t now = time(NULL);
    bool fresh = data_get()->t_cal != s_cal_seen;
    bool gave_up = s_cal_refresh_at && now - s_cal_refresh_at >= 30;
    bool moved = false;
    if (s_cal.mode == 0 && s_cal.day == 0) {
        int first = 0, n = cal_on_day(0, &first), mark = -1;
        for (int i = first; i < first + n && mark < 0; i++)
            if (data_get()->cal[i].start + data_get()->cal[i].minutes * 60 > now) mark = i;
        moved = mark != s_cal_mark;
    }
    if (!fresh && !gave_up && !moved) return;
    if (fresh || gave_up) s_cal_refresh_at = 0;
    // Keep the place if this is another day or the user has just been scrolling.
    bool touching = lv_display_get_inactive_time(NULL) < 20000;
    s_cal_keep_y = s_cal_col && (s_cal.day != 0 || touching) ? lv_obj_get_scroll_y(s_cal_col) : -1;
    ui_show(UI_SCR_CALENDAR, false);
}

// Lets the preview tool show a particular calendar view.
void preview_calendar(int mode, int day, int week) { s_cal.mode = mode; s_cal.day = day; s_cal.week = week; }
void preview_meeting(int offset_day)
{
    int first = 0;
    if (cal_on_day(offset_day, &first) < 2) return;
    lv_obj_t *probe = lv_obj_create(lv_layer_top());
    lv_obj_add_event_cb(probe, cal_open_meeting, LV_EVENT_CLICKED, (void *)(intptr_t)(first + 1));
    lv_obj_send_event(probe, LV_EVENT_CLICKED, NULL);
    lv_obj_delete(probe);
}

// ---------------------------------------------------------------- pipeline

static void pipe_pick(lv_event_t *e)
{
    settings_set_int("hs_pipe", (int)(intptr_t)lv_event_get_user_data(e));   // the dashboard tile follows
    ui_show(UI_SCR_PIPELINE, false);
}

lv_obj_t *pipeline_build(void)
{
    const dash_data_t *d = data_get();
    const pipe_t *p = data_pipe();
    lv_obj_t *body;
    char upd[24], sub[64];
    fmt_updated(upd, sizeof(upd), d->hs_live ? d->t_hs : 0);
    snprintf(sub, sizeof(sub), "%s · %s", d->hs_live ? "HubSpot, read-only" : "HubSpot", upd);
    lv_obj_t *scr = ui_screen_new("Sales pipeline", sub, &body);

    lv_obj_t *hero = row_box(body, 16);
    lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    char money[16], txt[48];
    fmt_money(money, sizeof(money), p->total);
    ui_text(hero, &font_num_56, T_INK, money);
    snprintf(txt, sizeof(txt), "%d NEW · 7 DAYS", p->new_7d);
    lv_obj_t *b = ui_badge(hero, txt, p->new_7d ? T_GOOD : T_MUTED, p->new_7d ? T_GOOD_SOFT : T_PANEL_HI);
    lv_obj_set_style_margin_bottom(b, 12, 0);
    snprintf(txt, sizeof(txt), "open pipeline · %d deal%s", p->n_open, p->n_open == 1 ? "" : "s");
    lv_obj_t *cap = ui_text(hero, &font_text_16, T_FAINT, txt);
    lv_obj_set_style_margin_bottom(cap, 14, 0);
    lv_obj_t *gap = lv_obj_create(hero);            // pushes the pipeline switch to the right
    lv_obj_remove_style_all(gap);
    lv_obj_set_height(gap, 1);
    lv_obj_set_flex_grow(gap, 1);
    for (int i = 0; i < PIPES && PIPES > 1; i++) {      // nothing to switch between with one pipeline
        lv_obj_t *pill = ui_pill_button(hero, d->pipes[i].name, i == data_pipe_index());
        lv_obj_set_style_margin_bottom(pill, 8, 0);
        ui_tappable(pill, pipe_pick, (void *)(intptr_t)i);
    }

    // one column per stage, deals as cards inside it
    lv_obj_t *board = ui_box(body, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_width(board, lv_pct(100));
    lv_obj_set_flex_grow(board, 1);
    for (int i = 0; i < p->n_stages; i++) {
        bool won = i == p->n_stages - 1;
        lv_obj_t *colm = ui_card(board);
        lv_obj_set_height(colm, lv_pct(100));
        lv_obj_set_flex_grow(colm, 1);
        lv_obj_set_style_pad_all(colm, 14, 0);
        lv_obj_set_style_pad_row(colm, 8, 0);
        lv_obj_set_style_bg_color(colm, T_BG_2, 0);
        lv_obj_add_flag(colm, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(colm, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(colm, LV_SCROLLBAR_MODE_OFF);

        lv_obj_t *top = lv_obj_create(colm);       // stage colour bar
        lv_obj_remove_style_all(top);
        lv_obj_set_size(top, 36, 4);
        lv_obj_set_style_radius(top, 2, 0);
        lv_obj_set_style_bg_opa(top, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(top, won ? T_GOOD : T_BRAND, 0);
        ui_eyebrow(colm, won ? T_GOOD : T_MUTED, p->stages[i].name);
        fmt_money(money, sizeof(money), p->stages[i].value);
        ui_text(colm, &font_num_40, T_INK, money);
        snprintf(txt, sizeof(txt), "%d deal%s", p->stages[i].count, p->stages[i].count == 1 ? "" : "s");
        lv_obj_set_style_margin_bottom(ui_text(colm, &font_text_16, T_FAINT, txt), 6, 0);

        int shown = 0;
        for (int k = 0; k < p->n_deals; k++) {
            const deal_t *dl = &p->deals[k];
            if (dl->stage_i != i) continue;
            shown++;
            lv_obj_t *c = ui_card(colm);
            lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_set_style_radius(c, 16, 0);
            lv_obj_set_style_pad_all(c, 14, 0);
            lv_obj_set_style_pad_row(c, 6, 0);
            if (dl->is_new) lv_obj_set_style_border_color(c, T_WARM, 0);
            lv_obj_t *nm = ui_wrap(c, &font_text_18, T_INK, dl->name);
            lv_label_set_long_mode(nm, LV_LABEL_LONG_WRAP);
            lv_obj_t *r = row_box(c, 8);
            if (dl->amount) fmt_money(money, sizeof(money), dl->amount);
            lv_obj_set_flex_grow(ui_text(r, &font_mono_16, dl->amount ? T_BRAND : T_FAINT, dl->amount ? money : "no amount"), 1);
            if (dl->is_new) ui_badge(r, "NEW", T_WARM, T_WARM_SOFT);
        }
        if (p->stages[i].count > shown) {
            snprintf(txt, sizeof(txt), "+%d more", p->stages[i].count - shown);
            lv_obj_set_style_margin_left(ui_text(colm, &font_text_16, T_FAINT, txt), 14, 0);
        }
        ui_enter(colm, 40 * i);
    }
    return scr;
}

// ---------------------------------------------------------------- weather

static int s_place;

void ui_weather_place(int place) { s_place = place >= 0 && place < WX_PLACES ? place : 0; }

static void tab_cb(lv_event_t *e)
{
    int v = (int)(intptr_t)lv_event_get_user_data(e);
    if (v >= 0) { s_place = v; ui_show(UI_SCR_WEATHER, false); }
    else ui_show(v == -1 ? UI_SCR_WXMAP : UI_SCR_WEATHER, false);
}

// Place tabs plus the Forecast / Rain map switch, shared by both weather screens.
static void weather_tabs(lv_obj_t *body, bool on_map)
{
    lv_obj_t *row = row_box(body, 8);
    for (int p = 0; p < WX_PLACES; p++) {
        lv_obj_t *b = ui_pill_button(row, data_get()->wx[p].place, false);
        lv_obj_set_style_pad_ver(b, 10, 0);
        if (p == s_place) {
            lv_obj_set_style_bg_color(b, T_BRAND_SOFT, 0);
            lv_obj_set_style_border_color(b, T_BRAND_DEEP, 0);
        }
        if (on_map) { lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(b, tab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)p); lv_obj_add_event_cb(b, tab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1); }
        else ui_tappable(b, tab_cb, (void *)(intptr_t)p);
    }
    lv_obj_t *grow = ui_box(row, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(grow, 1);
    const char *names[] = { "Forecast", "Rain map" };
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = ui_pill_button(row, names[i], false);
        lv_obj_set_style_pad_ver(b, 10, 0);
        if ((i == 1) == on_map) {
            lv_obj_set_style_bg_color(b, T_BRAND_SOFT, 0);
            lv_obj_set_style_border_color(b, T_BRAND_DEEP, 0);
        }
        ui_tappable(b, tab_cb, (void *)(intptr_t)(i == 1 ? -1 : -2));
    }
}

static void place_subtitle(char *out, int len, const weather_t *w)
{
    char hm[8];
    fmt_place_time(hm, sizeof(hm), w);
    char upd[24];
    fmt_updated(upd, sizeof(upd), w->live ? data_get()->t_wx : 0);
    snprintf(out, len, "%s local time · %s%s", hm, w->live ? "Open-Meteo · " : "", upd);
}

lv_obj_t *weather_build(void)
{
    const weather_t *w = &data_get()->wx[s_place];
    bool night = !w->is_day;
    lv_obj_t *body;
    char t[96], hm[8];
    place_subtitle(t, sizeof(t), w);
    lv_obj_t *scr = ui_screen_new("Weather", t, &body);
    weather_tabs(body, false);

    lv_obj_t *top = ui_box(body, LV_FLEX_FLOW_ROW, UI_GAP);
    lv_obj_set_size(top, lv_pct(100), 270);

    lv_obj_t *now = ui_card(top);
    lv_obj_set_size(now, lv_pct(46), lv_pct(100));
    lv_obj_set_style_bg_color(now, T_HERO, 0);
    lv_obj_set_style_border_color(now, T_HERO_LINE, 0);
    lv_obj_set_style_pad_row(now, 4, 0);
    ui_eyebrow(now, T_BRAND, w->place);
    lv_obj_t *r = row_box(now, 20);
    ui_text(r, &font_icon_64, ui_wx_color(w->cond, night), ui_wx_icon(w->cond, night));
    snprintf(t, sizeof(t), "%d°", w->temp);
    ui_text(r, &font_clock_120, T_INK, t);
    ui_temp_units(r, w, w->temp, true);
    ui_text(now, &font_title_32, T_INK, wx_name(w->cond));
    snprintf(t, sizeof(t), "Feels like %d° / %d° · High %d° / %d° · Low %d° / %d°", w->feels, wx_other_temp(w, w->feels),
             w->hi, wx_other_temp(w, w->hi), w->lo, wx_other_temp(w, w->lo));
    ui_text(now, &font_text_18, T_MUTED, t);

    lv_obj_t *side = ui_box(top, LV_FLEX_FLOW_COLUMN, UI_GAP);
    lv_obj_set_height(side, lv_pct(100));
    lv_obj_set_flex_grow(side, 1);
    lv_obj_t *next = ui_card(side);
    lv_obj_set_width(next, lv_pct(100));
    lv_obj_set_flex_grow(next, 1);
    if (w->next_alert) lv_obj_set_style_border_color(next, T_BLUE, 0);
    ui_card_header(next, IC_UMBRELLA, CHIP_BLUE, "Coming up", NULL);
    ui_text(next, &font_title_40, w->next_alert ? T_BLUE_FG : T_INK, w->next);
    int peak = 0;
    for (int i = 1; i < 8; i++) if (w->hours[i].precip_pct > w->hours[peak].precip_pct) peak = i;
    fmt_hm(hm, sizeof(hm), w->hours[peak].at + w->utc_offset - data_get()->wx[0].utc_offset);
    if (w->hours[peak].precip_pct >= 20) snprintf(t, sizeof(t), "Rain chance peaks at %d%% around %s.", w->hours[peak].precip_pct, hm);
    else snprintf(t, sizeof(t), "Rain chance stays under 20%% for the next 8 hours.");
    ui_text(next, &font_text_18, T_MUTED, t);

    lv_obj_t *facts = ui_box(side, LV_FLEX_FLOW_ROW, UI_GAP);
    lv_obj_set_width(facts, lv_pct(100));
    const char *ficon[] = { IC_WIND, IC_DROPLETS, IC_SUNRISE, IC_SUNSET };
    const char *fname[] = { "Wind", "Humidity", "Sunrise", "Sunset" };
    int shift = w->utc_offset - data_get()->wx[0].utc_offset;   // show the place's own clock
    for (int i = 0; i < 4; i++) {
        lv_obj_t *c = ui_card(facts);
        lv_obj_set_flex_grow(c, 1);
        lv_obj_set_height(c, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_all(c, 14, 0);
        lv_obj_set_style_pad_row(c, 4, 0);
        lv_obj_t *hr = row_box(c, 8);
        ui_text(hr, &font_icon_20, T_MUTED, ficon[i]);
        ui_eyebrow(hr, T_MUTED, fname[i]);
        if (i == 0) snprintf(t, sizeof(t), "%d %s", w->wind, w->unit == 'F' ? "mph" : "km/h");
        else if (i == 1) snprintf(t, sizeof(t), "%d%%", w->humidity);
        else fmt_hm(t, sizeof(t), (i == 2 ? w->sunrise : w->sunset) + shift);
        ui_text(c, &font_bold_24, T_INK, t);
    }

    lv_obj_t *hours = ui_card(body);
    lv_obj_set_width(hours, lv_pct(100));
    lv_obj_set_flex_grow(hours, 1);
    ui_eyebrow(hours, T_MUTED, "Next 8 hours");
    lv_obj_t *hr = ui_box(hours, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_width(hr, lv_pct(100));
    lv_obj_set_flex_grow(hr, 1);
    for (int i = 0; i < 8; i++) {
        const wx_hour_t *x = &w->hours[i];
        lv_obj_t *c = ui_box(hr, LV_FLEX_FLOW_COLUMN, 4);
        lv_obj_set_flex_grow(c, 1);
        lv_obj_set_height(c, lv_pct(100));
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        if (i == 0) snprintf(hm, sizeof(hm), "Now"); else fmt_hm(hm, sizeof(hm), x->at + shift);
        ui_text(c, &font_mono_13, i == 0 ? T_BRAND : T_FAINT, hm);
        bool n = x->at < w->sunrise || x->at >= w->sunset;
        ui_text(c, &font_icon_32, ui_wx_color(x->cond, n), ui_wx_icon(x->cond, n));
        snprintf(t, sizeof(t), "%d°", x->temp);
        ui_text(c, &font_num_40, T_INK, t);
        snprintf(t, sizeof(t), "%d°%c", wx_other_temp(w, x->temp), wx_other_unit(w));
        ui_text(c, &font_text_16, T_MUTED, t);
        snprintf(t, sizeof(t), "%d%%", x->precip_pct);
        lv_obj_t *p = row_box(c, 4);
        lv_obj_set_width(p, LV_SIZE_CONTENT);
        ui_text(p, &font_icon_20, x->precip_pct >= 50 ? T_BLUE_FG : T_FAINT, IC_DROPLETS);
        ui_text(p, &font_text_16, x->precip_pct >= 50 ? T_BLUE_FG : T_FAINT, t);
    }
    return scr;
}

// ---------------------------------------------------------------- rain map

// A quiet animated map: coast, borders and lakes as thin outlines, rain as soft dots on a grid
// that step through the next three hours. One frame every 1.2 s, no motion otherwise.
static struct {
    lv_obj_t *dots[RADAR_ROWS][RADAR_COLS];
    lv_obj_t *ticks[RADAR_FRAMES];
    lv_obj_t *when;
    lv_timer_t *timer;
    int frame, place;
} s_map;

static void map_frame(lv_timer_t *tm)
{
    const weather_t *w = &data_get()->wx[s_map.place];
    int f = s_map.frame;
    static const uint8_t size[5] = { 0, 14, 24, 36, 50 };
    for (int r = 0; r < RADAR_ROWS; r++)
        for (int c = 0; c < RADAR_COLS; c++) {
            lv_obj_t *d = s_map.dots[r][c];
            int lvl = w->radar[f][r][c];
            if (!lvl) { lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN); continue; }
            lv_obj_remove_flag(d, LV_OBJ_FLAG_HIDDEN);
            int sz = size[lvl];
            lv_obj_set_size(d, sz, sz);
            lv_obj_set_pos(d, (int)((c + 0.5f) * MAP_PX_W / RADAR_COLS) - sz / 2, (int)((r + 0.5f) * MAP_PX_H / RADAR_ROWS) - sz / 2);
            lv_obj_set_style_bg_color(d, lvl >= 4 ? T_WARM : lvl == 3 ? T_BRAND_DEEP : T_BLUE, 0);
            lv_obj_set_style_bg_opa(d, lvl == 1 ? LV_OPA_40 : LV_OPA_60, 0);
        }
    for (int i = 0; i < RADAR_FRAMES; i++) {
        lv_obj_set_style_bg_color(s_map.ticks[i], i == f ? T_BRAND : i < f ? T_FAINT : T_LINE, 0);
        lv_obj_set_width(s_map.ticks[i], i == f ? 28 : 12);
    }
    if (f == 0) lv_label_set_text(s_map.when, "Now");
    else if (f * 15 < 60) lv_label_set_text_fmt(s_map.when, "+%d min", f * 15);
    else lv_label_set_text_fmt(s_map.when, "+%d h %02d", f * 15 / 60, f * 15 % 60);
    s_map.frame = (f + 1) % RADAR_FRAMES;
}

// Each map owns its timer: the previous screen is deleted after the new one is built.
static void map_deleted(lv_event_t *e) { lv_timer_delete(lv_event_get_user_data(e)); }

lv_obj_t *wxmap_build(void)
{
    const weather_t *w = &data_get()->wx[s_place];
    lv_obj_t *body;
    char t[96];
    place_subtitle(t, sizeof(t), w);
    lv_obj_t *scr = ui_screen_new("Rain map", t, &body);
    weather_tabs(body, true);

    lv_obj_t *row = ui_box(body, LV_FLEX_FLOW_ROW, UI_GAP);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_flex_grow(row, 1);

    lv_obj_t *card = ui_card(row);
    lv_obj_set_size(card, MAP_PX_W + 32, lv_pct(100));
    lv_obj_set_style_pad_all(card, 16, 0);
    lv_obj_set_style_pad_row(card, 14, 0);

    lv_obj_t *map = lv_obj_create(card);
    lv_obj_remove_style_all(map);
    lv_obj_set_size(map, MAP_PX_W, MAP_PX_H);
    lv_obj_set_style_radius(map, 16, 0);
    lv_obj_set_style_clip_corner(map, true, 0);
    lv_obj_set_style_bg_opa(map, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(map, T_BG_2, 0);
    lv_obj_remove_flag(map, LV_OBJ_FLAG_SCROLLABLE);

    for (int km = 50; km <= 150; km += 50) {       // distance rings
        int d = km * 2 * MAP_PX_W / (2 * MAP_HALF_W_KM);
        lv_obj_t *ring = lv_obj_create(map);
        lv_obj_remove_style_all(ring);
        lv_obj_set_size(ring, d, d);
        lv_obj_center(ring);
        lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(ring, T_HAIR, 0);
        lv_obj_set_style_border_width(ring, 1, 0);
        if (km < 150) {
            lv_obj_t *l = ui_text(map, &font_mono_13, T_FAINT, km == 50 ? "50 km" : "100 km");
            lv_obj_align(l, LV_ALIGN_CENTER, 0, -d / 2 + 10);
        }
    }
    for (int i = 0; i < MAP_LINE_N[s_place] && !demo_on(); i++) {      // the outline would give the real place away
        const map_line_t *ml = &MAP_LINES[s_place][i];
        lv_obj_t *ln = lv_line_create(map);
        lv_line_set_points(ln, ml->pts, ml->n);
        lv_obj_set_style_line_width(ln, ml->kind == 1 ? 1 : 2, 0);
        lv_obj_set_style_line_color(ln, ml->kind == 0 ? T_MUTED : ml->kind == 1 ? T_LINE : T_BLUE, 0);
        lv_obj_set_style_line_opa(ln, ml->kind == 2 ? LV_OPA_50 : LV_OPA_COVER, 0);
        lv_obj_set_style_line_rounded(ln, true, 0);
    }
    for (int r = 0; r < RADAR_ROWS; r++)
        for (int c = 0; c < RADAR_COLS; c++) {
            lv_obj_t *d = lv_obj_create(map);
            lv_obj_remove_style_all(d);
            lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
            lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
            s_map.dots[r][c] = d;
        }
    lv_obj_t *pin = ui_dot(map, T_WARM, 12);
    lv_obj_center(pin);
    lv_obj_t *pl = ui_text(map, &font_bold_20, T_INK, w->place);
    lv_obj_align(pl, LV_ALIGN_CENTER, 0, 24);

    lv_obj_t *tl = row_box(card, 6);
    s_map.when = ui_text(tl, &font_mono_16, T_INK, "Now");
    lv_obj_set_width(s_map.when, 96);
    for (int i = 0; i < RADAR_FRAMES; i++) {
        lv_obj_t *k = lv_obj_create(tl);
        lv_obj_remove_style_all(k);
        lv_obj_set_size(k, 12, 6);
        lv_obj_set_style_radius(k, 3, 0);
        lv_obj_set_style_bg_opa(k, LV_OPA_COVER, 0);
        s_map.ticks[i] = k;
    }
    lv_obj_t *grow = ui_box(tl, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(grow, 1);
    ui_text(tl, &font_text_16, T_FAINT, "next 3 hours · 15-minute steps");

    if (!w->radar_any) {
        lv_obj_t *none = ui_badge(map, "NO RAIN WITHIN 160 KM FOR THE NEXT 3 HOURS", T_MUTED, T_PANEL);
        lv_obj_align(none, LV_ALIGN_BOTTOM_MID, 0, -16);
    }

    lv_obj_t *side = ui_box(row, LV_FLEX_FLOW_COLUMN, UI_GAP);
    lv_obj_set_height(side, lv_pct(100));
    lv_obj_set_flex_grow(side, 1);

    lv_obj_t *now = ui_card(side);
    lv_obj_set_size(now, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(now, T_HERO, 0);
    lv_obj_set_style_border_color(now, T_HERO_LINE, 0);
    ui_eyebrow(now, T_BRAND, w->place);
    lv_obj_t *nr = row_box(now, 14);
    ui_text(nr, &font_icon_64, ui_wx_color(w->cond, !w->is_day), ui_wx_icon(w->cond, !w->is_day));
    snprintf(t, sizeof(t), "%d°", w->temp);
    ui_text(nr, &font_num_56, T_INK, t);
    ui_temp_units(nr, w, w->temp, false);
    ui_text(now, &font_text_18, T_MUTED, wx_name(w->cond));

    lv_obj_t *next = ui_card(side);
    lv_obj_set_size(next, lv_pct(100), LV_SIZE_CONTENT);
    if (w->next_alert) lv_obj_set_style_border_color(next, T_BLUE, 0);
    ui_card_header(next, IC_UMBRELLA, CHIP_BLUE, "Coming up", NULL);
    lv_obj_t *nx = ui_wrap(next, &font_title_32, w->next_alert ? T_BLUE_FG : T_INK, w->next);
    lv_label_set_long_mode(nx, LV_LABEL_LONG_WRAP);

    lv_obj_set_flex_grow(next, 1);
    lv_obj_t *lg = row_box(card, 10);
    lv_obj_set_style_margin_top(lg, 6, 0);
    lv_obj_set_style_margin_right(ui_eyebrow(lg, T_MUTED, "Intensity"), 8, 0);
    const char *ln[] = { "Light", "Moderate", "Heavy", "Very heavy" };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *d = lv_obj_create(lg);
        lv_obj_remove_style_all(d);
        int sz = 10 + i * 5;
        lv_obj_set_size(d, sz, sz);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, i == 0 ? LV_OPA_40 : LV_OPA_60, 0);
        lv_obj_set_style_bg_color(d, i == 3 ? T_WARM : i == 2 ? T_BRAND_DEEP : T_BLUE, 0);
        lv_obj_set_style_margin_right(ui_text(lg, &font_text_16, T_MUTED, ln[i]), 14, 0);
    }

    s_map.frame = 0;
    s_map.place = s_place;
    map_frame(NULL);
    if (w->radar_any) {
        s_map.timer = lv_timer_create(map_frame, 1200, NULL);
        lv_obj_add_event_cb(map, map_deleted, LV_EVENT_DELETE, s_map.timer);
    }
    return scr;
}

// ---------------------------------------------------------------- markets

lv_obj_t *stocks_build(void)
{
    const dash_data_t *d = data_get();
    lv_obj_t *body;
    char msub[64], mupd[24];
    fmt_updated(mupd, sizeof(mupd), d->t_mkt);
    snprintf(msub, sizeof(msub), "%s · %s", d->market_open ? d->market_note : "Market closed", mupd);
    lv_obj_t *scr = ui_screen_new("Markets", msub, &body);
    lv_obj_t *grid = ui_box(body, LV_FLEX_FLOW_ROW_WRAP, UI_GAP);
    lv_obj_set_size(grid, lv_pct(100), lv_pct(100));
    for (int i = 0; i < d->n_quotes; i++) {
        const quote_t *q = &d->quotes[i];
        bool up = q->change_bp >= 0;
        lv_obj_t *c = ui_card(grid);
        lv_obj_set_size(c, (g_ui_w - 48 - 2 * UI_GAP) / 3, 300);
        lv_obj_t *h = row_box(c, 10);
        lv_obj_t *nm = ui_box(h, LV_FLEX_FLOW_COLUMN, 2);
        lv_obj_set_flex_grow(nm, 1);
        ui_text(nm, &font_bold_24, T_INK, q->sym);
        ui_text(nm, &font_text_16, T_MUTED, q->name);
        char t[24];
        fmt_change(t, sizeof(t), q->change_bp);
        ui_badge(h, t, up ? T_GOOD : T_BAD, up ? T_GOOD_SOFT : T_BAD_SOFT);
        fmt_price(t, sizeof(t), q);
        lv_obj_set_style_margin_top(ui_text(c, &font_num_40, T_INK, t), 8, 0);
        lv_obj_t *sp = ui_box(c, LV_FLEX_FLOW_ROW, 0);
        lv_obj_set_flex_grow(sp, 1);
        ui_sparkline(c, q->series, 14, up ? T_GOOD : T_BAD, (g_ui_w - 48 - 2 * UI_GAP) / 3 - 46, 90);
        ui_enter(c, 40 * i);
    }
    return scr;
}

// ---------------------------------------------------------------- portfolio

lv_obj_t *portfolio_build(void)
{
    const dash_data_t *d = data_get();
    lv_obj_t *body;
    char sub[64], uhm[8];
    fmt_hm(uhm, sizeof(uhm), d->pf_t1);
    snprintf(sub, sizeof(sub), d->pf_live ? "Last 7 days · updated %s · Yahoo Finance" : "Sample holdings · last 7 days", uhm);
    lv_obj_t *scr = ui_screen_new("Portfolio", sub, &body);
    char v[32], t[64], ch[16];

    lv_obj_t *top = ui_card(body);
    lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, 24, 0);
    lv_obj_set_style_bg_color(top, T_HERO, 0);
    lv_obj_set_style_border_color(top, T_HERO_LINE, 0);
    lv_obj_t *sum = ui_box(top, LV_FLEX_FLOW_COLUMN, 4);
    ui_eyebrow(sum, T_BRAND, "Total value");
    fmt_usd(v, sizeof(v), d->pf_value_cents, true);
    ui_text(sum, &font_num_56, T_INK, v);
    lv_obj_t *bd = ui_box(sum, LV_FLEX_FLOW_ROW, 8);
    bool dup = d->pf_day_cents >= 0, wup = d->pf_week_bp >= 0;
    fmt_usd(v, sizeof(v), d->pf_day_cents, false);
    fmt_change(ch, sizeof(ch), d->pf_day_bp);
    snprintf(t, sizeof(t), "TODAY %s%s  %s", dup ? "+" : "", v, ch);
    ui_badge(bd, t, dup ? T_GOOD : T_BAD, dup ? T_GOOD_SOFT : T_BAD_SOFT);
    fmt_change(ch, sizeof(ch), d->pf_week_bp);
    snprintf(t, sizeof(t), "7 DAYS %s", ch);
    ui_badge(bd, t, wup ? T_GOOD : T_BAD, wup ? T_GOOD_SOFT : T_BAD_SOFT);
    lv_obj_t *gap = ui_box(top, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(gap, 1);
    ui_chart_axes(top, d->pf_week, PF_PTS, wup ? T_GOOD : T_BAD, g_ui_landscape ? 620 : 320, 130, (long)d->pf_week_t0, (long)d->pf_t1, true);

    lv_obj_t *list = ui_card(body);
    lv_obj_set_width(list, lv_pct(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_style_pad_row(list, 0, 0);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);
    for (int i = 0; i < d->n_pf; i++) {
        const holding_t *h = &d->pf[i];
        bool up = h->change_bp >= 0, w7 = h->week_bp >= 0;
        lv_obj_t *r = row_box(list, 14);
        lv_obj_set_style_pad_ver(r, 9, 0);
        if (i) { lv_obj_set_style_border_side(r, LV_BORDER_SIDE_TOP, 0); lv_obj_set_style_border_width(r, 1, 0); lv_obj_set_style_border_color(r, T_HAIR, 0); }
        lv_obj_t *nm = ui_box(r, LV_FLEX_FLOW_COLUMN, 0);
        lv_obj_set_width(nm, g_ui_landscape ? 250 : 150);
        ui_text(nm, &font_bold_20, T_INK, h->sym);
        lv_obj_t *nl = ui_text(nm, &font_text_16, T_MUTED, h->name);
        lv_obj_set_size(nl, lv_pct(100), lv_font_get_line_height(&font_text_16));
        lv_label_set_long_mode(nl, LV_LABEL_LONG_MODE_DOTS);
        if (g_ui_landscape) {
            lv_obj_t *sh = ui_box(r, LV_FLEX_FLOW_COLUMN, 0);
            lv_obj_set_width(sh, 170);
            char q[24];
            snprintf(q, sizeof(q), "%.4f", h->shares);
            for (char *e = q + strlen(q) - 1; e > q && (*e == '0' || *e == '.'); e--) { bool dot = *e == '.'; *e = 0; if (dot) break; }
            snprintf(t, sizeof(t), "%s %s", q, h->shares == 1 ? "share" : "shares");
            ui_text(sh, &font_mono_13, T_MUTED, t);
            fmt_usd(v, sizeof(v), h->price_cents, true);
            snprintf(t, sizeof(t), "at %s", v);
            ui_text(sh, &font_mono_13, T_FAINT, t);
        }
        lv_obj_t *sp = ui_box(r, LV_FLEX_FLOW_ROW, 0);
        lv_obj_set_flex_grow(sp, 1);
        ui_sparkline(r, h->week, 14, w7 ? T_GOOD : T_BAD, g_ui_landscape ? 220 : 120, 40);
        fmt_change(ch, sizeof(ch), h->week_bp);
        lv_obj_t *wk = ui_text(r, &font_mono_16, w7 ? T_GOOD : T_BAD, ch);
        lv_obj_set_width(wk, 84);
        lv_obj_set_style_text_align(wk, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_t *val = ui_box(r, LV_FLEX_FLOW_COLUMN, 0);
        lv_obj_set_width(val, 150);
        lv_obj_set_flex_align(val, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
        fmt_usd(v, sizeof(v), (long long)(h->shares * h->price_cents), false);
        ui_text(val, &font_bold_20, T_INK, v);
        fmt_change(ch, sizeof(ch), h->change_bp);
        snprintf(t, sizeof(t), "%s today", ch);
        ui_text(val, &font_mono_13, up ? T_GOOD : T_BAD, t);
    }
    return scr;
}

// ---------------------------------------------------------------- status

static void service_card(lv_obj_t *parent, const service_t *s, bool big)
{
    lv_obj_t *c = ui_card(parent);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, 18, 0);
    lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
    ui_dot(c, ui_state_color(s->state), big ? 16 : 12);
    lv_obj_t *col = ui_box(c, LV_FLEX_FLOW_COLUMN, 4);
    lv_obj_set_flex_grow(col, 1);
    ui_text(col, big ? &font_title_32 : &font_bold_24, T_INK, s->name);
    ui_text(col, &font_text_18, T_MUTED, s->detail);
    const char *st = s->state == SVC_OK ? "OPERATIONAL" : s->state == SVC_DEGRADED ? "DEGRADED" : "OUTAGE";
    ui_badge(c, st, ui_state_color(s->state), s->state == SVC_OK ? T_GOOD_SOFT : T_WARN_SOFT);
}

lv_obj_t *status_build(void)
{
    const dash_data_t *d = data_get();
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new("Status", demo_on() ? "Claude and your bots" : "Claude and your bots · sample data", &body);
    lv_obj_t *col = scroll_col(body);
    service_card(col, &d->claude, true);
    ui_eyebrow(col, T_FAINT, "Bots");
    for (int i = 0; i < d->n_bots; i++) service_card(col, &d->bots[i], false);
    return scr;
}

// ---------------------------------------------------------------- camera test

static struct { lv_obj_t *img, *status, *dot; lv_timer_t *timer; uint32_t seen; lv_image_dsc_t dsc; } s_cam;

static void cam_tick(lv_timer_t *t)
{
    uint32_t n = cam_frames();
    if (n != s_cam.seen && s_cam.img) { s_cam.seen = n; lv_obj_invalidate(s_cam.img); }
    char st[96];
    cam_status(st, sizeof(st));
    if (s_cam.status && strcmp(lv_label_get_text(s_cam.status), st) != 0) lv_label_set_text(s_cam.status, st);
    if (s_cam.dot) lv_obj_set_style_bg_color(s_cam.dot, cam_running() ? T_BAD : T_LINE, 0);
}

static void cam_closed(lv_event_t *e)
{
    cam_stop();
    if (s_cam.timer) lv_timer_delete(s_cam.timer);
    memset(&s_cam, 0, sizeof(s_cam));
}

static void open_camera(lv_event_t *e) { ui_show(UI_SCR_CAMERA, true); }

lv_obj_t *camera_build(void)
{
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new("Camera test", "Live picture, shown only on this display", &body);
    lv_obj_t *r = ui_box(body, g_ui_landscape ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN, UI_GAP);
    lv_obj_set_size(r, lv_pct(100), lv_pct(100));

    lv_obj_t *frame = lv_obj_create(r);
    lv_obj_remove_style_all(frame);
    lv_obj_set_size(frame, g_ui_landscape ? CAM_VIEW_W : lv_pct(100), g_ui_landscape ? CAM_VIEW_H : CAM_VIEW_H * 3 / 4);
    lv_obj_set_style_radius(frame, UI_RADIUS, 0);
    lv_obj_set_style_clip_corner(frame, true, 0);
    lv_obj_set_style_bg_opa(frame, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(frame, lv_color_black(), 0);

    const uint16_t *px = cam_start();
    if (px) {
        s_cam.dsc = (lv_image_dsc_t){ .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = CAM_VIEW_W,
                                                  .h = CAM_VIEW_H, .stride = CAM_VIEW_W * 2 },
                                      .data_size = CAM_VIEW_W * CAM_VIEW_H * 2, .data = (const uint8_t *)px };
        s_cam.img = lv_image_create(frame);
        lv_image_set_src(s_cam.img, &s_cam.dsc);
        lv_obj_center(s_cam.img);       // portrait shows the middle of the picture
    }

    lv_obj_t *side = ui_card(r);
    lv_obj_set_flex_grow(side, 1);
    if (g_ui_landscape) lv_obj_set_height(side, CAM_VIEW_H); else lv_obj_set_width(side, lv_pct(100));
    lv_obj_t *on = row_box(side, 10);
    s_cam.dot = ui_dot(on, T_BAD, 12);
    ui_text(on, &font_bold_20, T_INK, "Camera on");
    s_cam.status = ui_wrap(side, &font_text_16, T_MUTED, "Starting the camera...");
    lv_obj_set_width(s_cam.status, lv_pct(100));
    lv_obj_t *note = ui_wrap(side, &font_text_16, T_FAINT, "Nothing is saved or sent. The camera switches off when you leave this screen.");
    lv_obj_set_width(note, lv_pct(100));

    s_cam.timer = lv_timer_create(cam_tick, 80, NULL);
    lv_obj_add_event_cb(scr, cam_closed, LV_EVENT_DELETE, NULL);
    return scr;
}

// ---------------------------------------------------------------- settings

static lv_obj_t *s_info, *s_log, *s_bri_sl, *s_bri_lbl;

// With automatic brightness on, the slider shows the level in use and moving it holds that level
// for 30 minutes. With it off, the slider is the level, as before.
static void brightness_show(void)
{
    if (!s_bri_sl || !s_bri_lbl) return;
    bool autob = settings_get_int("auto_bri", 1);
    int now = ui_brightness_target();
    time_t until = ui_brightness_hold_until();
    char t[64];
    if (!autob) snprintf(t, sizeof(t), "Far right is the panel's maximum");
    else if (until) { char hm[8]; fmt_hm(hm, sizeof(hm), until); snprintf(t, sizeof(t), "Your setting until %s, then automatic", hm); }
    else snprintf(t, sizeof(t), "Automatic \xC2\xB7 %d %%", now);
    if (strcmp(lv_label_get_text(s_bri_lbl), t) != 0) lv_label_set_text(s_bri_lbl, t);
    if (!lv_obj_has_state(s_bri_sl, LV_STATE_PRESSED) && lv_slider_get_value(s_bri_sl) != now) lv_slider_set_value(s_bri_sl, now, LV_ANIM_ON);
}

static void on_brightness(lv_event_t *e)
{
    int v = lv_slider_get_value(lv_event_get_target(e));
    board_set_brightness(v);
    if (settings_get_int("auto_bri", 1)) ui_brightness_hold(v);
    else if (lv_event_get_code(e) == LV_EVENT_RELEASED) { settings_set_int("brightness", v); ui_brightness_changed(); }
    brightness_show();
}

static void on_rotate(lv_event_t *e)
{
    settings_set_int("rotation", (int)(intptr_t)lv_event_get_user_data(e));
    updater_confirm_now();
    esp_restart();
}

static void on_theme(lv_event_t *e)
{
    settings_set_int("theme", (int)(intptr_t)lv_event_get_user_data(e));
    ui_theme_refresh();
    ui_show(UI_SCR_SETTINGS, false);
}

static void on_toggle(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target(e);
    const char *key = lv_event_get_user_data(e);
    settings_set_int(key, lv_obj_has_state(sw, LV_STATE_CHECKED));
    bool cam_key = !strcmp(key, "lock_on") || !strcmp(key, "auto_bri");
    if (cam_key && lv_obj_has_state(sw, LV_STATE_CHECKED)) guard_retry();   // also clears "switched off after a restart"
    else guard_start();
    ui_brightness_changed();
}

static lv_obj_t *setting_row(lv_obj_t *card, const char *title, const char *desc)
{
    lv_obj_t *r = row_box(card, 16);
    lv_obj_set_style_pad_ver(r, 8, 0);
    lv_obj_t *t = ui_box(r, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_flex_grow(t, 1);
    ui_text(t, &font_text_18, T_INK, title);
    if (desc) ui_text(t, &font_text_16, T_MUTED, desc);
    return r;
}

static void toggle(lv_obj_t *row, const char *key, int def)
{
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, 56, 32);
    lv_obj_set_style_bg_color(sw, T_LINE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, T_BRAND_DEEP, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB);
    if (settings_get_int(key, def)) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, on_toggle, LV_EVENT_VALUE_CHANGED, (void *)key);
}

// Settings is split into tabs down the left; add a tab here when a new feature needs its own page.
typedef enum { SET_DISPLAY, SET_LOOK, SET_LOCK, SET_NOTIFY, SET_CALENDAR, SET_DATA, SET_RESOURCES, SET_DEVICE, SET_PRIVACY, SET_WIFI, SET_ABOUT, SET_TABS } set_tab_t;
static const struct { const char *name, *icon; chip_tone_t tone; } SET_TAB[SET_TABS] = {
    [SET_DISPLAY]  = { "Display",       IC_MONITOR,      CHIP_VIOLET },
    [SET_LOOK]     = { "Appearance",    IC_SUN,          CHIP_WARM },
    [SET_LOCK]     = { "Lock & sleep",  IC_SHIELD_CHECK, CHIP_GOOD },
    [SET_NOTIFY]   = { "Notifications", IC_BELL,         CHIP_WARM },
    [SET_CALENDAR] = { "Calendar",      IC_CALENDAR,     CHIP_BLUE },
    [SET_DATA]     = { "Data",          IC_ACTIVITY,     CHIP_VIOLET },
    [SET_RESOURCES] = { "Resources",    IC_GAUGE,        CHIP_WARM },
    [SET_DEVICE]   = { "Device",        IC_CPU,          CHIP_BLUE },
    [SET_PRIVACY]  = { "Privacy",       IC_SHIELD_CHECK, CHIP_GOOD },
    [SET_WIFI]     = { "Connections",   IC_WIFI,         CHIP_BLUE },
    [SET_ABOUT]    = { "About",         IC_CIRCLE_CHECK, CHIP_VIOLET },
};
static int s_set_tab;

static void on_set_tab(lv_event_t *e)
{
    s_set_tab = (int)(intptr_t)lv_event_get_user_data(e);
    ui_show(UI_SCR_SETTINGS, false);
}

static void set_display(lv_obj_t *c)
{
    lv_obj_t *bh = row_box(c, 8);
    lv_obj_t *bl = ui_text(bh, &font_text_18, T_INK, "Brightness");
    lv_obj_set_flex_grow(bl, 1);
    ui_track(&s_bri_lbl, ui_text(bh, &font_text_16, T_MUTED, ""));
    lv_obj_t *sl = lv_slider_create(c);
    ui_track(&s_bri_sl, sl);
    lv_obj_set_width(sl, lv_pct(100));
    lv_obj_set_style_margin_ver(sl, 8, 0);
    lv_obj_set_style_bg_color(sl, T_LINE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, T_BLUE, LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(sl, T_BRAND, LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(sl, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, T_INK, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, 9, LV_PART_KNOB);
    lv_obj_set_ext_click_area(sl, 24);
    lv_slider_set_range(sl, 5, 100);
    lv_slider_set_value(sl, ui_brightness_target(), LV_ANIM_OFF);
    brightness_show();
    lv_obj_add_event_cb(sl, on_brightness, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(sl, on_brightness, LV_EVENT_RELEASED, NULL);
    toggle(setting_row(c, "Automatic brightness", "Follows the room light, checked every 10 minutes. Move the slider to overrule it for 30 minutes"), "auto_bri", 1);
    lv_obj_t *trow = setting_row(c, "Theme", "Auto follows sunrise and sunset");
    lv_obj_t *seg = ui_box(trow, LV_FLEX_FLOW_ROW, 6);
    const char *tn[] = { "Auto", "Light", "Dark" };
    int cur = settings_get_int("theme", 0);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *p = ui_pill_button(seg, tn[i], false);
        lv_obj_set_style_pad_hor(p, 18, 0);
        lv_obj_set_style_pad_ver(p, 8, 0);
        if (i == cur) {
            lv_obj_set_style_bg_color(p, T_BRAND_SOFT, 0);
            lv_obj_set_style_border_color(p, T_BRAND_DEEP, 0);
        }
        ui_tappable(p, on_theme, (void *)(intptr_t)i);
    }
    toggle(setting_row(c, "Night mode", "Dim clock from 22:00 to 07:00"), "night", 1);
    lv_obj_t *orow = setting_row(c, "Orientation", "The display restarts when you change it");
    int deg = settings_get_int("rotation", 270);
    lv_obj_t *f = ui_pill_button(orow, "Flip 180°", false);
    lv_obj_set_style_pad_ver(f, 8, 0);
    ui_tappable(f, on_rotate, (void *)(intptr_t)((deg + 180) % 360));
    lv_obj_t *p = ui_pill_button(orow, g_ui_landscape ? "Portrait" : "Landscape", false);
    lv_obj_set_style_pad_ver(p, 8, 0);
    ui_tappable(p, on_rotate, (void *)(intptr_t)((deg + 90) % 360));
}

// Appearance: the look (colours and corners), what stands at the top left, and the names of the two views.
static void on_look(lv_event_t *e)
{
    settings_set_int("look", (int)(intptr_t)lv_event_get_user_data(e));
    ui_look_apply();
    ui_show(UI_SCR_SETTINGS, false);
}

static void on_logo(lv_event_t *e)
{
    settings_set_int("logo", (int)(intptr_t)lv_event_get_user_data(e));
    ui_show(UI_SCR_SETTINGS, false);
}

static void on_name_edit(lv_event_t *e);

static void name_row(lv_obj_t *c, const char *title, const char *desc, const char *key, const char *def)
{
    char v[24];
    demo_str(key, v, sizeof(v), def);
    lv_obj_t *r = setting_row(c, title, desc);
    ui_text(r, &font_text_18, T_INK, v);
    lv_obj_t *b = ui_pill_button(r, "Change", false);
    lv_obj_set_style_pad_ver(b, 8, 0);
    ui_tappable(b, on_name_edit, (void *)key);
}

static void set_look(lv_obj_t *c)
{
    bool light = ui_theme_is_light();
    int cur = settings_get_int("look", 0);
    ui_text(c, &font_text_18, T_INK, "Theme");
    ui_text(c, &font_text_16, T_MUTED, "Colours and corners. Each one has a light and a dark side: that choice stays under Display.");
    lv_obj_t *grid = ui_box(c, LV_FLEX_FLOW_ROW_WRAP, 12);
    lv_obj_set_width(grid, lv_pct(100));
    lv_obj_set_style_pad_row(grid, 12, 0);
    for (int i = 0; i < UI_LOOKS; i++) {
        int rad = ui_look_radius(i) * 2 / 3;
        lv_obj_t *t = ui_box(grid, LV_FLEX_FLOW_ROW, 12);
        lv_obj_set_size(t, g_ui_landscape ? lv_pct(32) : lv_pct(48), 84);
        lv_obj_set_style_pad_all(t, 12, 0);
        lv_obj_set_style_radius(t, rad, 0);
        lv_obj_set_style_bg_color(t, lv_color_hex(ui_look_colour(i, light, P_BG)), 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(t, i == cur ? 3 : 1, 0);
        lv_obj_set_style_border_color(t, i == cur ? T_BRAND_DEEP : T_LINE, 0);
        lv_obj_set_flex_align(t, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *card = ui_box(t, LV_FLEX_FLOW_ROW, 5);      // a small tile in that look's colours
        lv_obj_set_size(card, 92, 56);
        lv_obj_set_style_radius(card, rad, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(ui_look_colour(i, light, P_PANEL)), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(card, 1, 0);
        lv_obj_set_style_border_color(card, lv_color_hex(ui_look_colour(i, light, P_LINE)), 0);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        static const int dot[3] = { P_BRAND, P_WARM, P_BLUE };
        for (int d = 0; d < 3; d++) {
            lv_obj_t *o = ui_box(card, LV_FLEX_FLOW_ROW, 0);
            lv_obj_set_size(o, 18, 18);
            lv_obj_set_style_radius(o, rad > 9 ? 9 : rad / 2, 0);
            lv_obj_set_style_bg_color(o, lv_color_hex(ui_look_colour(i, light, dot[d])), 0);
            lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        }
        lv_obj_t *txt = ui_box(t, LV_FLEX_FLOW_COLUMN, 0);
        lv_obj_set_flex_grow(txt, 1);
        ui_text(txt, &font_bold_20, lv_color_hex(ui_look_colour(i, light, P_INK)), ui_look_name(i));
        ui_text(txt, &font_mono_13, lv_color_hex(ui_look_colour(i, light, P_MUTED)), i == cur ? "IN USE" : "TAP TO USE");
        ui_tappable(t, on_look, (void *)(intptr_t)i);
    }
    lv_obj_t *lrow = setting_row(c, "Top left corner", ui_logo_is_own() ? "Showing your own logo, sent from the Mac" : "Your own logo is sent from the Mac: see appearance.txt there");
    lv_obj_t *seg = ui_box(lrow, LV_FLEX_FLOW_ROW, 6);
    const char *ln[] = { "Logo", "Name", "Nothing" };
    int lk = demo_int("logo", UI_LOGO_DEFAULT);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *p = ui_pill_button(seg, ln[i], false);
        lv_obj_set_style_pad_hor(p, 18, 0);
        lv_obj_set_style_pad_ver(p, 8, 0);
        if (i == lk) { lv_obj_set_style_bg_color(p, T_BRAND_SOFT, 0); lv_obj_set_style_border_color(p, T_BRAND_DEEP, 0); }
        ui_tappable(p, on_logo, (void *)(intptr_t)i);
    }
    name_row(c, "Name", "Shown at the top left when \"Name\" is chosen", "brand", "tinyDeskOS");
    name_row(c, "Work view", "The left side of the switch at the top", "name_work", "Work");
    name_row(c, "Personal view", "The right side of the switch; its first letter is the initial", "name_me", "Personal");
}

// About: what this software is, its terms and where its source lives. These stay with every copy.
static void set_about(lv_obj_t *c)
{
    char line[160];
    lv_obj_set_style_pad_row(c, 14, 0);
    lv_obj_t *head = row_box(c, 16);
    if (!demo_on()) {
        lv_obj_t *mark = lv_image_create(head);
        lv_image_set_src(mark, ui_logo());
        lv_obj_set_style_image_recolor(mark, T_INK, 0);
        lv_obj_set_style_image_recolor_opa(mark, LV_OPA_COVER, 0);
    }
    lv_obj_t *t = ui_box(head, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_flex_grow(t, 1);
    snprintf(line, sizeof(line), PROJECT_NAME " %s", esp_app_get_description()->version);
    ui_text(t, &font_title_32, T_INK, line);
    ui_text(t, &font_text_16, T_MUTED, "Open firmware for the Guition JC8012P4A1C desk display");

    ui_eyebrow(c, T_BRAND, "Source code and instructions");
    lv_obj_t *url = ui_box(c, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_style_bg_color(url, T_PANEL_HI, 0);
    lv_obj_set_style_bg_opa(url, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(url, 12, 0);
    lv_obj_set_style_pad_hor(url, 18, 0);
    lv_obj_set_style_pad_ver(url, 12, 0);
    ui_text(url, &font_bold_24, T_INK, PROJECT_URL);

    ui_eyebrow(c, T_BRAND, "Licence");
    lv_obj_t *w = ui_wrap(c, &font_text_18, T_INK, "Free software under the " PROJECT_LICENCE ". Copyright " PROJECT_AUTHOR " and contributors.");
    lv_obj_set_width(w, lv_pct(100));
    w = ui_wrap(c, &font_text_16, T_MUTED, "You may use, change and share it. If you pass on a changed version, pass on its source under the same licence and keep these notices. It comes without any warranty.");
    lv_obj_set_width(w, lv_pct(100));

    ui_eyebrow(c, T_BRAND, "This display");
    w = ui_wrap(c, &font_text_16, T_MUTED, OWN_IS_PUBLIC || demo_on() ? "Built with the standard configuration." : "Built with its owner's own configuration, which is not part of the published source.");
    lv_obj_set_width(w, lv_pct(100));

    ui_eyebrow(c, T_BRAND, "Built on");
    w = ui_wrap(c, &font_text_16, T_MUTED, "ESP-IDF, LVGL, Lucide icons, Natural Earth map data and the board vendor's drivers. The full list with licences is in the source, in THIRD-PARTY-NOTICES.md.");
    lv_obj_set_width(w, lv_pct(100));
}

// Lock & sleep: the sleep schedule, locking when nobody is there, and the code.
static lv_obj_t *s_guard_lbl;

static void on_time_step(lv_event_t *e)
{
    int a = (int)(intptr_t)lv_event_get_user_data(e);          // bit 0: which time, the rest: step in minutes
    const char *key = (a & 1) ? "sl_to" : "sl_from";
    int v = settings_get_int(key, (a & 1) ? 7 * 60 : 22 * 60) + (a >> 1);
    settings_set_int(key, ((v % 1440) + 1440) % 1440);
    ui_show(UI_SCR_SETTINGS, false);
}

static void on_lock_min(lv_event_t *e)
{
    settings_set_int("lock_min", (int)(intptr_t)lv_event_get_user_data(e));
    ui_show(UI_SCR_SETTINGS, false);
}

static void on_lock_now(lv_event_t *e) { ui_lock_now(); }
static void on_change_code(lv_event_t *e) { ui_lock_change_code(); }

static void time_stepper(lv_obj_t *row, int which)
{
    int v = settings_get_int(which ? "sl_to" : "sl_from", which ? 7 * 60 : 22 * 60);
    lv_obj_t *g = ui_box(row, LV_FLEX_FLOW_ROW, 10);
    lv_obj_set_flex_align(g, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    for (int k = 0; k < 2; k++) {
        if (k) {
            char t[24];
            snprintf(t, sizeof(t), "%02d:%02d", v / 60, v % 60);
            lv_obj_t *l = ui_text(g, &font_bold_24, T_INK, t);
            lv_obj_set_width(l, 84);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        }
        lv_obj_t *b = ui_pill_button(g, k ? "+" : "\xE2\x80\x93", false);
        lv_obj_set_size(b, 56, 48);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_ext_click_area(b, 6);
        ui_tappable(b, on_time_step, (void *)(intptr_t)(((k ? 15 : -15) * 2) | which));
    }
}

static void set_lock(lv_obj_t *c)
{
    toggle(setting_row(c, "Sleep schedule", "Screen off between these times; a touch wakes it for a minute"), "sl_on", 0);
    time_stepper(setting_row(c, "Goes to sleep", NULL), 0);
    time_stepper(setting_row(c, "Wakes up", NULL), 1);

    lv_obj_t *lr = setting_row(c, "Lock when nobody is there", "No movement seen by the camera and no touch locks the screen");
    lv_obj_set_style_margin_top(lr, 10, 0);
    toggle(lr, "lock_on", 1);
    lv_obj_t *mrow = setting_row(c, "Lock after", "Without movement in front of the display");
    lv_obj_t *seg = ui_box(mrow, LV_FLEX_FLOW_ROW, 6);
    static const int mins[] = { 2, 5, 10, 15 };
    int cur = settings_get_int("lock_min", 5);
    for (int i = 0; i < 4; i++) {
        char t[12];
        snprintf(t, sizeof(t), "%d min", mins[i]);
        lv_obj_t *p = ui_pill_button(seg, t, false);
        lv_obj_set_style_pad_hor(p, 16, 0);
        lv_obj_set_style_pad_ver(p, 8, 0);
        if (mins[i] == cur) { lv_obj_set_style_bg_color(p, T_BRAND_SOFT, 0); lv_obj_set_style_border_color(p, T_BRAND_DEEP, 0); }
        ui_tappable(p, on_lock_min, (void *)(intptr_t)mins[i]);
    }
    toggle(setting_row(c, "Pause focus when I leave the desk", "A focus session waits after two minutes without movement and goes on when you are back"), "f_away", 1);
    toggle(setting_row(c, "Keep the area with each focus session", "The session log also notes the area word of the task, such as Finance, for the statistics. Never the task, people or notes"), "f_area", 0);
    char pin[8];
    bool own = settings_get_str("lock_pin", pin, sizeof(pin), "1234") == ESP_OK && strcmp(pin, "1234") != 0;
    lv_obj_t *crow = setting_row(c, "Code", own ? "Four digits, your own code is set" : "Four digits. Still the starting code 1234: change it.");
    lv_obj_t *ch = ui_pill_button(crow, "Change code", false);
    lv_obj_set_style_pad_ver(ch, 8, 0);
    ui_tappable(ch, on_change_code, NULL);
    lv_obj_t *ln = ui_pill_button(crow, "Lock now", true);
    lv_obj_set_style_pad_ver(ln, 8, 0);
    ui_tappable(ln, on_lock_now, NULL);
    ui_track(&s_guard_lbl, ui_text(c, &font_mono_13, T_MUTED, " "));
    lv_obj_set_style_margin_top(s_guard_lbl, 8, 0);
    lv_obj_t *n = ui_wrap(c, &font_text_16, T_FAINT, "The camera's picture is reduced to 576 grey values on the chip and dropped. No picture is stored or sent. A red dot in the top bar shows when the sensor is on.");
    lv_obj_set_width(n, lv_pct(100));
}

static void set_notify(lv_obj_t *c)
{
    toggle(setting_row(c, "Meeting countdown", "Pop-up one minute before a meeting"), "n_count", 1);
    toggle(setting_row(c, "Five-minute heads-up", "Pop-up five minutes before a meeting, to wrap up. Goes away after a minute or when you acknowledge it"), "n_head", 1);
    toggle(setting_row(c, "New meeting bookings", "When someone books time with you"), "n_meet", 1);
    toggle(setting_row(c, "New deals", "When a deal enters the pipeline"), "n_deal", 1);
    toggle(setting_row(c, "Status changes", "Claude or a bot goes down"), "n_status", 1);
    toggle(setting_row(c, "Weather alerts", "Rain or storms on the way"), "n_wx", 1);
}

static void set_calendar(lv_obj_t *c)
{
    const dash_data_t *d = data_get();
    char t[96];
    lv_obj_t *st = row_box(c, 10);
    ui_dot(st, d->cal_live ? T_GOOD : T_WARN, 10);
    ui_text(st, &font_text_18, T_INK, d->cal_live ? "Connected by private link, read-only" : "Not connected: showing sample meetings");
    snprintf(t, sizeof(t), "%d meetings loaded, from last week to three weeks ahead", d->n_cal);
    ui_text(c, &font_mono_13, T_MUTED, t);
    ui_text(c, &font_mono_13, T_MUTED, d->cal_live ? "Refreshes every 10 minutes" : "Connect on the Mac with: deskos calendar");
    toggle(setting_row(c, "Meeting countdown", "Pop-up one minute before a meeting"), "n_count", 1);
    toggle(setting_row(c, "Five-minute heads-up", "Pop-up five minutes before a meeting, to wrap up. Goes away after a minute or when you acknowledge it"), "n_head", 1);
    toggle(setting_row(c, "New meeting bookings", "When someone books time with you"), "n_meet", 1);
}

// Data: when each source last delivered, and a button to fetch everything again now.
static lv_obj_t *s_data_lbl[6], *s_refresh_lbl;
static time_t s_refresh_at;

static void on_refresh_all(lv_event_t *e)
{
    net_refresh_all();
    s_refresh_at = time(NULL);
    settings_tick();
}

static void data_age(char *out, size_t len, time_t t, const char *every)
{
    if (!t) { snprintf(out, len, "Not loaded yet · %s", every); return; }
    char hm[8];
    fmt_hm(hm, sizeof(hm), t);
    long ago = (long)(time(NULL) - t);
    if (ago < 90) snprintf(out, len, "Updated %s, just now · %s", hm, every);
    else if (ago < 3600) snprintf(out, len, "Updated %s, %ld min ago · %s", hm, ago / 60, every);
    else snprintf(out, len, "Updated %s, %ld h %02ld min ago · %s", hm, ago / 3600, ago / 60 % 60, every);
}

static void set_data(lv_obj_t *c)
{
    static const char *name[6] = { "Calendar", "Tasks", "Pipeline", "Portfolio", "Markets", "Weather" };
    lv_obj_t *top = setting_row(c, "Refresh everything now", "Fetches calendar, pipeline, portfolio, markets and weather again");
    ui_track(&s_refresh_lbl, lv_obj_get_child(lv_obj_get_child(top, 0), 1));
    lv_obj_t *b = ui_pill_button(top, "Refresh now", true);
    lv_obj_set_style_pad_ver(b, 10, 0);
    ui_tappable(b, on_refresh_all, NULL);
    toggle(setting_row(c, "Show sample data", "On: tiles without a connection show made-up figures marked SAMPLE. Off: they say how to connect"), "demo", OWN_DEMO_DEFAULT);
    for (int i = 0; i < 6; i++) {
        lv_obj_t *r = setting_row(c, name[i], " ");
        ui_track(&s_data_lbl[i], lv_obj_get_child(lv_obj_get_child(r, 0), 1));
    }
    lv_obj_t *n = ui_wrap(c, &font_text_16, T_FAINT, "The weather service allows a fixed number of lookups a day; refreshing often can use them up until the next day.");
    lv_obj_set_width(n, lv_pct(100));
    lv_obj_set_style_margin_top(n, 8, 0);
}

// Resources: how much the display has left of what it runs on. Refreshed every second.
enum { RES_INT, RES_EXT, RES_TEMP, RES_LINK, RES_RUN, RES_ROWS };
static lv_obj_t *s_res_lbl[RES_ROWS], *s_res_bar[2];

static lv_obj_t *res_bar(lv_obj_t *c)
{
    lv_obj_t *b = lv_bar_create(c);
    lv_obj_set_size(b, lv_pct(100), 8);
    lv_obj_set_style_radius(b, 4, 0);
    lv_obj_set_style_radius(b, 4, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(b, T_LINE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, T_BRAND, LV_PART_INDICATOR);
    lv_obj_set_style_margin_bottom(b, 6, 0);
    lv_bar_set_range(b, 0, 100);
    return b;
}

static void set_resources(lv_obj_t *c)
{
    static const char *name[RES_ROWS] = { "Internal memory", "External memory", "Chip temperature", "Wi-Fi link", "Running" };
    for (int i = 0; i < RES_ROWS; i++) {
        lv_obj_t *r = setting_row(c, name[i], " ");
        ui_track(&s_res_lbl[i], lv_obj_get_child(lv_obj_get_child(r, 0), 1));
        if (i < 2) ui_track(&s_res_bar[i], res_bar(c));
    }
    lv_obj_t *n = ui_wrap(c, &font_text_16, T_FAINT, "Internal memory is the scarce one: the link to the Wi-Fi chip needs it, and connections start to fail when little is left. The bar turns orange below 60 KB free.");
    lv_obj_set_width(n, lv_pct(100));
    lv_obj_set_style_margin_top(n, 8, 0);
}

static void res_set(int i, const char *t)
{
    if (s_res_lbl[i] && strcmp(lv_label_get_text(s_res_lbl[i]), t) != 0) lv_label_set_text(s_res_lbl[i], t);
}

static void resources_tick(void)
{
    if (!s_res_lbl[0]) return;
    sys_stats_t st;
    sys_stats(&st);
    char t[128];
    snprintf(t, sizeof(t), "%d KB free of %d KB · lowest since start %d KB · largest block %d KB", st.int_free_kb, st.int_total_kb, st.int_min_kb, st.int_largest_kb);
    res_set(RES_INT, t);
    snprintf(t, sizeof(t), "%d.%d MB free of %d MB", st.ext_free_kb / 1024, st.ext_free_kb % 1024 * 10 / 1024, (st.ext_total_kb + 512) / 1024);
    res_set(RES_EXT, t);
    if (st.temp_c > -1000) snprintf(t, sizeof(t), "%d °C · %d °F", st.temp_c, st.temp_c * 9 / 5 + 32); else snprintf(t, sizeof(t), "Not available");
    res_set(RES_TEMP, t);
    char ago[40];
    if (st.since_ok_s < 0) snprintf(ago, sizeof(ago), "no answer yet");
    else if (st.since_ok_s < 90) snprintf(ago, sizeof(ago), "last answer %d s ago", st.since_ok_s);
    else snprintf(ago, sizeof(ago), "last answer %d min ago", st.since_ok_s / 60);
    snprintf(t, sizeof(t), "Signal %d dBm · %s · %d failed in a row · rejoined %d times", st.rssi, ago, st.fails, st.rejoins);
    res_set(RES_LINK, t);
    snprintf(t, sizeof(t), "%d h %02d min · last start: %s · %d tasks", st.uptime_s / 3600, st.uptime_s / 60 % 60, st.last_restart, st.tasks);
    res_set(RES_RUN, t);
    if (s_res_bar[0] && st.int_total_kb) {
        lv_bar_set_value(s_res_bar[0], 100 - st.int_free_kb * 100 / st.int_total_kb, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(s_res_bar[0], st.int_free_kb < 60 ? T_WARM : T_BRAND, LV_PART_INDICATOR);
    }
    if (s_res_bar[1] && st.ext_total_kb) lv_bar_set_value(s_res_bar[1], 100 - st.ext_free_kb * 100 / st.ext_total_kb, LV_ANIM_OFF);
}

static void set_device(lv_obj_t *c)
{
    ui_track(&s_info, ui_text(c, &font_text_16, T_INK, ""));
    lv_obj_set_style_text_line_space(s_info, 6, 0);
    lv_obj_t *crow = setting_row(c, "Camera test", "Live picture on this display only; off when you leave");
    lv_obj_t *test = ui_pill_button(crow, "Open", false);
    lv_obj_set_style_pad_ver(test, 8, 0);
    ui_tappable(test, open_camera, NULL);
}

static void on_demo(lv_event_t *e) { demo_set(lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED)); }

static void set_privacy(lv_obj_t *c)
{
    lv_obj_t *dr = setting_row(c, "Demo mode", "Every screen shows made-up data and neutral names, for filming or showing the display. Your own data keeps updating unseen. A restart ends it");
    lv_obj_t *sw = lv_switch_create(dr);
    lv_obj_set_size(sw, 56, 32);
    lv_obj_set_style_bg_color(sw, T_LINE, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, T_BRAND_DEEP, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB);
    if (demo_on()) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, on_demo, LV_EVENT_VALUE_CHANGED, NULL);
    bool lock = settings_get_int("lock_on", 1), autob = settings_get_int("auto_bri", 1);
    lv_obj_t *cam = row_box(c, 10);
    ui_dot(cam, lock || autob ? T_WARN : T_GOOD, 10);
    ui_text(cam, &font_text_18, T_INK, lock && autob ? "Camera looks for movement and room light" : lock ? "Camera looks for movement"
            : autob ? "Camera checks the room light every 10 minutes" : "Camera off unless you open the test");
    if (lock || autob) {
        lv_obj_t *w = ui_wrap(c, &font_text_16, T_MUTED, "Each look lasts about 1.5 seconds. The picture becomes 576 grey values on the chip and is dropped; a red dot in the top bar shows when the sensor is on. Switch both off under Display and Lock & sleep.");
        lv_obj_set_width(w, lv_pct(100));
    }
    ui_text(c, &font_mono_13, T_MUTED, "Microphone: no driver. Nothing is stored or sent from the camera.");
    lv_obj_t *h = ui_text(c, &font_text_18, T_INK, "Connections this display made");
    lv_obj_set_style_margin_top(h, 10, 0);
    ui_track(&s_log, ui_text(c, &font_mono_13, T_INK, ""));
    lv_obj_set_style_text_line_space(s_log, 5, 0);
}

// ---------------------------------------------------------------- Connections: pick a Wi-Fi network on the display

// The password screen: an overlay with its own keyboard. What is typed lives only in s_pw.text
// until Join hands it to the network code, and is wiped when the overlay closes.
// The same overlay edits a name under Appearance: then `key` is the setting it saves to.
static struct { lv_obj_t *root, *field, *keys, *hint, *eye; char ssid[33], text[64]; int n, page, max; bool show, shift_once; const char *key; } s_pw;
static const char *s_pw_want;      // the setting the next pw_open() is for; NULL: a Wi-Fi password
static lv_obj_t *s_wifi_status;
static int s_wifi_scan_seen = -1, s_wifi_join_seen = -1;
static char s_wifi_tried[33];

static const char *const KEYS_LOWER[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n", "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
                                          "ABC", "z", "x", "c", "v", "b", "n", "m", "Del", "\n", "!?@", "Space", "#+=", "" };
static const char *const KEYS_UPPER[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n", "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
                                          "abc", "Z", "X", "C", "V", "B", "N", "M", "Del", "\n", "!?@", "Space", "#+=", "" };
static const char *const KEYS_DIGIT[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "@", "#", "$", "%", "&", "*", "-", "+", "=", "_", "\n",
                                          "!", "?", ".", ",", ":", ";", "'", "\"", "Del", "\n", "abc", "Space", "#+=", "" };
static const char *const KEYS_SIGNS[] = { "~", "`", "|", "\\", "/", "<", ">", "[", "]", "{", "\n", "}", "(", ")", "^", "\n",
                                          "abc", "Space", "!?@", "Del", "" };

static void pw_draw(void)
{
    if (!s_pw.root) return;
    char t[80];
    if (!s_pw.n) snprintf(t, sizeof(t), s_pw.key ? "Name" : "Password");
    else if (s_pw.show) snprintf(t, sizeof(t), "%s", s_pw.text);
    else { memset(t, '*', s_pw.n); t[s_pw.n] = 0; }
    lv_label_set_text(s_pw.field, t);
    lv_obj_set_style_text_color(s_pw.field, s_pw.n ? T_INK : T_FAINT, 0);
    char h[64];
    if (s_pw.key) snprintf(h, sizeof(h), "%d of %d characters", s_pw.n, s_pw.max);
    else snprintf(h, sizeof(h), s_pw.n < 8 ? "%d characters \xC2\xB7 a Wi-Fi password has at least 8" : "%d characters", s_pw.n);
    lv_label_set_text(s_pw.hint, h);
}

static void pw_page(int page)
{
    static const char *const *const MAP[4] = { KEYS_LOWER, KEYS_UPPER, KEYS_DIGIT, KEYS_SIGNS };
    s_pw.page = page;
    lv_buttonmatrix_set_map(s_pw.keys, (const char **)MAP[page]);
    int n = 0;
    for (const char *const *k = MAP[page]; (*k)[0]; k++) {
        if ((*k)[0] == '\n') continue;
        bool wide = strlen(*k) > 1 && (*k)[0] != '\\';
        lv_buttonmatrix_set_button_width(s_pw.keys, n, !strcmp(*k, "Space") ? 6 : wide ? 2 : 1);
        n++;
    }
}

static void pw_close(void)
{
    memset(s_pw.text, 0, sizeof(s_pw.text));
    s_pw.n = 0;
    if (s_pw.root) lv_obj_delete(s_pw.root);
    s_pw.root = NULL;
}

static void pw_back(lv_event_t *e) { pw_close(); }
static void pw_eye(lv_event_t *e)
{
    s_pw.show = !s_pw.show;
    lv_label_set_text(lv_obj_get_child(s_pw.eye, 0), s_pw.show ? "Hide" : "Show");
    pw_draw();
}

static void wifi_try(const char *ssid, const char *pass)
{
    strlcpy(s_wifi_tried, ssid, sizeof(s_wifi_tried));
    net_wifi_join(ssid, pass);
    s_wifi_join_seen = -1;
}

static void pw_join(lv_event_t *e)
{
    if (s_pw.key) {
        if (!s_pw.n) return;
        settings_set_str(s_pw.key, s_pw.text);
        pw_close();
        ui_show(UI_SCR_SETTINGS, false);
        return;
    }
    if (s_pw.n < 8) return;
    wifi_try(s_pw.ssid, s_pw.text);
    pw_close();
    ui_show(UI_SCR_SETTINGS, false);
}

static void pw_key(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target(e);
    uint32_t id = lv_buttonmatrix_get_selected_button(m);
    const char *k = id == LV_BUTTONMATRIX_BUTTON_NONE ? NULL : lv_buttonmatrix_get_button_text(m, id);
    if (!k) return;
    if (!strcmp(k, "Del")) { if (s_pw.n) s_pw.text[--s_pw.n] = 0; }
    else if (!strcmp(k, "ABC")) { s_pw.shift_once = true; pw_page(1); }
    else if (!strcmp(k, "abc")) pw_page(0);
    else if (!strcmp(k, "!?@")) pw_page(2);
    else if (!strcmp(k, "#+=")) pw_page(3);
    else if (s_pw.n < (s_pw.key ? s_pw.max : (int)sizeof(s_pw.text) - 1)) {
        s_pw.text[s_pw.n++] = !strcmp(k, "Space") ? ' ' : k[0];
        s_pw.text[s_pw.n] = 0;
        if (s_pw.page == 1 && s_pw.shift_once) pw_page(0);     // one capital, then small letters again
    }
    pw_draw();
}

static void pw_open(const char *ssid)
{
    pw_close();
    strlcpy(s_pw.ssid, ssid, sizeof(s_pw.ssid));
    s_pw.key = s_pw_want;
    s_pw_want = NULL;
    s_pw.show = s_pw.key != NULL;
    lv_obj_t *r = s_pw.root = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(r, T_BG, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(r, 24, 0);
    lv_obj_set_style_pad_row(r, 16, 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *top = row_box(r, 16);
    lv_obj_t *back = ui_pill_button(top, "Cancel", false);
    ui_tappable(back, pw_back, NULL);
    lv_obj_t *tt = ui_box(top, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_flex_grow(tt, 1);
    ui_eyebrow(tt, T_BLUE_FG, s_pw.key ? "Change the name" : "Join Wi-Fi network");
    lv_obj_t *nm = ui_text(tt, &font_bold_28, T_INK, ssid);
    lv_obj_set_width(nm, lv_pct(100));
    lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
    lv_obj_set_height(nm, lv_font_get_line_height(&font_bold_28));
    lv_obj_t *join = ui_pill_button(top, s_pw.key ? "Save" : "Join", true);
    ui_tappable(join, pw_join, NULL);

    lv_obj_t *box = row_box(r, 12);
    lv_obj_set_style_bg_color(box, T_PANEL, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 16, 0);
    lv_obj_set_style_border_color(box, T_BLUE, 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_pad_hor(box, 20, 0);
    lv_obj_set_style_pad_ver(box, 12, 0);
    s_pw.field = ui_text(box, &font_text_28, T_FAINT, "Password");
    lv_obj_set_flex_grow(s_pw.field, 1);
    lv_label_set_long_mode(s_pw.field, LV_LABEL_LONG_DOT);
    lv_obj_set_height(s_pw.field, lv_font_get_line_height(&font_text_28));
    s_pw.eye = ui_pill_button(box, "Show", false);
    lv_obj_set_style_pad_ver(s_pw.eye, 8, 0);
    ui_tappable(s_pw.eye, pw_eye, NULL);
    if (s_pw.key) lv_obj_add_flag(s_pw.eye, LV_OBJ_FLAG_HIDDEN);
    s_pw.hint = ui_text(r, &font_text_16, T_MUTED, "");

    lv_obj_t *k = s_pw.keys = lv_buttonmatrix_create(r);
    lv_obj_remove_style_all(k);
    lv_obj_set_width(k, lv_pct(100));
    lv_obj_set_flex_grow(k, 1);
    lv_obj_set_style_pad_row(k, 10, 0);
    lv_obj_set_style_pad_column(k, 10, 0);
    lv_obj_set_style_text_font(k, &font_text_28, LV_PART_ITEMS);
    lv_obj_set_style_text_color(k, T_INK, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(k, T_PANEL_HI, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(k, 14, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(k, T_BRAND_SOFT, LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(k, pw_key, LV_EVENT_VALUE_CHANGED, NULL);
    pw_page(0);
    pw_draw();
}

// Appearance: type one of the three names. The setting's key says which one.
static void name_open(const char *key)
{
    static const struct { const char *key, *title, *def; int max; } N[] = {
        { "brand", "Name at the top left", "tinyDeskOS", 16 }, { "name_work", "Work view", "Work", 10 }, { "name_me", "Personal view", "Personal", 10 } };
    for (int i = 0; i < 3; i++) {
        if (strcmp(key, N[i].key)) continue;
        s_pw_want = N[i].key;
        pw_open(N[i].title);
        s_pw.max = N[i].max;
        settings_get_str(N[i].key, s_pw.text, N[i].max + 1, N[i].def);
        s_pw.n = strlen(s_pw.text);
        pw_draw();
    }
}
static void on_name_edit(lv_event_t *e) { name_open(lv_event_get_user_data(e)); }
void preview_name_edit(const char *key) { name_open(key); }

void ui_wifi_close(void) { pw_close(); }
void preview_wifi_entry(const char *ssid, const char *typed, bool show)
{
    pw_open(ssid);
    strlcpy(s_wifi_tried, ssid, sizeof(s_wifi_tried));
    s_pw.n = snprintf(s_pw.text, sizeof(s_pw.text), "%s", typed);
    if (show) pw_eye(NULL); else pw_draw();
}

static void on_wifi_search(lv_event_t *e) { net_wifi_scan(); s_wifi_scan_seen = -1; }

static void on_wifi_pick(lv_event_t *e)
{
    static net_ap_t ap[NET_AP_MAX];
    int i = (int)(intptr_t)lv_event_get_user_data(e), n = net_wifi_found(ap, NET_AP_MAX);
    if (i >= n || net_wifi_join_state() == NET_JOIN_RUNNING) return;
    if (ap[i].secured) pw_open(ap[i].ssid); else wifi_try(ap[i].ssid, "");
}

static void wifi_status(char *t, size_t len)
{
    net_scan_t sc = net_wifi_scan_state();
    net_join_t jn = net_wifi_join_state();
    char now[33];
    net_wifi_name(now, sizeof(now));
    if (jn == NET_JOIN_RUNNING) snprintf(t, len, "Joining %s... this takes up to half a minute", s_wifi_tried);
    else if (sc == NET_SCAN_RUNNING) snprintf(t, len, "Searching for networks...");
    else if (jn == NET_JOIN_WRONG_PASS) snprintf(t, len, "%s did not accept the password. %s%s", s_wifi_tried, now[0] ? "Back on " : "", now);
    else if (jn == NET_JOIN_NOT_REACHED) snprintf(t, len, "%s could not be joined. %s%s", s_wifi_tried, now[0] ? "Back on " : "", now);
    else if (jn == NET_JOIN_DONE) snprintf(t, len, "Joined %s. It is used from now on", s_wifi_tried);
    else if (sc == NET_SCAN_FAILED) snprintf(t, len, "The search did not work. Try again in a moment");
    else if (sc == NET_SCAN_DONE) snprintf(t, len, "Tap a network to join it");
    else snprintf(t, len, "Search to see the networks in reach");
}

static void set_wifi(lv_obj_t *c)
{
    char now[33], ip[20], d[96];
    net_wifi_name(now, sizeof(now));
    net_ip_string(ip, sizeof(ip));
    if (demo_on()) { if (now[0]) strlcpy(now, DEMO_WIFI, sizeof(now)); strlcpy(ip, DEMO_IP, sizeof(ip)); }   // no network name or address in demo mode
    if (now[0] && net_is_connected()) snprintf(d, sizeof(d), "%s \xC2\xB7 signal %d dBm \xC2\xB7 %s", now, net_rssi(), ip);
    else if (now[0]) snprintf(d, sizeof(d), "%s \xC2\xB7 not connected right now", now);
    else snprintf(d, sizeof(d), "No network chosen yet");
    lv_obj_t *top = setting_row(c, "Wi-Fi", d);
    lv_obj_t *b = ui_pill_button(top, "Search", true);
    lv_obj_set_style_pad_ver(b, 10, 0);
    ui_tappable(b, on_wifi_search, NULL);
    char st[120];
    wifi_status(st, sizeof(st));
    net_join_t jn = net_wifi_join_state();
    ui_track(&s_wifi_status, ui_text(c, &font_text_16, jn == NET_JOIN_WRONG_PASS || jn == NET_JOIN_NOT_REACHED ? T_WARM : jn == NET_JOIN_DONE ? T_GOOD : T_MUTED, st));

    static net_ap_t ap[NET_AP_MAX];
    int n = demo_on() ? 0 : net_wifi_found(ap, NET_AP_MAX);          // the networks in reach are not listed in demo mode
    lv_obj_t *list = ui_box(c, LV_FLEX_FLOW_COLUMN, 6);
    lv_obj_set_width(list, lv_pct(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    for (int i = 0; i < n; i++) {
        bool cur = !strcmp(ap[i].ssid, now) && net_is_connected();
        lv_obj_t *r = row_box(list, 14);
        lv_obj_set_style_bg_color(r, T_PANEL_HI, 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(r, 14, 0);
        lv_obj_set_style_pad_hor(r, 16, 0);
        lv_obj_set_style_pad_ver(r, 12, 0);
        lv_obj_t *bars = ui_box(r, LV_FLEX_FLOW_ROW, 3);        // signal: one to four bars
        lv_obj_set_flex_align(bars, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
        lv_obj_set_height(bars, 22);
        int level = ap[i].rssi >= -55 ? 4 : ap[i].rssi >= -67 ? 3 : ap[i].rssi >= -78 ? 2 : 1;
        for (int k = 0; k < 4; k++) {
            lv_obj_t *bar = lv_obj_create(bars);
            lv_obj_remove_style_all(bar);
            lv_obj_set_size(bar, 5, 7 + k * 5);
            lv_obj_set_style_radius(bar, 2, 0);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(bar, k < level ? T_BLUE_FG : T_LINE, 0);
        }
        lv_obj_t *nm = ui_text(r, &font_text_20, T_INK, ap[i].ssid);
        lv_obj_set_flex_grow(nm, 1);
        lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        lv_obj_set_height(nm, lv_font_get_line_height(&font_text_20));
        if (cur) ui_text(r, &font_text_16, T_GOOD, "Connected");
        else ui_text(r, &font_text_16, T_MUTED, ap[i].secured ? "Password" : "Open");
        if (!cur) { ui_text(r, &font_icon_20, T_FAINT, IC_CHEVRON_RIGHT); ui_tappable(r, on_wifi_pick, (void *)(intptr_t)i); }
    }
    lv_obj_t *note = ui_wrap(c, &font_text_16, T_FAINT, "The password stays on this display. A new network is kept only once it connects; otherwise the display returns to the one it had. Updates and the log reach your Mac only while both are on the same network.");
    lv_obj_set_width(note, lv_pct(100));
}

// Once a second while Settings is open: redraw the page when a search or a join has finished.
static void wifi_tick(void)
{
    if (s_set_tab != SET_WIFI) return;
    int sc = net_wifi_scan_state(), jn = net_wifi_join_state();
    bool redraw = s_wifi_scan_seen >= 0 && (sc != s_wifi_scan_seen || jn != s_wifi_join_seen) && sc != NET_SCAN_RUNNING && jn != NET_JOIN_RUNNING;
    s_wifi_scan_seen = sc; s_wifi_join_seen = jn;
    if (redraw && !s_pw.root) { ui_show(UI_SCR_SETTINGS, false); return; }
    if (s_wifi_status) {
        char st[120];
        wifi_status(st, sizeof(st));
        if (strcmp(lv_label_get_text(s_wifi_status), st) != 0) lv_label_set_text(s_wifi_status, st);
    }
}

lv_obj_t *settings_build(void)
{
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new("Settings", SET_TAB[s_set_tab].name, &body);
    lv_obj_t *row = ui_box(body, g_ui_landscape ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN, UI_GAP);
    lv_obj_set_size(row, lv_pct(100), lv_pct(100));

    lv_obj_t *side = ui_card(row);                       // the tabs
    lv_obj_set_style_pad_all(side, 10, 0);
    lv_obj_set_style_pad_row(side, 4, 0);
    lv_obj_set_style_pad_column(side, 4, 0);
    if (g_ui_landscape) lv_obj_set_size(side, 250, lv_pct(100));
    else { lv_obj_set_size(side, lv_pct(100), LV_SIZE_CONTENT); lv_obj_set_flex_flow(side, LV_FLEX_FLOW_ROW_WRAP); }
    for (int i = 0; i < SET_TABS; i++) {
        lv_obj_t *t = ui_box(side, LV_FLEX_FLOW_ROW, 12);
        lv_obj_set_size(t, g_ui_landscape ? lv_pct(100) : LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_align(t, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_all(t, 10, 0);
        lv_obj_set_style_radius(t, 16, 0);
        if (i == s_set_tab) { lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(t, T_BRAND_SOFT, 0); }
        ui_chip(t, SET_TAB[i].icon, SET_TAB[i].tone, 32);
        ui_text(t, &font_text_18, i == s_set_tab ? T_INK : T_MUTED, SET_TAB[i].name);
        ui_tappable(t, on_set_tab, (void *)(intptr_t)i);
    }

    lv_obj_t *pane = ui_card(row);
    lv_obj_set_flex_grow(pane, 1);
    if (g_ui_landscape) lv_obj_set_height(pane, lv_pct(100)); else lv_obj_set_width(pane, lv_pct(100));
    lv_obj_set_style_pad_row(pane, 6, 0);
    lv_obj_add_flag(pane, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(pane, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(pane, LV_SCROLLBAR_MODE_AUTO);
    switch (s_set_tab) {
    case SET_LOOK:     set_look(pane); break;
    case SET_LOCK:     set_lock(pane); break;
    case SET_NOTIFY:   set_notify(pane); break;
    case SET_CALENDAR: set_calendar(pane); break;
    case SET_DATA:     set_data(pane); break;
    case SET_RESOURCES: set_resources(pane); break;
    case SET_DEVICE:   set_device(pane); break;
    case SET_PRIVACY:  set_privacy(pane); break;
    case SET_WIFI:     set_wifi(pane); break;
    case SET_ABOUT:    set_about(pane); break;
    default:           set_display(pane); break;
    }
    settings_tick();
    return scr;
}

void preview_settings_tab(int tab) { s_set_tab = tab; }

void settings_tick(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    char ip[20];
    net_ip_string(ip, sizeof(ip));
    if (demo_on()) strlcpy(ip, DEMO_IP, sizeof(ip));
    int64_t up = esp_timer_get_time() / 1000000;
    int r_n, r_avg, r_max;
    board_render_stats(&r_n, &r_avg, &r_max);
    if (s_info) lv_label_set_text_fmt(s_info,
        "tinyDeskOS %s\n"
        "Wi-Fi chip %s  ·  ESP32-P4 v%d.%d\n"
        "IP %s  ·  signal %d dBm\n"
        "Running for %lldh %02lldm\n"
        "Updates: %s\n"
        "Drawing: %d ms per frame on average, %d ms slowest",
        app->version, cp_update_version(), chip.revision / 100, chip.revision % 100,
        ip, net_rssi(), up / 3600, (up / 60) % 60, updater_status(), r_avg, r_max);
    resources_tick();
    brightness_show();
    wifi_tick();
    if (s_guard_lbl) {
        char g[160];
        guard_status(g, sizeof(g));
        if (strcmp(lv_label_get_text(s_guard_lbl), g) != 0) lv_label_set_text(s_guard_lbl, g);
    }
    if (s_data_lbl[0]) {
        const dash_data_t *d = data_get();
        const time_t when[6] = { d->cal_live ? d->t_cal : 0, d->tasks_live ? d->t_tasks : 0, d->hs_live ? d->t_hs : 0, d->pf_live ? d->pf_t1 : 0, d->t_mkt, d->t_wx };
        static const char *every[6] = { "every 10 min", "every 5 min", "every 10 min", "every 10-20 min", "every 5-30 min", "every 10 min" };
        static const char *how[4] = { "./deskos calendar", "./deskos slack", "./deskos hubspot", "owner/portfolio.txt, then ./deskos deploy" };
        for (int i = 0; i < 6; i++) {
            char t[96];
            if (i < 4 && !when[i] && !dash_source_connected(i + 1)) snprintf(t, sizeof(t), "Not set up \xC2\xB7 on your Mac: %s", how[i]);
            else data_age(t, sizeof(t), when[i], every[i]);
            if (s_data_lbl[i] && strcmp(lv_label_get_text(s_data_lbl[i]), t) != 0) lv_label_set_text(s_data_lbl[i], t);
        }
        if (s_refresh_lbl) {
            bool busy = s_refresh_at && time(NULL) - s_refresh_at < 20;
            const char *t = busy ? "Refreshing... times below change as each source answers" : "Fetches calendar, pipeline, portfolio, markets and weather again";
            if (strcmp(lv_label_get_text(s_refresh_lbl), t) != 0) lv_label_set_text(s_refresh_lbl, t);
        }
    }
    if (!s_log) return;
    netlog_entry_t log[10];
    size_t n = netlog_snapshot(log, 10);
    char out[10 * 96] = "";
    for (size_t k = 0; k < n; k++) {
        char line[96];
        const char *host = demo_on() && strstr(log[k].host, ".local") ? DEMO_MAC_NAME : log[k].host;     // not the owner's computer by name
        snprintf(line, sizeof(line), "%s%-4.7s %.44s  x%lu", k ? "\n" : "", log[k].method, host, (unsigned long)log[k].count);
        strlcat(out, line, sizeof(out));
    }
    lv_label_set_text(s_log, n ? out : "None yet");
}

// ---------------------------------------------------------------- notification centre

static void note_open(lv_event_t *e)
{
    ui_screen_t target = (ui_screen_t)(intptr_t)lv_event_get_user_data(e);
    lv_obj_delete_async(lv_obj_get_parent(lv_obj_get_parent(lv_event_get_current_target(e))));
    ui_show(target, true);
}

static void center_close(lv_event_t *e)
{
    lv_obj_t *t = lv_event_get_target(e);
    if (t == lv_event_get_current_target(e)) lv_obj_delete_async(t);
}

void notes_center_build(lv_obj_t *layer)
{
    lv_obj_t *scrim = lv_obj_create(layer);
    lv_obj_remove_style_all(scrim);
    lv_obj_set_size(scrim, g_ui_w, g_ui_h);
    lv_obj_set_style_bg_opa(scrim, LV_OPA_60, 0);
    lv_obj_set_style_bg_color(scrim, lv_color_black(), 0);
    lv_obj_add_flag(scrim, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scrim, center_close, LV_EVENT_CLICKED, NULL);

    lv_obj_t *sheet = ui_card(scrim);
    lv_obj_set_size(sheet, 560, g_ui_h - UI_BAR_H - 24);
    lv_obj_align(sheet, LV_ALIGN_TOP_RIGHT, -24, UI_BAR_H + 4);
    lv_obj_set_style_bg_color(sheet, T_BG_2, 0);
    lv_obj_set_style_bg_grad_dir(sheet, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_border_color(sheet, T_LINE, 0);
    lv_obj_set_style_shadow_width(sheet, 80, 0);
    lv_obj_set_style_shadow_color(sheet, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(sheet, LV_OPA_70, 0);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(sheet, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_row(sheet, 12, 0);
    ui_text(sheet, &font_title_32, T_INK, "Notifications");

    const ui_note_t *notes;
    int n = ui_notes(&notes);
    for (int i = n - 1; i >= 0; i--) {
        const ui_note_t *nt = &notes[i];
        lv_obj_t *c = ui_card(sheet);
        lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(c, 14, 0);
        lv_obj_set_style_pad_all(c, 16, 0);
        ui_tappable(c, note_open, (void *)(intptr_t)nt->target);
        chip_tone_t tone = nt->kind == NOTE_DEAL ? CHIP_WARM : nt->kind == NOTE_ALERT ? CHIP_WARN : CHIP_BLUE;
        ui_chip(c, nt->kind == NOTE_DEAL ? IC_HANDSHAKE : nt->kind == NOTE_MEETING ? IC_CALENDAR : nt->kind == NOTE_WEATHER ? IC_UMBRELLA : IC_TRIANGLE_ALERT, tone, 40);
        lv_obj_t *col = ui_box(c, LV_FLEX_FLOW_COLUMN, 4);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_t *h = row_box(col, 8);
        lv_obj_t *t = ui_text(h, &font_bold_20, T_INK, nt->title);
        lv_obj_set_flex_grow(t, 1);
        if (nt->unread) ui_dot(h, T_WARM, 8);
        ui_wrap(col, &font_text_16, T_MUTED, nt->body);
    }
    if (!n) ui_text(sheet, &font_text_18, T_MUTED, "You're all caught up.");
    ui_notes_mark_read();
}
