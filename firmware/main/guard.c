#include "guard.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "camera.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "settings.h"
#include "tasks.h"

static const char *TAG = "guard";

#define LOOK_EVERY_S    30      // movement: one look this often while nobody touches the screen
#define LIGHT_EVERY_S   600     // room light: every 10 minutes
#define MOVED_CELLS     5       // this many of the 576 cells must change to count as movement
#define CELL_STEP       20      // by at least this much (of 255), after evening out overall brightness

static volatile bool s_task, s_paused;
static volatile int s_touch_idle, s_light = -1, s_auto = -1, s_moved = -1;
static volatile int64_t s_seen_us;          // when somebody was last seen (movement or touch)
static volatile time_t s_look_at;
static const char *volatile s_err;
static volatile bool s_cam_ok, s_tripped;

#define FIRST_LOOK_S    90      // after the 60 s in which a new firmware has to prove itself (updater.c)
#define TRIED_LOOKS     3       // the first looks after a start are marked in the settings, see below

// How many cells differ between two looks. Overall brightness is evened out first, so a cloud or a
// lamp does not count as movement.
int guard_moved_cells(const unsigned char *a, int luma_a, const unsigned char *b, int luma_b, int n)
{
    if (luma_a < 1) luma_a = 1;
    if (luma_b < 1) luma_b = 1;
    int moved = 0;
    for (int i = 0; i < n; i++) {
        int bb = b[i] * luma_a / luma_b;
        if (abs(a[i] - bb) >= CELL_STEP) moved++;
    }
    return moved;
}

// Dark room 13 %, a normally lit office about 88 %, daylight 100 % of full brightness. The curve is
// the first estimate raised by AUTO_BOOST, because that one ran too dim for the owner.
// The two ends are estimates until they have been checked against this display's camera.
#define AUTO_BOOST 126   // percent of the first curve: a fifth more (0.9.3), then 5 % on top (0.9.4)
#define AUTO_MIN   ((10 * AUTO_BOOST + 50) / 100)
int guard_percent_for_light(int light)
{
    if (light < 1) return -1;
    double lg = log10((double)light);
    int p = (int)(10 + (lg - 3.0) * 90 / 2.3 + 0.5);
    p = p < 10 ? 10 : p > 100 ? 100 : p;
    p = (p * AUTO_BOOST + 50) / 100;
    return p > 100 ? 100 : p;
}

static void task(void *arg)
{
    static cam_look_t prev, cur;
    bool have_prev = false;
    int64_t next_look = 0, next_light = FIRST_LOOK_S * 1000000LL;
    int looks = 0;
    s_seen_us = esp_timer_get_time();
    for (;;) {
        bool lock = settings_get_int("lock_on", 1);
        bool autob = settings_get_int("auto_bri", 1);
        if (!lock && !autob) {                      // nothing uses the camera: wait until something does
            s_auto = -1;
            have_prev = false;
            vTaskDelay(pdMS_TO_TICKS(3000));
            continue;
        }
        int64_t now = esp_timer_get_time();
        bool watch = lock && !s_paused && s_touch_idle >= LOOK_EVERY_S;
        if (!watch) {                               // a touch is proof enough; start fresh afterwards
            if (!s_paused) s_seen_us = now - (int64_t)s_touch_idle * 1000000;
            have_prev = false;
            next_look = now + 2 * 1000000LL;
        }
        bool light_due = autob && now >= next_light;
        if (now >= FIRST_LOOK_S * 1000000LL && ((watch && now >= next_look) || light_due)) {
            // If the display restarts in the middle of a look, "cam_try" is still set at the next
            // start and the camera stays off until it is switched on again by hand: no restart loop.
            bool mark = looks++ < TRIED_LOOKS;
            if (mark) settings_set_int("cam_try", 1);
            const char *err = cam_look(&cur);
            if (mark) settings_set_int("cam_try", 0);
            s_err = err;
            s_cam_ok = !err;
            s_look_at = time(NULL);
            now = esp_timer_get_time();
            if (!err) {
                if (watch) {
                    int moved = have_prev ? guard_moved_cells(prev.cell, prev.luma, cur.cell, cur.luma, sizeof(cur.cell)) : -1;
                    if (!have_prev || moved >= MOVED_CELLS) s_seen_us = now;
                    s_moved = moved;
                    prev = cur;
                    have_prev = true;
                }
                if (cur.light > 0) {                        // small changes are ignored so the panel does not hunt
                    int p = guard_percent_for_light(cur.light);
                    s_light = cur.light;
                    if (s_auto < 0 || abs(p - s_auto) >= 5 || p == AUTO_MIN || p == 100) s_auto = p;
                }
                ESP_LOGI(TAG, "look: grey %d, exposure %d, gain %d, light %d -> %d %%, cells moved %d", cur.luma, cur.exposure,
                         cur.gain, cur.light, (int)s_auto, (int)s_moved);
            } else ESP_LOGW(TAG, "look failed: %s", err);
            if (watch) next_look = now + LOOK_EVERY_S * 1000000LL;
            if (light_due) next_light = now + (err ? 60 : LIGHT_EVERY_S) * 1000000LL;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void guard_start(void)
{
    if (s_task || (!settings_get_int("lock_on", 1) && !settings_get_int("auto_bri", 1))) return;
    s_tripped = settings_get_int("cam_try", 0);
    if (s_tripped) { ESP_LOGW(TAG, "the display restarted during the last camera look: camera stays off"); return; }
    s_task = true;
    // Core 0: the camera shares an interrupt with the display, which lives there (see camera.c).
    if (!task_start("guard", task, 8192, 2, 0, false)) s_task = false;
}

bool guard_tripped(void) { return s_tripped; }
void guard_retry(void) { settings_set_int("cam_try", 0); s_tripped = false; guard_start(); }

void guard_ui(int touch_idle_s, bool paused) { s_touch_idle = touch_idle_s; s_paused = paused; }

int guard_still_s(void)
{
    if (!s_task || !s_cam_ok) return -1;
    int s = (int)((esp_timer_get_time() - s_seen_us) / 1000000);
    return s < s_touch_idle ? s : s_touch_idle;
}

int guard_auto_percent(void) { return settings_get_int("auto_bri", 1) ? s_auto : -1; }
bool guard_camera_on(void) { return cam_sensor_on(); }

void guard_status(char *out, size_t len)
{
    if (s_tripped) { snprintf(out, len, "Camera switched off: the display restarted during a look. Flip a camera switch to try again."); return; }
    if (!s_task || (!settings_get_int("lock_on", 1) && !settings_get_int("auto_bri", 1))) { snprintf(out, len, "Camera is off: nothing here uses it"); return; }
    if (s_err) { snprintf(out, len, "Camera: %s", (const char *)s_err); return; }
    if (!s_look_at) { snprintf(out, len, "Camera: first look 90 seconds after the display starts"); return; }
    char hm[8];
    time_t t = s_look_at;
    struct tm lt;
    localtime_r(&t, &lt);
    strftime(hm, sizeof(hm), "%H:%M", &lt);
    int n = snprintf(out, len, "Last look %s", hm);
    if (s_moved >= 0 && n < (int)len) n += snprintf(out + n, len - n, " \xC2\xB7 %s", s_moved >= MOVED_CELLS ? "movement seen" : "no movement");
    if (s_light > 0 && n < (int)len) snprintf(out + n, len - n, " \xC2\xB7 room light %d, screen at %d %%", (int)s_light, (int)s_auto);
}
