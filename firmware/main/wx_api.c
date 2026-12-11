#include "wx_api.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "cJSON.h"

#define HOST "https://api.open-meteo.com/v1/forecast"

void wx_url_forecast(char *out, size_t len, int place)
{
    const wx_place_t *p = &WX_PLACE[place];
    snprintf(out, len,
        HOST "?latitude=%.4f&longitude=%.4f"
        "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,wind_speed_10m,is_day"
        "&hourly=temperature_2m,weather_code,precipitation_probability&forecast_hours=8"
        "&minutely_15=precipitation,weather_code&forecast_minutely_15=24"
        "&daily=temperature_2m_max,temperature_2m_min,sunrise,sunset&forecast_days=1"
        "&timezone=auto&timeformat=unixtime%s",
        p->lat, p->lon, p->unit == 'F' ? "&wind_speed_unit=mph" : "");
}

void wx_url_radar(char *out, size_t len, int place)
{
    const wx_place_t *p = &WX_PLACE[place];
    size_t n = snprintf(out, len, HOST "?minutely_15=precipitation&forecast_minutely_15=%d&timeformat=unixtime&latitude=", RADAR_FRAMES);
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < RADAR_ROWS * RADAR_COLS && n < len; i++) {
            int r = i / RADAR_COLS, c = i % RADAR_COLS;
            float v = pass == 0 ? p->lat + p->half_lat * (1 - 2 * (r + 0.5f) / RADAR_ROWS)
                                : p->lon - p->half_lon + 2 * p->half_lon * (c + 0.5f) / RADAR_COLS;
            n += snprintf(out + n, len - n, "%s%.3f", i ? "," : "", v);
        }
        if (pass == 0 && n < len) n += snprintf(out + n, len - n, "&longitude=");
    }
}

static wx_t wmo(int code)
{
    if (code == 0) return WX_CLEAR;
    if (code <= 2) return WX_PARTLY;
    if (code == 3) return WX_CLOUDY;
    if (code == 45 || code == 48) return WX_FOG;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return WX_SNOW;
    if (code >= 95) return WX_STORM;
    return WX_RAIN;
}

static bool is_wet(wx_t c) { return c == WX_RAIN || c == WX_STORM || c == WX_SNOW; }

static double num(const cJSON *obj, const char *key, int idx)
{
    const cJSON *v = cJSON_GetObjectItem(obj, key);
    if (idx >= 0) v = cJSON_GetArrayItem(v, idx);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}

static void span(char *out, size_t len, const char *what, const char *verb, long sec)
{
    long m = sec < 60 ? 1 : sec / 60;
    if (m < 60) snprintf(out, len, "%s %s %ld min", what, verb, m);
    else snprintf(out, len, "%s %s %ld h %02ld", what, verb, m / 60, m % 60);
}

bool wx_parse_forecast(const char *json, weather_t *w)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *cur = cJSON_GetObjectItem(root, "current"), *hr = cJSON_GetObjectItem(root, "hourly");
    const cJSON *m15 = cJSON_GetObjectItem(root, "minutely_15"), *day = cJSON_GetObjectItem(root, "daily");
    if (!cur || !hr || !day) { cJSON_Delete(root); return false; }

    w->utc_offset = (int)num(root, "utc_offset_seconds", -1);
    w->temp = (int)lround(num(cur, "temperature_2m", -1));
    w->feels = (int)lround(num(cur, "apparent_temperature", -1));
    w->humidity = (int)lround(num(cur, "relative_humidity_2m", -1));
    w->wind = (int)lround(num(cur, "wind_speed_10m", -1));
    w->cond = wmo((int)num(cur, "weather_code", -1));
    w->is_day = num(cur, "is_day", -1) > 0;
    w->hi = (int)lround(num(day, "temperature_2m_max", 0));
    w->lo = (int)lround(num(day, "temperature_2m_min", 0));
    w->sunrise = (time_t)num(day, "sunrise", 0);
    w->sunset = (time_t)num(day, "sunset", 0);
    for (int i = 0; i < 8; i++) {
        w->hours[i] = (wx_hour_t){ (time_t)num(hr, "time", i), (int)lround(num(hr, "temperature_2m", i)),
                                   wmo((int)num(hr, "weather_code", i)), (int)num(hr, "precipitation_probability", i) };
    }

    // What happens next, from the 15-minute precipitation forecast.
    time_t now = (time_t)num(cur, "time", -1);
    int n = cJSON_GetArraySize(cJSON_GetObjectItem(m15, "time"));
#define WET(i) (num(m15, "precipitation", i) >= 0.1 || is_wet(wmo((int)num(m15, "weather_code", i))))
    bool wet_now = is_wet(w->cond) || (n > 0 && WET(0));
    int change = -1;
    for (int i = 1; i < n && change < 0; i++)
        if (WET(i) != wet_now) change = i;
    wx_t kind = wmo((int)num(m15, "weather_code", wet_now ? 0 : change < 0 ? 0 : change));
    if (wet_now && is_wet(w->cond)) kind = w->cond;
    if (!is_wet(kind)) kind = WX_RAIN;
    const char *what = kind == WX_SNOW ? "Snow" : kind == WX_STORM ? "Storms" : "Rain";
    if (change < 0) {
        if (wet_now) snprintf(w->next, sizeof(w->next), "%s for 6+ hours", what);
        else snprintf(w->next, sizeof(w->next), "Dry for 6+ hours");
        w->next_alert = false;
        w->next_cond = wet_now ? kind : w->hours[3].cond;
    } else {
        long sec = (long)((time_t)num(m15, "time", change) - now);
        span(w->next, sizeof(w->next), what, wet_now ? (kind == WX_STORM ? "ease in" : "stops in") : "in", sec);
        w->next_alert = !wet_now;
        w->next_cond = kind == WX_PARTLY || kind == WX_CLEAR || kind == WX_CLOUDY ? WX_RAIN : kind;
    }
    w->live = true;
    cJSON_Delete(root);
    return true;
}

bool wx_parse_radar(const char *json, weather_t *w)
{
    cJSON *root = cJSON_Parse(json);
    if (!cJSON_IsArray(root) || cJSON_GetArraySize(root) != RADAR_ROWS * RADAR_COLS) { cJSON_Delete(root); return false; }
    w->radar_any = false;
    int i = 0;
    const cJSON *pt;
    cJSON_ArrayForEach(pt, root) {
        const cJSON *m15 = cJSON_GetObjectItem(pt, "minutely_15");
        for (int f = 0; f < RADAR_FRAMES; f++) {
            double mm = num(m15, "precipitation", f);   // per 15 minutes
            uint8_t lvl = mm < 0.05 ? 0 : mm < 0.25 ? 1 : mm < 1.0 ? 2 : mm < 2.5 ? 3 : 4;
            w->radar[f][i / RADAR_COLS][i % RADAR_COLS] = lvl;
            if (lvl) w->radar_any = true;
        }
        i++;
    }
    cJSON_Delete(root);
    return true;
}

#ifdef ESP_PLATFORM
#include "board.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"

static const char *TAG = "wx";

static char *http_get(const char *url) { return net_http_get("api.open-meteo.com", url, 128 * 1024); }

// One round of this source; returns the milliseconds until the next one. Called by the data task.
int wx_step(void)
{
    static char url[2560];
    static weather_t tmp;
    static int cycle, quick_retries;
    bool missed = false;
    for (int p = 0; p < WX_PLACES; p++) {
        tmp = data_get()->wx[p];
        strlcpy(tmp.place, WX_PLACE[p].name, sizeof(tmp.place));
        tmp.unit = WX_PLACE[p].unit;
        wx_url_forecast(url, sizeof(url), p);
        char *body = http_get(url);
        bool ok = body && wx_parse_forecast(body, &tmp);
        free(body);
        if (ok) {
            // The rain map asks for 84 points, and the free weather service counts each point
            // against its 10,000-a-day allowance. So it is refreshed every 30 minutes at home
            // and hourly for the second place (about 6,300 a day in all), not with every forecast.
            if (cycle % (p == 0 ? 3 : 6) == 0) {
                wx_url_radar(url, sizeof(url), p);
                body = http_get(url);
                if (!body || !wx_parse_radar(body, &tmp)) { memset(tmp.radar, 0, sizeof(tmp.radar)); tmp.radar_any = false; }
                free(body);
            }
            if (board_lvgl_lock(2000)) {
                data_mut()->wx[p] = tmp;
                data_mut()->t_wx = time(NULL);
                data_mut()->rev++;
                board_lvgl_unlock();
            }
            ESP_LOGI(TAG, "%s %d°C, %s", tmp.place, tmp.temp, tmp.next);
        } else {
            ESP_LOGW(TAG, "no forecast for %s", WX_PLACE[p].name);
            missed = true;
        }
    }
    if (missed && quick_retries < 2) { quick_retries++; return 60 * 1000; }   // e.g. just after start-up
    if (!missed) { quick_retries = 0; cycle++; }
    return 10 * 60 * 1000;

}

#endif
