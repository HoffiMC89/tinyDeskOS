# Third-party parts in tinyDeskOS

tinyDeskOS contains or is built from the following work by others. Each keeps its own licence.
tinyDeskOS itself is licensed under the GNU General Public License, version 3 or later (see `LICENSE`).
The licences below are compatible with it: Apache 2.0, MIT, ISC and the public domain can be combined
into a GPL 3.0 work, and the touch driver's "version 2 or later" allows version 3. The font licences
cover the fonts, not the program.
Parts marked "downloaded at build time" are not in this repository; the build fetches them.

## In this repository

| Part | Where | From | Licence |
|---|---|---|---|
| Touch driver for the GSL3680 chip, coordinate code | `firmware/components/esp_lcd_touch_gsl3680/gsl_point_id.c`, `gsl_point_id.h` | Silead Inc., 2010-2016 | GNU General Public License, version 2 or later (stated in the file) |
| Touch driver for the GSL3680 chip, glue code | `firmware/components/esp_lcd_touch_gsl3680/esp_lcd_touch_gsl3680.c` and its header | the display vendor's demo project | no licence stated in the files |
| Camera sensor driver OV02C10 | `firmware/components/ov02c10/` | Espressif Systems, via the display vendor's demo | Apache License 2.0 |
| Wi-Fi co-processor firmware project | `coprocessor/` | Espressif Systems (ESP-Hosted example) | Apache License 2.0 |
| Lucide icons | `firmware/assets/lucide/`, converted in `firmware/main/assets/font_icon_*.c` | Lucide contributors; portions Cole Bemis (Feather) | ISC, portions MIT (see `firmware/assets/lucide/LICENSE`) |
| Inter typeface | `firmware/assets/fonts/Inter-*.ttf`, converted in `firmware/main/assets/font_text_*.c`, `font_bold_*.c` | The Inter Project Authors | SIL Open Font License 1.1 (see `Inter-OFL.txt`) |
| Source Serif 4 typeface | `firmware/assets/fonts/SourceSerif4-*.ttf`, converted in `font_clock_*.c`, `font_title_*.c`, `font_num_*.c` | Adobe | SIL Open Font License 1.1 (see `SourceSerif4-OFL.md`) |
| Roboto Mono typeface | `firmware/assets/fonts/RobotoMono-Medium.ttf`, converted in `font_mono_*.c` | The Roboto Mono Project Authors | Apache License 2.0 |
| Natural Earth map data | `firmware/assets/naturalearth/`, converted in `firmware/main/assets/map_data.c` | naturalearthdata.com | public domain |

## Downloaded at build time

| Part | Licence |
|---|---|
| ESP-IDF and its components (Espressif Systems) | Apache License 2.0 |
| LVGL graphics library | MIT |
| esp_lvgl_port, esp_lcd_touch, esp_lcd_jd9365, esp_wifi_remote, esp_hosted, mdns, esp_codec_dev, esp_video, esp_cam_sensor (Espressif Systems) | Apache License 2.0 |
| cJSON (Dave Gamble and contributors) | MIT |

## Services the display talks to

The display reads from these services with the owner's own accounts and keys. tinyDeskOS is not
affiliated with or endorsed by any of them: Open-Meteo (weather), Yahoo Finance (quotes),
Google Calendar or any calendar with a private link, Slack (a task list), HubSpot (deals).
