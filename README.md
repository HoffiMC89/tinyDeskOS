# tinyDeskOS

Open firmware for the Guition JC8012P4A1C, a 10.1-inch touch display with an ESP32-P4. It turns the
board into a desk dashboard that runs on its own over Wi-Fi: your next meetings, your tasks, a focus
timer, the weather, the markets and a sales pipeline, at a glance.

![tinyDeskOS on the display, in its printed stand](docs/stand-dashboard.jpg)

*The screen shows demo data only: the meetings, tasks, names and numbers are made up.*

![A tour of the screens](docs/tour.gif)

*A tour of the screens, drawn by the firmware's own code, with demo data.*

Everything is drawn on the device with LVGL 9. There is no cloud service in between and no account
to create: the display talks straight to the services you connect, with your own keys.

## What it does

| | |
|---|---|
| **Dashboard** | Clock and weather, the next three meetings, tasks by priority, and a row of numbers. Tiles can be added, removed and rearranged on the display. A second, personal view sits one tap away. |
| **Calendar** | Day and five-day view, meeting details, overlaps. A pop-up five minutes before a meeting and a countdown one minute before. |
| **Tasks** | Tasks by priority from a list you keep in Slack, with search. Tick one off on the display. |
| **Focus** | 25, 50 or 90 minute sessions that hold notifications back, pause when you leave the desk, and keep statistics by area. |
| **Weather** | Forecast and a rain map for two places. |
| **Markets and portfolio** | Quotes, and the value of your own holdings. The share counts never leave the display. |
| **Sales pipeline** | Deals by stage from HubSpot. |
| **Lock and sleep** | A code, locking when nobody is at the desk, a sleep schedule and a dim night clock. |
| **Appearance** | Six themes, each light and dark, your own name or logo at the top. |

![The dashboard](docs/dashboard.png)

| | |
|---|---|
| ![Dark theme](docs/dashboard-dark.png) | ![Calendar](docs/calendar.png) |
| ![Five-minute heads-up before a meeting](docs/heads-up.png) | ![Focus session](docs/focus.png) |
| ![Focus statistics](docs/statistics.png) | ![Tasks](docs/tasks.png) |
| ![Rain map](docs/rain-map.png) | ![Sales pipeline](docs/pipeline.png) |

Six themes, each in light and dark, and a second, personal view:

| | | |
|---|---|---|
| ![Ocean theme](docs/theme-ocean.png) | ![Sand theme, dark](docs/theme-sand-dark.png) | ![Personal view](docs/personal.png) |

Every picture shows made-up data. The screens are drawn in the display's demo mode by the preview
tool in this repository, which draws the real screens on a Mac without the board. The pictures of the stand,
with and without the display, are computer renderings of the stand's model, not photographs. All screens are in
[docs/tinyDeskOS-screens.pdf](docs/tinyDeskOS-screens.pdf).

## A stand to print

![The printable stand](docs/stand-bare.jpg)

The display comes as a bare panel. [stand/](stand/) holds a desk stand designed for it, ready for a
3D printer: one part, no supports, no screws. The display leans back at a comfortable angle, rests
in the stand by its own weight, and its cable leaves out of sight through the frame. Print
settings, a technical drawing, how to fit the display and how to change the tilt are in
[stand/README.md](stand/README.md).

So the whole thing is a display for 50 to 80 dollars, a few dollars of filament, and this
software.

## Where the project stands

tinyDeskOS runs every day on its author's display. It is not yet a finished product for others:

- The tools are written for macOS.
- Setup is guided ([SETUP.md](SETUP.md), or `/setup` in Claude Code), but it has so far only been
  run on the author's own board, not from scratch on a second one.
- The dashboard has tiles for audience numbers and for the status of your own services that have
  nothing to connect to yet. They are left out of the standard layout.

## What you need

- A Guition JC8012P4A1C (ESP32-P4 with an ESP32-C6 for Wi-Fi, 16 MB flash, 800 x 1280 panel).
  It sells for roughly 50 to 80 US dollars on Alibaba and AliExpress; search for the model number.
  Other boards will not work without changes to `firmware/main/board.c`.
- A USB-C cable for the first install. After that, updates go over Wi-Fi.
- A Mac with Python 3 and ESP-IDF 6.1.

## Installing

[SETUP.md](SETUP.md) takes a new board from its factory state to a working display, step by step:
build tools, a backup of the factory firmware, your own signing key, the install, and your
services. If you use Claude Code, open this folder in it and type `/setup`; it walks through the
same steps with you. `./deskos doctor` shows at any time what is done and what comes next.

All 59 screens are shown in [docs/tinyDeskOS-screens.pdf](docs/tinyDeskOS-screens.pdf).

The commands you will use afterwards, run from the folder that holds this file:

| Command | What it does |
|---|---|
| `./deskos doctor` | Checks that everything a first install needs is there, and names the next step |
| `./deskos install` | First time, over USB: checks that a backup of the factory firmware exists, wipes the board, installs tinyDeskOS and asks for Wi-Fi and timezone |
| `./deskos deploy` | Builds a signed update and offers it on your Mac; the display fetches it over Wi-Fi within 30 seconds |
| `./deskos settings` | Changes Wi-Fi or timezone over USB |
| `./deskos status` | Asks the running display for its version |
| `./deskos log` | Shows the display's log over Wi-Fi |
| `./deskos restore` | Puts the factory firmware back from your backup |

`./deskos` with no arguments lists every command, including the ones that connect a calendar, the
Slack task list and HubSpot. Each of those asks for its key with hidden input and hands it to the
display over USB. Keys are stored on the display only, never in a file on your Mac.

Raise the number in `firmware/version.txt` before each `deploy`.

## Making it yours

The code is the same for everyone. What belongs to one display lives in a folder called `owner`
next to the code, which is never committed:

| File | What it holds |
|---|---|
| `owner/config.txt` | Your weather places (one or two), focus areas, market symbols, HubSpot pipelines and your own theme. Start from `config.example.txt`. |
| `owner/appearance.txt` | Theme, the name or logo at the top, and what the two views are called. Start from `appearance.example.txt`. Most of it can also be set on the display under Settings, Appearance. |
| `owner/portfolio.txt` | Your holdings. Start from `portfolio.example.txt`. |
| `owner/brand/` | Your own fonts and logo, if you want them built in (`tools/make_assets.sh owner`). |
| `owner/keys/` | Your signing key, created by `./deskos key`. Back it up; never share it. |

Without that folder the build uses the examples, and that is what the pictures above show.

## Connecting your services

Clock, weather and markets work as soon as the display is on Wi-Fi. Everything else waits for you:
a tile whose source is not connected says so and names the command that connects it.

![A fresh install](docs/not-set-up.png)

| Source | Command | What it asks for |
|---|---|---|
| Calendar | `./deskos calendar` | your calendar's private link (read-only) |
| Tasks | `./deskos slack` | a Slack token and the link to the canvas with your task list |
| Sales pipeline | `./deskos hubspot` | a read-only HubSpot key; pipelines and stages are named in `owner/config.txt` |
| Portfolio | `owner/portfolio.txt`, then `./deskos deploy` | your holdings, in a file |
| Personal calendar | `./deskos personal-calendar` | a second private link |

Settings, Data on the display shows the state of each source. The switch "Show sample data" there
fills unconnected tiles with made-up figures marked SAMPLE.

![Appearance settings](docs/appearance.png)

## How it stays private and safe

- All firmware is built from the source in `firmware/`. Bluetooth is off. The microphone is not used.
- The camera is used on the device only, to notice movement and room light. Its picture is reduced
  to 576 grey values on the chip and dropped; nothing is stored or sent. A red dot shows while the
  sensor is on, and both uses can be switched off.
- The display never listens for connections. It asks your Mac for an update only while
  `./deskos deploy` is running.
- Settings, About on the display names the licence and where this source lives.
- Updates must be signed with your own key. A new version has to run for a minute with Wi-Fi before
  it is kept; otherwise the board goes back to the previous one.
- Settings, Privacy on the display lists every host it has contacted.
- Nothing is burned into the chip, so the factory firmware can always be put back over USB.

## Demo mode

Settings, Privacy has a switch called Demo mode. While it is on, every screen shows made-up
meetings, tasks, deals and holdings, with neutral names in place of yours, no logo, no place names
and no network details. It is meant for filming the display or showing it to someone without
showing your data. Your own data keeps updating behind it and is back the moment you switch it
off, or when the display restarts. Nothing is written to your task list or your statistics while
it is on.

## The preview tool

`tools/preview` builds the real screens for macOS and saves them as pictures, so a change can be
looked at before it goes anywhere near the board.

```
./deskos config
cd tools/preview && make PUBLIC=1
./build/preview-public <an empty folder>
```

`make` without `PUBLIC=1` builds with your `owner` folder. `DESKOS_DEMO=1` fills every tile with
sample data. `DESKOS_FAKE_TIME=<unix seconds>` stops the clock, so two runs produce identical
pictures that can be compared file by file.

## Layout

- `firmware/`: the ESP-IDF project. `main/board.c` drives display and touch, `net.c` Wi-Fi,
  `updater.c` updates, `ui*.c` the screens, `*_api.c` one file per service.
- `firmware/assets/`: the open fonts, icons, logo and map data the public build is made from.
- `tools/`: the `deskos` tool, the asset generators, the preview and the commit check.
- `coprocessor/`: the firmware project for the ESP32-C6 that provides Wi-Fi.
- `stand/`: print files for a desk stand, with print settings and how to fit the display.
- `docs/`: the pictures in this file and the screen overview.

## Working on the code

Switch the commit check on once after cloning:

```
git config core.hooksPath tools/git-hooks
```

It refuses a commit that contains a key, a private file or anything shaped like a token, a private
calendar link, a home-network address or an email address.

## Hardware notes

- ESP32-P4 rev 3.2, 16 MB flash, 32 MB PSRAM. USB-serial is a CH340.
- Panel JD9365: 2 lanes at 1500 Mbps, 70 MHz pixel clock.
- Pins: LCD reset 27, backlight 23, touch GSL3680 on I2C 7/8 (reset 22, interrupt 21), ESP32-C6
  over SDIO (CMD 19, CLK 18, D0-D3 14-17, reset 54).

## Licence

tinyDeskOS is free software. Copyright (C) 2026 Lars H.

You can redistribute it and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 3 of the License, or (at your option) any
later version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. The full
text is in [LICENSE](LICENSE).

In short: you may use, change and share it, including on displays you sell or give away. If you pass
on a changed version, you pass on its source under the same licence and keep the notices.

The parts by others listed below keep their own licences.

## Credits

tinyDeskOS builds on work by others: ESP-IDF, LVGL, the Lucide icons, the Inter, Source Serif and
Roboto Mono typefaces, Natural Earth map data and the board vendor's drivers. The full list with
licences is in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

Guition, ESP32, Slack, HubSpot, Google and the other names here belong to their owners. This
project is not affiliated with or endorsed by any of them.
