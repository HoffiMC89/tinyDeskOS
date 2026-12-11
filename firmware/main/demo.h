// Demo mode: every screen shows made-up data and neutral names, for filming the display or showing
// it to others. The owner's own data keeps arriving behind it and is back the moment it is switched
// off. It lives in memory only: a restart ends it. While it is on, nothing is written to the owner's
// task list, focus record or meeting record.
#pragma once

#include <stdbool.h>
#include <stddef.h>

bool demo_on(void);
void demo_set(bool on);                 // from the UI (LVGL lock held)

// An owner's own setting, or its stand-in while demo mode is on: "name_work", "name_me", "brand" (text),
// "logo", "f_area" (numbers). Other keys pass straight through to the settings.
void demo_str(const char *key, char *out, size_t len, const char *def);
int demo_int(const char *key, int def);
const char *demo_delivery_name(void);   // the name on the "jobs on time" tile

#define DEMO_AREAS      "Operations\nFinance\nPeople\nSales\nStrategy\n"     // the focus areas shown
#define DEMO_PLACE_HOME "Harbor City"
#define DEMO_PLACE_AWAY "Lakeside"
#define DEMO_WIFI       "Home Wi-Fi"
#define DEMO_IP         "192.168.1.50"
#define DEMO_MAC_NAME   "My-Mac.local"

// Sample focus sessions and meeting answers for the last two weeks, counted back from now.
#include "focus_log.h"
#include "meet_log.h"
int demo_focus_records(focus_rec_t *out, int max);
int demo_meet_records(meet_rec_t *out, int max);
const char *demo_area_name(int id);     // the areas those sessions belong to, 1..5
int demo_area_id(const char *name);

// Each part of the software that keeps data of its own swaps in sample data when asked.
bool data_demo_show(bool on);           // data.c: the dashboard's data; false: no memory for it
bool ui_demo_room(void);                // ui.c: makes room for demo mode's notifications; false: no memory
void focus_log_demo(bool on);           // focus_log.c: the focus sessions
void meet_log_demo(bool on);            // meet_log.c: the meeting record
void ui_demo_changed(bool on);          // ui.c: notifications, then redraw
