// Market quotes from Yahoo Finance's public chart endpoint (no account or key). One read request
// per symbol; only the ticker symbol leaves the device. Edit MKT_SYMBOLS in mkt_api.c to change tickers.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "data.h"

int mkt_count(void);
void mkt_url(char *out, size_t len, int i);
// Fills `q` (sym, name, price, change, series). `open` and `note` describe the trading session.
bool mkt_parse(const char *json, int i, quote_t *q, bool *open, char *note, size_t note_len);

// Device only: refreshes every 5 minutes while the market is open, every 30 minutes otherwise.
int mkt_step(void);     // device only: one round; returns the milliseconds until the next
