#include "net.h"
#include "tasks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "driver/temperature_sensor.h"
#include "esp_wifi.h"   // provided by esp_wifi_remote: the radio is the ESP32-C6
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "settings.h"

static const char *TAG = "net";

#define BIT_CONNECTED BIT0

static EventGroupHandle_t s_events;
static esp_netif_t *s_netif;
static bool s_time_set;

// ---------------------------------------------------------------- connection log

#define NETLOG_MAX 24
static netlog_entry_t s_log[NETLOG_MAX];
static SemaphoreHandle_t s_log_mutex;

void netlog_add(const char *host, const char *method)
{
    if (!s_log_mutex) return;
    xSemaphoreTake(s_log_mutex, portMAX_DELAY);
    int slot = -1, oldest = 0;
    for (int i = 0; i < NETLOG_MAX; i++) {
        if (s_log[i].count && strcmp(s_log[i].host, host) == 0 && strcmp(s_log[i].method, method) == 0) {
            slot = i;
            break;
        }
        if (!s_log[i].count) { if (slot < 0) slot = i; continue; }
        if (s_log[i].last_us < s_log[oldest].last_us) oldest = i;
    }
    if (slot < 0) slot = oldest;
    if (strcmp(s_log[slot].host, host) != 0 || strcmp(s_log[slot].method, method) != 0) {
        memset(&s_log[slot], 0, sizeof(s_log[slot]));
        strlcpy(s_log[slot].host, host, sizeof(s_log[slot].host));
        strlcpy(s_log[slot].method, method, sizeof(s_log[slot].method));
    }
    s_log[slot].count++;
    s_log[slot].last_us = esp_timer_get_time();
    xSemaphoreGive(s_log_mutex);
}

size_t netlog_snapshot(netlog_entry_t *out, size_t max)
{
    if (!s_log_mutex) return 0;
    size_t n = 0;
    xSemaphoreTake(s_log_mutex, portMAX_DELAY);
    for (int i = 0; i < NETLOG_MAX && n < max; i++) {
        if (s_log[i].count) out[n++] = s_log[i];
    }
    xSemaphoreGive(s_log_mutex);
    // newest first (tiny n, insertion sort)
    for (size_t i = 1; i < n; i++) {
        netlog_entry_t t = out[i];
        size_t j = i;
        while (j > 0 && out[j - 1].last_us < t.last_us) { out[j] = out[j - 1]; j--; }
        out[j] = t;
    }
    return n;
}

// ---------------------------------------------------------------- Wi-Fi

static volatile bool s_have_cfg, s_hold;     // a network is set; reconnecting is held back
static volatile int s_last_reason;

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT) ESP_LOGI(TAG, "Wi-Fi event %d", (int)id);
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_have_cfg) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(s_events, BIT_CONNECTED);
        s_last_reason = data ? ((wifi_event_sta_disconnected_t *)data)->reason : 0;
        ESP_LOGW(TAG, "Wi-Fi disconnected (reason %d)%s", s_last_reason, s_hold ? "" : ", retrying");
        vTaskDelay(pdMS_TO_TICKS(2000));
        if (!s_hold && s_have_cfg) esp_wifi_connect();      // held back while a search or a change of network runs
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "connected, ip " IPSTR, IP2STR(&e->ip_info.ip));
        xEventGroupSetBits(s_events, BIT_CONNECTED);
    }
}

static void on_time_sync(struct timeval *tv)
{
    s_time_set = true;
    ESP_LOGI(TAG, "clock synced");
}

esp_err_t net_start(void)
{
    s_events = xEventGroupCreate();
    s_log_mutex = xSemaphoreCreateMutex();

    char tz[64];
    settings_get_str("tz", tz, sizeof(tz), "UTC0");
    setenv("TZ", tz, 1);
    tzset();

    char ssid[33], pass[65];
    if (settings_get_str("wifi_ssid", ssid, sizeof(ssid), "") != ESP_OK) ssid[0] = 0;
    s_have_cfg = ssid[0] != 0;
    // Without a network the radio still starts, so one can be picked under Settings > Connections.
    if (!s_have_cfg) ESP_LOGW(TAG, "no Wi-Fi configured; pick one under Settings > Connections or run `./deskos settings` over USB");
    settings_get_str("wifi_pass", pass, sizeof(pass), "");

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_netif = esp_netif_create_default_wifi_sta();
    char hostname[32];
    settings_get_str("hostname", hostname, sizeof(hostname), "deskos");
    esp_netif_set_hostname(s_netif, hostname);

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));

    wifi_config_t wc = { 0 };
    strlcpy((char *)wc.sta.ssid, ssid, sizeof(wc.sta.ssid));
    strlcpy((char *)wc.sta.password, pass, sizeof(wc.sta.password));
    wc.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    memset(pass, 0, sizeof(pass));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    // The display is mains powered: no radio power saving. With it on, the radio sleeps between
    // the router's beacons and replies arrive late or not at all.
    esp_wifi_set_ps(WIFI_PS_NONE);

    // Clock: the only time server the device talks to.
    char ntp[64];
    settings_get_str("ntp", ntp, sizeof(ntp), "pool.ntp.org");
    static char ntp_keep[64];
    strlcpy(ntp_keep, ntp, sizeof(ntp_keep));
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG(ntp_keep);
    sntp.sync_cb = on_time_sync;
    esp_netif_sntp_init(&sntp);
    netlog_add(ntp_keep, "NTP");
    return ESP_OK;
}

bool net_is_connected(void)
{
    return s_events && (xEventGroupGetBits(s_events) & BIT_CONNECTED);
}

bool net_wait_connected(int timeout_ms)
{
    if (!s_events) return false;
    return xEventGroupWaitBits(s_events, BIT_CONNECTED, pdFALSE, pdTRUE, pdMS_TO_TICKS(timeout_ms)) & BIT_CONNECTED;
}

void net_ip_string(char *buf, size_t len)
{
    esp_netif_ip_info_t ip;
    if (s_netif && net_is_connected() && esp_netif_get_ip_info(s_netif, &ip) == ESP_OK) {
        snprintf(buf, len, IPSTR, IP2STR(&ip.ip));
    } else {
        strlcpy(buf, "-", len);
    }
}

bool net_time_is_set(void) { return s_time_set; }

// Signal strength is asked of the Wi-Fi chip by a background task and only read here. Asking is a
// round trip to the ESP32-C6 that can take seconds while a large download is running; done from
// the screen task (as it used to be, on the Settings page) it froze the whole display.
static volatile int s_rssi, s_chan;

// Self-recovery. Two things can go wrong while the router still lists the display as connected:
// the Wi-Fi chip stops answering the main chip, or every request fails. Both are noticed here.
static volatile uint32_t s_ok_ms;       // uptime of the last request that got an answer
static volatile int s_fail_streak;      // requests in a row that got none
static volatile int s_rejoins;          // times the display rejoined Wi-Fi by itself
static uint32_t up_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
// ---------------------------------------------------------------- choosing a network on the display

static net_ap_t s_found[NET_AP_MAX];
static volatile int s_found_n;
static volatile net_scan_t s_scan;
static volatile net_join_t s_join;
static char s_join_ssid[33], s_join_pass[65];

static void scan_task(void *arg)
{
    // A search cannot run while the radio is busy trying to connect, so hold that back meanwhile.
    bool was_on = net_is_connected();
    s_hold = true;
    if (!was_on) { esp_wifi_disconnect(); vTaskDelay(pdMS_TO_TICKS(300)); }
    wifi_scan_config_t sc = { 0 };
    esp_err_t err = esp_wifi_scan_start(&sc, true);
    uint16_t n = 32;
    wifi_ap_record_t *rec = heap_caps_calloc(n, sizeof(wifi_ap_record_t), MALLOC_CAP_SPIRAM);
    if (err == ESP_OK && rec) err = esp_wifi_scan_get_ap_records(&n, rec);
    else if (err == ESP_OK) err = ESP_ERR_NO_MEM;
    int m = 0;
    for (int i = 0; err == ESP_OK && i < n && m < NET_AP_MAX; i++) {     // records come strongest first
        const char *name = (const char *)rec[i].ssid;
        bool seen = !name[0];
        for (int k = 0; k < m && !seen; k++) seen = !strcmp(s_found[k].ssid, name);
        if (seen) continue;
        strlcpy(s_found[m].ssid, name, sizeof(s_found[m].ssid));
        s_found[m].rssi = rec[i].rssi;
        s_found[m].secured = rec[i].authmode != WIFI_AUTH_OPEN;
        m++;
    }
    free(rec);
    if (err == ESP_OK) s_found_n = m;
    ESP_LOGI(TAG, "Wi-Fi search: %s, %d networks", err == ESP_OK ? "done" : esp_err_to_name(err), m);
    s_hold = false;
    if (!net_is_connected() && s_have_cfg) esp_wifi_connect();
    s_scan = err == ESP_OK ? NET_SCAN_DONE : NET_SCAN_FAILED;
    vTaskDelete(NULL);
}

void net_wifi_scan(void)
{
    if (s_scan == NET_SCAN_RUNNING || s_join == NET_JOIN_RUNNING) return;
    s_scan = NET_SCAN_RUNNING;
    if (!task_start("wifi_scan", scan_task, 4096, 3, -1, false)) s_scan = NET_SCAN_FAILED;
}

net_scan_t net_wifi_scan_state(void) { return s_scan; }

int net_wifi_found(net_ap_t *out, int max)
{
    int n = s_scan == NET_SCAN_RUNNING ? 0 : s_found_n;
    if (n > max) n = max;
    memcpy(out, s_found, sizeof(net_ap_t) * n);
    return n;
}

// Tries the new network for 25 seconds. Only when it connects are the name and password stored;
// otherwise the display goes back to the network it had. The password is never logged.
static void join_task(void *arg)
{
    wifi_config_t old = { 0 }, wc = { 0 };
    bool had = s_have_cfg && esp_wifi_get_config(WIFI_IF_STA, &old) == ESP_OK && old.sta.ssid[0];
    strlcpy((char *)wc.sta.ssid, s_join_ssid, sizeof(wc.sta.ssid));
    strlcpy((char *)wc.sta.password, s_join_pass, sizeof(wc.sta.password));
    wc.sta.threshold.authmode = s_join_pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    ESP_LOGI(TAG, "trying Wi-Fi network \"%s\"", s_join_ssid);
    net_http_pause();                                       // nothing else uses the link while it changes
    s_hold = true;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(2500));                        // past the event handler's own wait
    xEventGroupClearBits(s_events, BIT_CONNECTED);
    s_last_reason = 0;
    bool ok = esp_wifi_set_config(WIFI_IF_STA, &wc) == ESP_OK;
    bool was_cfg = s_have_cfg;
    s_have_cfg = true; s_hold = false;
    if (ok) esp_wifi_connect();
    ok = ok && net_wait_connected(25000);
    if (ok) {
        settings_set_str("wifi_ssid", s_join_ssid);
        settings_set_str("wifi_pass", s_join_pass);
        ESP_LOGI(TAG, "Wi-Fi network changed to \"%s\"", s_join_ssid);
        s_join = NET_JOIN_DONE;
    } else {
        int why = s_last_reason;
        bool pass = why == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || why == WIFI_REASON_AUTH_FAIL || why == WIFI_REASON_HANDSHAKE_TIMEOUT
                    || why == WIFI_REASON_MIC_FAILURE || why == WIFI_REASON_AUTH_EXPIRE;
        ESP_LOGW(TAG, "\"%s\" not joined (reason %d), going back", s_join_ssid, why);
        s_hold = true;
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(2500));
        s_have_cfg = was_cfg;
        if (had) esp_wifi_set_config(WIFI_IF_STA, &old);
        s_hold = false;
        if (had) esp_wifi_connect();
        s_join = pass ? NET_JOIN_WRONG_PASS : NET_JOIN_NOT_REACHED;
    }
    memset(s_join_pass, 0, sizeof(s_join_pass));
    memset(&wc, 0, sizeof(wc)); memset(&old, 0, sizeof(old));
    net_http_resume();
    vTaskDelete(NULL);
}

void net_wifi_join(const char *ssid, const char *pass)
{
    if (s_join == NET_JOIN_RUNNING || s_scan == NET_SCAN_RUNNING || !s_events) return;
    strlcpy(s_join_ssid, ssid, sizeof(s_join_ssid));
    strlcpy(s_join_pass, pass, sizeof(s_join_pass));
    s_join = NET_JOIN_RUNNING;
    if (!task_start("wifi_join", join_task, 4096, 3, -1, false)) { memset(s_join_pass, 0, sizeof(s_join_pass)); s_join = NET_JOIN_NOT_REACHED; }
}

net_join_t net_wifi_join_state(void) { return s_join; }

void net_wifi_name(char *out, size_t len)
{
    wifi_config_t c = { 0 };
    out[0] = 0;
    if (s_have_cfg && esp_wifi_get_config(WIFI_IF_STA, &c) == ESP_OK) strlcpy(out, (const char *)c.sta.ssid, len);
    memset(&c, 0, sizeof(c));
}

static void link_result(bool ok)
{
    if (ok) { s_ok_ms = up_ms(); s_fail_streak = 0; } else s_fail_streak++;
}

static void rssi_task(void *arg)
{
    for (;;) {
        wifi_ap_record_t ap;
        static int silent;                  // checks in a row the Wi-Fi chip did not answer
        static uint32_t rejoined_ms;
        bool ok = net_is_connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
        s_rssi = ok ? ap.rssi : 0;
        s_chan = ok ? ap.primary : 0;
        silent = ok || !net_is_connected() ? 0 : silent + 1;
        uint32_t now = up_ms();
        if (silent >= 4 && now > 3 * 60 * 1000) {
            // About a minute and a half without a word from the Wi-Fi chip: only a restart brings it back.
            ESP_LOGE(TAG, "Wi-Fi chip is not answering, restarting the display");
            vTaskDelay(pdMS_TO_TICKS(200));
            esp_restart();
        }
        if (net_is_connected() && s_fail_streak >= 6 && now - s_ok_ms > 4 * 60 * 1000 && now - rejoined_ms > 10 * 60 * 1000) {
            // Connected, but nothing has got through for four minutes: join the network afresh.
            ESP_LOGW(TAG, "no request has succeeded for %u s, rejoining Wi-Fi", (unsigned)((now - s_ok_ms) / 1000));
            rejoined_ms = now;
            s_rejoins++;
            esp_wifi_disconnect();              // the disconnect event connects again
        }
        vTaskDelay(pdMS_TO_TICKS(15000));
    }
}

int net_rssi(void)
{
    static bool started;
    if (!started) { started = true; xTaskCreate(rssi_task, "rssi", 4096, NULL, 2, NULL); }
    return s_rssi;
}

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"

// One download at a time. Several at once (calendar, prices, weather) starve each other on the
// link to the Wi-Fi chip: requests time out and a large download can arrive cut short.
static SemaphoreHandle_t s_http_lock;
static void http_lock(void)
{
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    portENTER_CRITICAL(&mux);
    bool make = !s_http_lock;
    portEXIT_CRITICAL(&mux);
    if (make) { SemaphoreHandle_t m = xSemaphoreCreateMutex(); portENTER_CRITICAL(&mux); if (!s_http_lock) { s_http_lock = m; m = NULL; } portEXIT_CRITICAL(&mux); if (m) vSemaphoreDelete(m); }
    xSemaphoreTake(s_http_lock, portMAX_DELAY);
}
static void http_unlock(void) { xSemaphoreGive(s_http_lock); }
void net_http_pause(void) { http_lock(); }
void net_http_resume(void) { http_unlock(); }

// Free internal RAM before each request: when it runs short, connections time out.
static void mem_log(const char *host)
{
    net_rssi();                                     // makes sure the signal is being measured
    ESP_LOGI("net", "%s: signal %d dBm, channel %d, internal RAM free %u KB, largest block %u KB", host, s_rssi, s_chan,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
}

char *net_http_get(const char *host, const char *url, size_t max)
{
    http_lock();
    mem_log(host);
    netlog_add(host, "GET");
    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 8000, .crt_bundle_attach = esp_crt_bundle_attach,
                                     .buffer_size = 4096, .buffer_size_tx = 2560, .user_agent = "desk-dashboard/1.0" };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    char *buf = NULL;
    bool opened = esp_http_client_open(c, 0) == ESP_OK;
    link_result(opened);
    if (opened) {
        esp_http_client_fetch_headers(c);
        if (esp_http_client_get_status_code(c) == 200 && (buf = heap_caps_malloc(max, MALLOC_CAP_SPIRAM))) {
            size_t got = 0;
            int r;
            while (got < max - 1 && (r = esp_http_client_read(c, buf + got, max - 1 - got)) > 0) got += r;
            buf[got] = 0;
        }
    }
    esp_http_client_cleanup(c);
    http_unlock();
    return buf;
}

char *net_http(const char *host, const char *method, const char *url, const char *bearer, const char *form_body,
               size_t max, int *status)
{
    http_lock();
    mem_log(host);
    netlog_add(host, method);
    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 20000, .crt_bundle_attach = esp_crt_bundle_attach,
                                     .buffer_size = 4096, .buffer_size_tx = 2560, .user_agent = "desk-dashboard/1.0" };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    char *buf = NULL, *auth = NULL;
    int body_len = form_body ? (int)strlen(form_body) : 0;
    if (status) *status = 0;
    esp_http_client_set_method(c, strcmp(method, "POST") == 0 ? HTTP_METHOD_POST : HTTP_METHOD_GET);
    if (form_body) esp_http_client_set_header(c, "Content-Type", form_body[0] == '{' ? "application/json" : "application/x-www-form-urlencoded");
    if (bearer && (auth = malloc(strlen(bearer) + 8))) {
        sprintf(auth, "Bearer %s", bearer);
        esp_http_client_set_header(c, "Authorization", auth);
    }
    if (esp_http_client_open(c, body_len) == ESP_OK && (!body_len || esp_http_client_write(c, form_body, body_len) == body_len)) {
        esp_http_client_fetch_headers(c);
        link_result(esp_http_client_get_status_code(c) > 0);
        if (status) *status = esp_http_client_get_status_code(c);
        if ((buf = heap_caps_malloc(max, MALLOC_CAP_SPIRAM))) {
            size_t got = 0;
            int r;
            while (got < max - 1 && (r = esp_http_client_read(c, buf + got, max - 1 - got)) > 0) got += r;
            buf[got] = 0;
        }
    }
    if (status && *status == 0) link_result(false);
    esp_http_client_cleanup(c);
    free(auth);
    http_unlock();
    return buf;
}

static volatile uint32_t s_refresh_seq;

void net_refresh_all(void) { s_refresh_seq++; }

// "Refresh" on one screen: only that source is fetched again (the weather service counts lookups).
static volatile uint32_t s_refresh_one, s_wake_seq;
void net_refresh_one(int source) { s_refresh_one |= 1u << source; s_wake_seq++; }
uint32_t net_refresh_take(void) { uint32_t m = s_refresh_one; s_refresh_one &= ~m; return m; }
uint32_t net_refresh_seq(void) { return s_refresh_seq; }

void sys_stats(sys_stats_t *o)
{
    static temperature_sensor_handle_t tsens;
    static bool tried;
    if (!tried) {
        tried = true;
        temperature_sensor_config_t cfg = TEMPERATURE_SENSOR_CONFIG_DEFAULT(20, 100);
        if (temperature_sensor_install(&cfg, &tsens) != ESP_OK || temperature_sensor_enable(tsens) != ESP_OK) tsens = NULL;
    }
    float t = 0;
    memset(o, 0, sizeof(*o));
    o->int_free_kb = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
    o->int_total_kb = heap_caps_get_total_size(MALLOC_CAP_INTERNAL) / 1024;
    o->int_min_kb = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024;
    o->int_largest_kb = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
    o->ext_free_kb = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024;
    o->ext_total_kb = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024;
    o->temp_c = tsens && temperature_sensor_get_celsius(tsens, &t) == ESP_OK ? (int)(t + 0.5f) : -1000;
    o->tasks = uxTaskGetNumberOfTasks();
    o->rssi = net_rssi();
    o->since_ok_s = s_ok_ms ? (int)((up_ms() - s_ok_ms) / 1000) : -1;
    o->fails = s_fail_streak;
    o->rejoins = s_rejoins;
    o->uptime_s = up_ms() / 1000;
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  o->last_restart = "power was connected"; break;
    case ESP_RST_SW:       o->last_restart = "restarted itself (update or recovery)"; break;
    case ESP_RST_PANIC:    o->last_restart = "software crash"; break;
    case ESP_RST_BROWNOUT: o->last_restart = "power dipped too low"; break;
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: o->last_restart = "watchdog (it hung)"; break;
    default:               o->last_restart = "reset button or USB"; break;
    }
}

void net_sleep(int ms)
{
    uint32_t seq = s_refresh_seq, wake = s_wake_seq;
    for (int left = ms; left > 0 && seq == s_refresh_seq && wake == s_wake_seq; left -= 250) vTaskDelay(pdMS_TO_TICKS(left < 250 ? left : 250));
}
