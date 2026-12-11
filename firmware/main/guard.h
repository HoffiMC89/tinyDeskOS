// The watcher: short camera looks for movement (to lock the screen when nobody is there) and for
// room light (automatic brightness). Pictures are reduced to grey values on the chip and dropped.
#pragma once

#include <stdbool.h>
#include <stddef.h>

void guard_start(void);                 // starts the watcher if a camera feature is on; safe to call again
// From the screen, once a second: how long since the last touch, and whether looking for movement
// is pointless right now (locked or asleep).
void guard_ui(int touch_idle_s, bool paused);
int  guard_still_s(void);               // seconds since somebody was last seen or touched; -1: the camera cannot tell
int  guard_auto_percent(void);          // automatic brightness, 13-100 % of full brightness; -1: no reading yet
bool guard_camera_on(void);             // the sensor is on right now
void guard_status(char *out, size_t len);
bool guard_tripped(void);               // the display restarted during a look, so the camera was switched off
void guard_retry(void);                 // the owner switched a camera feature on again: try once more

// Shared arithmetic (also used by the Mac preview and tests).
int guard_moved_cells(const unsigned char *a, int luma_a, const unsigned char *b, int luma_b, int n);
int guard_percent_for_light(int light);
