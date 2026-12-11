#pragma once

#include <stdbool.h>
#include "data.h"
#include "lvgl.h"

typedef enum {
    UI_SCR_DASH,
    UI_SCR_CALENDAR,
    UI_SCR_PIPELINE,
    UI_SCR_STATUS,
    UI_SCR_WEATHER,
    UI_SCR_WXMAP,       // animated rain map
    UI_SCR_STOCKS,
    UI_SCR_PORTFOLIO,   // the owner's holdings over 7 days
    UI_SCR_CAMERA,      // live camera test, reached from Settings        // inbox: senders and subjects
    UI_SCR_TASKS,       // the task list with each task's context
    UI_SCR_SETTINGS,
    UI_SCR_EDIT,        // dashboard in edit mode with the widget picker
    UI_SCR_AMBIENT,     // night / idle clock
    UI_SCR_FOCUS,       // focus mode: start page, the running session, the finished page
    UI_SCR_FOCUS_STATS, // focus statistics
    UI_SCR_COUNT
} ui_screen_t;

typedef enum { NOTE_MEETING, NOTE_DEAL, NOTE_ALERT, NOTE_WEATHER } note_kind_t;

// Builds the UI. Must be called with the LVGL lock held.
void ui_start(lv_display_t *disp);

// Navigation (LVGL lock held).
void ui_show(ui_screen_t s, bool animate);
void ui_back(void);
void ui_weather_place(int place);   // which place the weather and map screens show

// Notifications: a toast slides in from the top; tapping it opens `target`.
// Every notification is also kept in the notification centre.
void ui_notify(note_kind_t kind, const char *title, const char *body, ui_screen_t target);
void ui_open_notification_center(void);

// The meeting countdown: a pop-up over everything, from one minute before a meeting starts until it
// is acknowledged. Shown automatically (setting "n_count"); this call is for previews.
struct meeting_s;
void ui_countdown_show(const char *title, const char *who, const char *where, long start, int minutes);
// The bar five minutes before `next`; `now_in` is the meeting running at the moment, or NULL.
void ui_headsup_show(const meeting_t *next, const meeting_t *now_in);

// Re-reads the "theme" setting (0 auto by daylight, 1 light, 2 dark) and redraws if it changed.
void ui_theme_refresh(void);
