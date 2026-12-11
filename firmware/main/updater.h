#pragma once

#include "esp_err.h"

// Over-the-air updates, pulled by the device (it never listens for connections).
// When `deskos deploy` runs on the Mac it serves a manifest at http://<hub>/deskos/manifest.json.
// The device checks it every 30 s; a newer firmware is downloaded into the idle OTA slot and only
// accepted if its RSA-3072 signature matches the key built into this firmware.

esp_err_t updater_start(void);
const char *updater_status(void);   // short human-readable status for the System screen

// Accept a freshly installed firmware now (e.g. the user just used the touchscreen, so it clearly
// works). Call before any deliberate restart, or the restart would count as a failed update.
void updater_confirm_now(void);
