// The record of how meeting warnings were answered: one 12-byte line per meeting, no meeting names.
// It shows whether the five-minute warning and the one-minute countdown were acknowledged, and how
// long before the start. Kept next to the focus sessions and sent to the owner's Mac only when it asks.
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { MEET_NOT_SHOWN, MEET_ACKED, MEET_EXPIRED };

typedef struct {
    uint32_t start;         // when the meeting began (Unix time)
    int16_t count_s;        // countdown acknowledged this many seconds before the start (negative: after it)
    uint8_t head;           // the five-minute warning: MEET_*
    uint8_t head_s;         // seconds it stood before it was acknowledged
    uint8_t count;          // the one-minute countdown: MEET_*
    uint8_t spare[2];
    uint8_t mark;           // 0xA5 on a written line
} meet_rec_t;

void meet_log_init(void);                   // at start, from the main task
int meet_log_count(void);
const meet_rec_t *meet_log_at(int i);       // oldest first
void meet_log_add(const meet_rec_t *r);     // from the screen (its lock is held)
bool meet_log_is_sample(void);
void meet_log_send(const char *hub);        // the Mac asked: post every line to it as CSV
