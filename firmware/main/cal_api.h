// Google Calendar, read-only: today's upcoming meetings for the dashboard.
#pragma once

#include <stddef.h>
#include <time.h>
#include "data.h"

// The request for events that end after `now`, within the next 18 hours (recurring ones expanded).
void cal_url(char *out, size_t len, time_t now);
// Fills `out` from an events.list reply; returns how many, or -1 if the reply is not valid.
// Skips all-day entries, cancelled events and ones the user declined.
int cal_parse(const char *json, meeting_t *out, int max, time_t now);
// Keeps only characters the display's fonts can draw (Latin letters incl. accents); straightens quotes.
void cal_clean_text(char *s);

// The same from a calendar link (iCalendar text, e.g. Google's "secret address in iCal format").
// Repeating meetings are worked out on the device. `ics` is changed while reading. `me` is the
// owner's email (may be empty): used to leave out meetings they declined and to spot bookings by others.
// Fills `out` (in time order) with every meeting that touches [from, to).
int cal_parse_ics(char *ics, const char *me, meeting_t *out, int max, time_t from, time_t to, time_t now);

void cal_all_day(bool keep);   // also keep all-day entries in the next cal_parse_ics() (personal calendar)
int cal2_step(void);    // device only: the personal calendar (setting "cal2_url")
int cal_step(void);     // device only: one round; returns the milliseconds until the next
