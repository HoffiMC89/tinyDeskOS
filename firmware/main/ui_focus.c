// Focus mode: a timed session during which notifications wait. Every session goes into the record
// in focus_log.c, which the statistics page reads.
#include "demo.h"
#include "owner_config.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "data.h"
#include "focus_log.h"
#include "guard.h"
#include "settings.h"
#include "ui_internal.h"
#include "meet_log.h"

typedef enum { F_IDLE, F_RUN, F_PAUSE, F_DONE } fstate_t;
#define END_FINISHED FOCUS_END_FINISHED
#define END_EARLY    FOCUS_END_EARLY
#define END_MEETING  FOCUS_END_MEETING
#define s_log_n      focus_log_count()
#define s_log_sample focus_log_is_sample()
#define log_add      focus_log_add

static fstate_t s_state;
static int s_pick = 50;             // minutes chosen on the start page
static int s_planned;               // minutes of the running session, extensions included
static time_t s_started, s_ends;    // while running
static time_t s_paused_at;
static int s_left_s;                // seconds left while paused
static int s_pauses, s_held;
static bool s_auto_paused, s_break;
static void finish(int how);
static char s_task[96];
static char s_area[24];             // the area word the next session is for (kept in the log only with the owner's switch on)
static int s_stats_tab;             // the statistics page's lower right card: 0 = by area, 1 = latest sessions
static bool area_on(void) { return demo_int("f_area", 0) != 0; }
static lv_obj_t *s_lbl_left, *s_arc, *s_lbl_clock, *s_lbl_held;

bool focus_running(void) { return s_state == F_RUN || s_state == F_PAUSE; }
bool focus_holding(void) { return focus_running() && !s_break; }
void focus_note_held(void) { s_held++; }
void focus_pick_task(const char *title, const char *area) { snprintf(s_task, sizeof(s_task), "%s", title ? title : ""); snprintf(s_area, sizeof(s_area), "%s", area ? area : ""); }

static int left_s(void)
{
    if (s_state == F_PAUSE) return s_left_s;
    long l = (long)(s_ends - time(NULL));
    return l > 0 ? (int)l : 0;
}

void focus_bar_text(char *out, size_t len)
{
    int l = left_s();
    snprintf(out, len, "%s %d:%02d", s_state == F_PAUSE ? "Paused" : "Focus", l / 60, l % 60);
}

static void fmt_dur(char *out, size_t len, int min)
{
    if (min < 60) snprintf(out, len, "%d min", min);
    else snprintf(out, len, "%d h %02d", min / 60, min % 60);
}

static void fmt_big(char *out, size_t len, int min) { snprintf(out, len, "%d:%02d", min / 60, min % 60); }

// ---------------------------------------------------------------- the log

static time_t day_start(time_t t, int days_back)
{
    struct tm lt;
    localtime_r(&t, &lt);
    lt.tm_mday -= days_back; lt.tm_hour = lt.tm_min = lt.tm_sec = 0; lt.tm_isdst = -1;
    return mktime(&lt);
}

// Minutes focused on the day `back` days ago, and how many sessions.
static int day_minutes(int back, int *sessions)
{
    time_t a = day_start(time(NULL), back), b = day_start(time(NULL), back - 1);
    int m = 0, n = 0;
    for (int i = 0; i < s_log_n; i++) if (focus_log_at(i)->start >= a && focus_log_at(i)->start < b) { m += focus_log_at(i)->actual; n++; }
    if (sessions) *sessions = n;
    return m;
}

static int week_minutes(void)
{
    struct tm lt; time_t now = time(NULL);
    localtime_r(&now, &lt);
    int since_monday = (lt.tm_wday + 6) % 7, m = 0;
    for (int b = 0; b <= since_monday; b++) m += day_minutes(b, NULL);
    return m;
}

// Days in a row with at least one session, weekends skipped, counting today only once it has one.
static int streak(void)
{
    int n = 0;
    for (int b = 0; b < 60; b++) {
        time_t t = day_start(time(NULL), b);
        struct tm lt; localtime_r(&t, &lt);
        int ses; day_minutes(b, &ses);
        if (ses) n++;
        else if (lt.tm_wday == 0 || lt.tm_wday == 6 || b == 0) continue;
        else break;
    }
    return n;
}

// ---------------------------------------------------------------- session control

static void start_session(int minutes)
{
    s_state = F_RUN;
    s_planned = minutes;
    s_started = time(NULL);
    s_ends = s_started + minutes * 60;
    s_pauses = s_held = 0;
    s_auto_paused = s_break = false;
}

static void finish(int how)
{
    int actual = s_planned - (left_s() + 59) / 60;
    if (how == END_FINISHED) actual = s_planned;
    if (s_break) { s_state = F_IDLE; s_task[0] = s_area[0] = 0; ui_show(UI_SCR_DASH, false); return; }
    if (actual > 0) log_add(s_started, s_planned, actual, how, s_pauses, area_on() ? focus_area_id(s_area) : 0);
    s_state = F_DONE;
    ui_show(UI_SCR_FOCUS, false);
}

static void pause_now(bool by_camera)
{
    s_left_s = left_s(); s_paused_at = time(NULL); s_state = F_PAUSE; s_pauses++; s_auto_paused = by_camera;
}

static void resume_now(void) { s_ends = time(NULL) + s_left_s; s_state = F_RUN; }

static void on_len(lv_event_t *e) { s_pick = (int)(intptr_t)lv_event_get_user_data(e); ui_show(UI_SCR_FOCUS, false); }
static void on_start(lv_event_t *e) { start_session((int)(intptr_t)lv_event_get_user_data(e)); ui_show(UI_SCR_FOCUS, false); }
static void on_more(lv_event_t *e) { s_planned += 10; if (s_state == F_PAUSE) s_left_s += 600; else s_ends += 600; ui_show(UI_SCR_FOCUS, false); }
static void on_end(lv_event_t *e) { finish(END_EARLY); }
static void on_resume(lv_event_t *e) { resume_now(); ui_show(UI_SCR_FOCUS, false); }
static void on_dash(lv_event_t *e) { if (s_state == F_DONE) { s_state = F_IDLE; s_task[0] = s_area[0] = 0; } ui_show(UI_SCR_DASH, true); }
static void on_stats(lv_event_t *e) { ui_show(UI_SCR_FOCUS_STATS, true); }
static void on_break(lv_event_t *e) { start_session(5); s_break = true; snprintf(s_task, sizeof(s_task), "Break"); ui_show(UI_SCR_FOCUS, false); }

// The meeting pop-up came up: the session is over, cut by the meeting.
void focus_meeting(void) { if (focus_running()) finish(END_MEETING); }

// Once a second, whatever screen is showing.
void focus_tick(ui_screen_t current)
{
    if (s_state == F_RUN) {
        if (left_s() <= 0) { finish(END_FINISHED); return; }
        int still = guard_still_s();
        if (settings_get_int("f_away", 1) && still >= 120) { pause_now(true); if (current == UI_SCR_FOCUS) ui_show(UI_SCR_FOCUS, false); return; }
    } else if (s_state == F_PAUSE && time(NULL) - s_paused_at > 30 * 60) {
        finish(END_EARLY); return;                      // away for half an hour: that session is over
    } else if (s_state == F_PAUSE && s_auto_paused) {
        int still = guard_still_s();
        if (still >= 0 && still < 10) { resume_now(); if (current == UI_SCR_FOCUS) ui_show(UI_SCR_FOCUS, false); return; }
    }
    if (current != UI_SCR_FOCUS || !focus_running()) return;
    int l = left_s();
    char buf[40];
    if (s_lbl_left && s_state == F_RUN) { snprintf(buf, sizeof(buf), "%d:%02d", l / 60, l % 60); lv_label_set_text(s_lbl_left, buf); }
    if (s_arc) lv_arc_set_value(s_arc, s_planned ? l * 1000 / (s_planned * 60) : 0);
    if (s_lbl_clock) { time_t now = time(NULL); fmt_hm(buf, sizeof(buf), now); lv_label_set_text(s_lbl_clock, buf); }
    if (s_lbl_held) {
        if (s_held) snprintf(buf, sizeof(buf), "%d notification%s waiting", s_held, s_held == 1 ? "" : "s");
        else snprintf(buf, sizeof(buf), "No notifications waiting");
        lv_label_set_text(s_lbl_held, buf);
    }
}

// ---------------------------------------------------------------- shared pieces

static lv_obj_t *bare_screen(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scr, T_BG, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    return scr;
}

static lv_obj_t *info_row(lv_obj_t *parent, const char *icon, lv_color_t icon_c, const char *text, lv_color_t text_c)
{
    lv_obj_t *r = ui_box(parent, LV_FLEX_FLOW_ROW, 14);
    lv_obj_set_width(r, lv_pct(100));
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_text(r, &font_icon_24, icon_c, icon);
    lv_obj_t *l = ui_text(r, &font_text_20, text_c, text);
    lv_obj_set_flex_grow(l, 1);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    return l;
}

// "Next: Sales Sync in 48 min", and whether it starts before `within_s` seconds are over.
static bool next_meeting(char *out, size_t len, int within_s)
{
    const dash_data_t *d = data_get();
    time_t now = time(NULL);
    for (int i = 0; i < d->n_meetings; i++) {
        if (d->meetings[i].start <= now) continue;
        char until[32];
        fmt_until(until, sizeof(until), d->meetings[i].start);
        snprintf(out, len, "%.40s %s", d->meetings[i].title, until);
        return d->meetings[i].start - now < within_s;
    }
    snprintf(out, len, "No more meetings today");
    return false;
}

// ---------------------------------------------------------------- start page

static void stat_line(lv_obj_t *parent, const char *label, const char *value)
{
    lv_obj_t *r = ui_box(parent, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_width(r, lv_pct(100));
    lv_obj_t *l = ui_text(r, &font_text_18, T_MUTED, label);
    lv_obj_set_flex_grow(l, 1);
    ui_text(r, &font_bold_20, T_INK, value);
}

// The areas offered on the start page. The owner's list is the setting "f_tabs" (one per line); until
// it is changed it holds five things a COO's week goes to, and the two companies.
#define TABS_MAX 12
#define TABS_STD OWN_FOCUS_AREAS      // the standard areas, from the config file
static char s_tab[TABS_MAX][24];
static int s_tabs;
static bool s_tabs_edit;            // the page for adding and removing areas is open
static char s_new[20];              // the area being typed there
static bool s_shift;
static lv_obj_t *s_new_lbl;

static void tabs_load(void)
{
    static char all[TABS_MAX * 25];
    if (demo_on()) strlcpy(all, DEMO_AREAS, sizeof(all));     // the owner's own list is not shown, and not changed
    else settings_get_str("f_tabs", all, sizeof(all), TABS_STD);
    s_tabs = 0;
    for (char *p = all; *p && s_tabs < TABS_MAX; ) {
        size_t n = strcspn(p, "\n");
        if (n) snprintf(s_tab[s_tabs++], sizeof(s_tab[0]), "%.*s", (int)n, p);
        p += n + (p[n] == '\n');
    }
}

static void tabs_save(void)
{
    if (demo_on()) return;
    static char all[TABS_MAX * 25];
    all[0] = 0;
    for (int i = 0; i < s_tabs; i++) { strlcat(all, s_tab[i], sizeof(all)); strlcat(all, "\n", sizeof(all)); }
    settings_set_str("f_tabs", s_tabs ? all : "\n");
}

static void on_area(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= s_tabs || !strcasecmp(s_area, s_tab[i])) s_area[0] = 0;      // a second tap takes it off again
    else { snprintf(s_area, sizeof(s_area), "%s", s_tab[i]); s_task[0] = 0; }
    ui_show(UI_SCR_FOCUS, false);
}

static void on_tabs_edit(lv_event_t *e) { s_tabs_edit = true; s_new[0] = 0; s_shift = true; ui_show(UI_SCR_FOCUS, false); }
static void on_tabs_done(lv_event_t *e) { s_tabs_edit = false; ui_show(UI_SCR_FOCUS, false); }
static void on_tabs_std(lv_event_t *e) { if (!demo_on()) settings_set_str("f_tabs", TABS_STD); ui_show(UI_SCR_FOCUS, false); }
static void on_tab_remove(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    tabs_load();
    if (i < 0 || i >= s_tabs) return;
    if (!strcasecmp(s_area, s_tab[i])) s_area[0] = 0;
    memmove(s_tab[i], s_tab[i + 1], sizeof(s_tab[0]) * (size_t)(s_tabs - 1 - i));
    s_tabs--;
    tabs_save();
    ui_show(UI_SCR_FOCUS, false);
}
static void on_tab_add(lv_event_t *e)
{
    int n = (int)strlen(s_new);
    while (n && s_new[n - 1] == ' ') s_new[--n] = 0;
    tabs_load();
    if (!n || s_tabs >= TABS_MAX) return;
    for (int i = 0; i < s_tabs; i++) if (!strcasecmp(s_tab[i], s_new)) { s_new[0] = 0; ui_show(UI_SCR_FOCUS, false); return; }
    strlcpy(s_tab[s_tabs++], s_new, sizeof(s_tab[0]));
    tabs_save();
    snprintf(s_area, sizeof(s_area), "%s", s_new);          // the new one is picked for the next session
    s_task[0] = 0;
    s_new[0] = 0; s_shift = true;
    ui_show(UI_SCR_FOCUS, false);
}

static void new_draw(void)
{
    if (!s_new_lbl) return;
    char t[40];
    snprintf(t, sizeof(t), "%s|", s_new);
    lv_label_set_text(s_new_lbl, t);
}

static const char *const TAB_KEYS[] = { "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n", "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
                                        "Aa", "z", "x", "c", "v", "b", "n", "m", "&", "Del", "\n", "Space", "" };
static void on_tab_key(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target(e);
    uint32_t id = lv_buttonmatrix_get_selected_button(m);
    const char *k = id == LV_BUTTONMATRIX_BUTTON_NONE ? NULL : lv_buttonmatrix_get_button_text(m, id);
    if (!k) return;
    int n = (int)strlen(s_new);
    if (!strcmp(k, "Del")) { if (n) s_new[--n] = 0; s_shift = !n || s_new[n - 1] == ' '; }
    else if (!strcmp(k, "Aa")) s_shift = !s_shift;
    else if (!strcmp(k, "Space")) { if (n && s_new[n - 1] != ' ' && n < (int)sizeof(s_new) - 1) { s_new[n] = ' '; s_new[n + 1] = 0; s_shift = true; } }
    else if (n < (int)sizeof(s_new) - 1) {
        s_new[n] = s_shift && k[0] >= 'a' && k[0] <= 'z' ? k[0] - 32 : k[0];       // a word starts with a capital; "Aa" switches the next letter
        s_new[n + 1] = 0;
        s_shift = false;
    }
    new_draw();
}

// The page behind "+ Edit": the list with a way to take an area off, a field for a new one, and a keyboard.
static lv_obj_t *tabs_build(void)
{
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new("Focus areas", "What a focus session can count towards. Sessions already recorded keep their area.", &body);
    tabs_load();
    lv_obj_t *top = ui_card(body);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_flex_grow(top, 1);
    lv_obj_set_style_pad_all(top, 16, 0);
    lv_obj_t *row = ui_box(top, LV_FLEX_FLOW_ROW, 10);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *box = ui_box(row, LV_FLEX_FLOW_ROW, 10);
    lv_obj_set_flex_grow(box, 1);
    lv_obj_set_height(box, 52);
    lv_obj_set_flex_align(box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_color(box, T_BG, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 14, 0);
    lv_obj_set_style_border_color(box, T_BRAND, 0);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_pad_hor(box, 16, 0);
    ui_eyebrow(box, T_BRAND, "New area");
    ui_track(&s_new_lbl, ui_text(box, &font_text_20, T_INK, ""));
    lv_obj_t *b = ui_pill_button(row, s_tabs >= TABS_MAX ? "List is full" : "Add", false);
    lv_obj_set_style_pad_ver(b, 12, 0);
    ui_tappable(b, on_tab_add, NULL);
    b = ui_pill_button(row, "Done", true);
    lv_obj_set_style_pad_ver(b, 12, 0);
    ui_tappable(b, on_tabs_done, NULL);

    char head[48];
    snprintf(head, sizeof(head), "Your areas \xC2\xB7 %d of %d \xC2\xB7 tap one to remove it", s_tabs, TABS_MAX);
    lv_obj_set_style_margin_top(ui_eyebrow(top, T_FAINT, head), 6, 0);
    lv_obj_t *ar = ui_box(top, LV_FLEX_FLOW_ROW_WRAP, 8);
    lv_obj_set_width(ar, lv_pct(100));
    for (int i = 0; i < s_tabs; i++) {
        lv_obj_t *c = ui_pill_button(ar, "", false);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(c, 10, 0);
        lv_obj_set_style_pad_hor(c, 16, 0);
        lv_obj_set_style_pad_ver(c, 9, 0);
        lv_label_set_text(lv_obj_get_child(c, 0), s_tab[i]);
        ui_text(c, &font_icon_20, T_WARM, IC_X);
        ui_tappable(c, on_tab_remove, (void *)(intptr_t)i);
    }
    lv_obj_t *sp = ui_box(top, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(sp, 1);
    lv_obj_t *foot = ui_box(top, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_width(foot, lv_pct(100));
    lv_obj_set_flex_align(foot, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_flex_grow(ui_wrap(foot, &font_text_16, T_MUTED, "A task you focus on brings its own area along, even when it is not on this list."), 1);
    b = ui_pill_button(foot, "Back to the standard seven", false);
    lv_obj_set_style_pad_ver(b, 9, 0);
    lv_obj_set_style_pad_hor(b, 16, 0);
    lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &font_text_16, 0);
    ui_tappable(b, on_tabs_std, NULL);

    lv_obj_t *k = lv_buttonmatrix_create(body);
    lv_obj_remove_style_all(k);
    lv_obj_set_size(k, lv_pct(100), 270);
    lv_obj_set_style_pad_row(k, 8, 0);
    lv_obj_set_style_pad_column(k, 8, 0);
    lv_obj_set_style_text_font(k, &font_text_28, LV_PART_ITEMS);
    lv_obj_set_style_text_color(k, T_INK, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(k, T_PANEL_HI, LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(k, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(k, 14, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(k, T_BRAND_SOFT, LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_buttonmatrix_set_map(k, (const char **)TAB_KEYS);
    lv_buttonmatrix_set_button_width(k, 19, 2);
    lv_buttonmatrix_set_button_width(k, 28, 2);
    lv_obj_add_event_cb(k, on_tab_key, LV_EVENT_VALUE_CHANGED, NULL);
    new_draw();
    return scr;
}

static void area_chip(lv_obj_t *parent, const char *name, bool on, int index)
{
    lv_obj_t *b = ui_pill_button(parent, name, false);
    lv_obj_set_style_pad_hor(b, 16, 0);
    lv_obj_set_style_pad_ver(b, 9, 0);
    if (on) { lv_obj_set_style_bg_color(b, T_BRAND_SOFT, 0); lv_obj_set_style_border_color(b, T_BRAND, 0); lv_obj_set_style_border_width(b, 2, 0); }
    ui_tappable(b, on_area, (void *)(intptr_t)index);
    if (on) lv_obj_set_style_bg_color(b, T_BRAND_SOFT, 0);
}

static lv_obj_t *start_build(void)
{
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new("Focus", "Notifications wait until the session is over. Meetings still come through.", &body);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_ROW);

    lv_obj_t *left = ui_card(body);
    lv_obj_set_height(left, lv_pct(100));
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_style_pad_all(left, 28, 0);
    lv_obj_set_style_pad_row(left, 14, 0);
    ui_eyebrow(left, T_FAINT, "How long");
    lv_obj_t *row = ui_box(left, LV_FLEX_FLOW_ROW, 14);
    lv_obj_set_width(row, lv_pct(100));
    static const struct { int min; const char *note; } L[] = { { 25, "A short push" }, { 50, "One solid block" }, { 90, "A long stretch" } };
    for (int i = 0; i < 3; i++) {
        bool on = L[i].min == s_pick;
        lv_obj_t *c = ui_card(row);
        lv_obj_set_flex_grow(c, 1);
        lv_obj_set_height(c, 168);
        lv_obj_set_style_pad_row(c, 2, 0);
        lv_obj_set_style_bg_color(c, on ? T_BRAND_SOFT : T_BG, 0);
        lv_obj_set_style_border_color(c, on ? T_BRAND : T_LINE, 0);
        lv_obj_set_style_border_width(c, on ? 2 : 1, 0);
        ui_tappable(c, on_len, (void *)(intptr_t)L[i].min);
        lv_obj_set_style_bg_color(c, on ? T_BRAND_SOFT : T_BG, 0);
        lv_obj_t *n = ui_box(c, LV_FLEX_FLOW_ROW, 8);
        lv_obj_set_flex_align(n, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
        char num[8];
        snprintf(num, sizeof(num), "%d", L[i].min);
        ui_text(n, &font_num_56, on ? T_BRAND : T_INK, num);
        lv_obj_set_style_pad_bottom(ui_text(n, &font_text_20, T_MUTED, "min"), 10, 0);
        ui_text(c, &font_text_18, T_MUTED, L[i].note);
    }

    lv_obj_set_style_margin_top(ui_eyebrow(left, T_FAINT, "Working on"), 12, 0);
    if (s_task[0]) ui_wrap(left, &font_bold_24, T_INK, s_task);
    else ui_wrap(left, &font_text_20, T_MUTED, "No task chosen. Open a task and tap \"Focus on this\" to start with its name.");

    if (area_on()) {                                         // what the session counts towards: the task's area, or one picked here
        lv_obj_t *ar = ui_box(left, LV_FLEX_FLOW_ROW_WRAP, 8);
        lv_obj_set_width(ar, lv_pct(100));
        lv_obj_set_flex_align(ar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_eyebrow(ar, T_FAINT, "Area");
        bool have = false;
        tabs_load();
        for (int i = 0; i < s_tabs; i++) {
            bool on = !strcasecmp(s_area, s_tab[i]);
            have |= on;
            area_chip(ar, s_tab[i], on, i);
        }
        if (s_area[0] && !have) area_chip(ar, s_area, true, -1);      // a task's own area that is not on the list
        lv_obj_t *add = ui_pill_button(ar, "+ Edit", false);
        lv_obj_set_style_pad_hor(add, 16, 0);
        lv_obj_set_style_pad_ver(add, 9, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(add, 0), T_BRAND, 0);
        ui_tappable(add, on_tabs_edit, NULL);
    }

    char nm[96], line[160];
    bool clash = next_meeting(nm, sizeof(nm), s_pick * 60);
    if (clash) snprintf(line, sizeof(line), "%s. The session stops when its pop-up shows.", nm);
    else snprintf(line, sizeof(line), "Next: %s. %d minutes fit.", nm, s_pick);
    if (!data_get()->n_meetings) snprintf(line, sizeof(line), "No more meetings today.");
    lv_obj_set_style_margin_top(info_row(left, IC_CALENDAR, clash ? T_WARN : T_BLUE_FG, line, clash ? T_WARN : T_MUTED), 0, 0);
    if (guard_still_s() >= 0 && settings_get_int("f_away", 1)) info_row(left, IC_EYE, T_MUTED, "Pauses by itself when you leave the desk for two minutes.", T_MUTED);

    lv_obj_t *sp = ui_box(left, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(sp, 1);
    char label[32];
    snprintf(label, sizeof(label), "Start %d min of focus", s_pick);
    lv_obj_t *go = ui_pill_button(left, label, true);
    lv_obj_set_style_pad_hor(go, 44, 0);
    lv_obj_set_style_pad_ver(go, 18, 0);
    ui_tappable(go, on_start, (void *)(intptr_t)s_pick);

    lv_obj_t *right = ui_card(body);
    lv_obj_set_size(right, 380, lv_pct(100));
    lv_obj_set_style_pad_all(right, 28, 0);
    ui_eyebrow(right, T_FAINT, "Today");
    int ses, today = day_minutes(0, &ses);
    char v[24], sub[40];
    fmt_big(v, sizeof(v), today);
    ui_text(right, &font_num_56, T_INK, v);
    snprintf(sub, sizeof(sub), "hours \xC2\xB7 %d session%s%s", ses, ses == 1 ? "" : "s", s_log_sample ? " \xC2\xB7 sample" : "");
    ui_text(right, &font_text_18, T_MUTED, sub);
    lv_obj_t *hr = ui_box(right, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_size(hr, lv_pct(100), 1);
    lv_obj_set_style_bg_color(hr, T_HAIR, 0);
    lv_obj_set_style_bg_opa(hr, LV_OPA_COVER, 0);
    lv_obj_set_style_margin_ver(hr, 10, 0);
    fmt_dur(v, sizeof(v), week_minutes());
    stat_line(right, "This week", v);
    snprintf(v, sizeof(v), "%d days", streak());
    stat_line(right, "Days in a row", v);
    sp = ui_box(right, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(sp, 1);
    lv_obj_t *st = ui_pill_button(right, "Statistics", false);
    lv_obj_set_width(st, lv_pct(100));
    ui_tappable(st, on_stats, NULL);
    return scr;
}

// ---------------------------------------------------------------- running and paused

static lv_obj_t *running_build(void)
{
    bool paused = s_state == F_PAUSE;
    lv_obj_t *scr = bare_screen();
    lv_obj_set_style_pad_all(scr, 48, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(scr, 64, 0);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    int l = left_s();
    lv_obj_t *ring = lv_obj_create(scr);
    lv_obj_remove_style_all(ring);
    lv_obj_set_size(ring, 520, 520);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *arc = lv_arc_create(ring);
    ui_track(&s_arc, arc);
    lv_obj_set_size(arc, 520, 520);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_range(arc, 0, 1000);
    lv_arc_set_value(arc, s_planned ? l * 1000 / (s_planned * 60) : 0);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, 18, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, T_PANEL_HI, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 18, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, paused ? T_FAINT : T_BRAND, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_obj_t *mid = ui_box(ring, LV_FLEX_FLOW_COLUMN, 16);
    lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_center(mid);
    char buf[48];
    ui_eyebrow(mid, paused ? T_WARN : T_BRAND, paused ? "Paused" : "Left");
    snprintf(buf, sizeof(buf), "%d:%02d", l / 60, l % 60);
    ui_track(&s_lbl_left, ui_text(mid, &font_clock_120, paused ? T_MUTED : T_INK, buf));
    snprintf(buf, sizeof(buf), "of %d minutes", s_planned);
    ui_text(mid, &font_text_20, T_MUTED, buf);

    lv_obj_t *col = ui_box(scr, LV_FLEX_FLOW_COLUMN, 14);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_height(col, lv_pct(100));
    lv_obj_t *top = ui_box(col, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *eb = ui_eyebrow(top, T_BRAND, "Focus");
    lv_obj_set_flex_grow(eb, 1);
    if (guard_camera_on()) lv_obj_set_style_shadow_width(ui_dot(top, T_BAD, 10), 0, 0);   // the sensor is on: always shown
    time_t now = time(NULL);
    fmt_hm(buf, sizeof(buf), now);
    ui_track(&s_lbl_clock, ui_text(top, &font_text_24, T_MUTED, buf));

    lv_obj_t *sp = ui_box(col, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(sp, 1);
    ui_wrap(col, &font_title_40, T_INK, s_task[0] ? s_task : "Deep work");
    if (paused) {
        char hm[8], line[96];
        fmt_hm(hm, sizeof(hm), s_paused_at);
        if (s_auto_paused) snprintf(line, sizeof(line), "You left the desk at %s. It goes on when you are back.", hm);
        else snprintf(line, sizeof(line), "Paused at %s.", hm);
        ui_wrap(col, &font_text_20, T_WARN, line);
    }
    lv_obj_t *gap = ui_box(col, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_height(gap, 10);
    char nm[96], line[128];
    bool clash = next_meeting(nm, sizeof(nm), l);
    snprintf(line, sizeof(line), "%s%s", data_get()->n_meetings ? "Next: " : "", nm);
    info_row(col, IC_CALENDAR, clash ? T_WARN : T_BLUE_FG, line, clash ? T_WARN : T_INK);
    if (s_held) snprintf(line, sizeof(line), "%d notification%s waiting", s_held, s_held == 1 ? "" : "s");
    else snprintf(line, sizeof(line), "No notifications waiting");
    ui_track(&s_lbl_held, info_row(col, IC_BELL, s_held ? T_WARM : T_MUTED, line, T_INK));
    fmt_hm(buf, sizeof(buf), paused ? now + l : s_ends);
    snprintf(line, sizeof(line), "Done at %s%s", buf, paused ? " if you go on now" : "");
    info_row(col, IC_CLOCK, T_MUTED, line, T_INK);
    sp = ui_box(col, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(sp, 1);

    lv_obj_t *btn = ui_box(col, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_width(btn, lv_pct(100));
    if (paused) ui_tappable(ui_pill_button(btn, "Go on now", true), on_resume, NULL);
    ui_tappable(ui_pill_button(btn, "+10 min", false), on_more, NULL);
    ui_tappable(ui_pill_button(btn, "End early", false), on_end, NULL);
    ui_tappable(ui_pill_button(btn, "Dashboard", false), on_dash, NULL);
    return scr;
}

// ---------------------------------------------------------------- finished

static lv_obj_t *done_build(void)
{
    lv_obj_t *scr = bare_screen();
    lv_obj_set_style_pad_all(scr, 40, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(scr, 40, 0);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    const focus_rec_t *r = s_log_n ? focus_log_at(s_log_n - 1) : NULL;
    lv_obj_t *left = ui_box(scr, LV_FLEX_FLOW_COLUMN, 10);
    lv_obj_set_width(left, 520);
    ui_chip(left, IC_CIRCLE_CHECK, CHIP_GOOD, 64);
    char line[128], v[24];
    snprintf(line, sizeof(line), "%d minutes done", r ? r->actual : 0);
    lv_obj_set_style_margin_top(ui_wrap(left, &font_title_40, T_INK, line), 12, 0);
    if (r && r->end == END_MEETING) ui_wrap(left, &font_text_20, T_MUTED, "Stopped for your meeting.");
    if (r && r->end == END_EARLY) { snprintf(line, sizeof(line), "Ended early, %d minutes were planned.", r->planned); ui_wrap(left, &font_text_20, T_MUTED, line); }
    if (s_task[0]) ui_wrap(left, &font_text_20, T_MUTED, s_task);
    int ses, today = day_minutes(0, &ses);
    fmt_dur(v, sizeof(v), today);
    snprintf(line, sizeof(line), "Session %d today \xC2\xB7 %s focused \xC2\xB7 %d days in a row", ses, v, streak());
    lv_obj_set_style_margin_top(ui_wrap(left, &font_text_18, T_BRAND, line), 6, 0);
    lv_obj_t *btn = ui_box(left, LV_FLEX_FLOW_ROW_WRAP, 12);
    lv_obj_set_width(btn, lv_pct(100));
    lv_obj_set_style_pad_row(btn, 12, 0);
    lv_obj_set_style_margin_top(btn, 26, 0);
    ui_tappable(ui_pill_button(btn, "5 min break", true), on_break, NULL);
    ui_tappable(ui_pill_button(btn, "Dashboard", false), on_dash, NULL);
    ui_tappable(ui_pill_button(btn, "Statistics", false), on_stats, NULL);

    lv_obj_t *card = ui_card(scr);
    lv_obj_set_flex_grow(card, 1);
    lv_obj_set_height(card, lv_pct(100));
    lv_obj_set_style_pad_all(card, 26, 0);
    lv_obj_set_style_pad_row(card, 12, 0);
    const ui_note_t *notes;
    int n = ui_notes(&notes), shown = 0, waiting = 0;
    for (int i = 0; i < n; i++) waiting += notes[i].when >= (long)s_started;
    snprintf(line, sizeof(line), "While you were focused \xC2\xB7 %d", waiting);
    ui_eyebrow(card, T_FAINT, line);
    for (int i = n - 1; i >= 0 && shown < 5; i--) {
        const ui_note_t *nt = &notes[i];
        if (nt->when < (long)s_started) continue;
        lv_obj_t *row = ui_box(card, LV_FLEX_FLOW_ROW, 14);
        lv_obj_set_width(row, lv_pct(100));
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_ver(row, 6, 0);
        chip_tone_t tone = nt->kind == NOTE_DEAL ? CHIP_WARM : nt->kind == NOTE_ALERT ? CHIP_WARN : CHIP_BLUE;
        ui_chip(row, nt->kind == NOTE_DEAL ? IC_HANDSHAKE : nt->kind == NOTE_MEETING ? IC_CALENDAR : nt->kind == NOTE_WEATHER ? IC_UMBRELLA : IC_TRIANGLE_ALERT, tone, 44);
        lv_obj_t *c = ui_box(row, LV_FLEX_FLOW_COLUMN, 2);
        lv_obj_set_flex_grow(c, 1);
        lv_obj_t *t = ui_text(c, &font_bold_20, T_INK, nt->title);
        lv_obj_set_width(t, lv_pct(100));
        lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
        lv_obj_t *b = ui_text(c, &font_text_16, T_MUTED, nt->body);
        lv_obj_set_width(b, lv_pct(100));
        lv_label_set_long_mode(b, LV_LABEL_LONG_DOT);
        char hm[8];
        fmt_hm(hm, sizeof(hm), (time_t)nt->when);
        ui_text(row, &font_mono_13, T_FAINT, hm);
        shown++;
    }
    if (!shown) {
        lv_obj_t *sp = ui_box(card, LV_FLEX_FLOW_ROW, 0);
        lv_obj_set_flex_grow(sp, 1);
        ui_text(card, &font_bold_24, T_INK, "Nothing came in");
        ui_text(card, &font_text_18, T_MUTED, "No notifications were held back.");
        sp = ui_box(card, LV_FLEX_FLOW_ROW, 0);
        lv_obj_set_flex_grow(sp, 1);
    }
    return scr;
}

lv_obj_t *focus_build(void)
{
    s_lbl_left = s_arc = s_lbl_clock = s_lbl_held = NULL;
    s_new_lbl = NULL;
    if (focus_running() || s_state == F_DONE || !area_on()) s_tabs_edit = false;
    return focus_running() ? running_build() : s_state == F_DONE ? done_build() : s_tabs_edit ? tabs_build() : start_build();
}

// ---------------------------------------------------------------- statistics

static void stat_card(lv_obj_t *row, const char *label, const char *value, const char *note)
{
    lv_obj_t *c = ui_card(row);
    lv_obj_set_flex_grow(c, 1);
    lv_obj_set_height(c, lv_pct(100));
    lv_obj_set_style_pad_all(c, 20, 0);
    lv_obj_set_style_pad_row(c, 2, 0);
    ui_eyebrow(c, T_FAINT, label);
    ui_text(c, &font_num_40, T_INK, value);
    ui_text(c, &font_text_16, T_MUTED, note);
}

static void on_stats_tab(lv_event_t *e) { s_stats_tab = (int)(intptr_t)lv_event_get_user_data(e); ui_show(UI_SCR_FOCUS_STATS, false); }

// Minutes per area since Monday, the largest first; sessions without an area come last.
static void by_area(lv_obj_t *scr, lv_obj_t *card)
{
    struct tm lt; time_t now = time(NULL);
    localtime_r(&now, &lt);
    time_t from = day_start(now, (lt.tm_wday + 6) % 7);
    int min[FOCUS_AREAS + 1] = { 0 }, top = 0, total = 0;
    for (int i = 0; i < s_log_n; i++) {
        const focus_rec_t *r = focus_log_at(i);
        if ((time_t)r->start < from) continue;
        min[r->area <= FOCUS_AREAS ? r->area : 0] += r->actual;
        total += r->actual;
    }
    if (!total) { ui_wrap(card, &font_text_18, T_MUTED, "No focus yet this week. Sessions started from a task count towards its area."); return; }
    for (int a = 0; a <= FOCUS_AREAS; a++) if (min[a] > top) top = min[a];
    lv_obj_update_layout(scr);
    int fit = (lv_obj_get_content_height(card) - 46) / 38, w = lv_obj_get_content_width(card) - 120 - 86 - 24;
    for (int shown = 0; shown < fit; shown++) {
        int best = -1;
        for (int a = 1; a <= FOCUS_AREAS; a++) if (min[a] > 0 && (best < 0 || min[a] > min[best])) best = a;
        if (best < 0) { if (min[0] <= 0) break; best = 0; }
        lv_obj_t *rw = ui_box(card, LV_FLEX_FLOW_ROW, 12);
        lv_obj_set_size(rw, lv_pct(100), 38);
        lv_obj_set_flex_align(rw, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *nm = ui_text(rw, &font_text_18, best ? T_INK : T_MUTED, best ? focus_area_name(best) : "No area");
        lv_obj_set_width(nm, 120);
        lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
        lv_obj_set_height(nm, lv_font_get_line_height(&font_text_18));
        lv_obj_t *track = ui_box(rw, LV_FLEX_FLOW_ROW, 0);
        lv_obj_set_size(track, w, 12);
        lv_obj_set_style_radius(track, 6, 0);
        lv_obj_set_style_bg_color(track, T_PANEL_HI, 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
        lv_obj_t *fill = ui_box(track, LV_FLEX_FLOW_ROW, 0);
        lv_obj_set_size(fill, 12 + (w - 12) * min[best] / top, 12);
        lv_obj_set_style_radius(fill, 6, 0);
        lv_obj_set_style_bg_color(fill, best ? T_BRAND : T_FAINT, 0);
        lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
        char v[24];
        fmt_dur(v, sizeof(v), min[best]);
        lv_obj_t *d = ui_text(rw, &font_mono_13, T_MUTED, v);
        lv_obj_set_width(d, 86);
        lv_obj_set_style_text_align(d, LV_TEXT_ALIGN_RIGHT, 0);
        min[best] = -1;
    }
}

// How the meeting warnings were answered in the last 14 days. On time = the one-minute countdown was
// acknowledged before the meeting began.
static void meetings_card(lv_obj_t *scr, lv_obj_t *card)
{
    time_t from = day_start(time(NULL), 13);
    int n = meet_log_count(), all = 0, on_time = 0, late = 0, late_s = 0, missed = 0, head = 0, head_ok = 0;
    for (int i = 0; i < n; i++) {
        const meet_rec_t *r = meet_log_at(i);
        if ((time_t)r->start < from) continue;
        if (r->head) { head++; head_ok += r->head == MEET_ACKED; }
        if (!r->count) continue;
        all++;
        if (r->count == MEET_EXPIRED) missed++;
        else if (r->count_s >= 0) on_time++;
        else { late++; late_s += -r->count_s; }
    }
    if (!all && !head) { ui_wrap(card, &font_text_18, T_MUTED, "Nothing yet. Each meeting warning you acknowledge, or let pass, is counted here."); return; }
    lv_obj_t *top = ui_box(card, LV_FLEX_FLOW_ROW, 12);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    char v[16], t[96];
    snprintf(v, sizeof(v), "%d%%", all ? on_time * 100 / all : 0);
    ui_text(top, &font_num_40, T_INK, v);
    snprintf(t, sizeof(t), "on time \xC2\xB7 %d of %d meetings, 14 days", on_time, all);
    lv_obj_set_style_pad_bottom(ui_text(top, &font_text_16, T_MUTED, t), 6, 0);
    const struct { const char *label; lv_color_t c; char text[64]; } R[3] = {
        { "Late", T_WARM, "" }, { "Countdown not acknowledged", T_MUTED, "" }, { "Five-minute warning acknowledged", T_MUTED, "" } };
    char val[3][64];
    if (late) snprintf(val[0], sizeof(val[0]), "%d \xC2\xB7 by %d s on average", late, late_s / late); else snprintf(val[0], sizeof(val[0]), "0");
    snprintf(val[1], sizeof(val[1]), "%d", missed);
    snprintf(val[2], sizeof(val[2]), "%d of %d", head_ok, head);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *rw = ui_box(card, LV_FLEX_FLOW_ROW, 8);
        lv_obj_set_size(rw, lv_pct(100), 32);
        lv_obj_set_flex_align(rw, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_flex_grow(ui_text(rw, &font_text_16, T_MUTED, R[i].label), 1);
        ui_text(rw, &font_text_18, i == 0 && late ? T_WARM : T_INK, val[i]);
    }
    lv_obj_update_layout(scr);
    int fit = (lv_obj_get_content_height(card) - 46 - 56 - 96) / 36;
    for (int i = n - 1, shown = 0; i >= 0 && shown < fit; i--) {
        const meet_rec_t *r = meet_log_at(i);
        if (!r->count) continue;
        lv_obj_t *rw = ui_box(card, LV_FLEX_FLOW_ROW, 10);
        lv_obj_set_size(rw, lv_pct(100), 36);
        lv_obj_set_flex_align(rw, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        char when[24], hm[8], d[8];
        struct tm lt; time_t st = r->start; localtime_r(&st, &lt);
        fmt_hm(hm, sizeof(hm), st);
        strftime(d, sizeof(d), "%a", &lt);
        snprintf(when, sizeof(when), "%s %s", st >= day_start(time(NULL), 0) ? "Today" : d, hm);
        lv_obj_set_flex_grow(ui_text(rw, &font_mono_16, T_MUTED, when), 1);
        if (r->count == MEET_EXPIRED) ui_badge(rw, "NOT ACKNOWLEDGED", T_MUTED, T_PANEL_HI);
        else if (r->count_s >= 0) { snprintf(t, sizeof(t), "ON TIME \xC2\xB7 %d S TO SPARE", r->count_s); ui_badge(rw, t, T_GOOD, T_GOOD_SOFT); }
        else { snprintf(t, sizeof(t), "%d S LATE", -r->count_s); ui_badge(rw, t, T_WARM, T_WARM_SOFT); }
        shown++;
    }
}

lv_obj_t *focus_stats_build(void)
{
    lv_obj_t *body;
    lv_obj_t *scr = ui_screen_new("Statistics", s_log_sample ? "Sample sessions" : !s_log_n ? "No sessions yet. They are kept on this display." : "Kept on this display \xC2\xB7 copy to the Mac with deskos focus-export", &body);
    time_t now = time(NULL);
    char v[24], note[48];

    lv_obj_t *row = ui_box(body, LV_FLEX_FLOW_ROW, UI_GAP);
    lv_obj_set_size(row, lv_pct(100), 128);
    int ses, today = day_minutes(0, &ses);
    fmt_big(v, sizeof(v), today); snprintf(note, sizeof(note), "hours \xC2\xB7 %d session%s", ses, ses == 1 ? "" : "s");
    stat_card(row, "Today", v, note);
    int days14 = 0, total14 = 0, fin = 0, all = 0, mins[14], peak = 60;
    for (int b = 0; b < 14; b++) { mins[b] = day_minutes(b, NULL); total14 += mins[b]; days14 += mins[b] > 0; if (mins[b] > peak) peak = mins[b]; }
    fmt_big(v, sizeof(v), week_minutes());
    stat_card(row, "This week", v, "hours \xC2\xB7 Monday to today");
    snprintf(v, sizeof(v), "%d", streak());
    stat_card(row, "Days in a row", v, "weekends do not break it");
    for (int i = 0; i < s_log_n; i++) if (focus_log_at(i)->start >= day_start(now, 13)) { all++; fin += focus_log_at(i)->end == END_FINISHED; }
    snprintf(v, sizeof(v), "%d%%", all ? fin * 100 / all : 0);
    snprintf(note, sizeof(note), "%d of %d sessions finished", fin, all);
    stat_card(row, "Finished", v, note);

    lv_obj_t *low = ui_box(body, LV_FLEX_FLOW_ROW, UI_GAP);
    lv_obj_set_width(low, lv_pct(100));
    lv_obj_set_flex_grow(low, 1);

    // minutes per day, the last 14 days, today on the right
    lv_obj_t *ch = ui_card(low);
    lv_obj_set_flex_grow(ch, 1);
    lv_obj_set_height(ch, lv_pct(100));
    lv_obj_t *head = ui_box(ch, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_width(head, lv_pct(100));
    lv_obj_t *e = ui_eyebrow(head, T_FAINT, "Last 14 days");
    lv_obj_set_flex_grow(e, 1);
    fmt_dur(v, sizeof(v), days14 ? total14 / days14 : 0);
    snprintf(note, sizeof(note), "%s on a day with focus", v);
    ui_text(head, &font_text_16, T_MUTED, s_log_n ? note : "Nothing yet");
    lv_obj_t *bars = ui_box(ch, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_width(bars, lv_pct(100));
    lv_obj_set_flex_grow(bars, 1);
    lv_obj_set_flex_align(bars, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_update_layout(scr);
    int room = lv_obj_get_content_height(bars) - 24 - 22 - 8;
    for (int b = 13; b >= 0; b--) {
        lv_obj_t *c = ui_box(bars, LV_FLEX_FLOW_COLUMN, 4);
        lv_obj_set_flex_grow(c, 1);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        char top[12] = "";
        if (mins[b] >= 60) snprintf(top, sizeof(top), "%d:%02d", mins[b] / 60, mins[b] % 60); else if (mins[b]) snprintf(top, sizeof(top), "%d", mins[b]);
        ui_text(c, &font_mono_13, b ? T_FAINT : T_INK, top);
        lv_obj_t *bar = lv_obj_create(c);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, lv_pct(100), mins[b] ? 6 + mins[b] * (room - 6) / peak : 3);
        lv_obj_set_style_radius(bar, 8, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, !mins[b] ? T_HAIR : b ? T_BRAND_DEEP : T_BRAND, 0);
        time_t t = day_start(now, b); struct tm lt; localtime_r(&t, &lt);
        static const char *WD[] = { "Su", "Mo", "Tu", "We", "Th", "Fr", "Sa" };
        ui_text(c, &font_mono_13, b ? T_FAINT : T_INK, b ? WD[lt.tm_wday] : "Today");
    }

    lv_obj_t *right = ui_box(low, LV_FLEX_FLOW_COLUMN, UI_GAP);
    lv_obj_set_size(right, 470, lv_pct(100));

    // which hours of the day the minutes fall into
    lv_obj_t *hc = ui_card(right);
    lv_obj_set_width(hc, lv_pct(100));
    lv_obj_set_style_pad_all(hc, 20, 0);
    int hour[24] = { 0 }, hpeak = 1, best = 9;
    for (int i = 0; i < s_log_n; i++) {
        struct tm lt; time_t st = focus_log_at(i)->start; localtime_r(&st, &lt);
        for (int m = 0; m < focus_log_at(i)->actual; m++) hour[(lt.tm_hour + (lt.tm_min + m) / 60) % 24]++;
    }
    for (int h = 0; h < 24; h++) if (hour[h] > hpeak) { hpeak = hour[h]; best = h; }
    head = ui_box(hc, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_width(head, lv_pct(100));
    e = ui_eyebrow(head, T_FAINT, "Your best hours");
    lv_obj_set_flex_grow(e, 1);
    snprintf(note, sizeof(note), "Most between %d and %d", best, best + 1);
    if (s_log_n) ui_text(head, &font_text_16, T_MUTED, note); else best = -1;
    lv_obj_t *strip = ui_box(hc, LV_FLEX_FLOW_ROW, 4);
    lv_obj_set_width(strip, lv_pct(100));
    for (int h = 7; h <= 19; h++) {
        lv_obj_t *c = ui_box(strip, LV_FLEX_FLOW_COLUMN, 4);
        lv_obj_set_flex_grow(c, 1);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *cell = lv_obj_create(c);
        lv_obj_remove_style_all(cell);
        lv_obj_set_size(cell, lv_pct(100), 40);
        lv_obj_set_style_radius(cell, 8, 0);
        lv_obj_set_style_bg_color(cell, hour[h] ? T_BRAND : T_PANEL_HI, 0);
        lv_obj_set_style_bg_opa(cell, hour[h] ? 50 + hour[h] * 205 / hpeak : LV_OPA_COVER, 0);
        char hs[4];
        snprintf(hs, sizeof(hs), "%d", h);
        ui_text(c, &font_mono_13, h == best ? T_INK : T_FAINT, hs);
    }

    // by area this week, or the latest sessions, newest first
    lv_obj_t *lc = ui_card(right);
    lv_obj_set_width(lc, lv_pct(100));
    lv_obj_set_flex_grow(lc, 1);
    lv_obj_set_style_pad_all(lc, 20, 0);
    lv_obj_set_style_pad_row(lc, 0, 0);
    bool areas = area_on() || s_log_sample;
    if (!areas && s_stats_tab == 0) s_stats_tab = 1;
    lv_obj_t *tb = ui_box(lc, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_width(tb, lv_pct(100));
    lv_obj_set_style_margin_bottom(tb, 8, 0);
    static const char *TAB[] = { "By area", "Sessions", "Meetings" };
    for (int t = areas ? 0 : 1; t < 3; t++) {
        lv_obj_t *b = ui_pill_button(tb, TAB[t], false);
        lv_obj_set_style_pad_hor(b, 14, 0);
        lv_obj_set_style_pad_ver(b, 7, 0);
        lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &font_text_16, 0);
        if (t == s_stats_tab) { lv_obj_set_style_bg_color(b, T_BRAND_SOFT, 0); lv_obj_set_style_border_color(b, T_BRAND, 0); }
        ui_tappable(b, on_stats_tab, (void *)(intptr_t)t);
        if (t == s_stats_tab) lv_obj_set_style_bg_color(b, T_BRAND_SOFT, 0);
    }
    if (s_stats_tab == 0) { by_area(scr, lc); return scr; }
    if (s_stats_tab == 2) { meetings_card(scr, lc); return scr; }
    lv_obj_update_layout(scr);
    int fit = (lv_obj_get_content_height(lc) - 46) / 44;
    if (!s_log_n) ui_wrap(lc, &font_text_18, T_MUTED, "Your first session will show up here. Start one with the Focus button on the dashboard.");
    for (int i = s_log_n - 1, shown = 0; i >= 0 && shown < fit; i--, shown++) {
        const focus_rec_t *r = focus_log_at(i);
        lv_obj_t *rw = ui_box(lc, LV_FLEX_FLOW_ROW, 10);
        lv_obj_set_size(rw, lv_pct(100), 44);
        lv_obj_set_flex_align(rw, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        char when[24], hm[8], len[24];
        fmt_hm(hm, sizeof(hm), r->start);
        if (r->start >= day_start(now, 0)) snprintf(when, sizeof(when), "Today %s", hm);
        else { struct tm lt; time_t st = r->start; localtime_r(&st, &lt); char d[8]; strftime(d, sizeof(d), "%a", &lt); snprintf(when, sizeof(when), "%s %s", d, hm); }
        lv_obj_set_width(ui_text(rw, &font_mono_16, T_MUTED, when), 118);
        if (r->actual == r->planned) snprintf(len, sizeof(len), "%d min", r->actual); else snprintf(len, sizeof(len), "%d of %d min", r->actual, r->planned);
        lv_obj_t *l = ui_text(rw, &font_text_18, T_INK, len);
        lv_obj_set_flex_grow(l, 1);
        if (r->end == END_FINISHED) ui_badge(rw, "FINISHED", T_GOOD, T_GOOD_SOFT);
        else if (r->end == END_EARLY) ui_badge(rw, "ENDED EARLY", T_WARN, T_WARN_SOFT);
        else ui_badge(rw, "MEETING", T_BLUE_FG, T_BLUE_SOFT);
    }
    return scr;
}

// For the Mac preview: put the session into a given state.
void preview_focus_tabs(bool edit, const char *typed) { s_tabs_edit = edit; snprintf(s_new, sizeof(s_new), "%s", typed); }
void preview_focus_area(const char *area, int tab) { snprintf(s_area, sizeof(s_area), "%s", area); s_stats_tab = tab; }
void preview_focus(int state, int planned, int left, const char *task, int held)
{
    time_t now = time(NULL);
    snprintf(s_task, sizeof(s_task), "%s", task ? task : "");
    s_state = (fstate_t)state; s_planned = planned; s_pick = planned ? planned : 50;
    s_started = now - (planned * 60 - left); s_ends = now + left; s_left_s = left;
    s_paused_at = now - 4 * 60; s_auto_paused = true; s_pauses = state == F_PAUSE; s_held = held;
    if (state == F_DONE) log_add(s_started, planned, planned - left / 60, left ? END_EARLY : END_FINISHED, 0, 0);
}
