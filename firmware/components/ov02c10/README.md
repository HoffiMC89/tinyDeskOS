# OV02C10 sensor driver

The camera sensor on the Guition JC8012P4A1. Espressif's `esp_cam_sensor` has no driver for it.

Source: https://github.com/chickymonkey/camera_OV02C10_component (components/ov02c10), which
packages the driver from Guition's `video_lcd_display` demo. The files carry Espressif
Apache-2.0 headers; the upstream repository has no licence file of its own.

Changed for DeskOS: `ov02c10_config.h` rewritten (no ESPHome), ESPHome glue files left out.
The driver only writes sensor registers over I2C. It runs when the Camera test screen is open.
