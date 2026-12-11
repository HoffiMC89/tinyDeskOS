// HubSpot deals, read-only: the open deals of each sales pipeline grouped into a few columns,
// and what was won in the last 30 days. The display asks HubSpot directly with an access token
// that may only read deals (handed over USB with `deskos hubspot`, never shown or logged).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include "data.h"

#define HS_HOST "api.hubapi.com"
#define HS_URL  "https://api.hubapi.com/crm/v3/objects/deals/search"

// The search request for pipeline `pipe`: kind 0 = deals in the stages shown, newest first;
// kind 1 = deals closed as won in the last 30 days. `after` continues a long list ("" = start).
void hs_body(char *out, size_t len, int pipe, int kind, const char *after, time_t now);

// Parsing. hs_begin() resets `p` to the empty columns of that pipeline; hs_feed() adds one page of
// deals and returns how many it held (-1 = not a valid reply), writing the next page's cursor to
// `after` ("" = that was the last page); hs_feed_won() adds the won deals.
void hs_begin(pipe_t *p, int pipe);
int hs_feed(pipe_t *p, int pipe, const char *json, time_t now, char *after, size_t after_len);
bool hs_feed_won(pipe_t *p, const char *json);

int hs_step(void);     // device only: one round; returns the milliseconds until the next

// The name a pipeline has in the config file.
const char *hs_pipe_name(int pipe);
