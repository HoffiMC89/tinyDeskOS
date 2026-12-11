// The lock screen with its keypad, the sleep schedule, and the brightness the panel is set to.
// Both the lock and the sleep cover sit on LVGL's system layer, above toasts and pop-ups, so
// nothing from the dashboard shows through while the display is locked.
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "guard.h"
#include "net.h"
#include "settings.h"
#include "ui_internal.h"

enum { M_UNLOCK, M_CURRENT, M_NEW, M_REPEAT };
#define CODE_LEN    4
#define MAX_WRONG   5
#define WAIT_S      30

static lv_display_t *s_disp;
static lv_obj_t *s_lock, *s_sleep, *s_dots[CODE_LEN], *s_msg, *s_title, *s_clock, *s_cam;
static char s_in[CODE_LEN + 1], s_new[CODE_LEN + 1];
static int s_n, s_mode, s_wrong, s_applied = -1;
static time_t s_wait_until;
static bool s_built_light;

bool ui_locked(void) { return s_lock && s_mode == M_UNLOCK; }
void ui_brightness_changed(void) { s_applied = -1; }

static void code_get(char *out)
{
    settings_get_str("lock_pin", out, CODE_LEN + 1, "1234");
    bool ok = strlen(out) == CODE_LEN;
    for (int i = 0; ok && i < CODE_LEN; i++) ok = out[i] >= '0' && out[i] <= '9';
    if (!ok) strcpy(out, "1234");
}

// With automatic brightness on, the room light sets the level. Moving the slider overrules that for
// HOLD_S, then the level glides back to automatic. The hold is not kept over a restart.
#define HOLD_S (30 * 60)
static int s_hold = -1;
static time_t s_hold_until;

static bool held(void)
{
    if (s_hold < 0) return false;
    time_t now = time(NULL);
    if (guard_auto_percent() < 0 || now >= s_hold_until || now < s_hold_until - HOLD_S - 60) { s_hold = -1; return false; }
    return true;
}

void ui_brightness_hold(int percent) { s_hold = percent; s_hold_until = time(NULL) + HOLD_S; s_applied = -1; }
time_t ui_brightness_hold_until(void) { return held() ? s_hold_until : 0; }

// What the panel is set to while awake: the slider's level, or with automatic brightness on the
// level the room light asks for (or the one set by hand, while that holds).
int ui_brightness_target(void)
{
    int a = guard_auto_percent();
    if (a < 0) return settings_get_int("brightness", 80);
    if (held()) return s_hold;
    return a < 5 ? 5 : a;
}

// Room-light changes and the end of a hold glide; everything else is immediate. Dark while asleep.
static void brightness_apply(bool jump)
{
    int b = ui_brightness_target();
    if (s_sleep) b = 0;
    if (b == s_applied) return;
    if (!jump && s_applied > 0 && b > 0) b = b > s_applied ? (b - s_applied > 3 ? s_applied + 3 : b) : (s_applied - b > 3 ? s_applied - 3 : b);
    board_set_brightness(b);
    s_applied = b;
}

static void titles(const char *msg, bool bad)
{
    static const char *t[] = { "Enter your code", "Current code", "New code", "Repeat the new code" };
    if (s_title) lv_label_set_text(s_title, t[s_mode]);
    if (s_msg) {
        lv_label_set_text(s_msg, msg ? msg : " ");
        lv_obj_set_style_text_color(s_msg, bad ? T_BAD : T_MUTED, 0);
    }
    for (int i = 0; i < CODE_LEN; i++) if (s_dots[i]) {
        lv_obj_set_style_bg_color(s_dots[i], i < s_n ? T_INK : T_BG, 0);
        lv_obj_set_style_border_color(s_dots[i], i < s_n ? T_INK : T_FAINT, 0);
    }
}

void ui_lock_close(void)
{
    if (s_lock) lv_obj_delete(s_lock);
    s_n = s_wrong = 0;
}

static void close_async(void)
{
    lv_obj_t *l = s_lock;
    s_lock = NULL;
    s_n = s_wrong = 0;
    if (l) lv_obj_delete_async(l);
}

static void entered(void)
{
    char code[CODE_LEN + 1];
    code_get(code);
    s_n = 0;
    switch (s_mode) {
    case M_UNLOCK:
    case M_CURRENT:
        if (strcmp(s_in, code) != 0) {
            if (++s_wrong >= MAX_WRONG) { s_wrong = 0; s_wait_until = time(NULL) + WAIT_S; titles("Too many tries", true); }
            else titles("Wrong code", true);
            return;
        }
        s_wrong = 0;
        if (s_mode == M_UNLOCK) { close_async(); lv_display_trigger_activity(s_disp); return; }
        s_mode = M_NEW;
        titles(NULL, false);
        return;
    case M_NEW:
        strcpy(s_new, s_in);
        s_mode = M_REPEAT;
        titles(NULL, false);
        return;
    default:
        if (strcmp(s_in, s_new) != 0) { s_mode = M_NEW; titles("The two codes differ. Start again.", true); return; }
        settings_set_str("lock_pin", s_new);
        close_async();
        ui_show(UI_SCR_SETTINGS, false);
        ui_notify(NOTE_ALERT, "Lock code changed", "The new code unlocks this display from now on.", UI_SCR_SETTINGS);
    }
}

static void key_cb(lv_event_t *e)
{
    int k = (int)(intptr_t)lv_event_get_user_data(e);
    if (k == 11) { close_async(); return; }                         // cancel (changing the code only)
    if (time(NULL) < s_wait_until) return;
    if (k == 10) { if (s_n) s_n--; titles(NULL, false); return; }
    if (s_n >= CODE_LEN) return;
    s_in[s_n++] = (char)('0' + k);
    s_in[s_n] = 0;
    titles(NULL, false);
    if (s_n == CODE_LEN) entered();
}

static lv_obj_t *key(lv_obj_t *pad, int k)
{
    lv_obj_t *b = lv_obj_create(pad);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 116, 92);
    lv_obj_set_style_radius(b, UI_RADIUS, 0);
    if (k < 0) return b;                                            // the empty corner
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, T_PANEL, 0);
    lv_obj_set_style_bg_color(b, T_PANEL_HI, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b, T_LINE, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    char d[2] = { (char)('0' + k), 0 };
    lv_obj_t *l = k == 10 ? ui_text(b, &font_icon_32, T_MUTED, IC_CHEVRON_LEFT) : ui_text(b, &font_num_40, T_INK, d);
    lv_obj_center(l);
    ui_tappable(b, key_cb, (void *)(intptr_t)k);
    return b;
}

static void clock_text(char *hm, size_t n1, char *date, size_t n2)
{
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    if (net_time_is_set()) strftime(hm, n1, "%H:%M", &lt); else snprintf(hm, n1, "--:--");
    strftime(date, n2, "%A \xC2\xB7 %B %e", &lt);
}

static void lock_show(int mode)
{
    if (s_lock) lv_obj_delete(s_lock);
    s_mode = mode;
    s_n = 0;
    s_built_light = ui_theme_is_light();
    lv_obj_t *l = lv_obj_create(lv_display_get_layer_sys(s_disp));
    ui_track(&s_lock, l);
    lv_obj_remove_style_all(l);
    lv_obj_set_size(l, g_ui_w, g_ui_h);
    lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(l, T_BG, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_CLICKABLE);                      // swallows touches meant for what is underneath
    lv_obj_set_flex_flow(l, g_ui_landscape ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(l, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *left = ui_box(l, LV_FLEX_FLOW_COLUMN, 10);
    lv_obj_set_width(left, g_ui_landscape ? 560 : lv_pct(90));
    if (mode == M_UNLOCK) {
        char hm[8], date[48];
        clock_text(hm, sizeof(hm), date, sizeof(date));
        lv_obj_t *who = ui_box(left, LV_FLEX_FLOW_ROW, 12);
        lv_obj_set_flex_align(who, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_chip(who, IC_SHIELD_CHECK, CHIP_VIOLET, 40);
        ui_eyebrow(who, T_MUTED, "LOCKED");
        ui_track(&s_clock, ui_text(left, &font_clock_120, T_INK, hm));
        lv_obj_set_style_margin_top(ui_eyebrow(left, T_BRAND, date), 12, 0);
        lv_obj_t *n = ui_wrap(left, &font_text_18, T_MUTED, "This display is locked. Nothing is shown until the code is entered.");
        lv_obj_set_width(n, 460);
        lv_obj_set_style_margin_top(n, 18, 0);
    } else {
        ui_chip(left, IC_SHIELD_CHECK, CHIP_VIOLET, 40);
        ui_text(left, &font_title_40, T_INK, "Change the lock code");
        lv_obj_t *n = ui_wrap(left, &font_text_18, T_MUTED, "Four digits. Enter the current code first, then the new one twice.");
        lv_obj_set_width(n, 460);
        lv_obj_t *c = ui_pill_button(left, "Cancel", false);
        lv_obj_set_style_margin_top(c, 18, 0);
        ui_tappable(c, key_cb, (void *)(intptr_t)11);
    }
    lv_obj_t *cam = ui_box(left, LV_FLEX_FLOW_ROW, 8);              // only visible while the sensor is on
    lv_obj_set_flex_align(cam, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_margin_top(cam, 14, 0);
    ui_dot(cam, T_BAD, 10);
    ui_text(cam, &font_text_16, T_MUTED, "Camera on: measuring the room light");
    ui_track(&s_cam, cam);
    if (!guard_camera_on()) lv_obj_add_flag(cam, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *card = ui_card(l);
    lv_obj_set_size(card, 3 * 116 + 2 * 14 + 2 * 36, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(card, 36, 0);
    lv_obj_set_style_pad_row(card, 14, 0);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_track(&s_title, ui_text(card, &font_bold_24, T_INK, ""));
    lv_obj_t *dots = ui_box(card, LV_FLEX_FLOW_ROW, 18);
    lv_obj_set_style_margin_top(dots, 6, 0);
    for (int i = 0; i < CODE_LEN; i++) {
        lv_obj_t *d = ui_dot(dots, T_BG, 20);
        lv_obj_set_style_shadow_width(d, 0, 0);
        lv_obj_set_style_border_width(d, 2, 0);
        ui_track(&s_dots[i], d);
    }
    ui_track(&s_msg, ui_text(card, &font_text_16, T_MUTED, " "));
    lv_obj_t *pad = ui_box(card, LV_FLEX_FLOW_ROW_WRAP, 14);
    lv_obj_set_width(pad, 3 * 116 + 2 * 14);
    lv_obj_set_style_pad_row(pad, 14, 0);
    static const int order[12] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, -1, 0, 10 };
    for (int i = 0; i < 12; i++) key(pad, order[i]);
    titles(NULL, false);
}

void ui_lock_now(void) { lock_show(M_UNLOCK); }
void ui_lock_change_code(void) { lock_show(M_CURRENT); }

static void sleep_wake(lv_event_t *e)
{
    lv_obj_t *s = s_sleep;
    s_sleep = NULL;
    if (s) lv_obj_delete_async(s);
    brightness_apply(true);
}

static void sleep_show(void)
{
    if (settings_get_int("lock_on", 1) && !ui_locked()) lock_show(M_UNLOCK);
    lv_obj_t *s = lv_obj_create(lv_display_get_layer_sys(s_disp));
    ui_track(&s_sleep, s);
    lv_obj_remove_style_all(s);
    lv_obj_set_size(s, g_ui_w, g_ui_h);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s, lv_color_black(), 0);
    lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s, sleep_wake, LV_EVENT_PRESSED, NULL);
    brightness_apply(true);
}

bool ui_sleep_window(int minute_of_day)
{
    if (!settings_get_int("sl_on", 0)) return false;
    int from = settings_get_int("sl_from", 22 * 60), to = settings_get_int("sl_to", 7 * 60);
    if (from == to) return false;
    return from < to ? (minute_of_day >= from && minute_of_day < to) : (minute_of_day >= from || minute_of_day < to);
}

bool lock_tick(lv_display_t *disp)
{
    s_disp = disp;
    int idle_s = (int)(lv_display_get_inactive_time(disp) / 1000);
    guard_ui(idle_s, ui_locked() || s_sleep);

    if (!s_lock && settings_get_int("lock_on", 1)) {
        int still = guard_still_s();                        // -1: the camera cannot tell, so go by touch alone
        if ((still < 0 ? idle_s : still) >= settings_get_int("lock_min", 5) * 60) lock_show(M_UNLOCK);
    }

    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    bool window = net_time_is_set() && ui_sleep_window(lt.tm_hour * 60 + lt.tm_min);
    bool was_asleep = s_sleep != NULL;
    if (window && !s_sleep && idle_s >= (ui_locked() ? 30 : 60)) sleep_show();
    else if (!window && s_sleep) sleep_wake(NULL);

    if (ui_locked()) {
        if (s_built_light != ui_theme_is_light() && !s_n) lock_show(M_UNLOCK);     // sunrise or sunset while locked
        char hm[8], date[48];
        clock_text(hm, sizeof(hm), date, sizeof(date));
        if (s_clock && strcmp(lv_label_get_text(s_clock), hm) != 0) lv_label_set_text(s_clock, hm);
    }
    if (s_lock && s_wait_until) {
        long left = (long)(s_wait_until - now);
        if (left > 0) { char m[48]; snprintf(m, sizeof(m), "Too many tries. Wait %ld s.", left); titles(m, true); }
        else { s_wait_until = 0; titles(NULL, false); }
    }
    if (s_cam) { if (guard_camera_on()) lv_obj_remove_flag(s_cam, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(s_cam, LV_OBJ_FLAG_HIDDEN); }
    brightness_apply(was_asleep != (s_sleep != NULL));
    return s_sleep != NULL;
}
