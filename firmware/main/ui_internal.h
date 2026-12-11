// Shared between the ui_*.c files.
#pragma once

#include "ui.h"
#include "ui_theme.h"

extern bool g_ui_landscape;
extern int32_t g_ui_w, g_ui_h;

// A screen with the standard top bar. `title` NULL = dashboard bar (logo); otherwise a back bar.
lv_obj_t *ui_screen_new(const char *title, const char *subtitle, lv_obj_t **body);

// Dashboard (ui_dash.c)
lv_obj_t *dash_build(bool edit_mode);
int dash_view(void);           // 0 = work, 1 = personal
void dash_view_set(int v);
void dash_tick(void);           // once per second while the dashboard is visible

// Detail screens (ui_screens.c)
lv_obj_t *calendar_build(void);
lv_obj_t *pipeline_build(void);
lv_obj_t *status_build(void);
lv_obj_t *weather_build(void);
lv_obj_t *wxmap_build(void);
extern bool g_ui_no_enter;      // true while a screen is rebuilt in place: skip entrance animations
lv_obj_t *stocks_build(void);
lv_obj_t *camera_build(void);
lv_obj_t *portfolio_build(void);
lv_obj_t *settings_build(void);
// Tasks (ui_tasks.c)
lv_obj_t *tasks_build(void);
void tasks_tile(lv_obj_t *card);          // the dashboard tile
void settings_tick(void);
// Focus mode (ui_focus.c)
lv_obj_t *focus_build(void);
lv_obj_t *focus_stats_build(void);
void focus_tick(ui_screen_t current);    // once a second, on every screen
bool focus_running(void);                // a session is running or paused: notifications wait
bool focus_holding(void);                // ... and it is not a break
void focus_meeting(void);                // the meeting pop-up opened: a running session ends
void focus_note_held(void);              // a notification came in and was held back
void focus_bar_text(char *out, size_t len);   // "Focus 32:14" for the top bar
void focus_pick_task(const char *title, const char *area); // the task the next session is for, and its area word
// Lock screen and sleep schedule (ui_lock.c)
bool lock_tick(lv_display_t *disp);      // once a second; true while the display is asleep
bool ui_locked(void);
void ui_lock_now(void);
void ui_lock_change_code(void);
void ui_lock_close(void);
void ui_brightness_changed(void);        // the brightness setting was changed by hand
void ui_wifi_close(void);                // closes the Wi-Fi password screen and forgets what was typed
void ui_brightness_hold(int percent);    // automatic brightness overruled by hand, for 30 minutes
time_t ui_brightness_hold_until(void);   // when that ends; 0 when nothing is held
int ui_brightness_target(void);          // what the panel is set to while awake
bool ui_sleep_window(int minute_of_day);
void calendar_tick(void);
void notes_center_build(lv_obj_t *layer);

// Notification store (ui.c)
typedef struct {
    note_kind_t kind;
    char title[64];
    char body[240];
    ui_screen_t target;
    long when;
    bool unread;
} ui_note_t;
int ui_notes(const ui_note_t **out);
void ui_notes_mark_read(void);
int ui_unread_count(void);

// Meetings that run at the same time (blocks with nobody else invited never count). See ui_screens.c.
int ui_meeting_clash(const meeting_t *c, int n, int i, int *with, int *mins);
void ui_meeting_clash_text(char *out, size_t len, const meeting_t *m, const meeting_t *o, int mins, int count);

// Sources a tile can be connected to, in the order of ui_dash.c's src_t (1 calendar, 2 tasks,
// 3 pipeline, 4 portfolio, 5 personal calendar), and whether sample data may stand in for them.
bool dash_source_connected(int src);
bool dash_demo(void);
lv_obj_t *dash_setup_page(int screen);   // the page shown in place of a screen whose source is not connected, or NULL
