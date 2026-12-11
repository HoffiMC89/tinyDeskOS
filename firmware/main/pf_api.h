// The owner's portfolio: holdings and recurring buys come from portfolio.txt (built in as
// pf_config.h); prices come from Yahoo Finance, one ticker per request. Only ticker symbols
// are ever sent out. There is no connection to the broker.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include "data.h"

int pf_count(void);                                 // holdings
void pf_url(char *out, size_t len, int i);          // 7 days of hourly prices for holding i
bool pf_feed(int i, const char *json);              // take that reply
int pf_buy_count(void);                             // recurring buys
void pf_buy_url(char *out, size_t len, int k);      // 3 months of daily prices for buy k's ticker
bool pf_buy_feed(int k, const char *json);
// Works everything out from what has been fed so far. Returns false until prices have arrived.
bool pf_compute(dash_data_t *d, time_t now);

int pf_step(void);     // device only: one round; returns the milliseconds until the next
