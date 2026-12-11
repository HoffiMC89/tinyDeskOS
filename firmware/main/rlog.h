// The display's log, sent to the owner's own Mac over Wi-Fi (the same address the update check
// uses, one port up) so a fault can be read without a USB cable. Nothing goes anywhere else.
// What survives a crash: the last 4 KB of log and where the crash happened, sent after the restart.
#pragma once

void rlog_init(void);       // first thing at start: from here on every log line is kept
void rlog_start(void);      // once Wi-Fi is being set up: starts sending
