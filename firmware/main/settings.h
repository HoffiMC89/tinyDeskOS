#pragma once

#include <stddef.h>
#include "esp_err.h"

// Device settings in the "deskos" NVS namespace. Written once over USB by
// tools/deskos (`deskos setup`); never compiled into the firmware.

esp_err_t settings_init(void);
// Copies a string setting; returns ESP_ERR_NOT_FOUND (and writes def) when absent.
esp_err_t settings_get_str(const char *key, char *out, size_t len, const char *def);
esp_err_t settings_set_str(const char *key, const char *value);
int settings_get_int(const char *key, int def);
esp_err_t settings_set_int(const char *key, int value);
