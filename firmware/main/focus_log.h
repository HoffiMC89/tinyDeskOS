// The record of focus sessions: kept in the display's storage area, so it survives restarts and
// updates. One 12-byte line per session, no task names. With the
// owner's switch on, a line also carries the task's area word ("Finance"), never more. It leaves the display only when the
// owner's Mac asks for it (`deskos focus-export`), over the same link the update check uses.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

enum { FOCUS_END_FINISHED, FOCUS_END_EARLY, FOCUS_END_MEETING };

typedef struct {
    uint32_t start;             // when it began (Unix time)
    uint16_t planned, actual;   // minutes
    uint8_t end;                // FOCUS_END_*
    uint8_t pauses;
    uint8_t area;               // 0 = none, else a number from focus_area_id()
    uint8_t mark;               // 0xA5 on a written line
} focus_rec_t;

void focus_log_init(void);                  // at start, from the main task: reads the stored sessions
int focus_log_count(void);
const focus_rec_t *focus_log_at(int i);     // oldest first
void focus_log_add(time_t start, int planned, int actual, int end, int pauses, int area);
#define FOCUS_AREAS 40
int focus_area_id(const char *name);        // the number for an area word; a new word is added to the list. 0 = none
const char *focus_area_name(int id);        // "" for 0 or an unknown number
bool focus_log_is_sample(void);             // the Mac preview's made-up sessions
void focus_log_send(const char *hub);       // the Mac asked: post every session to it as CSV
