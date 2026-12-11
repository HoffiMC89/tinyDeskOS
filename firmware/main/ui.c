// tinyDeskOS shell: screens and navigation, top bars, notification toasts and store, night mode.
#include "demo.h"
#include <stdlib.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "esp_log.h"
#include "data.h"
#include "guard.h"
#include "net.h"
#include "settings.h"
#include "ui_internal.h"
#include "meet_log.h"

bool g_ui_landscape;
int32_t g_ui_w, g_ui_h;

static lv_display_t *s_disp;
static ui_screen_t s_current = UI_SCR_DASH;
static lv_obj_t *s_bar_time, *s_bar_wifi, *s_bar_bell_dot, *s_bar_cam;
static lv_obj_t *s_toast;

// ---------------------------------------------------------------- notification store

#define NOTES_MAX 20
// Two lists: the owner's, and a made-up one that is on show in demo mode. What arrives from the
// owner's sources during demo mode goes into the owner's list unseen and is there afterwards.
static bool s_demo_note;                 // the notification being raised is demo mode's own
static ui_note_t s_notes_real[NOTES_MAX], *s_notes_demo;       // demo mode's list: made when first needed, in external memory
static int s_note_n_real, s_note_n_demo;

bool ui_demo_room(void)
{
#ifdef ESP_PLATFORM
    if (!s_notes_demo) s_notes_demo = heap_caps_calloc(NOTES_MAX, sizeof(ui_note_t), MALLOC_CAP_SPIRAM);
#else
    if (!s_notes_demo) s_notes_demo = calloc(NOTES_MAX, sizeof(ui_note_t));
#endif
    return s_notes_demo != NULL;
}
#define s_notes  (demo_on() ? s_notes_demo : s_notes_real)
#define s_note_n (*(demo_on() ? &s_note_n_demo : &s_note_n_real))

int ui_notes(const ui_note_t **out) { *out = s_notes; return s_note_n; }
int ui_unread_count(void) { int n = 0; for (int i = 0; i < s_note_n; i++) n += s_notes[i].unread; return n; }
void ui_notes_mark_read(void)
{
    for (int i = 0; i < s_note_n; i++) s_notes[i].unread = false;
    if (s_bar_bell_dot) lv_obj_add_flag(s_bar_bell_dot, LV_OBJ_FLAG_HIDDEN);
}

// ---------------------------------------------------------------- top bars

static void open_settings(lv_event_t *e) { ui_show(UI_SCR_SETTINGS, true); }
static void open_center(lv_event_t *e) { ui_open_notification_center(); }
static void go_back(lv_event_t *e) { ui_back(); }
static void open_status(lv_event_t *e) { ui_show(UI_SCR_STATUS, true); }
static void open_focus(lv_event_t *e) { ui_show(UI_SCR_FOCUS, true); }
static lv_obj_t *s_bar_focus;

// Claude and the bots as one coloured dot each, with how many are up. Tap for the details.
static void status_dots(lv_obj_t *bar)
{
    const dash_data_t *d = data_get();
    if (!d->svc_live && !dash_demo()) return;          // nothing real to report, and no sample data wanted
    lv_obj_t *g = ui_box(bar, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_height(g, 48);
    lv_obj_set_style_pad_hor(g, 8, 0);
    lv_obj_set_flex_align(g, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_tappable(g, open_status, NULL);
    int ok = 0;
    for (int i = -1; i < d->n_bots; i++) {
        const service_t *sv = i < 0 ? &d->claude : &d->bots[i];
        if (sv->state == SVC_OK) ok++;
        lv_obj_t *dot = ui_dot(g, ui_state_color(sv->state), 11);
        lv_obj_set_style_shadow_width(dot, 0, 0);
    }
    char t[40];
    snprintf(t, sizeof(t), "%d of %d up%s", ok, d->n_bots + 1, d->svc_live ? "" : " · sample");
    lv_obj_set_style_margin_left(ui_text(g, &font_text_16, T_MUTED, t), 4, 0);
}

static lv_obj_t *icon_button(lv_obj_t *parent, const char *sym, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 48, 48);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, T_PANEL, 0);
    lv_obj_set_style_bg_color(b, T_PANEL_HI, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b, T_HAIR, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_ext_click_area(b, 12);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *i = ui_text(b, &font_icon_24, T_INK, sym);
    lv_obj_center(i);
    return b;
}

static void view_cb(lv_event_t *e) { dash_view_set((int)(intptr_t)lv_event_get_user_data(e)); ui_show(UI_SCR_DASH, false); }

// The switch next to the logo: the company dashboard, or the owner's personal one.
static void view_switch(lv_obj_t *bar)
{
    lv_obj_t *seg = ui_box(bar, LV_FLEX_FLOW_ROW, 2);
    lv_obj_set_style_bg_color(seg, T_PANEL, 0);
    lv_obj_set_style_bg_opa(seg, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(seg, T_LINE, 0);
    lv_obj_set_style_border_width(seg, 1, 0);
    lv_obj_set_style_radius(seg, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_all(seg, 4, 0);
    lv_obj_set_style_margin_left(seg, 10, 0);
    // The two views carry the owner's own names (settings "name_work", "name_me").
    char name[2][20];
    demo_str("name_work", name[0], sizeof(name[0]), "Work");
    demo_str("name_me", name[1], sizeof(name[1]), "Personal");
    for (int v = 0; v < 2; v++) {
        bool on = dash_view() == v;
        lv_obj_t *p = ui_box(seg, LV_FLEX_FLOW_ROW, 8);
        lv_obj_set_height(p, 40);
        lv_obj_set_style_pad_hor(p, 18, 0);
        lv_obj_set_style_radius(p, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_flex_align(p, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_remove_flag(p, LV_OBJ_FLAG_EVENT_BUBBLE);
        ui_tappable(p, view_cb, (void *)(intptr_t)v);
        if (on) { lv_obj_set_style_bg_color(p, v ? T_BLUE : T_INK, 0); lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0); }
        if (v) {
            lv_obj_t *av = ui_box(p, LV_FLEX_FLOW_ROW, 0);
            lv_obj_set_size(av, 24, 24);
            lv_obj_set_style_radius(av, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(av, on ? lv_color_white() : T_BLUE, 0);
            lv_obj_set_style_bg_opa(av, on ? LV_OPA_30 : LV_OPA_COVER, 0);
            lv_obj_set_flex_align(av, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            char ini[2] = { name[1][0] >= 'a' && name[1][0] <= 'z' ? name[1][0] - 32 : name[1][0], 0 };
            ui_text(av, &font_mono_13, lv_color_white(), ini);
        }
        ui_text(p, &font_bold_20, on ? (v ? lv_color_white() : T_BG) : T_MUTED, name[v]);
    }
}

static void top_bar(lv_obj_t *scr, const char *title, const char *subtitle)
{
    lv_obj_t *bar = ui_box(scr, LV_FLEX_FLOW_ROW, 14);
    lv_obj_set_size(bar, lv_pct(100), UI_BAR_H);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    if (!title) {
        // Top left: the logo mark, the owner's name as text, or nothing (setting "logo": 0, 1, 2).
        int logo_kind = demo_int("logo", UI_LOGO_DEFAULT);
        if (logo_kind == 0) {
            lv_obj_t *logo = lv_image_create(bar);
            lv_image_set_src(logo, ui_logo());
            lv_obj_set_style_image_recolor(logo, T_INK, 0);
            lv_obj_set_style_image_recolor_opa(logo, LV_OPA_COVER, 0);
        } else if (logo_kind == 1) {
            char brand[24];
            demo_str("brand", brand, sizeof(brand), "tinyDeskOS");
            ui_text(bar, &font_bold_28, T_INK, brand);
        }
        view_switch(bar);
        // Focus: starts a session, or shows the time left of the running one.
        bool on = focus_running();
        lv_obj_t *f = ui_box(bar, LV_FLEX_FLOW_ROW, 8);
        lv_obj_set_height(f, 48);
        lv_obj_set_style_pad_hor(f, 18, 0);
        lv_obj_set_style_radius(f, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(f, on ? T_BRAND_SOFT : T_PANEL, 0);
        lv_obj_set_style_bg_opa(f, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(f, on ? T_BRAND : T_LINE, 0);
        lv_obj_set_style_border_width(f, 1, 0);
        lv_obj_set_flex_align(f, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_text(f, &font_icon_20, on ? T_BRAND : T_MUTED, IC_TARGET);
        char ft[24] = "Focus";
        if (on) focus_bar_text(ft, sizeof(ft));
        lv_obj_t *fl = ui_text(f, &font_bold_20, on ? T_BRAND : T_MUTED, ft);
        if (on) ui_track(&s_bar_focus, fl);
        ui_tappable(f, open_focus, NULL);
        lv_obj_set_style_bg_color(f, on ? T_BRAND_SOFT : T_PANEL, 0);
        // No global "demo data" badge: the parts that are still samples say so themselves.
    } else {
        icon_button(bar, IC_CHEVRON_LEFT, go_back);
        lv_obj_t *t = ui_box(bar, LV_FLEX_FLOW_COLUMN, 0);
        ui_text(t, &font_title_32, T_INK, title);
        if (subtitle) ui_text(t, &font_text_16, T_MUTED, subtitle);
    }
    lv_obj_t *grow = ui_box(bar, LV_FLEX_FLOW_ROW, 0);
    lv_obj_set_flex_grow(grow, 1);

    if (!title) status_dots(bar);
    ui_track(&s_bar_cam, ui_dot(bar, T_BAD, 10));          // lit only while the camera sensor is on
    lv_obj_set_style_shadow_width(s_bar_cam, 0, 0);
    if (!guard_camera_on()) lv_obj_add_flag(s_bar_cam, LV_OBJ_FLAG_HIDDEN);
    char now_s[8];
    { time_t now = time(NULL); struct tm lt; localtime_r(&now, &lt); strftime(now_s, sizeof(now_s), "%H:%M", &lt); }
    ui_track(&s_bar_time, ui_text(bar, &font_text_20, T_MUTED, net_time_is_set() ? now_s : "--:--"));
    ui_track(&s_bar_wifi, ui_text(bar, &font_icon_24, T_GOOD, IC_WIFI));
    lv_obj_t *bell = icon_button(bar, IC_BELL, open_center);
    ui_track(&s_bar_bell_dot, ui_dot(bell, T_WARM, 12));
    lv_obj_align(s_bar_bell_dot, LV_ALIGN_TOP_RIGHT, -6, 6);
    if (!ui_unread_count()) lv_obj_add_flag(s_bar_bell_dot, LV_OBJ_FLAG_HIDDEN);
    if (!title) icon_button(bar, IC_SETTINGS, open_settings);
}

lv_obj_t *ui_screen_new(const char *title, const char *subtitle, lv_obj_t **body)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scr, T_BG, 0);
    lv_obj_set_style_pad_hor(scr, 24, 0);
    lv_obj_set_style_pad_bottom(scr, 24, 0);
    lv_obj_set_style_pad_top(scr, 8, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(scr, 12, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    top_bar(scr, title, subtitle);
    *body = ui_box(scr, LV_FLEX_FLOW_COLUMN, UI_GAP);
    lv_obj_set_width(*body, lv_pct(100));
    lv_obj_set_flex_grow(*body, 1);
    return scr;
}

// ---------------------------------------------------------------- night mode

static void wake(lv_event_t *e) { ui_show(UI_SCR_DASH, true); }

static lv_obj_t *ambient_build(void)
{
    const dash_data_t *d = data_get();
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(scr);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(scr, wake, LV_EVENT_CLICKED, NULL);
    lv_obj_t *col = ui_box(scr, LV_FLEX_FLOW_COLUMN, 6);
    lv_obj_center(col);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    char buf[64];
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    strftime(buf, sizeof(buf), "%H:%M", &lt);
    ui_track(&s_bar_time, ui_text(col, &font_clock_220, lv_color_hex(0x8A93A6), buf));
    strftime(buf, sizeof(buf), "%A · %B %e", &lt);
    lv_obj_set_style_margin_top(ui_eyebrow(col, lv_color_hex(0x7A5FAE), buf), 18, 0);
    if (d->n_meetings) {
        char hm[8], line[96];
        fmt_hm(hm, sizeof(hm), d->meetings[0].start);
        snprintf(line, sizeof(line), "Next: %s at %s", d->meetings[0].title, hm);
        lv_obj_t *l = ui_text(col, &font_text_20, lv_color_hex(0x5B6475), line);
        lv_obj_set_style_margin_top(l, 28, 0);
    }
    return scr;
}

// ---------------------------------------------------------------- toasts

static void anim_y(void *o, int32_t v) { lv_obj_set_style_translate_y(o, v, 0); }
static void anim_opa(void *o, int32_t v) { lv_obj_set_style_opa(o, v, 0); }
static void toast_gone(lv_anim_t *a)
{
    lv_obj_delete_async(a->var);
}

static void toast_hide(lv_obj_t *t)
{
    lv_anim_delete(t, NULL);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, t);
    lv_anim_set_duration(&a, 220);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
    lv_anim_set_values(&a, lv_obj_get_style_translate_y(t, 0), -160);
    lv_anim_set_exec_cb(&a, anim_y);
    lv_anim_set_completed_cb(&a, toast_gone);
    lv_anim_start(&a);
}

static void toast_tap(lv_event_t *e)
{
    ui_screen_t target = (ui_screen_t)(intptr_t)lv_event_get_user_data(e);
    toast_hide(lv_event_get_current_target(e));
    ui_notes_mark_read();
    ui_show(target, true);
}

static void toast_timeout(lv_timer_t *tm)
{
    lv_obj_t *t = lv_timer_get_user_data(tm);
    if (t == s_toast) toast_hide(t);
}

static void note_keep(ui_note_t *list, int *count, note_kind_t kind, const char *title, const char *body, ui_screen_t target, long when, bool unread)
{
    if (*count == NOTES_MAX) { memmove(list, list + 1, sizeof(list[0]) * (NOTES_MAX - 1)); (*count)--; }
    ui_note_t *n = &list[(*count)++];
    n->kind = kind;
    strlcpy(n->title, title, sizeof(n->title));
    strlcpy(n->body, body, sizeof(n->body));
    n->target = target;
    n->when = when;
    n->unread = unread;
}

void ui_notify(note_kind_t kind, const char *title, const char *body, ui_screen_t target)
{
    if (demo_on() && !s_demo_note) {                // from the owner's own sources: kept for later, not shown now
        note_keep(s_notes_real, &s_note_n_real, kind, title, body, target, (long)time(NULL), true);
        return;
    }
    if (s_note_n == NOTES_MAX) { memmove(s_notes, s_notes + 1, sizeof(s_notes[0]) * (NOTES_MAX - 1)); s_note_n--; }
    ui_note_t *n = &s_notes[s_note_n++];
    n->kind = kind;
    strlcpy(n->title, title, sizeof(n->title));
    strlcpy(n->body, body, sizeof(n->body));
    n->target = target;
    n->when = (long)time(NULL);
    n->unread = true;
    if (s_current == UI_SCR_AMBIENT) ui_show(UI_SCR_DASH, false);
    if (s_bar_bell_dot) lv_obj_remove_flag(s_bar_bell_dot, LV_OBJ_FLAG_HIDDEN);
    if (focus_holding()) { focus_note_held(); return; }     // kept in the notification centre; shown when the session ends
    if (s_toast) lv_obj_delete(s_toast);

    lv_obj_t *t = ui_card(lv_display_get_layer_top(s_disp));
    ui_track(&s_toast, t);
    lv_obj_set_size(t, 640, LV_SIZE_CONTENT);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 12);
    lv_obj_set_flex_flow(t, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(t, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(t, 18, 0);
    lv_obj_set_style_pad_column(t, 16, 0);
    lv_obj_set_style_bg_color(t, T_TOAST, 0);
    lv_obj_set_style_bg_grad_dir(t, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_border_color(t, kind == NOTE_DEAL ? T_WARM : kind == NOTE_WEATHER ? T_BLUE : T_BRAND_DEEP, 0);
    lv_obj_set_style_shadow_width(t, 50, 0);
    lv_obj_set_style_shadow_color(t, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(t, LV_OPA_70, 0);
    lv_obj_set_style_shadow_offset_y(t, 12, 0);
    ui_tappable(t, toast_tap, (void *)(intptr_t)target);
    lv_obj_set_style_bg_color(t, T_TOAST_HI, LV_STATE_PRESSED);

    chip_tone_t tone = kind == NOTE_DEAL ? CHIP_WARM : kind == NOTE_ALERT ? CHIP_WARN : CHIP_BLUE;
    ui_chip(t, kind == NOTE_DEAL ? IC_HANDSHAKE : kind == NOTE_MEETING ? IC_CALENDAR : kind == NOTE_WEATHER ? IC_UMBRELLA : IC_TRIANGLE_ALERT, tone, 48);
    lv_obj_t *col = ui_box(t, LV_FLEX_FLOW_COLUMN, 4);
    lv_obj_set_flex_grow(col, 1);
    ui_eyebrow(col, kind == NOTE_DEAL ? T_WARM : kind == NOTE_WEATHER ? T_BLUE_FG : T_BRAND, kind == NOTE_DEAL ? "New deal" : kind == NOTE_MEETING ? "Meeting booked" : kind == NOTE_WEATHER ? "Weather" : "Heads up");
    ui_wrap(col, &font_bold_20, T_INK, title);
    ui_wrap(col, &font_text_16, T_MUTED, body);
    ui_text(t, &font_icon_20, T_FAINT, IC_CHEVRON_RIGHT);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, t);
    lv_anim_set_duration(&a, 420);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
    lv_anim_set_values(&a, -160, 0);
    lv_anim_set_exec_cb(&a, anim_y);
    lv_anim_start(&a);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_duration(&a, 260);
    lv_anim_set_values(&a, 0, 255);
    lv_anim_set_exec_cb(&a, anim_opa);
    lv_anim_start(&a);

    lv_timer_t *tm = lv_timer_create(toast_timeout, 8000, t);
    lv_timer_set_repeat_count(tm, 1);
}

// ---------------------------------------------------------------- meeting countdown

static lv_obj_t *s_count, *s_count_num, *s_count_cap;
static lv_obj_t *s_head;
static long s_head_start, s_head_acked;

// How the two warnings for one meeting were answered; written to the meeting record once both are settled.
static meet_rec_t s_mrec;
static void mrec_write(void) { if (s_mrec.start && (s_mrec.head || s_mrec.count)) meet_log_add(&s_mrec); memset(&s_mrec, 0, sizeof(s_mrec)); }
static void mrec_for(long start) { if ((long)s_mrec.start != start) { mrec_write(); s_mrec.start = (uint32_t)start; } }
static long s_count_start, s_count_acked;

static void count_close(void) { if (s_count) lv_obj_delete(s_count); }

static void count_done(int how)
{
    long left = s_count_start - (long)time(NULL);
    mrec_for(s_count_start);
    s_mrec.count = (uint8_t)how;
    s_mrec.count_s = (int16_t)(left > 3000 ? 3000 : left < -3000 ? -3000 : left);
    mrec_write();
    s_count_acked = s_count_start;
    count_close();
}
static void count_ack(lv_event_t *e) { count_done(MEET_ACKED); }

static void count_update(void)
{
    if (!s_count) return;
    long left = s_count_start - (long)time(NULL);
    char buf[16];
    if (left > 0) {
        snprintf(buf, sizeof(buf), "%ld:%02ld", left / 60, left % 60);
        lv_label_set_text(s_count_num, buf);
    } else {
        lv_label_set_text(s_count_num, "0:00");
        lv_label_set_text(s_count_cap, "Starting now");
        if (left < -120) count_done(MEET_EXPIRED);                            // nobody there: clear it after two minutes
    }
}

void ui_countdown_show(const char *title, const char *who, const char *where, long start, int minutes)
{
    count_close();
    bool over_head = s_head != NULL && s_head_start == start;
    if (s_head) { s_head_acked = s_head_start; lv_obj_delete(s_head); }
    mrec_for(start);
    if (over_head) s_mrec.head = MEET_EXPIRED;
    if (s_toast) lv_obj_delete(s_toast);
    if (s_current == UI_SCR_AMBIENT) ui_show(UI_SCR_DASH, false);
    s_count_start = start;

    lv_obj_t *dim = lv_obj_create(lv_display_get_layer_top(s_disp));     // covers and blocks everything behind
    ui_track(&s_count, dim);
    lv_obj_remove_style_all(dim);
    lv_obj_set_size(dim, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(dim, LV_OPA_70, 0);
    lv_obj_set_style_bg_color(dim, lv_color_black(), 0);
    lv_obj_add_flag(dim, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(dim, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(dim, count_ack, LV_EVENT_CLICKED, NULL);   // a tap anywhere acknowledges, not only the button

    lv_obj_t *c = ui_card(dim);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_size(c, g_ui_landscape ? 720 : lv_pct(88), LV_SIZE_CONTENT);
    lv_obj_center(c);
    lv_obj_set_style_pad_all(c, 32, 0);
    lv_obj_set_style_pad_row(c, 6, 0);
    lv_obj_set_style_border_color(c, T_BRAND_DEEP, 0);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_shadow_width(c, 60, 0);
    lv_obj_set_style_shadow_color(c, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(c, LV_OPA_60, 0);

    ui_track(&s_count_cap, ui_eyebrow(c, T_BRAND, "Meeting starts in"));
    ui_track(&s_count_num, ui_text(c, &font_clock_120, T_INK, "1:00"));
    lv_obj_t *t = ui_wrap(c, &font_title_32, T_INK, title);
    lv_obj_set_width(t, lv_pct(100));
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *w = ui_wrap(c, &font_text_20, T_MUTED, who);
    lv_obj_set_width(w, lv_pct(100));
    lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *row = ui_box(c, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_style_margin_top(row, 8, 0);
    char hm1[8], hm2[8], span[24];
    fmt_hm(hm1, sizeof(hm1), start);
    fmt_hm(hm2, sizeof(hm2), start + minutes * 60);
    snprintf(span, sizeof(span), "%s - %s", hm1, hm2);
    ui_badge(row, span, T_INK, T_PANEL_HI);
    if (where && where[0]) ui_badge(row, where, T_MUTED, T_PANEL_HI);

    lv_obj_t *ok = ui_pill_button(c, "Acknowledge", true);
    lv_obj_set_style_margin_top(ok, 18, 0);
    lv_obj_set_style_pad_hor(ok, 48, 0);
    ui_tappable(ok, count_ack, NULL);
    count_update();
}

// Once a second: open the countdown when the next meeting is a minute away.
static void count_check(void)
{
    count_update();
    if (s_count || !settings_get_int("n_count", 1)) return;
    const dash_data_t *d = data_get();
    long now = (long)time(NULL);
    for (int i = 0; i < d->n_meetings; i++) {
        const meeting_t *m = &d->meetings[i];
        long left = (long)m->start - now;
        if (left > 0 && left <= 60 && (long)m->start != s_count_acked) {
            focus_meeting();
            ui_countdown_show(m->title, m->who, m->where, (long)m->start, m->minutes);
            return;
        }
    }
}

// ---------------------------------------------------------------- five-minute warning

// A pop-up in the middle of the screen five minutes before the next meeting: time to wrap up. It
// goes away by itself after a minute, or when it is acknowledged.
static lv_obj_t *s_head_num;
static long s_head_shown;

static void head_close(void) { if (s_head) lv_obj_delete(s_head); }
static void head_done(int how)
{
    long stood = (long)time(NULL) - s_head_shown;
    mrec_for(s_head_start);
    s_mrec.head = (uint8_t)how;
    s_mrec.head_s = (uint8_t)(stood < 0 ? 0 : stood > 250 ? 250 : stood);
    s_head_acked = s_head_start;
    head_close();
    if (!settings_get_int("n_count", 1)) mrec_write();          // no countdown will follow: the line is complete
}
static void head_ack(lv_event_t *e) { head_done(MEET_ACKED); }

void ui_headsup_show(const meeting_t *next, const meeting_t *now_in)
{
    head_close();
    if (s_toast) lv_obj_delete(s_toast);
    if (s_current == UI_SCR_AMBIENT) ui_show(UI_SCR_DASH, false);
    s_head_start = (long)next->start;
    s_head_shown = (long)time(NULL);

    lv_obj_t *dim = lv_obj_create(lv_display_get_layer_top(s_disp));
    ui_track(&s_head, dim);
    lv_obj_remove_style_all(dim);
    lv_obj_set_size(dim, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(dim, LV_OPA_70, 0);
    lv_obj_set_style_bg_color(dim, lv_color_black(), 0);
    lv_obj_add_flag(dim, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(dim, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(dim, head_ack, LV_EVENT_CLICKED, NULL);    // a tap anywhere acknowledges

    lv_obj_t *c = ui_card(dim);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_size(c, g_ui_landscape ? 720 : lv_pct(88), LV_SIZE_CONTENT);
    lv_obj_center(c);
    lv_obj_set_style_pad_all(c, 32, 0);
    lv_obj_set_style_pad_row(c, 6, 0);
    lv_obj_set_style_border_color(c, T_WARM, 0);
    lv_obj_set_style_border_width(c, 2, 0);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_shadow_width(c, 60, 0);
    lv_obj_set_style_shadow_color(c, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(c, LV_OPA_60, 0);

    ui_eyebrow(c, T_WARM, now_in ? "Time to wrap up \xC2\xB7 next meeting in" : "Next meeting in");
    long left = s_head_start - s_head_shown;
    char first[24];
    snprintf(first, sizeof(first), "%ld:%02ld", left > 0 ? left / 60 : 0, left > 0 ? left % 60 : 0);
    ui_track(&s_head_num, ui_text(c, &font_clock_120, T_INK, first));
    lv_obj_t *t = ui_wrap(c, &font_title_32, T_INK, next->title);
    lv_obj_set_width(t, lv_pct(100));
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    if (next->who[0]) {
        lv_obj_t *w = ui_wrap(c, &font_text_20, T_MUTED, next->who);
        lv_obj_set_width(w, lv_pct(100));
        lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_t *row = ui_box(c, LV_FLEX_FLOW_ROW, 8);
    lv_obj_set_style_margin_top(row, 8, 0);
    char hm1[8], hm2[8], span[24], line[160];
    fmt_hm(hm1, sizeof(hm1), next->start);
    fmt_hm(hm2, sizeof(hm2), next->start + next->minutes * 60);
    snprintf(span, sizeof(span), "%s - %s", hm1, hm2);
    ui_badge(row, span, T_INK, T_PANEL_HI);
    if (next->where[0]) ui_badge(row, next->where, T_MUTED, T_PANEL_HI);
    if (now_in) {
        long over = (long)now_in->start + now_in->minutes * 60;
        fmt_hm(hm1, sizeof(hm1), (time_t)over);
        snprintf(line, sizeof(line), over <= (long)next->start ? "You are in: %s, until %s" : "You are in: %s, which runs until %s", now_in->title, hm1);
        lv_obj_t *l = ui_wrap(c, &font_text_18, over > (long)next->start ? T_WARM : T_MUTED, line);
        lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_margin_top(l, 8, 0);
    }
    lv_obj_t *ok = ui_pill_button(c, "Acknowledge", true);
    lv_obj_set_style_margin_top(ok, 18, 0);
    lv_obj_set_style_pad_hor(ok, 48, 0);
    ui_tappable(ok, head_ack, NULL);
    lv_obj_set_style_margin_top(ui_text(c, &font_text_16, T_FAINT, "Goes away by itself after a minute"), 6, 0);
}

// Once a second: keep the time on the pop-up right, close it after a minute, and open it when the
// next meeting is five minutes away.
static void head_check(void)
{
    long now = (long)time(NULL);
    if (s_head) {
        long left = s_head_start - now;
        if (s_count || left <= 60 || now - s_head_shown >= 60) head_done(MEET_EXPIRED);
        else if (s_head_num) { char b[24]; snprintf(b, sizeof(b), "%ld:%02ld", left / 60, left % 60); lv_label_set_text(s_head_num, b); }
        return;
    }
    if (s_count || !settings_get_int("n_head", 1)) return;
    const dash_data_t *d = data_get();
    for (int i = 0; i < d->n_meetings; i++) {
        const meeting_t *m = &d->meetings[i], *in = NULL;
        long left = (long)m->start - now;
        if (left <= 120 || left > 300 || (long)m->start == s_head_acked) continue;
        for (int k = 0; k < d->n_meetings; k++)
            if (k != i && (long)d->meetings[k].start <= now && (long)d->meetings[k].start + d->meetings[k].minutes * 60 > now) { in = &d->meetings[k]; break; }
        ui_headsup_show(m, in);
        return;
    }
}

void ui_open_notification_center(void)
{
    if (s_toast) lv_obj_delete(s_toast);
    notes_center_build(lv_display_get_layer_top(s_disp));
}

// ---------------------------------------------------------------- navigation

static bool theme_sync(void)
{
    int mode = settings_get_int("theme", 0);
    bool light = mode == 1 || (mode == 0 && data_is_daytime());
    if (light == ui_theme_is_light()) return false;
    const weather_t *w = &data_get()->wx[0];
    ESP_LOGI("theme", "%s (setting %d, now %lld, sunrise %lld, sunset %lld)", light ? "light" : "dark", mode,
             (long long)time(NULL), (long long)w->sunrise, (long long)w->sunset);
    ui_theme_set(light);
    return true;
}

void ui_theme_refresh(void)
{
    if (theme_sync()) ui_show(s_current, false);
}

void ui_show(ui_screen_t s, bool animate)
{
    theme_sync();
    g_ui_no_enter = !animate && s == s_current;
    lv_obj_t *scr = dash_setup_page(s);        // a source that is not connected says so in place of its page
    if (!scr) switch (s) {
    case UI_SCR_CALENDAR: scr = calendar_build(); break;
    case UI_SCR_PIPELINE: scr = pipeline_build(); break;
    case UI_SCR_STATUS:   scr = status_build(); break;
    case UI_SCR_WEATHER:  scr = weather_build(); break;
    case UI_SCR_WXMAP:    scr = wxmap_build(); break;
    case UI_SCR_STOCKS:   scr = stocks_build(); break;
    case UI_SCR_PORTFOLIO: scr = portfolio_build(); break;
    case UI_SCR_CAMERA:   scr = camera_build(); break;
    case UI_SCR_TASKS:    scr = tasks_build(); break;
    case UI_SCR_SETTINGS: scr = settings_build(); break;
    case UI_SCR_EDIT:     scr = dash_build(true); break;
    case UI_SCR_AMBIENT:  scr = ambient_build(); break;
    case UI_SCR_FOCUS:    scr = focus_build(); break;
    case UI_SCR_FOCUS_STATS: scr = focus_stats_build(); break;
    default:              scr = dash_build(false); s = UI_SCR_DASH; break;
    }
    // Screens switch in a single frame. A slide or fade redraws two whole screens per step, and
    // at this resolution that is only a few steps a second: it read as lag, not as motion.
    s_current = s;
    lv_screen_load_anim(scr, LV_SCREEN_LOAD_ANIM_NONE, 0, 0, true);
}

// Demo mode on: a few made-up notifications are on show. Off: the owner's list is back. Then redraw.
void ui_demo_changed(bool on)
{
    if (on) {
        long now = (long)time(NULL);
        s_note_n_demo = 0;
        note_keep(s_notes_demo, &s_note_n_demo, NOTE_WEATHER, "Rain starts in 50 min", "Showers until about 16:00", UI_SCR_WEATHER, now - 55 * 60, false);
        note_keep(s_notes_demo, &s_note_n_demo, NOTE_MEETING, "AI strategy call with Dana Whitfield", "Booked for today \xC2\xB7 Google Meet", UI_SCR_CALENDAR, now - 31 * 60, false);
        note_keep(s_notes_demo, &s_note_n_demo, NOTE_DEAL, "Northwind Manufacturing \xC2\xB7 $24,000", "Discovery stage \xC2\xB7 created by a web form", UI_SCR_PIPELINE, now - 8 * 60, true);
    }
    if (s_toast) lv_obj_delete(s_toast);
    if (s_head) head_done(MEET_NOT_SHOWN);
    memset(&s_mrec, 0, sizeof(s_mrec));             // a warning in progress belongs to the data that was on show
    ui_look_apply();
    if (s_disp) ui_show(s_current == UI_SCR_AMBIENT ? UI_SCR_DASH : s_current, false);
}

void ui_back(void) { ui_show(UI_SCR_DASH, true); }

static void tick(lv_timer_t *t)
{
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    char buf[8];
    strftime(buf, sizeof(buf), "%H:%M", &lt);
    if (s_bar_time) lv_label_set_text(s_bar_time, net_time_is_set() ? buf : "--:--");
    if (s_bar_wifi) {
        lv_label_set_text(s_bar_wifi, net_is_connected() ? IC_WIFI : IC_WIFI_OFF);
        lv_obj_set_style_text_color(s_bar_wifi, net_is_connected() ? T_GOOD : T_WARN, 0);
    }
    if (s_bar_cam) { if (guard_camera_on()) lv_obj_remove_flag(s_bar_cam, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_bar_cam, LV_OBJ_FLAG_HIDDEN); }
    if (g_look_dirty && s_current != UI_SCR_EDIT && !focus_running()) {   // the Mac sent new appearance settings
        g_look_dirty = false;
        ui_logo_reload();
        ui_look_apply();
        ui_show(s_current, false);
    }
    if (s_current != UI_SCR_AMBIENT && s_current != UI_SCR_EDIT) ui_theme_refresh();  // sunrise / sunset switch
    static int seen_rev;
    static int demo_min = -1;
    if (lt.tm_min != demo_min) { demo_min = lt.tm_min; data_demo_tick(); }     // demo mode's data stays fresh
    if (data_get()->rev != seen_rev) {             // a data source delivered: redraw what shows it
        seen_rev = data_get()->rev;
        if (s_current == UI_SCR_DASH || s_current == UI_SCR_WEATHER || s_current == UI_SCR_WXMAP) ui_show(s_current, false);
    }
    if (dash_view() && lv_display_get_inactive_time(s_disp) > 5 * 60 * 1000) {     // personal view left open
        dash_view_set(0);
        if (s_current == UI_SCR_DASH) ui_show(UI_SCR_DASH, false);
    }
    count_check();
    head_check();
    focus_tick(s_current);
    if (s_bar_focus && focus_running()) { char ft[24]; focus_bar_text(ft, sizeof(ft)); lv_label_set_text(s_bar_focus, ft); }
    if (s_current == UI_SCR_DASH) dash_tick();
    if (s_current == UI_SCR_SETTINGS) settings_tick();
    if (s_current == UI_SCR_CALENDAR) calendar_tick();

    bool asleep = lock_tick(s_disp);
    // A locked display must not keep the camera running underneath.
    if ((ui_locked() || asleep) && s_current == UI_SCR_CAMERA) ui_show(UI_SCR_DASH, false);
    if (ui_locked() || asleep) ui_wifi_close();
    if (asleep) return;                 // asleep: the panel is dark, nothing else to decide

    // night mode: idle for 2 minutes between 22:00 and 07:00
    bool night = settings_get_int("night", 1) && (lt.tm_hour >= 22 || lt.tm_hour < 7);
    if (night && !focus_running() && s_current != UI_SCR_AMBIENT && lv_display_get_inactive_time(s_disp) > 120000) ui_show(UI_SCR_AMBIENT, true);
}

void ui_start(lv_display_t *disp)
{
    s_disp = disp;
    g_ui_w = lv_display_get_horizontal_resolution(disp);
    g_ui_h = lv_display_get_vertical_resolution(disp);
    g_ui_landscape = g_ui_w > g_ui_h;
    data_demo_init();
    ui_logo_reload();
    ui_theme_set(false);
    ui_show(UI_SCR_DASH, false);
    lv_timer_create(tick, 1000, NULL);
}
