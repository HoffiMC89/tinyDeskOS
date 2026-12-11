#include "demo.h"

#include <string.h>
#include <strings.h>
#include <time.h>
#include "owner_config.h"
#include "settings.h"

static bool s_on;

bool demo_on(void) { return s_on; }

void demo_set(bool on)
{
    if (on && !ui_demo_room()) on = false;          // no memory for it: it stays off
    s_on = on;                                      // set before the made-up data is built: its names depend on it
    if (on && !data_demo_show(true)) s_on = on = false;
    if (!on) data_demo_show(false);
    focus_log_demo(on);
    meet_log_demo(on);
    ui_demo_changed(on);
}

void demo_str(const char *key, char *out, size_t len, const char *def)
{
    static const struct { const char *key, *val; } STAND_IN[] = {
        { "name_work", "Work" }, { "name_me", "Sam" }, { "brand", "tinyDeskOS" } };
    if (s_on) for (int i = 0; i < 3; i++) if (!strcmp(key, STAND_IN[i].key)) { strlcpy(out, STAND_IN[i].val, len); return; }
    settings_get_str(key, out, len, def);
}

int demo_int(const char *key, int def)
{
    if (s_on && !strcmp(key, "logo")) return 1;        // the name as text: no logo picture
    if (s_on && !strcmp(key, "f_area")) return 1;      // focus by area is shown
    return settings_get_int(key, def);
}

const char *demo_delivery_name(void) { return s_on ? "Delivery" : OWN_DELIVERY_NAME; }

// ---------------------------------------------------------------- sample records

static const char *AREA[] = { "", "Operations", "Strategy", "Sales", "Finance", "People" };
const char *demo_area_name(int id) { return id > 0 && id < 6 ? AREA[id] : ""; }
int demo_area_id(const char *name) { for (int i = 1; i < 6; i++) if (name && !strcasecmp(AREA[i], name)) return i; return 0; }

static time_t day_start(time_t t, int back)
{
    struct tm lt;
    localtime_r(&t, &lt);
    lt.tm_mday -= back; lt.tm_hour = lt.tm_min = lt.tm_sec = 0; lt.tm_isdst = -1;
    return mktime(&lt);
}

int demo_focus_records(focus_rec_t *out, int max)
{
    static const struct { uint8_t back, h, m, planned, actual, end, pauses; } S[] = {
        { 13, 9, 10, 50, 50, 0, 0 }, { 13, 14, 0, 25, 25, 0, 0 }, { 12, 8, 40, 90, 90, 0, 1 }, { 12, 15, 30, 25, 12, 1, 0 },
        { 11, 9, 0, 50, 50, 0, 0 }, { 11, 11, 15, 50, 38, 2, 0 }, { 10, 10, 0, 25, 25, 0, 0 },
        { 7, 9, 20, 50, 50, 0, 0 }, { 7, 13, 30, 50, 50, 0, 1 }, { 7, 16, 0, 25, 25, 0, 0 },
        { 6, 8, 30, 90, 90, 0, 0 }, { 6, 14, 15, 50, 31, 1, 2 }, { 5, 9, 0, 50, 50, 0, 0 }, { 5, 10, 30, 25, 25, 0, 0 },
        { 4, 9, 45, 90, 74, 2, 0 }, { 4, 15, 0, 50, 50, 0, 0 }, { 3, 8, 50, 50, 50, 0, 0 }, { 3, 11, 0, 25, 25, 0, 0 },
        { 3, 14, 30, 50, 50, 0, 1 }, { 2, 10, 0, 25, 25, 0, 0 }, { 1, 9, 5, 90, 90, 0, 0 }, { 1, 13, 40, 50, 44, 1, 1 },
        { 0, 8, 35, 50, 50, 0, 0 }, { 0, 9, 40, 25, 25, 0, 0 },
    };
    static const char area[] = "\1\2\1\0\3\1\4\2\1\5\1\0\2\3\1\1\4\2\1\3\1\2\1\4";
    time_t now = time(NULL);
    int n = 0;
    for (int i = 0; i < (int)(sizeof(S) / sizeof(S[0])) && n < max; i++) {
        time_t t = day_start(now, S[i].back) + S[i].h * 3600 + S[i].m * 60;
        if (t + S[i].actual * 60 < now)
            out[n++] = (focus_rec_t){ (uint32_t)t, S[i].planned, S[i].actual, S[i].end, S[i].pauses, (uint8_t)area[i], 0xA5 };
    }
    return n;
}

int demo_meet_records(meet_rec_t *out, int max)
{
    static const struct { uint8_t back, h, m, head, head_s, count; int16_t cs; } S[] = {
        { 9, 10, 0, 1, 12, 1, 34 }, { 8, 14, 30, 2, 0, 1, 20 }, { 7, 9, 0, 1, 6, 1, 41 }, { 7, 11, 0, 1, 25, 1, -35 }, { 6, 15, 0, 1, 9, 1, 12 },
        { 5, 10, 30, 2, 0, 2, 0 }, { 4, 9, 30, 1, 14, 1, 28 }, { 3, 13, 0, 1, 7, 1, 45 }, { 2, 16, 0, 2, 0, 1, -80 }, { 1, 9, 0, 1, 18, 1, 22 },
        { 1, 11, 30, 1, 5, 1, 38 }, { 1, 15, 0, 1, 30, 1, 9 }, { 0, 9, 30, 1, 11, 1, 31 } };
    time_t now = time(NULL);
    int n = 0;
    for (int i = 0; i < (int)(sizeof(S) / sizeof(S[0])) && n < max; i++) {
        meet_rec_t r = { (uint32_t)(day_start(now, S[i].back) + S[i].h * 3600 + S[i].m * 60), S[i].cs, S[i].head, S[i].head_s, S[i].count, { 0, 0 }, 0xA5 };
        if ((time_t)r.start < now) out[n++] = r;
    }
    return n;
}
