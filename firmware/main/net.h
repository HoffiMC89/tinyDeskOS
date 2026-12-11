#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// Wi-Fi (through the ESP32-C6), clock sync and the connection log.

esp_err_t net_start(void);            // reads Wi-Fi settings from NVS and connects
bool net_is_connected(void);
bool net_wait_connected(int timeout_ms);
void net_ip_string(char *buf, size_t len);
bool net_time_is_set(void);
int net_rssi(void);                   // 0 when unknown

// Choosing a network on the display itself (Settings > Connections). The search and the join run in
// their own short-lived tasks; the screen asks for the state once a second.
#define NET_AP_MAX 14
typedef struct { char ssid[33]; int8_t rssi; bool secured; } net_ap_t;
typedef enum { NET_SCAN_IDLE, NET_SCAN_RUNNING, NET_SCAN_DONE, NET_SCAN_FAILED } net_scan_t;
typedef enum { NET_JOIN_IDLE, NET_JOIN_RUNNING, NET_JOIN_DONE, NET_JOIN_WRONG_PASS, NET_JOIN_NOT_REACHED } net_join_t;
void net_wifi_scan(void);                              // start a search
net_scan_t net_wifi_scan_state(void);
int net_wifi_found(net_ap_t *out, int max);            // strongest first, each name once
void net_wifi_join(const char *ssid, const char *pass); // try it; kept only if it connects, else back to the old one
net_join_t net_wifi_join_state(void);
void net_wifi_name(char *out, size_t len);             // the network in use ("" when none)

// Connection log: every outgoing request is recorded here and shown on the System screen.
typedef struct {
    char host[64];
    char method[8];
    uint32_t count;
    int64_t last_us;                  // esp_timer time of the last request
} netlog_entry_t;

void netlog_add(const char *host, const char *method);
size_t netlog_snapshot(netlog_entry_t *out, size_t max);  // most recent first

// The data tasks (weather, markets, calendar, portfolio) sleep between fetches with net_sleep().
// net_refresh_all() wakes them all at once: the "Refresh now" button in Settings.
// Hold back the data downloads while something more important uses the link (a firmware update).
void net_http_pause(void);
void net_http_resume(void);
void net_sleep(int ms);
void net_refresh_all(void);
#define NET_SRC_CALENDAR 2           // position in the fetch list in main.c
void net_refresh_one(int source);     // fetch just this source again now
uint32_t net_refresh_take(void);

// HTTPS GET (read-only) into a malloc'd, zero-terminated buffer; NULL on any error. Logged under `host`.
char *net_http_get(const char *host, const char *url, size_t max);
// General HTTPS request into a malloc'd, zero-terminated buffer (NULL if nothing was read).
// `bearer` adds an Authorization header; `form_body` is sent url-encoded with POST. Used only to
// sign in to Google (POST of the stored token) and to read from its APIs (GET).
char *net_http(const char *host, const char *method, const char *url, const char *bearer, const char *form_body,
               size_t max, int *status);

uint32_t net_refresh_seq(void);       // changes each time "Refresh now" is pressed

// What the Resources page in Settings shows.
typedef struct {
    int int_free_kb, int_total_kb, int_min_kb, int_largest_kb;   // internal RAM (the scarce one)
    int ext_free_kb, ext_total_kb;                               // external RAM
    int temp_c;                 // main chip, -1000 when unknown
    int tasks;                  // tasks running, system ones included
    int rssi;                   // Wi-Fi signal in dBm, 0 when unknown
    int since_ok_s;             // seconds since a request last got an answer, -1 if none yet
    int fails;                  // requests in a row without an answer
    int rejoins;                // times the display rejoined Wi-Fi by itself since start
    int uptime_s;
    const char *last_restart;   // why the display last started
} sys_stats_t;
void sys_stats(sys_stats_t *out);
