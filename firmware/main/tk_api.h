// Tasks from one Slack canvas: the checklists under the headings P1 to P4. The display reads
// the canvas with a token handed over USB (`deskos slack`, never shown or logged). Ticking a task
// here changes that one checklist item in the canvas, and nothing else, when writing is switched on.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "data.h"

#define TK_HOST "slack.com"
#define NET_SRC_TASKS 5              // position in the fetch list in main.c

// The canvas text out of Slack's reply to canvases.getContent, unescaped in place (NULL = refused).
char *tk_content(char *reply);
// Reads the tasks out of the canvas text; returns how many.
int tk_parse(const char *md, task_t *out, int max);
// A short piece of a task's title that Slack can search for (plain letters only).
void tk_snippet(const task_t *t, char *out, size_t len);
// The task's canvas line with its box ticked or cleared, as a JSON string body (no quotes around it).
bool tk_line_json(const char *md, const task_t *t, bool done, char *out, size_t len);

task_t *tk_store(void);              // room for TASKS_MAX tasks
void tk_demo(dash_data_t *d);        // sample tasks until the canvas is connected
void tk_demo_into(dash_data_t *d, task_t *store);   // the same into another list (demo mode)
void tk_show(const task_t *got, int n);   // puts freshly read tasks on screen (keeps ticks made here)
void tk_toggle(int index);           // UI: tick or reopen a task (LVGL lock held)
int tk_open_count(int prio, int *urgent);
bool tk_can_write(void);             // ticks are also written to Slack

int tk_step(void);                   // device only: one round; returns the milliseconds until the next
