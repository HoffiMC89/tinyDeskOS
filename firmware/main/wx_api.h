// Weather from Open-Meteo (open-meteo.com: open data, no account or key). One forecast request and
// one rain-grid request per place; only town-centre coordinates leave the device.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "data.h"

void wx_url_forecast(char *out, size_t len, int place);
void wx_url_radar(char *out, size_t len, int place);
bool wx_parse_forecast(const char *json, weather_t *w);   // w->place and w->unit must be set
bool wx_parse_radar(const char *json, weather_t *w);

// Device only: fetches every place every 10 minutes and updates the data model.
int wx_step(void);     // device only: one round; returns the milliseconds until the next
