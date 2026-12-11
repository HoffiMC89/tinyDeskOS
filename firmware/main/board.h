// Board support for the Guition JC8012P4A1C (ESP32-P4 + ESP32-C6, 10.1" 800x1280).
// Display, touch, backlight and the shared I2C bus. The speaker lives in audio.c. No camera driver.
#pragma once

#include "esp_err.h"
#include <stddef.h>
#include "lvgl.h"

#define BOARD_LCD_H_RES        800
#define BOARD_LCD_V_RES        1280

#define BOARD_PIN_LCD_RST      27
#define BOARD_PIN_BACKLIGHT    23
#define BOARD_PIN_I2C_SDA      7
#define BOARD_PIN_I2C_SCL      8
#define BOARD_PIN_TOUCH_RST    22
#define BOARD_PIN_TOUCH_INT    21

// Brings up the screen, touch and LVGL. Returns the LVGL display.
esp_err_t board_init(lv_display_t **out_disp);

// Applies the "rotation" setting (0/90/180/270, default 90 = landscape).
void board_apply_rotation(lv_display_t *disp);

// Lists which known chips answer on the I2C bus (address probe only).
void board_probe_i2c(char *out, size_t len);

// 0..100
esp_err_t board_set_brightness(int percent);

// Wrap every LVGL call made outside the LVGL task in these.
void board_touch_stats(unsigned *presses, unsigned *faults, unsigned *restarts);
bool board_lvgl_lock(int timeout_ms);
void board_lvgl_unlock(void);

// The shared I2C bus (touch, audio codec), as an i2c_master_bus_handle_t.
void *board_i2c_bus(void);

// Drawing speed over the last few seconds of activity, for the System card.
void board_render_stats(int *frames, int *avg_ms, int *max_ms);
