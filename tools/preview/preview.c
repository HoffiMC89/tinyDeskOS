// Renders the real tinyDeskOS UI (firmware/main/ui.c) on the Mac and saves one PNG per page.
// Hardware calls are replaced by stand-ins below that return realistic sample data.
// Usage: preview <out_dir> [portrait]
#include "owner_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "lvgl.h"
#include "board.h"
#include "cp_update.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "net.h"
#include "settings.h"
#include "ui.h"
#include "data.h"
#include "wx_api.h"
#include "mkt_api.h"
#include <unistd.h>
#include "updater.h"

// ---------------------------------------------------------------- stand-ins for the hardware

static int s_rotation = 270;
static int64_t now_us(void) { struct timeval tv; gettimeofday(&tv, NULL); return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec; }
static int64_t s_boot_us;

// DESKOS_FAKE_TIME=<unix seconds>: the clock stands still at that moment, so two runs give the same
// pictures and can be compared file by file. Everything in this program that asks for the time gets it.
time_t time(time_t *out)
{
    static time_t fixed = -1;
    if (fixed == -1) { const char *e = getenv("DESKOS_FAKE_TIME"); fixed = e ? (time_t)atol(e) : 0; }
    time_t v = fixed ? fixed : (time_t)(now_us() / 1000000);
    if (out) *out = v;
    return v;
}

const esp_app_desc_t *esp_app_get_description(void) { static esp_app_desc_t d = { "preview", "deskos" }; return &d; }
void esp_chip_info(esp_chip_info_t *o) { o->revision = 302; }
size_t heap_caps_get_free_size(int caps) { return caps == MALLOC_CAP_SPIRAM ? 29u << 20 : 214u << 10; }
void esp_restart(void) {}
int64_t esp_timer_get_time(void) { return now_us() - s_boot_us + 3 * 3600 * 1000000LL; }

esp_err_t board_set_brightness(int p) { return ESP_OK; }
void board_probe_i2c(char *out, size_t len) { snprintf(out, len, "audio codec, clock (RTC), CAMERA sensor, touch"); }
void board_apply_rotation(lv_display_t *d) {}
bool board_lvgl_lock(int t) { return true; }
void board_lvgl_unlock(void) {}

const char *cp_update_version(void) { return "3.1.0"; }
const char *updater_status(void) { return "up to date"; }
void updater_confirm_now(void) {}

bool net_is_connected(void) { return true; }
bool net_time_is_set(void) { return true; }
int net_rssi(void) { return -41; }
static int s_pv_wifi;   // 0 nothing searched, 1 found, 2 wrong password
void net_wifi_scan(void) {}
net_scan_t net_wifi_scan_state(void) { return s_pv_wifi ? NET_SCAN_DONE : NET_SCAN_IDLE; }
net_join_t net_wifi_join_state(void) { return s_pv_wifi == 2 ? NET_JOIN_WRONG_PASS : NET_JOIN_IDLE; }
void net_wifi_join(const char *ssid, const char *pass) {}
void net_wifi_name(char *out, size_t len) { snprintf(out, len, "Office"); }
int net_wifi_found(net_ap_t *out, int max)
{
    static const net_ap_t S[] = { { "Office", -41, true }, { "Office Guest", -44, false }, { "Home 5G", -58, true }, { "Workshop", -66, true },
                                  { "Neighbour-2G", -74, true }, { "Printer-Setup", -81, false } };
    int n = s_pv_wifi ? (int)(sizeof(S) / sizeof(S[0])) : 0;
    memcpy(out, S, sizeof(net_ap_t) * n);
    return n;
}
void net_refresh_all(void) {}
void net_refresh_one(int s) {}
void sys_stats(sys_stats_t *o)
{
    *o = (sys_stats_t){ .int_free_kb = 152, .int_total_kb = 378, .int_min_kb = 131, .int_largest_kb = 62,
                        .ext_free_kb = 27300, .ext_total_kb = 32768, .temp_c = 47, .tasks = 19, .rssi = -41,
                        .since_ok_s = 12, .fails = 0, .rejoins = 0, .uptime_s = 5 * 3600 + 14 * 60,
                        .last_restart = "power was connected" };
}
void net_ip_string(char *b, size_t n) { snprintf(b, n, "192.168.1.50"); }
size_t netlog_snapshot(netlog_entry_t *out, size_t max)
{
    const netlog_entry_t demo[] = {
        { "My-Mac.local", "GET", 368, 0 },
        { "calendar.google.com", "GET", 12, 0 },
        { "api.open-meteo.com", "GET", 96, 0 },
        { "query1.finance.yahoo.com", "GET", 48, 0 },
        { "pool.ntp.org", "NTP", 1, 0 },
    };
    size_t n = sizeof(demo) / sizeof(demo[0]);
    if (n > max) n = max;
    for (size_t i = 0; i < n; i++) { out[i] = demo[i]; out[i].last_us = esp_timer_get_time() - (int64_t)(i * 9000 + 12) * 1000000; }
    return n;
}

static const char *s_pv_brand, *s_pv_work = OWN_PREVIEW_WORK, *s_pv_me = OWN_PREVIEW_ME;   // from the config file
static int s_pv_look, s_pv_logo, s_pv_demo = OWN_DEMO_DEFAULT;
static const char *s_pv_keys = "";   // settings that count as present, e.g. "cal_url hs_token"
// DESKOS_LOOK_FILE: the lines `./deskos look` would send, to try names and an own logo without a display.
static struct { char key[16]; char *val; } s_lookfile[12];
static int s_lookfile_n;
static void lookfile_load(void)
{
    const char *path = getenv("DESKOS_LOOK_FILE");
    FILE *f = path ? fopen(path, "r") : NULL;
    if (!f) return;
    static char line[8200];
    while (s_lookfile_n < 12 && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\n")] = 0;
        char *v = strchr(line, ' ');
        if (!v) continue;
        *v++ = 0;
        snprintf(s_lookfile[s_lookfile_n].key, 16, "%s", line);
        s_lookfile[s_lookfile_n++].val = strdup(strcmp(v, "-") ? v : "");
    }
    fclose(f);
}
static const char *s_layout;   // a saved dashboard layout to preview, or NULL for the default
esp_err_t settings_get_str(const char *k, char *out, size_t len, const char *def)
{
    if (s_layout && strcmp(k, "layout4") == 0) { snprintf(out, len, "%s", s_layout); return ESP_OK; }
    for (int i = 0; i < s_lookfile_n; i++) if (strcmp(k, s_lookfile[i].key) == 0) { snprintf(out, len, "%s", s_lookfile[i].val); return ESP_OK; }
    if (k[0] && strstr(s_pv_keys, k)) { snprintf(out, len, "x"); return ESP_OK; }
    if (strcmp(k, "brand") == 0 && s_pv_brand) { snprintf(out, len, "%s", s_pv_brand); return ESP_OK; }
    if (strcmp(k, "name_work") == 0) { snprintf(out, len, "%s", s_pv_work); return ESP_OK; }
    if (strcmp(k, "name_me") == 0) { snprintf(out, len, "%s", s_pv_me); return ESP_OK; }
    snprintf(out, len, "%s", def ? def : ""); return ESP_ERR_NOT_FOUND;
}
esp_err_t settings_set_str(const char *k, const char *v) { return ESP_OK; }
static int s_theme, s_hs_pipe, s_pv_area;
int settings_get_int(const char *k, int def)
{
    for (int i = 0; i < s_lookfile_n; i++) if (strcmp(k, s_lookfile[i].key) == 0) return atoi(s_lookfile[i].val);
    if (strcmp(k, "demo") == 0) return s_pv_demo;
    if (strcmp(k, "look") == 0) return s_pv_look;
    if (strcmp(k, "logo") == 0) return s_pv_logo;
    if (strcmp(k, "hs_pipe") == 0) return s_hs_pipe;
    if (strcmp(k, "f_area") == 0) return s_pv_area;
    if (strcmp(k, "theme") == 0) return s_theme; return strcmp(k, "rotation") == 0 ? s_rotation : strcmp(k, "brightness") == 0 ? 80 : def; }
esp_err_t settings_set_int(const char *k, int v) { return ESP_OK; }

// ---------------------------------------------------------------- rendering

static uint16_t *s_fb;
static int32_t s_w, s_h;

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *src = (const uint16_t *)px;
    for (int32_t y = a->y1; y <= a->y2; y++)
        for (int32_t x = a->x1; x <= a->x2; x++) s_fb[y * s_w + x] = *src++;
    lv_display_flush_ready(d);
}

static uint32_t tick_cb(void) { return (uint32_t)(now_us() / 1000); }

static void save_png(const char *path)
{
    char bmp[512];
    snprintf(bmp, sizeof(bmp), "%s.bmp", path);
    FILE *f = fopen(bmp, "wb");
    int row = (s_w * 3 + 3) & ~3;
    uint32_t size = 54 + row * s_h;
    uint8_t h[54] = { 'B', 'M' };
    *(uint32_t *)(h + 2) = size; *(uint32_t *)(h + 10) = 54; *(uint32_t *)(h + 14) = 40;
    *(int32_t *)(h + 18) = s_w; *(int32_t *)(h + 22) = -s_h; *(uint16_t *)(h + 26) = 1; *(uint16_t *)(h + 28) = 24;
    fwrite(h, 1, 54, f);
    uint8_t *line = calloc(1, row);
    for (int32_t y = 0; y < s_h; y++) {
        for (int32_t x = 0; x < s_w; x++) {
            uint16_t c = s_fb[y * s_w + x];
            uint8_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
            line[x * 3 + 0] = (b << 3) | (b >> 2);
            line[x * 3 + 1] = (g << 2) | (g >> 4);
            line[x * 3 + 2] = (r << 3) | (r >> 2);
        }
        fwrite(line, 1, row, f);
    }
    free(line);
    fclose(f);
    char cmd[1200];
    snprintf(cmd, sizeof(cmd), "sips -s format png \"%s\" --out \"%s\" >/dev/null && rm \"%s\"", bmp, path, bmp);
    system(cmd);
    printf("%s\n", path);
}

static void settle(lv_display_t *d, int ms)
{
    int64_t until = now_us() + (int64_t)ms * 1000;
    do { lv_timer_handler(); usleep(5000); } while (now_us() < until);
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_display_get_layer_top(d));
    lv_refr_now(d);
}

// DESKOS_DUMP_TEXT=1: every piece of text on the screen and the layer above it, one line each, after
// the picture's name. Used to search what a screen shows for words that must not be there.
static void dump_obj(const char *shot, lv_obj_t *o)
{
    if (lv_obj_check_type(o, &lv_label_class)) printf("TEXT\t%s\t%s\n", shot, lv_label_get_text(o));
    if (lv_obj_check_type(o, &lv_buttonmatrix_class)) return;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) dump_obj(shot, lv_obj_get_child(o, i));
}
static void dump_text(const char *shot, lv_display_t *d) { dump_obj(shot, lv_screen_active()); dump_obj(shot, lv_display_get_layer_top(d)); }

static void clear_top(lv_display_t *d) { lv_obj_clean(lv_display_get_layer_top(d)); }

static char *slurp(const char *dir, const char *name, int place)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/.cache/%s_%d.json", dir, name, place);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = calloc(1, n + 1);
    fread(b, 1, n, f); fclose(f);
    return b;
}

// Loads the live Open-Meteo answers that `deskos preview` fetched, so mockups show real weather.
static void load_live_weather(const char *dir)
{
    for (int p = 0; p < WX_PLACES; p++) {
        weather_t *w = &data_mut()->wx[p];
        char *fc = slurp(dir, "forecast", p), *rd = slurp(dir, "radar", p);
        if (fc && wx_parse_forecast(fc, w)) {
            if (!rd || !wx_parse_radar(rd, w)) { memset(w->radar, 0, sizeof(w->radar)); w->radar_any = false; }
            printf("live weather: %s %d°%c, %s\n", w->place, w->temp, w->unit, w->next);
        }
        free(fc); free(rd);
    }
}

// Same for the market quotes.
static void load_live_quotes(const char *dir)
{
    static quote_t got[DATA_MAX];
    char note[32] = "";
    bool open = false, any = false;
    int ok = 0;
    for (int i = 0; i < mkt_count(); i++) {
        char *b = slurp(dir, "quote", i);
        if (b && mkt_parse(b, i, &got[ok], &open, note, sizeof(note))) { ok++; any |= open; }
        free(b);
    }
    if (!ok) return;
    dash_data_t *d = data_mut();
    memcpy(d->quotes, got, sizeof(got[0]) * ok);
    d->n_quotes = ok; d->market_open = any;
    snprintf(d->market_note, sizeof(d->market_note), "%s", note);
    printf("live quotes: %d, %s\n", ok, note);
}

// And the portfolio prices.
#include "pf_api.h"
static void load_live_portfolio(const char *dir)
{
    int ok = 0;
    for (int i = 0; i < pf_count(); i++) { char *b = slurp(dir, "pf", i); if (b && pf_feed(i, b)) ok++; free(b); }
    for (int i = 0; i < pf_buy_count(); i++) { char *b = slurp(dir, "pfbuy", i); if (b) pf_buy_feed(i, b); free(b); }
    data_mut()->t_wx = time(NULL) - 7 * 60; data_mut()->t_cal = time(NULL) - 4 * 60; data_mut()->cal_live = true; data_mut()->t_mkt = time(NULL) - 12 * 60;
    if (pf_compute(data_mut(), time(NULL))) printf("live portfolio: %d of %d prices\n", ok, pf_count());
}

// And the tasks (the canvas text saved by `deskos slack`).
#include "tk_api.h"
static void load_live_tasks(const char *dir)
{
    char *b = slurp(dir, "tasks", 0), *md = b ? tk_content(b) : NULL;
    int n = md ? tk_parse(md, tk_store(), TASKS_MAX) : 0;
    if (n) { tk_show(tk_store(), n); data_mut()->tasks_live = true; data_mut()->t_tasks = time(NULL) - 2 * 60; printf("live tasks: %d\n", n); }
    free(b);
}

// And the HubSpot pipelines (replies saved by `deskos hubspot`).
#include "hs_api.h"
static void load_live_hubspot(const char *dir)
{
    static pipe_t got[PIPES];
    for (int i = 0; i < PIPES; i++) {
        char after[16], *b = slurp(dir, "hs", i), *w = slurp(dir, "hswon", i);
        hs_begin(&got[i], i);
        bool ok = b && hs_feed(&got[i], i, b, time(NULL), after, sizeof(after)) >= 0;
        if (w) hs_feed_won(&got[i], w);
        free(b); free(w);
        if (!ok) return;
    }
    memcpy(data_mut()->pipes, got, sizeof(got));
    data_mut()->hs_live = true;
    data_mut()->t_hs = time(NULL) - 3 * 60;
    printf("live pipelines: %d and %d open deals\n", got[0].n_open, got[1].n_open);
}

void audio_chime(int kind) {}

// The focus record's stand-in: sample sessions for the last two weeks (none with DESKOS_FOCUS_EMPTY).
#include "focus_log.h"
#include "demo.h"
static focus_rec_t s_fl[96];
static int s_fl_n, s_fl_empty;
const char *focus_area_name(int id) { return demo_area_name(id); }
int focus_area_id(const char *name) { return demo_area_id(name); }
void focus_log_add(time_t start, int planned, int actual, int end, int pauses, int area)
{ if (s_fl_n < 96) s_fl[s_fl_n++] = (focus_rec_t){ (uint32_t)start, planned, actual, end, pauses, area, 0xA5 }; }
void focus_log_init(void) { s_fl_n = demo_focus_records(s_fl, 96); }      // the same made-up sessions demo mode shows
void focus_log_demo(bool on) { if (on && !s_fl_n) focus_log_init(); }
#include "meet_log.h"
static meet_rec_t s_ml[32]; static int s_ml_n;
void meet_log_add(const meet_rec_t *r) { if (s_ml_n < 32) s_ml[s_ml_n++] = *r; }
void meet_log_init(void) { s_ml_n = demo_meet_records(s_ml, 32); }
void meet_log_demo(bool on) { if (on && !s_ml_n) meet_log_init(); }
int meet_log_count(void) { return s_fl_empty ? 0 : s_ml_n; }
const meet_rec_t *meet_log_at(int i) { return &s_ml[i]; }
bool meet_log_is_sample(void) { return !demo_on(); }
int focus_log_count(void) { return s_fl_empty ? 0 : s_fl_n; }
const focus_rec_t *focus_log_at(int i) { return &s_fl[i]; }
bool focus_log_is_sample(void) { return !s_fl_empty && !demo_on(); }

// Camera stand-in: a fixed test pattern, so the Camera test screen's layout can be previewed.
#include "camera.h"
static uint16_t s_cam_px[CAM_VIEW_W * CAM_VIEW_H];
const uint16_t *cam_start(void)
{
    for (int y = 0; y < CAM_VIEW_H; y++) for (int x = 0; x < CAM_VIEW_W; x++) {
        int v = 40 + (x * 90 / CAM_VIEW_W) + (y * 60 / CAM_VIEW_H) + (((x / 64) + (y / 64)) & 1) * 14;
        s_cam_px[y * CAM_VIEW_W + x] = (uint16_t)(((v >> 3) << 11) | ((v >> 2) << 5) | (v >> 3));
    }
    return s_cam_px;
}
void cam_stop(void) {}
// The watcher (guard.c) is hardware; the preview shows a plausible state.
static int s_g_still = 40, s_g_cam;
void guard_start(void) {}
void guard_retry(void) {}
bool guard_tripped(void) { return false; }
void guard_ui(int idle, bool paused) {}
int guard_still_s(void) { return s_g_still; }
int guard_auto_percent(void) { return 64; }
bool guard_camera_on(void) { return s_g_cam; }
void guard_status(char *out, size_t len) { snprintf(out, len, "Last look 14:32 \xC2\xB7 movement seen \xC2\xB7 room light 41200, screen at 64 %%"); }
bool cam_running(void) { return true; }
uint32_t cam_frames(void) { return 1; }
void cam_status(char *out, size_t len) { snprintf(out, len, "1288x728 sensor picture\n15 pictures per second"); }
void board_render_stats(int *n, int *a, int *m) { *n = 900; *a = 9; *m = 21; }

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : ".";
    if (argc > 2 && strcmp(argv[2], "hs") == 0) {     // print the HubSpot search requests for `deskos hubspot`
        static char body[1400];
        for (int i = 0; i < PIPES; i++) for (int k = 0; k < 2; k++) {
            hs_body(body, sizeof(body), i, k, "", time(NULL));
            printf("%s_%d %s\n", k ? "hswon" : "hs", i, body);
        }
        return 0;
    }
    if (argc > 2 && strcmp(argv[2], "urls") == 0) {   // print the weather URLs for the fetch step
        static char url[4096];
        for (int p = 0; p < WX_PLACES; p++) {
            wx_url_forecast(url, sizeof(url), p); printf("forecast_%d %s\n", p, url);
            wx_url_radar(url, sizeof(url), p);    printf("radar_%d %s\n", p, url);
        }
        for (int i = 0; i < mkt_count(); i++) { mkt_url(url, sizeof(url), i); printf("quote_%d %s\n", i, url); }
        for (int i = 0; i < pf_count(); i++) { pf_url(url, sizeof(url), i); printf("pf_%d %s\n", i, url); }
        for (int i = 0; i < pf_buy_count(); i++) { pf_buy_url(url, sizeof(url), i); printf("pfbuy_%d %s\n", i, url); }
        return 0;
    }
    bool portrait = argc > 2 && strcmp(argv[2], "portrait") == 0;
    s_rotation = portrait ? 0 : 270;
    s_w = portrait ? 800 : 1280;
    s_h = portrait ? 1280 : 800;
    s_boot_us = now_us();

    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = lv_display_create(s_w, s_h);
    size_t bytes = (size_t)s_w * s_h * 2;
    s_fb = calloc(1, bytes);
    if (getenv("DESKOS_LIKE_DEVICE"))   // draw the way the display does: in quarter-screen bands, two buffers
        lv_display_set_buffers(d, malloc(bytes / 4), malloc(bytes / 4), bytes / 4, LV_DISPLAY_RENDER_MODE_PARTIAL);
    else
        lv_display_set_buffers(d, malloc(bytes), NULL, bytes, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(d, flush_cb);

    if (getenv("DESKOS_DEMO")) s_pv_demo = atoi(getenv("DESKOS_DEMO"));   // 1: sample data on every tile, 0: "not set up"
    lookfile_load();
    ui_start(d);
    load_live_weather(out);
    load_live_quotes(out);
    load_live_portfolio(out);
    load_live_hubspot(out);
    load_live_tasks(out);
    if (getenv("DESKOS_DEMO_MODE")) demo_set(true);     // every picture of this run in demo mode: made-up data, neutral names
    ui_show(UI_SCR_DASH, false);
    const char *sfx = portrait ? "-portrait" : "";
    char path[512];
#define SHOT(name, ms) do { settle(d, ms); if (getenv("DESKOS_DUMP_TEXT")) dump_text(name, d); snprintf(path, sizeof(path), "%s/%s%s.png", out, name, sfx); save_png(path); } while (0)

    SHOT("01-dashboard", 700);
    { extern void preview_tasks(int tab, int index); extern void tk_toggle(int index);
      if (getenv("DESKOS_ONLY_LOCK")) {
          extern void preview_settings_tab(int tab); extern void ui_lock_now(void); extern void ui_lock_change_code(void); extern void ui_lock_close(void);
          preview_settings_tab(2); ui_show(UI_SCR_SETTINGS, false); SHOT("40-settings-lock-sleep", 500);
          preview_settings_tab(0); ui_show(UI_SCR_SETTINGS, false); SHOT("41-settings-display-auto-brightness", 500);
          preview_settings_tab(8); ui_show(UI_SCR_SETTINGS, false); SHOT("42-settings-privacy", 500);
          ui_show(UI_SCR_DASH, false); ui_lock_now(); SHOT("43-lock-screen", 500);
          ui_lock_close(); ui_lock_change_code(); SHOT("44-change-code", 500);
          ui_lock_close(); s_g_cam = 1; ui_show(UI_SCR_DASH, false); SHOT("45-dashboard-camera-dot", 700); s_g_cam = 0;
          s_theme = 2; ui_show(UI_SCR_DASH, false); ui_lock_now(); SHOT("46-dark-lock-screen", 500);
          ui_lock_close(); s_theme = 1; ui_show(UI_SCR_DASH, false); ui_lock_now(); SHOT("47-light-lock-screen", 500);
          ui_lock_close(); preview_settings_tab(2); ui_show(UI_SCR_SETTINGS, false); SHOT("48-light-settings-lock-sleep", 500);
          { extern void preview_wifi_entry(const char *ssid, const char *typed, bool show); extern void ui_wifi_close(void);
            s_theme = 2; s_pv_wifi = 1; preview_settings_tab(9); ui_show(UI_SCR_SETTINGS, false); SHOT("51-dark-settings-connections", 500);
            preview_wifi_entry("Home 5G", "Sommer2024", true); SHOT("52-dark-wifi-password", 500); ui_wifi_close();
            s_theme = 1; ui_show(UI_SCR_SETTINGS, false); SHOT("53-light-settings-connections", 500);
            preview_wifi_entry("Home 5G", "Sommer2024", false); SHOT("54-light-wifi-password-hidden", 500); ui_wifi_close();
            s_pv_wifi = 2; ui_show(UI_SCR_SETTINGS, false); SHOT("55-light-wifi-wrong-password", 500); s_pv_wifi = 0; }
          { extern void ui_brightness_hold(int p); ui_brightness_hold(35); preview_settings_tab(0); ui_show(UI_SCR_SETTINGS, false); SHOT("49-light-settings-brightness-held", 500);
            s_theme = 2; ui_show(UI_SCR_SETTINGS, false); SHOT("50-dark-settings-brightness-held", 500); }
          return 0;
      }
      if (getenv("DESKOS_ONLY_FOCUS")) {
          extern void preview_focus(int state, int planned, int left, const char *task, int held);
          const char *task = "Draft the Q1 partner proposal";
          focus_log_init();
          time_t now = time(NULL), k_hs = data_get()->t_hs, k_wx = data_get()->t_wx;
          s_theme = 1;
          data_mut()->t_hs = now - 26 * 3600; data_mut()->t_wx = now - 190 * 60;
          ui_show(UI_SCR_DASH, false); SHOT("60-light-dashboard-focus-button-stale-tags", 700);
          s_theme = 2; ui_show(UI_SCR_DASH, false); SHOT("61-dark-dashboard-stale-tags", 700);
          data_mut()->t_hs = k_hs; data_mut()->t_wx = k_wx;
          s_theme = 1; preview_tasks(1, 2); ui_show(UI_SCR_TASKS, false); SHOT("62-light-task-focus-on-this", 600);
          preview_focus(0, 50, 0, task, 0); ui_show(UI_SCR_FOCUS, false); SHOT("63-light-focus-start", 500);
          s_theme = 2; ui_show(UI_SCR_FOCUS, false); SHOT("64-dark-focus-start", 500);
          preview_focus(1, 50, 32 * 60 + 14, task, 0);
          ui_notify(NOTE_DEAL, "Northwind Manufacturing \xC2\xB7 $24,000", "Discovery stage \xC2\xB7 created by HubSpot form", UI_SCR_PIPELINE);
          ui_notify(NOTE_MEETING, "AI strategy call with Dana Whitfield", "Booked for tomorrow 10:30 \xC2\xB7 Google Meet", UI_SCR_CALENDAR);
          ui_notify(NOTE_WEATHER, "Rain starts in 50 min", "Thunderstorms until about 16:00", UI_SCR_WEATHER);
          ui_show(UI_SCR_FOCUS, false); SHOT("65-dark-focus-running", 500);
          s_theme = 1; ui_show(UI_SCR_FOCUS, false); SHOT("66-light-focus-running", 500);
          ui_show(UI_SCR_DASH, false); SHOT("67-light-dashboard-while-focusing", 700);
          preview_focus(2, 50, 18 * 60 + 40, task, 3); ui_show(UI_SCR_FOCUS, false); SHOT("68-light-focus-paused", 500);
          s_theme = 2; ui_show(UI_SCR_FOCUS, false); SHOT("69-dark-focus-paused", 500);
          preview_focus(3, 50, 0, task, 3); ui_show(UI_SCR_FOCUS, false); SHOT("70-dark-focus-finished", 500);
          s_theme = 1; ui_show(UI_SCR_FOCUS, false); SHOT("71-light-focus-finished", 500);
          ui_show(UI_SCR_FOCUS_STATS, false); SHOT("72-light-focus-statistics", 500);
          s_theme = 2; ui_show(UI_SCR_FOCUS_STATS, false); SHOT("73-dark-focus-statistics", 500);
          s_fl_empty = 1; ui_show(UI_SCR_FOCUS_STATS, false); SHOT("74-dark-focus-statistics-empty", 500);
          preview_focus(0, 50, 0, "", 0); s_theme = 1; ui_show(UI_SCR_FOCUS, false); SHOT("75-light-focus-start-first-time", 500);
          return 0;
      }
      if (getenv("DESKOS_ONLY_HEAD")) {
          extern void preview_settings_tab(int tab); extern void preview_focus_area(const char *area, int tab);
          static meeting_t nx, in; time_t now = time(NULL);
          snprintf(nx.title, sizeof(nx.title), "Pipeline review"); snprintf(nx.who, sizeof(nx.who), "Grace, Phil"); snprintf(nx.where, sizeof(nx.where), "Office");
          nx.start = now + 4 * 60 + 32; nx.minutes = 45;
          snprintf(in.title, sizeof(in.title), "AI strategy call"); in.start = now - 26 * 60; in.minutes = 30;
          focus_log_init(); meet_log_init(); s_pv_area = 1;
          for (int th = 1; th <= 2; th++) {
              const char *pre = th == 1 ? "light" : "dark"; char nm[64];
              s_theme = th; ui_show(UI_SCR_DASH, false);
              ui_headsup_show(&nx, &in); snprintf(nm, sizeof(nm), "95-warning-in-a-meeting-%s", pre); SHOT(nm, 600);
              in.minutes = 45; ui_headsup_show(&nx, &in); snprintf(nm, sizeof(nm), "96-warning-meeting-runs-over-%s", pre); SHOT(nm, 600); in.minutes = 30;
              ui_headsup_show(&nx, NULL); snprintf(nm, sizeof(nm), "97-warning-not-in-a-meeting-%s", pre); SHOT(nm, 600);
              clear_top(d);
              preview_focus_area("", 2); ui_show(UI_SCR_FOCUS_STATS, false); snprintf(nm, sizeof(nm), "98-statistics-meetings-%s", pre); SHOT(nm, 500);
          }
          s_theme = 1; preview_settings_tab(3); ui_show(UI_SCR_SETTINGS, false); SHOT("99-settings-warning-switch-light", 500);
          return 0;
      }
      if (getenv("DESKOS_ONLY_AREA")) {
          extern void preview_focus_area(const char *area, int tab); extern void preview_focus(int state, int planned, int left, const char *task, int held); extern void preview_settings_tab(int tab);
          focus_log_init(); s_pv_area = 1;
          for (int th = 1; th <= 2; th++) {
              const char *pre = th == 1 ? "light" : "dark"; char nm[64];
              s_theme = th;
              preview_focus_area("", 0); ui_show(UI_SCR_FOCUS_STATS, false); snprintf(nm, sizeof(nm), "90-focus-statistics-by-area-%s", pre); SHOT(nm, 500);
              preview_focus_area("", 1); ui_show(UI_SCR_FOCUS_STATS, false); snprintf(nm, sizeof(nm), "91-focus-statistics-latest-%s", pre); SHOT(nm, 500);
              preview_focus(0, 50, 0, "", 0); preview_focus_area("", 0); ui_show(UI_SCR_FOCUS, false); snprintf(nm, sizeof(nm), "92-focus-start-pick-area-%s", pre); SHOT(nm, 500);
              preview_focus(0, 50, 0, data_get()->n_tasks > 4 ? data_get()->tasks[4].title : "Task", 0); preview_focus_area(data_get()->n_tasks > 4 ? data_get()->tasks[4].area : "Finance", 0);
              ui_show(UI_SCR_FOCUS, false); snprintf(nm, sizeof(nm), "93-focus-start-from-task-%s", pre); SHOT(nm, 500);
          }
          { extern void preview_focus_tabs(bool edit, const char *typed);
            for (int th = 1; th <= 2; th++) { char nm[64]; s_theme = th; preview_focus(0, 50, 0, "", 0); preview_focus_area("Sales", 0);
              preview_focus_tabs(true, "Board prep"); ui_show(UI_SCR_FOCUS, false); snprintf(nm, sizeof(nm), "92b-focus-areas-edit-%s", th == 1 ? "light" : "dark"); SHOT(nm, 500); }
            preview_focus_tabs(false, ""); }
          s_theme = 1; preview_settings_tab(2); ui_show(UI_SCR_SETTINGS, false); SHOT("94-settings-area-switch-light", 500);
          return 0;
      }
      if (getenv("DESKOS_ONLY_IDEAS")) {
          extern lv_obj_t *idea_build(int n);
          static const char *N[] = { "today-three", "focus-by-area", "day-wrap", "meeting-prep", "free-time", "scorecard", "cash-invoices", "team-out", "quick-note", "mac-companion", "home-extras" };
          s_theme = 1; ui_show(UI_SCR_STATUS, false);
          for (int i = 0; i < 11; i++) { char nm[64]; snprintf(nm, sizeof(nm), "idea-%02d-%s", i + 1, N[i]); lv_screen_load_anim(idea_build(i), LV_SCREEN_LOAD_ANIM_NONE, 0, 0, true); SHOT(nm, 500); }
          return 0;
      }
      if (getenv("DESKOS_ONLY_FIND")) {
          extern void preview_task_find(const char *q, bool due, bool typing); extern void preview_task_tile_scroll(int y);
          const char *q = getenv("DESKOS_FIND_Q") ? getenv("DESKOS_FIND_Q") : "call";
          for (int th = 1; th <= 2; th++) {
              const char *pre = th == 1 ? "light" : "dark"; char nm[64];
              s_theme = th;
#define FSHOT(n, ms) do { snprintf(nm, sizeof(nm), "%s-%s", n, pre); SHOT(nm, ms); } while (0)
              preview_task_tile_scroll(0); ui_show(UI_SCR_DASH, false); FSHOT("80-dashboard-tasks-scroll-top", 700);
              preview_task_tile_scroll(240); ui_show(UI_SCR_DASH, false); FSHOT("81-dashboard-tasks-scrolled", 700);
              preview_task_tile_scroll(0);
              preview_task_find("", false, false); preview_tasks(1, -1); ui_show(UI_SCR_TASKS, false); FSHOT("82-tasks-with-search-field", 600);
              preview_task_find("", false, true); ui_show(UI_SCR_TASKS, false); FSHOT("83-find-empty-quick-picks", 600);
              preview_task_find(q, false, true); ui_show(UI_SCR_TASKS, false); FSHOT("84-find-typing-results", 600);
              preview_task_find(q, false, false); ui_show(UI_SCR_TASKS, false); FSHOT("85-find-results-in-list", 600);
              preview_task_find("", true, false); ui_show(UI_SCR_TASKS, false); FSHOT("86-find-due-today", 600);
              preview_task_find("zzq", false, true); ui_show(UI_SCR_TASKS, false); FSHOT("87-find-nothing", 600);
              preview_task_find("", false, false);
          }
          return 0;
      }
      if (getenv("DESKOS_ONLY_LOOKS")) {   // every look, light and dark, with neutral names, and the Appearance page
          extern void preview_settings_tab(int tab); extern void ui_look_apply(void); extern const char *ui_look_name(int look);
          static const char *brand[] = { OWN_LOOK_NAME, "Northwind", "Greenfield", "Harbor & Co", "Atelier Nord", "studio/k" };
          s_pv_work = "Work"; s_pv_me = "Sam";
          for (int k = 0; k < 6; k++) {
              s_pv_look = k; s_pv_logo = k ? 1 : 0; s_pv_brand = brand[k]; s_pv_work = k ? "Work" : OWN_PREVIEW_WORK;
              for (int th = 1; th <= 2; th++) {
                  char nm[64]; snprintf(nm, sizeof(nm), "t%d-%s-dashboard-%s", k, ui_look_name(k), th == 1 ? "light" : "dark");
                  s_theme = th; ui_show(UI_SCR_DASH, false); ui_look_apply(); ui_show(UI_SCR_DASH, false); SHOT(nm, 700);
              }
          }
          s_pv_look = 3; s_pv_logo = 1; s_pv_brand = brand[3]; s_theme = 1; ui_show(UI_SCR_DASH, false); ui_look_apply();
          preview_settings_tab(1); ui_show(UI_SCR_SETTINGS, false); SHOT("t7-appearance-ocean-light", 500);
          { extern void dash_view_set(int v); dash_view_set(1); ui_show(UI_SCR_DASH, false); SHOT("t8-ocean-personal-light", 700); dash_view_set(0); }
          ui_show(UI_SCR_TASKS, false); SHOT("t9-ocean-tasks-light", 600);
          { extern void preview_name_edit(const char *key); extern void ui_wifi_close(void);
            preview_name_edit("brand"); SHOT("t7b-change-name-ocean-light", 500); ui_wifi_close(); }
          s_pv_look = 5; s_pv_brand = brand[5]; s_theme = 2; ui_show(UI_SCR_DASH, false); ui_look_apply();
          preview_settings_tab(1); ui_show(UI_SCR_SETTINGS, false); SHOT("t7-appearance-mono-dark", 500);
          return 0;
      }
      if (getenv("DESKOS_ONLY_DEMOMODE")) {   // demo mode switched on over whatever data is loaded: every main screen
          extern void preview_settings_tab(int tab); extern void dash_view_set(int v); extern void preview_tasks(int tab, int index);
          extern void preview_focus_area(const char *area, int tab); extern void ui_open_notification_center(void);
          s_theme = 1; ui_show(UI_SCR_DASH, false); SHOT("d00-before-your-own-dashboard", 700);
          preview_settings_tab(8); ui_show(UI_SCR_SETTINGS, false); SHOT("d01-privacy-switch-off", 500);
          demo_set(true);
          ui_show(UI_SCR_SETTINGS, false); SHOT("d02-privacy-switch-on", 500);
          ui_show(UI_SCR_DASH, false); SHOT("d03-dashboard", 700);
          s_theme = 2; ui_show(UI_SCR_DASH, false); SHOT("d04-dashboard-dark", 700); s_theme = 1;
          dash_view_set(1); ui_show(UI_SCR_DASH, false); SHOT("d05-personal-view", 700); dash_view_set(0);
          ui_show(UI_SCR_CALENDAR, false); SHOT("d06-calendar", 600);
          preview_tasks(1, 0); ui_show(UI_SCR_TASKS, false); SHOT("d07-tasks", 600);
          ui_show(UI_SCR_PIPELINE, false); SHOT("d08-pipeline", 700);
          ui_show(UI_SCR_PORTFOLIO, false); SHOT("d09-portfolio", 600);
          ui_show(UI_SCR_STOCKS, false); SHOT("d10-markets", 600);
          ui_show(UI_SCR_WEATHER, false); SHOT("d11-weather", 600);
          ui_show(UI_SCR_WXMAP, false); SHOT("d12-rain-map", 600);
          ui_show(UI_SCR_FOCUS, false); SHOT("d13-focus-start", 600);
          preview_focus_area("", 0); ui_show(UI_SCR_FOCUS_STATS, false); SHOT("d14-statistics-by-area", 600);
          preview_focus_area("", 2); ui_show(UI_SCR_FOCUS_STATS, false); SHOT("d15-statistics-meetings", 600);
          ui_show(UI_SCR_STATUS, false); SHOT("d16-status", 500);
          ui_show(UI_SCR_DASH, false); ui_open_notification_center(); SHOT("d17-notifications", 600); clear_top(d);
          preview_settings_tab(1); ui_show(UI_SCR_SETTINGS, false); SHOT("d18-settings-appearance", 500);
          preview_settings_tab(5); ui_show(UI_SCR_SETTINGS, false); SHOT("d19-settings-data", 500);
          preview_settings_tab(7); ui_show(UI_SCR_SETTINGS, false); SHOT("d20-settings-device", 500);
          preview_settings_tab(9); ui_show(UI_SCR_SETTINGS, false); SHOT("d21-settings-connections", 500);
          preview_settings_tab(10); ui_show(UI_SCR_SETTINGS, false); SHOT("d22-settings-about", 500);
          ui_show(UI_SCR_EDIT, false); SHOT("d23-edit-dashboard", 600);
          demo_set(false);
          ui_show(UI_SCR_DASH, false); SHOT("d24-after-your-own-dashboard-again", 700);
          return 0;
      }
      if (getenv("DESKOS_ONLY_SETUP")) {   // tiles without a connection, with "Show sample data" off
          extern void preview_settings_tab(int tab); extern void dash_view_set(int v);
          s_pv_demo = 0; s_pv_logo = 1; s_pv_brand = "tinyDeskOS"; data_mut()->cal_live = false;
          s_theme = 1; ui_show(UI_SCR_DASH, false); SHOT("s1-fresh-install-light", 700);
          s_theme = 2; ui_show(UI_SCR_DASH, false); SHOT("s2-fresh-install-dark", 700);
          s_theme = 1; dash_view_set(1); ui_show(UI_SCR_DASH, false); SHOT("s3-personal-view-fresh", 700); dash_view_set(0);
          preview_settings_tab(5); ui_show(UI_SCR_SETTINGS, false); SHOT("s4-settings-data-fresh", 600);
          ui_show(UI_SCR_CALENDAR, false); SHOT("p1-calendar-page-not-set-up", 500);
          ui_show(UI_SCR_TASKS, false); SHOT("p2-tasks-page-not-set-up", 500);
          ui_show(UI_SCR_PIPELINE, false); SHOT("p3-pipeline-page-not-set-up", 500);
          ui_show(UI_SCR_PORTFOLIO, false); SHOT("p4-portfolio-page-not-set-up", 500);
          s_theme = 2; ui_show(UI_SCR_CALENDAR, false); SHOT("p5-calendar-page-not-set-up-dark", 500); s_theme = 1;
          ui_show(UI_SCR_EDIT, false); SHOT("s3b-edit-dashboard-fresh", 600);
          s_pv_keys = "cal_url"; ui_show(UI_SCR_CALENDAR, false); SHOT("p6-calendar-page-waiting", 500);
          ui_show(UI_SCR_DASH, false); SHOT("s5-calendar-connected-waiting", 700);
          data_mut()->cal_live = true; data_mut()->t_cal = time(NULL) - 120;
          ui_show(UI_SCR_DASH, false); SHOT("s6-calendar-working-rest-not-set-up", 700);
          s_pv_keys = "cal_url tk_token tk_canvas"; data_mut()->tasks_live = true; data_mut()->t_tasks = time(NULL) - 60;
          ui_show(UI_SCR_DASH, false); SHOT("s7-calendar-and-tasks-working", 700);
          preview_settings_tab(5); ui_show(UI_SCR_SETTINGS, false); SHOT("s8-settings-data-partly", 600);
          s_pv_demo = 1; ui_show(UI_SCR_DASH, false); SHOT("s9-same-with-sample-data-on", 700);
          return 0;
      }
      if (getenv("DESKOS_ONLY_TASKS")) {
          tk_toggle(1);
          ui_show(UI_SCR_DASH, false);  SHOT("30-dashboard-task-ticked", 700);
          preview_tasks(1, 2); ui_show(UI_SCR_TASKS, false); SHOT("31-tasks-screen", 600);
          preview_tasks(1, 1); ui_show(UI_SCR_TASKS, false); SHOT("32-tasks-done-task", 600);
          preview_tasks(2, -1); ui_show(UI_SCR_TASKS, false); SHOT("33-tasks-p2", 600);
          preview_tasks(4, -1); ui_show(UI_SCR_TASKS, false); SHOT("38-tasks-p4", 600); preview_tasks(1, -1);
          { extern void dash_view_set(int v); dash_view_set(1); s_theme = 1; ui_show(UI_SCR_DASH, false); SHOT("36-personal-view", 700);
            s_theme = 2; ui_show(UI_SCR_DASH, false); SHOT("37-dark-personal-view", 700); s_theme = 0; dash_view_set(0); }
          s_theme = 2; preview_tasks(1, 2);
          ui_show(UI_SCR_DASH, false);  SHOT("34-dark-dashboard-tasks", 700);
          ui_show(UI_SCR_TASKS, false); SHOT("35-dark-tasks-screen", 600);
          return 0;
      } }
    ui_notify(NOTE_DEAL, "Northwind Manufacturing · $24,000", "Discovery stage · created 2 min ago by HubSpot form", UI_SCR_PIPELINE);
    SHOT("02-toast-new-deal", 700);
    clear_top(d);
    ui_notify(NOTE_MEETING, "AI strategy call with Dana Whitfield", "Booked for today 23:29 · Google Meet", UI_SCR_CALENDAR);
    SHOT("03-toast-meeting-booked", 700);
    clear_top(d);
    ui_notify(NOTE_ALERT, "Research panel is slow", "Responses take 9 s on average", UI_SCR_STATUS);
    clear_top(d);
    { char line[240]; extern void whats_new_preview(char *out, size_t len); whats_new_preview(line, sizeof(line));
      ui_notify(NOTE_ALERT, "Update installed", line, UI_SCR_SETTINGS); SHOT("04b-update-note", 900); }
    ui_open_notification_center();
    SHOT("04-notification-center", 500);
    clear_top(d);
    char wx_line[96]; snprintf(wx_line, sizeof(wx_line), "Thunderstorms until about 16:00 \xC2\xB7 %s", WX_PLACE[0].name);
    ui_notify(NOTE_WEATHER, "Rain starts in 50 min", wx_line, UI_SCR_WEATHER);
    SHOT("05-toast-weather", 700);
    clear_top(d);
    ui_weather_place(0);
    ui_show(UI_SCR_WEATHER, false);    SHOT("06a-weather-home", 500);
    ui_show(UI_SCR_WXMAP, false);      SHOT("06b-rain-map-home", 500);
    ui_weather_place(1);
    ui_show(UI_SCR_WEATHER, false);    SHOT("06c-weather-second-place", 500);
    ui_show(UI_SCR_WXMAP, false);      SHOT("06d-rain-map-second-place", 500);
    { weather_t *w = &data_mut()->wx[0]; weather_t keep = *w;   // sample storm, to judge the animation
      data_demo_radar(w); strlcpy(w->next, "Rain in 50 min", sizeof(w->next)); w->next_alert = true;
      ui_weather_place(0);
      ui_show(UI_SCR_WXMAP, false);    SHOT("06e-rain-map-sample-storm-1", 500);
      SHOT("06f-rain-map-sample-storm-2", 4800);
      *w = keep; }
    ui_show(UI_SCR_STOCKS, false);     SHOT("07-markets", 600);
    ui_show(UI_SCR_PIPELINE, false);   SHOT("08-sales-pipeline", 700);
    if (PIPES > 1) {
        s_hs_pipe = 1;
        ui_show(UI_SCR_PIPELINE, false);   SHOT("08b-sales-pipeline-second", 700);
        ui_show(UI_SCR_DASH, false);       SHOT("08c-dashboard-second-pipeline-on-tile", 700);
        s_hs_pipe = 0;
    }
    ui_show(UI_SCR_CALENDAR, false);   SHOT("09-calendar", 600);
    { extern void preview_calendar(int mode, int day, int week);
      preview_calendar(0, 1, 0); ui_show(UI_SCR_CALENDAR, false); SHOT("09a-calendar-day", 500);
      { extern void preview_meeting(int day); preview_meeting(2); SHOT("09d-meeting-details", 500); clear_top(d); }
      preview_calendar(1, 0, 0); ui_show(UI_SCR_CALENDAR, false); SHOT("09b-calendar-5-days", 500);
      preview_calendar(1, 0, 1); ui_show(UI_SCR_CALENDAR, false); SHOT("09c-calendar-5-days-next-week", 500);
      preview_calendar(0, 0, 0);
      { // a full day, to check that the list follows the clock: meetings every 45 min around now
        static meeting_t busy[11];
        const meeting_t *keep = data_get()->cal; int keep_n = data_get()->n_cal;
        time_t t = time(NULL) / 900 * 900 - 5 * 2700;
        for (int i = 0; i < 11; i++) {
            snprintf(busy[i].title, sizeof(busy[i].title), "Sample meeting %d", i + 1);
            snprintf(busy[i].who, sizeof(busy[i].who), "Sample attendee");
            snprintf(busy[i].where, sizeof(busy[i].where), "Google Meet");
            busy[i].start = t + i * 2700; busy[i].minutes = 30;
        }
        data_mut()->cal = busy; data_mut()->n_cal = 11;
        ui_show(UI_SCR_CALENDAR, false); SHOT("09e-calendar-busy-day", 500);
        data_mut()->cal = keep; data_mut()->n_cal = keep_n; }
      { // overlapping meetings, shown on "tomorrow" so the list starts at the top
        static meeting_t ov[12];
        const meeting_t *keep = data_get()->cal; int keep_n = data_get()->n_cal;
        struct tm lt; time_t now = time(NULL); localtime_r(&now, &lt);
        lt.tm_mday += 1; lt.tm_hour = lt.tm_min = lt.tm_sec = 0; lt.tm_isdst = -1;
        time_t d0 = mktime(&lt);
        static const struct { int h, m, len; const char *t, *w, *wh; } A[] = {
            { 9, 0, 60, "Monthly networking (Sam + Daniel)", "Daniel", "Google Meet" },
            { 10, 0, 15, "Check the Invoice and Client Reports", "Just you", "" },
            { 10, 0, 60, "Finance | Receivables and cash", "Ines, Omar +1", "Google Meet" },
            { 10, 45, 30, "Sales sync", "Rafael", "Google Meet" },
            { 11, 15, 45, "Legal review", "Bea Stone, Omar +3", "Google Meet" },
            { 12, 0, 60, "Lunch", "Just you", "" },
            { 13, 0, 300, "Focus time", "Just you", "" },
            { 15, 0, 60, "Sam / Rob: same page, bi-weekly", "Rob", "Google Meet" },
            { 16, 0, 30, "Grace / Sam: weekly sync", "Grace", "Google Meet" },
        }, B[] = {
            { 9, 0, 30, "Sample standup", "Sample team", "Google Meet" },
            { 10, 0, 60, "Sample client call", "Dana Whitfield", "Zoom" },
            { 10, 0, 60, "Sample board prep", "Sample partner", "Google Meet" },
            { 10, 30, 60, "Sample interview", "Sample candidate", "Google Meet" },
            { 12, 0, 60, "Lunch", "Just you", "" },
            { 14, 0, 30, "Sample 1:1", "Sample colleague", "Google Meet" },
        };
        extern void preview_calendar(int mode, int day, int week);
        for (int set = 0; set < 2; set++) {
            int cnt = set ? 6 : 9;
            memset(ov, 0, sizeof(ov));
            for (int i = 0; i < cnt; i++) {
                const typeof(A[0]) *x = set ? &B[i] : &A[i];
                snprintf(ov[i].title, sizeof(ov[i].title), "%s", x->t);
                snprintf(ov[i].who, sizeof(ov[i].who), "%s", x->w);
                snprintf(ov[i].where, sizeof(ov[i].where), "%s", x->wh);
                ov[i].start = d0 + x->h * 3600 + x->m * 60; ov[i].minutes = x->len;
            }
            data_mut()->cal = ov; data_mut()->n_cal = cnt;
            preview_calendar(0, 1, 0); ui_show(UI_SCR_CALENDAR, false);
            SHOT(set ? "09g-calendar-double-booked" : "09f-calendar-overlaps", 500);
        }
        preview_calendar(0, 0, 0);
        data_mut()->cal = keep; data_mut()->n_cal = keep_n; }
      { // the dashboard with overlapping meetings coming up
        static meeting_t keepm[DATA_MAX]; int keep_n = data_get()->n_meetings;
        memcpy(keepm, data_get()->meetings, sizeof(keepm));
        static const struct { int in, len; const char *t, *w, *wh; } A[] = {
            { 10, 60, "Finance | Receivables and cash", "Ines, Omar +1", "Google Meet" },
            { 55, 30, "Sales sync", "Rafael", "Google Meet" },
            { 85, 45, "Legal review", "Bea Stone, Omar +3", "Google Meet" },
            { 130, 60, "Lunch", "Just you", "" },
            { 190, 300, "Focus time", "Just you", "" },
        };
        time_t t0 = time(NULL) / 300 * 300;
        meeting_t *mm = data_mut()->meetings;
        memset(mm, 0, sizeof(keepm));
        for (int i = 0; i < 5; i++) {
            snprintf(mm[i].title, sizeof(mm[i].title), "%s", A[i].t);
            snprintf(mm[i].who, sizeof(mm[i].who), "%s", A[i].w);
            snprintf(mm[i].where, sizeof(mm[i].where), "%s", A[i].wh);
            mm[i].start = t0 + A[i].in * 60; mm[i].minutes = A[i].len;
        }
        data_mut()->n_meetings = 5;
        ui_show(UI_SCR_DASH, false); SHOT("01b-dashboard-overlaps", 700);
        memcpy(mm, keepm, sizeof(keepm)); data_mut()->n_meetings = keep_n; } }
    ui_show(UI_SCR_STATUS, false);     SHOT("10-status", 400);
    ui_show(UI_SCR_DASH, false);
    ui_countdown_show("AI strategy call", "Dana Whitfield · Northwind Mfg", "Google Meet", (long)time(NULL) + 42, 30);
    SHOT("22-meeting-countdown", 500);
    clear_top(d);
    { extern void preview_settings_tab(int tab);
      static const char *nm[] = { "11a-settings-display", "11j-settings-appearance", "11b-settings-lock-sleep", "11c-settings-notifications", "11d-settings-calendar", "11e-settings-data", "11f-settings-resources", "11g-settings-device", "11h-settings-privacy", "11i-settings-connections", "11k-settings-about" };
      for (int i = 0; i < 11; i++) { preview_settings_tab(i); ui_show(UI_SCR_SETTINGS, false); SHOT(nm[i], 400); }
      preview_settings_tab(0); }
    // Portfolio: the Markets card swapped for the Portfolio widget (ids as in ui_dash.c's widget_t).
    s_layout = "0:0,0,4,2;1:4,0,4,2;2:0,2,3,4;13:3,2,3,2;10:3,4,3,2;11:6,2,2,1;12:6,3,2,1;5:6,4,2,1;6:6,5,2,1";
    ui_show(UI_SCR_DASH, false);       SHOT("23-dashboard-with-portfolio", 700);
    ui_show(UI_SCR_PORTFOLIO, false);  SHOT("24-portfolio-7-days", 500);
    s_layout = NULL;
    ui_show(UI_SCR_CAMERA, false);     SHOT("21-camera-test", 400);
    ui_show(UI_SCR_SETTINGS, false);   SHOT("11-settings", 400);
    ui_show(UI_SCR_EDIT, false);       SHOT("12-edit-dashboard", 400);
    ui_show(UI_SCR_AMBIENT, false);    SHOT("13-night-mode", 400);
    s_theme = 1;                       // light theme (daytime)
    ui_show(UI_SCR_DASH, false);       SHOT("14-light-dashboard", 700);
    ui_show(UI_SCR_PIPELINE, false);   SHOT("15-light-sales-pipeline", 700);
    ui_show(UI_SCR_WEATHER, false);    SHOT("16-light-weather", 500);
    ui_show(UI_SCR_WXMAP, false);      SHOT("16b-light-rain-map", 500);
    ui_show(UI_SCR_SETTINGS, false);   SHOT("17-light-settings", 400);
    s_theme = 2; s_hs_pipe = 0;        // dark theme (evening)
    ui_show(UI_SCR_DASH, false);       SHOT("18-dark-dashboard", 700);
    return 0;
}

#include "whats_new.h"
void whats_new_preview(char *out, size_t len) { whats_new_text(out, len, WHATS_NEW_FOR); }
