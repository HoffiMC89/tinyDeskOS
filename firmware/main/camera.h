// The on-board camera: the live Camera test, and short looks for movement and room light (guard.c).
// Pictures go from the sensor to a buffer the screen draws from: nothing is stored or sent.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CAM_VIEW_W 966      // 3/4 of the sensor's 1288x728 picture
#define CAM_VIEW_H 546

// Starts the sensor and returns the RGB565 picture buffer (CAM_VIEW_W x CAM_VIEW_H), or NULL.
const uint16_t *cam_start(void);
void cam_stop(void);                        // stops the sensor
bool cam_running(void);
uint32_t cam_frames(void);                  // counts up with every new picture in the buffer
void cam_status(char *out, size_t len);     // "1288x728 · 14 pictures per second" or what went wrong

// A short look: the picture reduced to grey values on the chip, plus what the sensor needed to take it.
#define CAM_GRID_W 32
#define CAM_GRID_H 18
typedef struct {
    uint8_t cell[CAM_GRID_W * CAM_GRID_H];
    int luma;               // average grey value, 0-255
    int exposure, gain;     // sensor exposure (lines) and gain (x1000), -1 unknown
    int light;              // room light, no unit: bigger is brighter; -1 unknown
} cam_look_t;
// Switches the sensor on for about 1.5 s, fills `out` and switches it off. Call from a task on core 0.
// Returns NULL, or what went wrong. The picture itself is never kept.
const char *cam_look(cam_look_t *out);
bool cam_sensor_on(void);                   // the sensor is on right now (test or look)
