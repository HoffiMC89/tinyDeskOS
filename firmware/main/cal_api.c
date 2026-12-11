#include "cal_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

void cal_url(char *out, size_t len, time_t now)
{
    char a[24], b[24];
    struct tm g;
    time_t end = now + 18 * 3600;
    gmtime_r(&now, &g);
    strftime(a, sizeof(a), "%Y-%m-%dT%H:%M:%SZ", &g);
    gmtime_r(&end, &g);
    strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", &g);
    snprintf(out, len,
             "https://www.googleapis.com/calendar/v3/calendars/primary/events?singleEvents=true&orderBy=startTime"
             "&maxResults=12&timeMin=%s&timeMax=%s&fields=items(id,status,summary,location,hangoutLink,created,"
             "start,end,organizer(self),attendees(displayName,email,self,responseStatus))", a, b);
}

// "2026-12-06T09:00:00-05:00" or "...Z" to a UTC time_t; 0 if it is not a date-time.
static time_t rfc3339(const char *s)
{
    int y, mo, d, h, mi, se;
    if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &se) != 6) return 0;
    y -= mo <= 2;                                        // days since 1970-01-01 (civil calendar)
    int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    time_t t = ((time_t)era * 146097 + doe - 719468) * 86400 + h * 3600 + mi * 60 + se;
    const char *z = s + 19;
    while (*z && *z != 'Z' && *z != '+' && *z != '-') z++;   // skip fractional seconds
    int oh, om;
    if ((*z == '+' || *z == '-') && sscanf(z + 1, "%2d:%2d", &oh, &om) == 2) t -= (*z == '+' ? 1 : -1) * (oh * 3600 + om * 60);
    return t;
}

void cal_clean_text(char *s)
{
    unsigned char *r = (unsigned char *)s, *w = r;
    while (*r) {
        unsigned cp = *r;
        int n = cp < 0x80 ? 1 : (cp >> 5) == 6 ? 2 : (cp >> 4) == 14 ? 3 : (cp >> 3) == 30 ? 4 : 1;
        if (n == 2) cp = ((cp & 31) << 6) | (r[1] & 63);
        else if (n == 3 && r[1]) cp = ((cp & 15) << 12) | ((r[1] & 63) << 6) | (r[2] & 63);
        else if (n == 4) cp = 0x10000;
        bool keep = (cp >= 0x20 && cp < 0x7F) || (cp >= 0xA1 && cp <= 0xFF) || cp == 0x2013 || cp == 0x2014 || cp == 0x2026;
        if (keep) memmove(w, r, n), w += n;
        else if (cp == 0x2018 || cp == 0x2019) *w++ = '\'';
        else if (cp == 0x201C || cp == 0x201D) *w++ = '"';
        else if (cp == 0xA0 || cp == '\t' || cp == '\n') *w++ = ' ';
        for (int i = 0; i < n && *r; i++) r++;
    }
    while (w > (unsigned char *)s && w[-1] == ' ') w--;   // no trailing blank where an emoji was removed
    *w = 0;
}

static const char *str(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItem(o, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}

int cal_parse(const char *json, meeting_t *out, int max, time_t now)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *items = cJSON_GetObjectItem(root, "items");
    if (!cJSON_IsArray(items)) { cJSON_Delete(root); return -1; }
    int n = 0;
    const cJSON *ev;
    cJSON_ArrayForEach(ev, items) {
        if (n >= max) break;
        if (strcmp(str(ev, "status"), "cancelled") == 0) continue;
        time_t start = rfc3339(str(cJSON_GetObjectItem(ev, "start"), "dateTime"));
        time_t end = rfc3339(str(cJSON_GetObjectItem(ev, "end"), "dateTime"));
        if (!start || end <= now) continue;                 // all-day entry, or already over

        char who[64] = "";
        bool declined = false;
        int others = 0;
        const cJSON *at;
        cJSON_ArrayForEach(at, cJSON_GetObjectItem(ev, "attendees")) {
            if (cJSON_IsTrue(cJSON_GetObjectItem(at, "self"))) {
                declined = strcmp(str(at, "responseStatus"), "declined") == 0;
                continue;
            }
            const char *name = str(at, "displayName");
            if (!name[0]) name = str(at, "email");
            if (++others <= 2) {
                char one[40];
                snprintf(one, sizeof(one), "%s%.*s", who[0] ? ", " : "", (int)strcspn(name, "@") > 30 ? 30 : (int)strcspn(name, "@"), name);
                strlcat(who, one, sizeof(who));
            }
        }
        if (declined) continue;
        if (others > 2) { char more[16]; snprintf(more, sizeof(more), " +%d", others - 2); strlcat(who, more, sizeof(who)); }

        meeting_t *m = &out[n++];
        memset(m, 0, sizeof(*m));
        const char *title = str(ev, "summary");
        strlcpy(m->title, title[0] ? title : "(No title)", sizeof(m->title));
        strlcpy(m->who, who[0] ? who : "Just you", sizeof(m->who));
        const char *loc = str(ev, "location");
        strlcpy(m->where, str(ev, "hangoutLink")[0] ? "Google Meet" : strstr(loc, "zoom.us") ? "Zoom" : strstr(loc, "teams.microsoft") ? "Teams" : loc, sizeof(m->where));
        cal_clean_text(m->title); cal_clean_text(m->who); cal_clean_text(m->where);
        m->start = start;
        m->minutes = (int)((end - start) / 60);
        // Someone else put it on the calendar within the last 3 hours: show it as a new booking.
        time_t created = rfc3339(str(ev, "created"));
        bool mine = cJSON_IsTrue(cJSON_GetObjectItem(cJSON_GetObjectItem(ev, "organizer"), "self"));
        m->booked_new = !mine && created && now - created < 3 * 3600;
    }
    cJSON_Delete(root);
    return n;
}

// ---------------------------------------------------------------- calendar link (iCalendar)

#include <limits.h>
#include <strings.h>

static long days_civil(int y, int m, int d)
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return (long)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static void civil_days(long z, int *y, int *m, int *d)
{
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    int doe = (int)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)(yoe + era * 400) + (*m <= 2);
}

static int dow_of(long days) { return (int)(((days % 7) + 11) % 7); }   // 0 = Sunday

static int days_in_month(int y, int m)
{
    static const int n[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 29 : n[m - 1];
}

// n-th (1..) or last (-1) Sunday of a month, as a day count.
static long nth_sunday(int y, int m, int nth)
{
    if (nth > 0) { long first = days_civil(y, m, 1); return first + (7 - dow_of(first)) % 7 + (nth - 1) * 7; }
    long last = days_civil(y, m, days_in_month(y, m));
    return last - dow_of(last);
}

static int dow_code(const char *s)
{
    static const char *n[] = { "SU", "MO", "TU", "WE", "TH", "FR", "SA" };
    for (int i = 0; i < 7; i++) if (strncmp(s, n[i], 2) == 0) return i;
    return -1;
}

// n-th (1..) or n-th from last (-1..) given weekday of a month, as a day count.
static long nth_dow(int y, int m, int ord, int dow)
{
    if (ord > 0) { long first = days_civil(y, m, 1); return first + (dow - dow_of(first) + 7) % 7 + (ord - 1) * 7; }
    long last = days_civil(y, m, days_in_month(y, m));
    return last - (dow_of(last) - dow + 7) % 7 + (ord + 1) * 7;
}

// Time zones as the calendar feed itself defines them (its VTIMEZONE blocks), for zones not in the list below.
typedef struct { signed char month, ord, dow; int secs, off; bool set; } zrule_t;   // "from this moment each year, offset is `off`"
typedef struct { char name[40]; zrule_t std, dst; } fzone_t;
static fzone_t s_fz[16];
static int s_nfz;

static bool tz_is(const char *tz, const char *name)
{
    size_t n = strlen(name);
    if (*tz == '"') tz++;
    return !strncmp(tz, name, n) && (!tz[n] || tz[n] == ':' || tz[n] == ';' || tz[n] == '"');
}

static int fzone_offset(const char *tz, long days, int secs)
{
    for (int i = 0; i < s_nfz; i++) {
        const fzone_t *z = &s_fz[i];
        if (!tz_is(tz, z->name)) continue;
        if (!z->std.set && !z->dst.set) return INT_MIN;
        if (!z->dst.set || !z->dst.month) return z->std.set ? z->std.off : z->dst.off;
        if (!z->std.set || !z->std.month) return z->std.set ? z->std.off : z->dst.off;
        int y, m, d;
        civil_days(days, &y, &m, &d);
        long long t = (long long)days * 86400 + secs;
        long long a = (long long)nth_dow(y, z->dst.month, z->dst.ord, z->dst.dow) * 86400 + z->dst.secs;   // summer time starts
        long long b = (long long)nth_dow(y, z->std.month, z->std.ord, z->std.dow) * 86400 + z->std.secs;   // and ends
        bool dst = a < b ? (t >= a && t < b) : !(t >= b && t < a);
        return dst ? z->dst.off : z->std.off;
    }
    return INT_MIN;
}

// One line inside a VTIMEZONE block. `sub` is 0 outside STANDARD/DAYLIGHT, 1 in STANDARD, 2 in DAYLIGHT.
static void fzone_line(const char *line, int *sub)
{
    if (!strncmp(line, "TZID:", 5)) {
        if (s_nfz < (int)(sizeof(s_fz) / sizeof(s_fz[0]))) {
            memset(&s_fz[s_nfz], 0, sizeof(s_fz[0]));
            strlcpy(s_fz[s_nfz].name, line + 5, sizeof(s_fz[0].name));
            s_nfz++;
        }
        return;
    }
    if (!strcmp(line, "BEGIN:STANDARD")) { *sub = 1; return; }
    if (!strcmp(line, "BEGIN:DAYLIGHT")) { *sub = 2; return; }
    if (!strncmp(line, "END:", 4)) { *sub = 0; return; }
    if (!*sub || !s_nfz) return;
    zrule_t *r = *sub == 1 ? &s_fz[s_nfz - 1].std : &s_fz[s_nfz - 1].dst;
    if (!strncmp(line, "TZOFFSETTO:", 11)) {
        const char *v = line + 11;
        int sign = *v == '-' ? -1 : 1, h = 0, mi = 0;
        if (*v == '+' || *v == '-') v++;
        if (sscanf(v, "%2d%2d", &h, &mi) == 2) { r->off = sign * (h * 3600 + mi * 60); r->set = true; }
    } else if (!strncmp(line, "DTSTART", 7)) {
        const char *t = strchr(line, 'T') ? strrchr(line, 'T') : NULL;
        int h = 0, mi = 0;
        if (t && sscanf(t + 1, "%2d%2d", &h, &mi) == 2) r->secs = h * 3600 + mi * 60;
    } else if (!strncmp(line, "RRULE:", 6)) {
        const char *bm = strstr(line, "BYMONTH="), *bd = strstr(line, "BYDAY=");
        if (bm && bd) {
            char *end;
            int ord = (int)strtol(bd + 6, &end, 10), d = dow_code(end);
            if (ord && d >= 0) { r->month = (signed char)atoi(bm + 8); r->ord = (signed char)ord; r->dow = (signed char)d; }
        }
    }
}

// Seconds east of UTC for a wall-clock time in a named zone; INT_MIN if the zone is not known.
static int zone_offset(const char *tz, long days, int secs)
{
    static const struct { const char *name; short std_min; char rule; } Z[] = {   // rule: 0 none, 1 US, 2 EU
        { "America/New_York", -300, 1 }, { "America/Detroit", -300, 1 }, { "America/Toronto", -300, 1 },
        { "America/Chicago", -360, 1 }, { "America/Denver", -420, 1 }, { "America/Phoenix", -420, 0 },
        { "America/Los_Angeles", -480, 1 }, { "America/Anchorage", -540, 1 }, { "Pacific/Honolulu", -600, 0 },
        { "Europe/London", 0, 2 }, { "Europe/Dublin", 0, 2 }, { "Europe/Lisbon", 0, 2 },
        { "Europe/Helsinki", 120, 2 }, { "Europe/Athens", 120, 2 }, { "Europe/Kyiv", 120, 2 }, { "Europe/Kiev", 120, 2 },
        { "Europe/Bucharest", 120, 2 }, { "Europe/Sofia", 120, 2 }, { "Europe/Riga", 120, 2 }, { "Europe/Vilnius", 120, 2 },
        { "Europe/Tallinn", 120, 2 }, { "Europe/Istanbul", 180, 0 }, { "Europe/Moscow", 180, 0 },
        { "Europe/", 60, 2 },                       // every other European zone is Central European Time
        { "UTC", 0, 0 }, { "Etc/UTC", 0, 0 }, { "GMT", 0, 0 }, { "Asia/Kolkata", 330, 0 }, { "Asia/Calcutta", 330, 0 },
        { "Asia/Dubai", 240, 0 }, { "Asia/Singapore", 480, 0 }, { "Asia/Shanghai", 480, 0 }, { "Asia/Hong_Kong", 480, 0 },
        { "Asia/Tokyo", 540, 0 }, { "America/Sao_Paulo", -180, 0 }, { "America/Bogota", -300, 0 }, { "America/Mexico_City", -360, 0 },
    };
    for (size_t i = 0; i < sizeof(Z) / sizeof(Z[0]); i++) {
        size_t n = strlen(Z[i].name);
        if (strncmp(tz, Z[i].name, n) != 0 || (Z[i].name[n - 1] != '/' && tz[n] && tz[n] != ':' && tz[n] != ';')) continue;
        int std = Z[i].std_min * 60, y, m, d;
        civil_days(days, &y, &m, &d);
        long long t = (long long)days * 86400 + secs;
        bool dst = false;
        if (Z[i].rule == 1) dst = t >= (long long)nth_sunday(y, 3, 2) * 86400 + 7200 && t < (long long)nth_sunday(y, 11, 1) * 86400 + 7200;
        if (Z[i].rule == 2) dst = t - std >= (long long)nth_sunday(y, 3, -1) * 86400 + 3600 && t - std < (long long)nth_sunday(y, 10, -1) * 86400 + 3600;
        return std + (dst ? 3600 : 0);
    }
    return fzone_offset(tz, days, secs);
}

static time_t wall_to_utc(long days, int secs, const char *tz)
{
    int off = tz ? zone_offset(tz, days, secs) : INT_MIN;
    if (off != INT_MIN) return (time_t)((long long)days * 86400 + secs - off);
    struct tm t = { 0 };                              // unknown or no zone: the display's own time zone
    civil_days(days, &t.tm_year, &t.tm_mon, &t.tm_mday);
    t.tm_year -= 1900; t.tm_mon -= 1;
    t.tm_hour = secs / 3600; t.tm_min = secs / 60 % 60; t.tm_sec = secs % 60;
    t.tm_isdst = -1;
    return mktime(&t);
}

typedef struct { bool ok, date_only, utc; long days; int secs; const char *tz; time_t t; } ics_time_t;

// "20261206T140000Z", "20261206T090000" (+ zone from the property), or "20261206".
static ics_time_t ics_time(const char *v, const char *tz)
{
    ics_time_t r = { 0 };
    int y, m, d, h = 0, mi = 0, s = 0;
    if (!v || sscanf(v, "%4d%2d%2d", &y, &m, &d) != 3) return r;
    r.date_only = v[8] != 'T';
    if (!r.date_only && sscanf(v + 9, "%2d%2d%2d", &h, &mi, &s) < 2) return r;
    r.ok = true;
    r.days = days_civil(y, m, d);
    r.secs = h * 3600 + mi * 60 + s;
    r.utc = !r.date_only && v[15] == 'Z';
    r.tz = tz;
    r.t = r.utc ? (time_t)((long long)r.days * 86400 + r.secs) : wall_to_utc(r.days, r.secs, tz);
    return r;
}

typedef struct {
    char freq;                      // 'D', 'W', 'M', 'Y'
    int interval, count, wkst;
    time_t until;
    struct { signed char ord, dow; } byday[8];
    int n_byday;
    int monthday[4], n_monthday;
} rrule_t;

static bool rrule_parse(const char *s, rrule_t *r)
{
    memset(r, 0, sizeof(*r));
    r->interval = 1; r->wkst = 1;
    while (s && *s) {
        const char *eq = strchr(s, '='), *end = strchr(s, ';');
        if (!eq) break;
        const char *v = eq + 1;
        size_t k = eq - s;
        if (k == 4 && !strncmp(s, "FREQ", 4)) r->freq = !strncmp(v, "DAILY", 5) ? 'D' : !strncmp(v, "WEEKLY", 6) ? 'W' : !strncmp(v, "MONTHLY", 7) ? 'M' : !strncmp(v, "YEARLY", 6) ? 'Y' : 0;
        else if (k == 8 && !strncmp(s, "INTERVAL", 8)) r->interval = atoi(v) > 0 ? atoi(v) : 1;
        else if (k == 5 && !strncmp(s, "COUNT", 5)) r->count = atoi(v);
        else if (k == 4 && !strncmp(s, "WKST", 4)) { int d = dow_code(v); if (d >= 0) r->wkst = d; }
        else if (k == 5 && !strncmp(s, "UNTIL", 5)) {
            ics_time_t u = ics_time(v, NULL);
            if (u.ok) r->until = u.date_only ? (time_t)((long long)(u.days + 1) * 86400 + 12 * 3600) : u.t;
        } else if (k == 5 && !strncmp(s, "BYDAY", 5)) {
            for (const char *p = v; *p && *p != ';' && r->n_byday < 8;) {
                int ord = (int)strtol(p, (char **)&p, 10), d = dow_code(p);
                if (d >= 0) { r->byday[r->n_byday].ord = (signed char)ord; r->byday[r->n_byday++].dow = (signed char)d; }
                while (*p && *p != ',' && *p != ';') p++;
                if (*p == ',') p++;
            }
        } else if (k == 10 && !strncmp(s, "BYMONTHDAY", 10)) {
            for (const char *p = v; *p && *p != ';' && r->n_monthday < 4;) {
                r->monthday[r->n_monthday++] = (int)strtol(p, (char **)&p, 10);
                if (*p == ',') p++; else break;
            }
        }
        s = end ? end + 1 : NULL;
    }
    return r->freq != 0;
}

// Does the rule put an occurrence on local day `d`, for a series that started on day `s0`?
static bool rrule_on(const rrule_t *r, long s0, long d)
{
    if (d < s0) return false;
    int dw = dow_of(d);
    bool day_listed = r->n_byday == 0;
    for (int i = 0; i < r->n_byday; i++) if (r->byday[i].dow == dw) day_listed = true;
    int y, m, dd, y0, m0, d0;
    switch (r->freq) {
    case 'D': return (d - s0) % r->interval == 0 && day_listed;
    case 'W': {
        long w = (d + 4 - r->wkst) / 7, w0 = (s0 + 4 - r->wkst) / 7;
        return (w - w0) % r->interval == 0 && (r->n_byday ? day_listed : dw == dow_of(s0));
    }
    case 'M':
        civil_days(d, &y, &m, &dd); civil_days(s0, &y0, &m0, &d0);
        if (((y * 12 + m) - (y0 * 12 + m0)) % r->interval != 0) return false;
        if (r->n_monthday) {
            for (int i = 0; i < r->n_monthday; i++)
                if (r->monthday[i] == dd || (r->monthday[i] < 0 && days_in_month(y, m) + 1 + r->monthday[i] == dd)) return true;
            return false;
        }
        if (r->n_byday) {
            for (int i = 0; i < r->n_byday; i++) {
                int ord = r->byday[i].ord;
                if (r->byday[i].dow != dw) continue;
                if (ord == 0 || (ord > 0 && (dd - 1) / 7 + 1 == ord) || (ord < 0 && (days_in_month(y, m) - dd) / 7 + 1 == -ord)) return true;
            }
            return false;
        }
        return dd == d0;
    case 'Y':
        civil_days(d, &y, &m, &dd); civil_days(s0, &y0, &m0, &d0);
        return (y - y0) % r->interval == 0 && m == m0 && dd == d0;
    }
    return false;
}

static uint32_t hash_str(const char *s)
{
    uint32_t h = 2166136261u;
    while (s && *s) h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

// Splits "NAME;PARAMS:VALUE" in place. Returns the value; *params is "" when there are none.
static char *ics_split(char *line, char **params)
{
    bool quoted = false;
    char *p = line, *semi = NULL;
    for (; *p; p++) {
        if (*p == '"') quoted = !quoted;
        else if (*p == ';' && !quoted && !semi) semi = p;
        else if (*p == ':' && !quoted) break;
    }
    if (!*p) return NULL;
    *p = 0;
    if (semi) { *semi = 0; *params = semi + 1; } else *params = p;
    return p + 1;
}

static const char *ics_param(const char *params, const char *name)   // "TZID=Europe/Berlin;X=..." -> value start
{
    size_t n = strlen(name);
    for (const char *p = params; p && *p; p = strchr(p, ';') ? strchr(p, ';') + 1 : NULL)
        if (!strncasecmp(p, name, n) && p[n] == '=') return p + n + 1;
    return NULL;
}

static void ics_text(char *dst, size_t len, const char *v)   // undo \, \; \n \\ and clean
{
    size_t o = 0;
    for (; v && *v && o < len - 1; v++) {
        if (*v == '\\' && v[1]) { v++; dst[o++] = *v == 'n' || *v == 'N' ? ' ' : *v; }
        else dst[o++] = *v;
    }
    dst[o] = 0;
    cal_clean_text(dst);
}

// A meeting description as one plain line: HTML tags and entities dropped, blanks collapsed.
static void ics_plain(char *dst, size_t len, const char *v)
{
    size_t o = 0;
    bool tag = false, gap = false;
    for (; v && *v && o < len - 1; v++) {
        char ch = *v;
        if (ch == '\\' && v[1]) { v++; ch = *v == 'n' || *v == 'N' ? ' ' : *v; }
        if (ch == '<') { tag = true; gap = true; continue; }
        if (ch == '>' && tag) { tag = false; continue; }
        if (tag) continue;
        if (ch == '&') {
            const char *semi = strchr(v, ';');
            if (semi && semi - v <= 7) { ch = !strncmp(v, "&amp;", 5) ? '&' : ' '; v = semi; }
        }
        if (ch == ' ' || ch == '\t' || ch == '\r') { gap = true; continue; }
        if (gap && o) dst[o++] = ' ';
        gap = false;
        if (o < len - 1) dst[o++] = ch;
    }
    dst[o] = 0;
    cal_clean_text(dst);
}

static void found_add(meeting_t *f, int *n, int cap, const meeting_t *x)   // keeps the earliest `cap`, in order
{
    int i;
    if (*n < cap) i = (*n)++;
    else if (f[cap - 1].start > x->start) i = cap - 1;
    else return;
    f[i] = *x;
    for (; i > 0 && f[i - 1].start > f[i].start; i--) { meeting_t t = f[i]; f[i] = f[i - 1]; f[i - 1] = t; }
}

static bool s_all_day;                 // keep all-day entries too (the personal calendar)
void cal_all_day(bool keep) { s_all_day = keep; }

int cal_parse_ics(char *ics, const char *me, meeting_t *out, int max, time_t from, time_t to, time_t now)
{
    if (!ics || !strstr(ics, "BEGIN:VCALENDAR")) return -1;
    {   // A download that was cut short must not be mistaken for an empty calendar.
        size_t len = strlen(ics);
        const char *tail = len > 200 ? ics + len - 200 : ics;
        if (!strstr(tail, "END:VCALENDAR")) return -1;
    }
    // Unfold: a line break followed by a space or tab continues the previous line.
    char *w = ics;
    for (char *r = ics; *r; r++) {
        if (*r == '\r') continue;
        if (*r == '\n' && (r[1] == ' ' || r[1] == '\t')) { r++; continue; }
        *w++ = *r;
    }
    *w = 0;

    const time_t win_end = to;
    const long day_lo = (long)((from - 2 * 86400) / 86400), day_hi = (long)(win_end / 86400) + 1;
    enum { OVR = 256, EXD = 32, STARTS = 40 };
    static struct { uint32_t uid; time_t t; } ovr[OVR];
    int n_found = 0, n_ovr = 0;
    s_nfz = 0;

    for (int pass = 0; pass < 2; pass++) {
        // Pass 0 notes single changed occurrences of repeating meetings; pass 1 collects the meetings.
        char *line = ics;
        bool in_ev = false, in_tz = false;
        int tz_sub = 0;
        const char *summary = NULL, *location = NULL, *rrule = NULL, *status = NULL, *created = NULL, *descr = NULL;
        static char people[200];
        ics_time_t ds = { 0 }, de = { 0 }, rid = { 0 };
        time_t ex[EXD];
        int n_ex = 0, others = 0;
        uint32_t uid_hash = 0;
        char who[64] = "";
        bool declined = false, mine = false, meet = false, zoom = false, teams = false;
        long dur_s = 0;
        while (line && line < w) {
            char *nl = strchr(line, '\n'), saved = 0;
            if (nl) { saved = *nl; *nl = 0; }
            char *next = nl ? nl + 1 : NULL;
            if (!strcmp(line, "BEGIN:VEVENT")) {
                in_ev = true;
                summary = location = rrule = status = created = descr = NULL; people[0] = 0;
                ds = de = rid = (ics_time_t){ 0 };
                n_ex = others = 0; who[0] = 0; dur_s = 0; uid_hash = 0;
                declined = mine = meet = zoom = teams = false;
            } else if (!strcmp(line, "END:VEVENT") && in_ev) {
                in_ev = false;
                if (pass == 0) {
                    if (rid.ok && n_ovr < OVR && rid.t > from - 3 * 86400 && rid.t < win_end + 86400) { ovr[n_ovr].uid = uid_hash; ovr[n_ovr++].t = rid.t; }
                } else if (ds.ok && (!ds.date_only || s_all_day) && !declined && !(status && !strcmp(status, "CANCELLED"))) {
                    long len = de.ok ? (long)(de.t - ds.t) : dur_s ? dur_s : 1800;
                    time_t starts[STARTS];
                    int n_starts = 0;
                    rrule_t rr;
                    if (rrule && !rid.ok && rrule_parse(rrule, &rr)) {
                        uint32_t uh = uid_hash;
                        for (long d = day_lo; d <= day_hi && n_starts < STARTS; d++) {
                            if (!rrule_on(&rr, ds.days, d)) continue;
                            time_t t = ds.utc ? (time_t)((long long)d * 86400 + ds.secs) : wall_to_utc(d, ds.secs, ds.tz);
                            if (t + len <= from || t >= win_end || (rr.until && t > rr.until)) continue;
                            if (rr.count) {
                                int k = 0;
                                for (long x = ds.days; x <= d && k <= rr.count; x++) if (rrule_on(&rr, ds.days, x)) k++;
                                if (k > rr.count) continue;
                            }
                            bool skip = false;
                            for (int i = 0; i < n_ex; i++) if (ex[i] == t) skip = true;
                            for (int i = 0; i < n_ovr; i++) if (ovr[i].uid == uh && ovr[i].t == t) skip = true;
                            if (!skip) starts[n_starts++] = t;
                        }
                    } else if (ds.t + len > from && ds.t < win_end) {
                        starts[n_starts++] = ds.t;
                    }
                    if (n_starts) {
                        meeting_t f = { 0 };
                        ics_text(f.title, sizeof(f.title), summary && *summary ? summary : "(No title)");
                        if (others > 2) { char more[16]; snprintf(more, sizeof(more), " +%d", others - 2); strlcat(who, more, sizeof(who)); }
                        strlcpy(f.who, who[0] ? who : "Just you", sizeof(f.who));
                        cal_clean_text(f.who);
                        if (meet) strlcpy(f.where, "Google Meet", sizeof(f.where));
                        else if (zoom) strlcpy(f.where, "Zoom", sizeof(f.where));
                        else if (teams) strlcpy(f.where, "Teams", sizeof(f.where));
                        else ics_text(f.where, sizeof(f.where), location);
                        f.minutes = (int)(len / 60);
                        f.all_day = ds.date_only;
                        strlcpy(f.people, people, sizeof(f.people));
                        cal_clean_text(f.people);
                        ics_plain(f.desc, sizeof(f.desc), descr);
                        ics_time_t c = ics_time(created, NULL);
                        f.booked_new = !mine && me && *me && c.ok && now - c.t >= 0 && now - c.t < 3 * 3600;
                        for (int i = 0; i < n_starts; i++) { f.start = starts[i]; found_add(out, &n_found, max, &f); }
                    }
                }
            } else if (!in_ev && pass == 0 && !strcmp(line, "BEGIN:VTIMEZONE")) {
                in_tz = true; tz_sub = 0;
            } else if (in_tz) {
                if (!strcmp(line, "END:VTIMEZONE")) in_tz = false; else fzone_line(line, &tz_sub);
            } else if (in_ev) {
                char *params = NULL, *val = ics_split(line, &params);
                if (val) {
                    const char *tz = ics_param(params, "TZID");
                    if (!strcmp(line, "DTSTART")) ds = ics_time(val, tz);
                    else if (!strcmp(line, "DTEND")) de = ics_time(val, tz);
                    else if (!strcmp(line, "RECURRENCE-ID")) rid = ics_time(val, tz);
                    else if (!strcmp(line, "UID")) uid_hash = hash_str(val);
                    else if (pass == 0) { /* only times and ids matter in the first pass */ }
                    else if (!strcmp(line, "SUMMARY")) summary = val;
                    else if (!strcmp(line, "LOCATION")) { location = val; zoom |= strstr(val, "zoom.us") != NULL; teams |= strstr(val, "teams.microsoft") != NULL; meet |= strstr(val, "meet.google.com") != NULL; }
                    else if (!strcmp(line, "RRULE")) rrule = val;
                    else if (!strcmp(line, "STATUS")) status = val;
                    else if (!strcmp(line, "CREATED")) created = val;
                    else if (!strcmp(line, "X-GOOGLE-CONFERENCE")) meet |= strstr(val, "meet.google.com") != NULL;
                    else if (!strcmp(line, "DESCRIPTION")) { descr = val; zoom |= strstr(val, "zoom.us/j") != NULL; teams |= strstr(val, "teams.microsoft.com/l/meetup") != NULL; }
                    else if (!strcmp(line, "DURATION")) {
                        int dd = 0, hh = 0, mm = 0;
                        const char *p = val + (val[0] == 'P');
                        if (strchr(p, 'D')) dd = atoi(p);
                        const char *tp = strchr(p, 'T');
                        if (tp) { if (strchr(tp, 'H')) { hh = atoi(tp + 1); if (strchr(tp, 'M')) mm = atoi(strchr(tp, 'H') + 1); } else if (strchr(tp, 'M')) mm = atoi(tp + 1); }
                        dur_s = dd * 86400L + hh * 3600L + mm * 60L;
                    } else if (!strcmp(line, "EXDATE")) {
                        for (char *p = val; p && *p && n_ex < EXD; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL) {
                            ics_time_t e = ics_time(p, tz);
                            if (e.ok) ex[n_ex++] = e.t;
                        }
                    } else if (!strcmp(line, "ORGANIZER")) {
                        const char *mail = strcasestr(val, "mailto:");
                        mine = me && *me && mail && !strcasecmp(mail + 7, me);
                    } else if (!strcmp(line, "ATTENDEE")) {
                        const char *mail = strcasestr(val, "mailto:");
                        const char *ps = ics_param(params, "PARTSTAT");
                        if (me && *me && mail && !strcasecmp(mail + 7, me)) {
                            declined = ps && !strncasecmp(ps, "DECLINED", 8);
                        } else if (!ics_param(params, "CUTYPE") || strncasecmp(ics_param(params, "CUTYPE"), "RESOURCE", 8)) {
                            const char *cn = ics_param(params, "CN");
                            char name[40] = "";
                            if (cn) { if (*cn == '"') cn++; snprintf(name, sizeof(name), "%.*s", (int)(strcspn(cn, "\";") > 30 ? 30 : strcspn(cn, "\";")), cn); }
                            if (!name[0] || strchr(name, '@')) { const char *src = name[0] ? name : mail ? mail + 7 : ""; char t[40]; snprintf(t, sizeof(t), "%.*s", (int)(strcspn(src, "@") > 30 ? 30 : strcspn(src, "@")), src); strlcpy(name, t, sizeof(name)); }
                            if (name[0]) { if (people[0]) strlcat(people, ", ", sizeof(people)); strlcat(people, name, sizeof(people)); }
                            if (name[0] && ++others <= 2) { if (who[0]) strlcat(who, ", ", sizeof(who)); strlcat(who, name, sizeof(who)); }
                        }
                    }
                    // put the separators back so the second pass reads the same text
                    if (pass == 0) { val[-1] = ':'; if (params != val - 1) params[-1] = ';'; }
                }
            }
            if (nl && pass == 0) *nl = saved;
            line = next;
        }
        if (pass == 0) continue;
    }
    return n_found;
}

#ifdef ESP_PLATFORM
#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "settings.h"
#include "ui.h"

static const char *TAG = "cal";

// Trades the stored refresh token for a short-lived access token. Returns false if Google says no.
static bool sign_in(char *token, size_t len)
{
    static char body[900], cid[160], secret[80], refresh[400];
    settings_get_str("g_cid", cid, sizeof(cid), "");
    settings_get_str("g_secret", secret, sizeof(secret), "");
    settings_get_str("g_refresh", refresh, sizeof(refresh), "");
    if (!cid[0] || !refresh[0]) return false;
    snprintf(body, sizeof(body), "grant_type=refresh_token&client_id=%s&client_secret=%s&refresh_token=%s", cid, secret, refresh);
    int status = 0;
    char *reply = net_http("oauth2.googleapis.com", "POST", "https://oauth2.googleapis.com/token", NULL, body, 4096, &status);
    cJSON *root = reply ? cJSON_Parse(reply) : NULL;
    const cJSON *t = cJSON_GetObjectItem(root, "access_token");
    bool ok = status == 200 && cJSON_IsString(t);
    if (ok) strlcpy(token, t->valuestring, len);
    else ESP_LOGW(TAG, "sign-in refused (HTTP %d)", status);
    cJSON_Delete(root);
    free(reply);
    return ok;
}

// One round of this source; returns the milliseconds until the next one. Called by the data task.
int cal_step(void)
{
    static char token[512], url[640], link[400], me[96];
    static meeting_t got[DATA_MAX];
    static time_t known[DATA_MAX];          // start times already announced as new bookings
    static bool first = true;
    static int misses, n_week = -1;
    static meeting_t *week;                // scratch copy of the calendar weeks, swapped in under the lock
    static time_t token_until;
    char probe[8];
    settings_get_str("cal_url", link, sizeof(link), "");
    settings_get_str("g_refresh", probe, sizeof(probe), "");
    if (!link[0] && !probe[0]) {
        return 30000;                       // no calendar connected yet: the dashboard stays on sample data
    }
    time_t now = time(NULL);
    if (!net_time_is_set()) { return 3000; }
    int status = 0, n;
    if (link[0]) {
        // A private calendar link: the whole calendar as text, read-only by nature.
        settings_get_str("cal_me", me, sizeof(me), "");
        if (!strcmp(me, "-")) me[0] = 0;        // "-" means the owner skipped the email question
        char *reply = net_http("calendar.google.com", "GET", link, NULL, NULL, 6 * 1024 * 1024, &status);
        time_t from, to;
        data_cal_range(now, &from, &to);
        if (!week) week = heap_caps_calloc(CAL_MAX, sizeof(meeting_t), MALLOC_CAP_SPIRAM);
        n_week = reply && status == 200 && week ? cal_parse_ics(reply, me, week, CAL_MAX, from, to, now) : -1;
        free(reply);
        n = n_week < 0 ? -1 : data_cal_upcoming(week, n_week, now, got, DATA_MAX);
    } else {
        if (now >= token_until) {
            if (!sign_in(token, sizeof(token))) { return 5 * 60 * 1000; }
            token_until = now + 45 * 60;
        }
        cal_url(url, sizeof(url), now);
        char *reply = net_http("www.googleapis.com", "GET", url, token, NULL, 64 * 1024, &status);
        n = reply ? cal_parse(reply, got, DATA_MAX, now) : -1;
        free(reply);
        if (status == 401) token_until = 0;
    }
    if (n >= 0 && board_lvgl_lock(2000)) {
        dash_data_t *d = data_mut();
        memcpy(d->meetings, got, sizeof(got));
        d->n_meetings = n;
        d->cal_live = true;
        d->t_cal = time(NULL);
        if (n_week >= 0 && data_cal_store()) {
            memcpy(data_cal_store(), week, sizeof(meeting_t) * n_week);
            d->cal = data_cal_store();
            d->n_cal = n_week;
        }
        d->rev++;
        for (int i = 0; i < n && !first; i++) {
            bool seen = false;
            for (int k = 0; k < DATA_MAX; k++) if (known[k] == got[i].start) seen = true;
            if (got[i].booked_new && !seen && settings_get_int("n_meet", 1)) {
                char when[40], hm[8];
                fmt_hm(hm, sizeof(hm), got[i].start);
                snprintf(when, sizeof(when), "Today %s · %.20s", hm, got[i].where);
                ui_notify(NOTE_MEETING, got[i].title, when, UI_SCR_CALENDAR);
            }
        }
        board_lvgl_unlock();
        for (int i = 0; i < DATA_MAX; i++) known[i] = i < n && got[i].booked_new ? got[i].start : 0;
        first = false;
        ESP_LOGI(TAG, "%d meetings in the next 18 hours, %d in the calendar weeks", n, n_week);
    } else if (n < 0) {
        ESP_LOGW(TAG, "calendar not read (HTTP %d)", status);
        if (++misses <= 3) { return 30 * 1000; }   // try again soon, a few times
    }
    misses = 0;
    return (link[0] ? 10 : 2) * 60 * 1000;   // the link is the whole calendar (megabytes): every 10 minutes

}

// What the calendar calls itself (X-WR-CALNAME), cut to fit the key line without splitting a letter.
static void ics_name(const char *ics, char *out, size_t len, const char *fallback)
{
    strlcpy(out, fallback, len);
    const char *p = strstr(ics, "X-WR-CALNAME");
    const char *end = strstr(ics, "BEGIN:VEVENT");
    if (!p || (end && p > end)) return;
    p = strchr(p, ':');
    if (!p) return;
    p++;
    while (*p == ' ') p++;
    size_t n = strcspn(p, "\r\n");
    if (n >= len) { n = len - 1; while (n > 0 && ((unsigned char)p[n] & 0xC0) == 0x80) n--; }
    while (n > 0 && p[n - 1] == ' ') n--;
    if (!n) return;
    memcpy(out, p, n); out[n] = 0;
}

// The personal calendars: up to PCAL_SRC private links (the owner's own, the family's and two more),
// shown together in the personal view the way the phone shows them, each entry marked with the
// calendar it comes from. Read-only.
int cal2_step(void)
{
    static const char *const KEY[PCAL_SRC] = { "cal2_url", "cal3_url", "cal4_url", "cal5_url" };
    static const char *const FALLBACK[PCAL_SRC] = { "Own", "Family", "Third", "Fourth" };
    static char name[PCAL_SRC][12];
    static char link[400];
    static meeting_t *got, *one;
    static int misses;
    if (!net_time_is_set()) return 3000;
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    lt.tm_hour = lt.tm_min = lt.tm_sec = 0; lt.tm_isdst = -1;
    time_t from = mktime(&lt);
    int n = 0, links = 0, failed = 0;
    for (int k = 0; k < PCAL_SRC; k++) {
        settings_get_str(KEY[k], link, sizeof(link), "");
        if (strncmp(link, "https://", 8)) { name[k][0] = 0; continue; }     // not connected, or removed with "-"
        links++;
        if (!got) got = heap_caps_calloc(PCAL_MAX, sizeof(meeting_t), MALLOC_CAP_SPIRAM);
        if (!one) one = heap_caps_calloc(PCAL_MAX, sizeof(meeting_t), MALLOC_CAP_SPIRAM);
        if (!got || !one) return 60 * 1000;
        char host[64] = "calendar";
        const char *h = strstr(link, "://");
        if (h) { h += 3; size_t len = strcspn(h, "/"); if (len < sizeof(host)) { memcpy(host, h, len); host[len] = 0; } }
        int status = 0;
        char *reply = net_http(host, "GET", link, NULL, NULL, 3 * 1024 * 1024, &status);
        cal_all_day(true);
        int m = reply && status == 200 ? cal_parse_ics(reply, "", one, PCAL_MAX, from, from + 14 * 86400, now) : -1;
        cal_all_day(false);
        if (m >= 0) ics_name(reply, name[k], sizeof(name[k]), FALLBACK[k]);
        else if (!name[k][0]) strlcpy(name[k], FALLBACK[k], sizeof(name[k]));
        free(reply);
        if (m < 0) { failed++; ESP_LOGW(TAG, "personal calendar %d not read (HTTP %d)", k + 1, status); continue; }
        ESP_LOGI(TAG, "personal calendar %d read: %d entries", k + 1, m);
        for (int i = 0; i < m && n < PCAL_MAX; i++) { one[i].src = (uint8_t)k; got[n++] = one[i]; }
    }
    if (!links) {                                           // every link removed: stop showing what was read from them
        if (data_get()->pcal_live && board_lvgl_lock(2000)) {
            dash_data_t *d = data_mut();
            d->n_pcal = 0; d->pcal_live = false; memset(d->pcal_name, 0, sizeof(d->pcal_name));
            d->rev++;
            board_lvgl_unlock();
        }
        return 30000;
    }
    if (failed && ++misses <= 3) return 60 * 1000;       // keep what is shown and try again soon, a few times
    for (int i = 1; i < n; i++) {                           // all calendars in one list, by time
        meeting_t m = got[i];
        int j = i;
        for (; j > 0 && got[j - 1].start > m.start; j--) got[j] = got[j - 1];
        got[j] = m;
    }
    if (failed < links && data_pcal_store() && board_lvgl_lock(2000)) {
        dash_data_t *d = data_mut();
        memcpy(data_pcal_store(), got, sizeof(meeting_t) * n);
        d->pcal = data_pcal_store(); d->n_pcal = n; d->pcal_live = true; d->t_pcal = time(NULL);
        memcpy(d->pcal_name, name, sizeof(d->pcal_name));
        d->rev++;
        board_lvgl_unlock();
    }
    misses = 0;
    return 15 * 60 * 1000;
}

#endif
