# tinyDeskOS

A standalone desk dashboard for the Guition JC8012P4A1C (ESP32-P4 + ESP32-C6, 10.1" 800x1280 touch).

## Commands (run from this folder in Terminal)

| Command | What it does |
|---|---|
| `./deskos install` | First time only, over USB: checks the factory backup exists, wipes the board, installs tinyDeskOS, asks for Wi-Fi and timezone |
| `./deskos deploy` | Builds a signed update and serves it on this Mac; the display picks it up over Wi-Fi within 30 s |
| `./deskos settings` | Changes Wi-Fi or timezone over USB |
| `./deskos monitor` | Shows the display's log over USB (Ctrl+] to quit) |
| `./deskos restore` | Puts the factory firmware back from `backup/` |

Bump `firmware/version.txt` before each `deploy`; the display installs any version that differs from the one it runs.

## How it stays private and safe

- All firmware is built from source in `firmware/`. There is no camera or microphone code, and Bluetooth is disabled. The speaker plays notification chimes only (`firmware/main/audio.c`).
- Outside hosts the display contacts: `api.open-meteo.com` (weather; sends two town-centre coordinates) and `query1.finance.yahoo.com` (quotes; sends ticker symbols). Tickers are listed in `firmware/main/mkt_api.c`, places in `tools/make_maps.py`.
- The display never listens for connections. It pulls updates from this Mac only while `deskos deploy` runs.
- Updates must be signed with `keys/deskos-signing.pem` (RSA-3072). Unsigned or wrongly signed images are rejected.
  **Back up this key.** Without it, you can only update over USB.
- A new firmware must run for 60 s with Wi-Fi before it is kept; otherwise the board rolls back to the previous one.
- No eFuses are burned, so everything can be undone over USB (`./deskos restore`).
- The System page lists every host the display has contacted.

## Layout

- `firmware/`: ESP-IDF 6.1.1 + LVGL 9 project (`main/board.c` display/touch, `net.c` Wi-Fi and connection log, `updater.c` OTA, `ui.c` launcher)
- `tools/`: the `deskos` script and the toolchain environment
- `toolchain/`: ESP-IDF and compilers (about 4 GB)
- `keys/`: your firmware signing key (private, keep out of git)
- `backup/`: full 16 MB dump of the factory firmware
- `reference/`: vendor demo source, used only for the panel's startup sequence

## Hardware notes

- Chip ESP32-P4 rev v3.2, 16 MB flash, 32 MB PSRAM. USB-serial is a CH340.
- Panel JD9365 "new panel" timing: 2 lanes at 1500 Mbps, 70 MHz DPI clock.
- Pins: LCD reset 27, backlight 23, touch GSL3680 on I2C 7/8 (reset 22, int 21), C6 over SDIO (CMD 19, CLK 18, D0-D3 14-17, reset 54).
- The touch driver (`firmware/components/esp_lcd_touch_gsl3680`) comes from the vendor and includes a closed coordinate library for the touch chip. That chip has no network access.
