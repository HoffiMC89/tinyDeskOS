#pragma once

// Updates the ESP32-C6 Wi-Fi chip from the "c6fw" partition when its esp-hosted
// firmware is older than the one tinyDeskOS expects. Restarts the device after an update.
void cp_update_check(void);
const char *cp_update_version(void);   // e.g. "3.1.0", "?" before the check ran
