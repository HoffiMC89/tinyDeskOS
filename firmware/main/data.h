// The dashboard's data model. Apps (calendar, HubSpot, weather, markets...) fill it; widgets only
// read it. Until a source is connected, data_demo_init() fills it with realistic sample data and
// `demo` is set, which the UI shows as a "Demo data" badge.
#pragma once

#include <stdbool.h>
#include <time.h>
#include "wx_places.h"

#define DATA_MAX 8
#define DEALS_MAX 12
#define PCAL_SRC 4          // personal calendars shown together, each in its own colour
#define PCAL_MAX 40         // entries kept from the personal calendar (today and 13 days on)
#define CAL_MAX 320         // meetings kept for the calendar views (four calendar weeks)

typedef struct {
    char title[64];
    char who[64];
    char where[40];
    time_t start;
    int minutes;
    bool booked_new;        // booked through a scheduling link since last seen
    char people[200];       // everyone invited, for the details view
    char desc[240];         // start of the meeting's description, plain text
    bool all_day;           // an all-day entry (personal calendar only)
    uint8_t src;            // personal calendars only: which of the PCAL_SRC links it came from
} meeting_t;

typedef struct {
    char name[64];
    int stage_i;            // index into the pipeline's stages[]
    int amount;             // USD, 0 = none entered
    time_t created;
    bool is_new;
} deal_t;

typedef struct {
    char name[20];
    int count;
    int value;              // USD
} stage_t;

// One HubSpot sales pipeline, its stages folded into a few columns. The last column is work
// already won and under way; `total` and `n_open` count the columns before it.
#include "owner_config.h"
#define PIPES OWN_PIPES_N         // one or two sales pipelines, from the config file
#define PIPE_DEALS 60
typedef struct {
    char name[16];
    stage_t stages[DATA_MAX];
    int n_stages;
    int total;              // USD, open deals
    int n_open;
    int new_7d;             // open deals created in the last 7 days
    int won_count, won_value;   // closed as won in the last 30 days
    deal_t deals[PIPE_DEALS];   // newest first, a few per column
    int n_deals;
} pipe_t;

typedef enum { SVC_OK, SVC_DEGRADED, SVC_DOWN } svc_state_t;

typedef struct {
    char name[32];
    svc_state_t state;
    char detail[48];
} service_t;

typedef enum { WX_CLEAR, WX_PARTLY, WX_CLOUDY, WX_RAIN, WX_STORM, WX_SNOW, WX_FOG } wx_t;

typedef struct {
    time_t at;
    int temp;
    wx_t cond;
    int precip_pct;
} wx_hour_t;

typedef struct {
    char place[24];
    char unit;              // 'F' = wind in mph, 'C' = km/h. Temperatures are always Celsius.
    int temp, feels, hi, lo;
    wx_t cond;
    int wind;               // mph or km/h
    int humidity;
    char next[48];          // what happens next, e.g. "Rain in 50 min"
    wx_t next_cond;
    bool next_alert;        // rain/storm coming: worth a notification
    wx_hour_t hours[8];
    time_t sunrise, sunset;
    bool is_day;
    int utc_offset;         // seconds, for the place's local time
    bool live;              // filled from the weather service (not demo data)
    // Rain map: precipitation level 0..4 on a grid around the place, one frame per 15 minutes.
    uint8_t radar[RADAR_FRAMES][RADAR_ROWS][RADAR_COLS];
    bool radar_any;         // any rain in any frame
} weather_t;

typedef struct {
    char sym[8];
    char name[24];
    bool is_index;
    int price_cents;
    int change_bp;          // day change in basis points (125 = +1.25%)
    int series[14];         // intraday, oldest first
} quote_t;

#define PF_MAX 24
#define PF_PTS 28           // points in the portfolio line charts
typedef struct {
    char sym[8];
    char name[24];
    double shares;
    int price_cents;
    int change_bp;          // today
    int week_bp;            // over the last 7 days
    int week[14];           // price over the last 7 days, oldest first
} holding_t;

// One figure on the "Numbers" tile: followers, subscribers, a percentage.
#define NUMS 4
typedef struct {
    char label[16];
    int value;
    bool pct;               // a percentage: the change is then in points
    int delta;              // change over the period in `note`
    char note[12];          // "30 days"
} num_t;

// One task from the Slack canvas (sections P1, P2 and P3).
#define TASKS_MAX 64
typedef struct {
    char title[160];
    char area[24];
    char due[40];
    char who[64];
    char src[48];           // where it came from: "Slack · Granola"
    char note[900];         // the context note, plain text
    uint8_t prio;           // 1..3
    bool done;              // ticked, in the canvas or here
    bool wait;              // ticked or reopened here; Slack has not been told yet
    bool urgent;            // due today or overdue
    uint32_t key;           // stays the same for this task from one read to the next
    uint32_t off, len;      // its line in the canvas text last read (for the tick)
} task_t;

typedef struct {
    bool demo;
    time_t updated;

    const task_t *tasks;    // in canvas order
    int n_tasks;
    bool tasks_live;        // tasks come from the Slack canvas (not sample data)
    time_t t_tasks;

    meeting_t meetings[DATA_MAX];
    int n_meetings;
    bool cal_live;          // meetings come from the connected calendar (not sample data)
    const meeting_t *pcal;  // the personal calendar: today and the 13 days after, in time order
    int n_pcal;
    char pcal_name[PCAL_SRC][12];   // what each personal calendar is called; empty when that link is not connected
    bool pcal_live;
    time_t t_pcal;
    const meeting_t *cal;   // every meeting from last week's Monday to four weeks on, in time order
    int n_cal;

    pipe_t pipes[PIPES];
    bool hs_live;           // pipelines come from HubSpot (not sample data)

    service_t claude;
    service_t bots[DATA_MAX];
    int n_bots;

    char social_channel[24];
    int social_followers;
    int social_delta_7d;
    int social_series[14];  // daily followers, oldest first

    int mc_on_time_pct;     // delivery: jobs on time
    int mc_jobs_open;
    int mc_series[14];

    num_t nums[NUMS];       // sample figures until each has a source
    bool svc_live;          // Claude and bot status come from a real check (not sample data)

    weather_t wx[WX_PLACES];  // [0] is home
    int rev;                // bumped whenever a source updates the data
    time_t t_wx, t_mkt, t_cal, t_hs;   // when each source last delivered (the portfolio keeps its own: pf_t1)

    holding_t pf[PF_MAX];     // the owner's portfolio, largest position first
    int n_pf;
    long long pf_value_cents; // total value now
    long long pf_day_cents;   // change today
    int pf_day_bp, pf_week_bp;
    int pf_day[PF_PTS];       // total value through today, in dollars, oldest first
    int pf_week[PF_PTS];      // total value over the last 7 days, in dollars
    time_t pf_day_t0, pf_week_t0, pf_t1;   // when those lines start and end
    bool pf_live;

    quote_t quotes[DATA_MAX];
    int n_quotes;
    bool market_open;
    char market_note[32];   // "Closes in 2 h 14 min"
} dash_data_t;

const dash_data_t *data_get(void);
dash_data_t *data_mut(void);     // for data sources; hold the LVGL lock while writing
void data_demo_radar(weather_t *w);  // a sample storm front, for previews
void data_demo_init(void);
const char *wx_name(wx_t c);
int wx_other_temp(const weather_t *w, int v);                 // the same temperature in the other unit
char wx_other_unit(const weather_t *w);                       // 'C' for a Fahrenheit place and the reverse
meeting_t *data_pcal_store(void);                              // room for PCAL_MAX entries
meeting_t *data_cal_store(void);                               // room for CAL_MAX meetings (allocated once)
void data_cal_range(time_t now, time_t *from, time_t *to);      // Monday 00:00 of last week, and 28 days later
// Fills `out` with the meetings still ahead in the next 18 hours (for the dashboard); returns how many.
int data_cal_upcoming(const meeting_t *cal, int n, time_t now, meeting_t *out, int max);
void fmt_usd(char *out, int len, long long cents, bool with_cents);   // "$48,213" or "$48,213.40"
void fmt_updated(char *out, int len, time_t t);                // "updated 12:41", or "sample data" when t is 0
void fmt_ago(char *out, int len, time_t when);                 // "4 min", "2 h", "Tue"
void fmt_place_time(char *out, int len, const weather_t *w);  // local time at the place, "14:30"
bool data_is_daytime(void);  // between today's sunrise and sunset (07:00-19:00 without weather)

// Formatting helpers shared by widgets.
int data_pipe_index(void);                            // which pipeline the dashboard tile shows
const pipe_t *data_pipe(void);
void fmt_money(char *out, int len, int usd);         // $1.2M, $482k, $9,400
void fmt_until(char *out, int len, time_t when);     // "in 12 min", "in 2 h", "now", "at 9:00"
void fmt_hm(char *out, int len, time_t when);        // "14:30"
void fmt_price(char *out, int len, const quote_t *q); // "$182.44", "5,987.40"
void fmt_change(char *out, int len, int bp);         // "+1.25%"

void data_demo_tick(void);          // demo mode: keeps the made-up data looking fresh (once a minute)
void data_demo_toggle_task(int index);   // demo mode: tick a made-up task
