#!/usr/bin/env python3
"""Makes docs/tinyDeskOS-screens.pdf: one page per screen of the standard build, with a short description.

It draws the screens with the preview tool (tools/preview, built with `make PUBLIC=1`), lays them
out as a web page and prints that to PDF with Google Chrome. Sample data only: the public build has
no owner folder in it. Run it after a change to the screens:

    ./deskos config && (cd tools/preview && make PUBLIC=1) && python3 tools/make_screens_pdf.py
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PREVIEW = ROOT / "tools" / "preview" / "build" / "preview-public"
CHROME = Path("/Applications/Google Chrome.app/Contents/MacOS/Google Chrome")
OUT = ROOT / "docs" / "tinyDeskOS-screens.pdf"
URL = "github.com/HoffiMC89/tinyDeskOS"

# group, title, picture (without .png), description
PAGES = [
    ("Getting started", "A fresh install", "s1-fresh-install-light",
     "Clock, weather and markets work as soon as the display is on Wi-Fi. Every other tile says what would be there and names the command that connects it."),
    ("Getting started", "A page that is not set up", "p1-calendar-page-not-set-up",
     "Opening a page without a connection shows the steps to connect it."),
    ("Getting started", "One service at a time", "s6-calendar-working-rest-not-set-up",
     "Here only the calendar is connected. The rest waits until you get to it; nothing has to be connected."),

    ("Dashboard", "Work dashboard", "01-dashboard",
     "The home screen: clock and weather, the next meetings, tasks by priority and the sales numbers. The switch at the top left changes to the personal view; the Focus button starts a focus session."),
    ("Dashboard", "Work dashboard, dark", "18-dark-dashboard",
     "The same screen in the dark theme. On Auto the display switches between light and dark at sunrise and sunset."),
    ("Dashboard", "Scrolling the task tile", "81-dashboard-tasks-scrolled-light",
     "The task tile scrolls: swipe up to reach the tasks further down. A tap on a task opens it."),
    ("Dashboard", "Edit the dashboard", "12-edit-dashboard",
     "Remove tiles with the cross, add others from the row at the bottom, or go back to the standard layout."),
    ("Dashboard", "Personal view", "36-personal-view",
     "A second view for private things: your holdings and a personal calendar. It goes back to the work view by itself after five minutes."),
    ("Dashboard", "Personal view, dark", "37-dark-personal-view", "The same view in the dark theme."),

    ("Notifications", "New deal", "02-toast-new-deal", "A note slides in when a deal enters the pipeline. A tap opens the pipeline."),
    ("Notifications", "Meeting booked", "03-toast-meeting-booked", "When someone books time with you."),
    ("Notifications", "Weather warning", "05-toast-weather", "When rain or a storm is on its way."),
    ("Notifications", "Five-minute heads-up", "95-warning-in-a-meeting-light",
     "Five minutes before a meeting a pop-up says it is time to wrap up, with the meeting you are in and the one that comes next. It goes away after a minute, or when you acknowledge it."),
    ("Notifications", "Meeting countdown", "22-meeting-countdown", "One minute before a meeting, a countdown to its start."),
    ("Notifications", "Notification list", "04-notification-center", "Everything that came in, newest first."),

    ("Calendar", "Calendar", "09-calendar", "Today's meetings on the left, the coming days on the right."),
    ("Calendar", "Five-day view", "09b-calendar-5-days", "The working week at a glance."),
    ("Calendar", "Meeting details", "09d-meeting-details", "Who, where and what it is about."),
    ("Calendar", "Overlaps and double bookings", "09g-calendar-double-booked", "Meetings that overlap are drawn side by side and marked."),

    ("Tasks", "Tasks", "31-tasks-screen",
     "All open tasks by priority, with the details of the chosen task on the right. The search field above the priorities finds a task by any word in it."),
    ("Tasks", "A finished task", "32-tasks-done-task", "Ticking a task off on the display also ticks it in the list it came from."),
    ("Tasks", "Find a task", "83-find-empty-quick-picks-light",
     "A tap on the search field opens the keyboard. Before you type, quick picks offer the tasks due today or overdue and each area."),
    ("Tasks", "Search results", "84-find-typing-results-light",
     "Results appear while you type. Every word you type must occur in the task: in its title, area, people, due date or notes."),
    ("Tasks", "Due today or overdue", "86-find-due-today-light", "A search stays on the Tasks page as a filtered list until you clear it."),
    ("Tasks", "Tasks, dark", "35-dark-tasks-screen", "The same page in the dark theme."),

    ("Focus", "Start a focus session", "63-light-focus-start",
     "Choose 25, 50 or 90 minutes. The page shows the next meeting, because the session stops when its pop-up shows. Notifications wait until the session is over."),
    ("Focus", "Focus on a task", "62-light-task-focus-on-this", "Every task has a \"Focus on this\" button. It starts a session with that task's name on it."),
    ("Focus", "Choose an area", "92-focus-start-pick-area-light",
     "A session can count towards an area such as Finance or Sales. A task brings its own area along."),
    ("Focus", "Your focus areas", "92b-focus-areas-edit-light", "The list of areas is yours: add one with the keyboard, tap one to remove it."),
    ("Focus", "Session running", "66-light-focus-running", "The time left, what you are working on, the next meeting and how many notifications are waiting."),
    ("Focus", "Session running, dark", "65-dark-focus-running", "The same screen in the dark theme."),
    ("Focus", "Paused while away", "68-light-focus-paused",
     "When the camera sees no movement for two minutes the session pauses, and it goes on when you are back."),
    ("Focus", "Dashboard while focusing", "67-light-dashboard-while-focusing", "The dashboard stays usable during a session; the Focus button shows the time left."),
    ("Focus", "Session finished", "71-light-focus-finished", "A summary of the session, the notifications that waited, and a five-minute break if you want one."),
    ("Focus", "Statistics by area", "90-focus-statistics-by-area-light",
     "Focus time today, this week and over the last 14 days, your best hours, and the minutes per area since Monday."),
    ("Focus", "Statistics: sessions", "91-focus-statistics-latest-light", "The latest sessions with their length and whether they were finished."),
    ("Focus", "Statistics: meetings", "98-statistics-meetings-light",
     "How often you made a meeting on time: you count as on time when you acknowledge the one-minute countdown before the meeting starts."),

    ("Weather", "Forecast", "06a-weather-home", "Now, the coming hours and when rain is due, for up to two places."),
    ("Weather", "Rain map", "06b-rain-map-home", "Rain over the next three hours on an outline map, in 15-minute steps."),

    ("Money", "Markets", "07-markets", "Indexes and the shares you follow."),
    ("Money", "Portfolio", "24-portfolio-7-days", "The value of your holdings over the last week. The share counts never leave the display."),

    ("Sales pipeline", "Sales pipeline", "08-sales-pipeline", "Deals by stage from HubSpot, with the newest deals in each column."),

    ("Lock, sleep and night", "Lock screen", "47-light-lock-screen", "Nothing is shown until the code is entered. The display can lock by itself when nobody is at the desk."),
    ("Lock, sleep and night", "Lock screen, dark", "46-dark-lock-screen", "The same screen in the dark theme."),
    ("Lock, sleep and night", "Change the code", "44-change-code", "Four digits, entered twice."),
    ("Lock, sleep and night", "Night mode", "13-night-mode", "A dim clock at night, with the next meeting underneath."),

    ("Settings", "Display", "11a-settings-display", "Brightness, light or dark, night mode and orientation. With automatic brightness on, the room light sets the level."),
    ("Settings", "Appearance", "11j-settings-appearance",
     "Six themes, each with a light and a dark side, what stands at the top left (a logo, a name or nothing), and what the two views are called."),
    ("Settings", "Lock & sleep", "11b-settings-lock-sleep", "Sleep times, locking when nobody is at the desk, the code, and two switches for focus sessions."),
    ("Settings", "Notifications", "11c-settings-notifications", "One switch per kind of notification."),
    ("Settings", "Calendar", "11d-settings-calendar", "The state of the calendar connection and its notifications."),
    ("Settings", "Data", "11e-settings-data", "Every source with the time of its last update, and the switch for sample data."),
    ("Settings", "Resources", "11f-settings-resources", "Memory, temperature and the Wi-Fi link."),
    ("Settings", "Device", "11g-settings-device", "Version, chip, address and the camera test."),
    ("Settings", "Camera test", "21-camera-test", "The live picture, shown on this display only. The camera is used to notice movement and room light, nothing else."),
    ("Settings", "Privacy", "11h-settings-privacy", "What the camera does, and every host the display has contacted."),
    ("Settings", "Connections", "51-dark-settings-connections", "The Wi-Fi network in use and the networks in reach."),
    ("Settings", "Wi-Fi password", "54-light-wifi-password-hidden", "The password is typed on the display and stays there."),
    ("Settings", "About", "11k-settings-about", "The version, where the source code lives, and the licence. These stay with every copy of the software."),
]

CSS = """
@page { size: 297mm 210mm; margin: 0; }
* { box-sizing: border-box; }
body { margin: 0; font-family: -apple-system, 'Helvetica Neue', Arial, sans-serif; color: #212B36; }
.page { width: 297mm; height: 210mm; padding: 11mm 14mm 9mm; page-break-after: always; display: flex; flex-direction: column; background: #F4F5FA; }
.page:last-child { page-break-after: auto; }
.eyebrow { font-size: 8.5pt; letter-spacing: .16em; text-transform: uppercase; color: #4F46E5; font-weight: 600; }
h2 { font-size: 19pt; margin: 1.5mm 0 1.5mm; font-weight: 650; }
p.desc { font-size: 10.5pt; line-height: 1.4; margin: 0 0 5mm; color: #45525F; max-width: 230mm; min-height: 9mm; }
.shot { flex: 1; display: flex; align-items: center; justify-content: center; min-height: 0; }
.shot img { height: 148mm; width: auto; border-radius: 4mm; box-shadow: 0 2mm 8mm rgba(20,30,50,.18); border: .3mm solid #DFE3EB; }
.foot { display: flex; justify-content: space-between; font-size: 8pt; color: #919EAB; margin-top: 4mm; }
.cover { justify-content: center; background: #0B0D17; color: #F2F4F8; }
.cover h1 { font-size: 40pt; margin: 2mm 0 4mm; font-weight: 650; }
.cover p { font-size: 13pt; line-height: 1.5; color: #A0A9B8; max-width: 190mm; margin: 0 0 4mm; }
.cover .eyebrow { color: #A5B4FC; }
.cover ul { columns: 2; max-width: 190mm; padding-left: 5mm; color: #A0A9B8; font-size: 11.5pt; line-height: 1.7; margin: 4mm 0 0; }
.cover p.src { margin-top: 9mm; font-size: 11pt; }
"""


def shoot(folder):
    """Every screen of the public build into `folder`: the sample-data run, then each special mode."""
    base = dict(os.environ, DESKOS_FAKE_TIME="1797000300")
    env = dict(base, DESKOS_DEMO_MODE="1")           # demo mode: made-up data that looks real, no SAMPLE marks
    quiet = dict(stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    subprocess.run([str(PREVIEW), str(folder)], env=env, **quiet)
    for mode in ("LOCK", "TASKS", "FOCUS", "HEAD", "AREA", "FIND"):
        subprocess.run([str(PREVIEW), str(folder)], env=dict(env, **{f"DESKOS_ONLY_{mode}": "1"}), **quiet)
    subprocess.run([str(PREVIEW), str(folder)], env=dict(base, DESKOS_ONLY_SETUP="1"), **quiet)   # a fresh install, without demo mode


def main():
    if not PREVIEW.exists():
        sys.exit("Build the public preview first: ./deskos config && (cd tools/preview && make PUBLIC=1)")
    version = (ROOT / "firmware" / "version.txt").read_text().strip()
    esc = lambda t: t.replace("&", "&amp;").replace("<", "&lt;")
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        shoot(tmp)
        missing = [p[2] for p in PAGES if not (tmp / f"{p[2]}.png").exists()]
        if missing:
            sys.exit("These screens were not drawn: " + ", ".join(missing))
        groups = []
        for g, *_ in PAGES:
            if groups and groups[-1][0] == g:
                groups[-1][1] += 1
            else:
                groups.append([g, 1])
        n = len(PAGES)
        items = "".join(f"<li>{esc(g)} · {c} screen{'s' if c > 1 else ''}</li>" for g, c in groups)
        html = [f"<!doctype html><html><head><meta charset='utf-8'><title>tinyDeskOS screens</title><style>{CSS}</style></head><body>",
                f"<div class='page cover'><div class='eyebrow'>Screen overview · tinyDeskOS {version}</div><h1>tinyDeskOS</h1>"
                "<p>Open firmware that turns the Guition JC8012P4A1C, a 10.1-inch touch display (1280 × 800), into a desk dashboard. "
                "It runs on its own over Wi-Fi and shows the working day at a glance: meetings, tasks, focus sessions, a sales pipeline, "
                "weather, markets and a personal view.</p>"
                f"<p>This document shows {n} screens of the standard build, grouped by area. Apart from the first three they are filled "
                f"with made-up data, drawn in the display's demo mode: the names, deals, tasks, meetings and holdings are not real.</p><ul>{items}</ul>"
                f"<p class='src'>Source code and instructions: {URL} · GNU General Public License, version 3 or later</p></div>"]
        for i, (g, title, pic, desc) in enumerate(PAGES, 1):
            html.append(f"<div class='page'><div class='eyebrow'>{esc(g)}</div><h2>{esc(title)}</h2><p class='desc'>{esc(desc)}</p>"
                        f"<div class='shot'><img src='{pic}.png'></div>"
                        f"<div class='foot'><span>tinyDeskOS {version} · screen overview · {URL}</span><span>{i} / {n}</span></div></div>")
        html.append("</body></html>")
        page = tmp / "screens.html"
        page.write_text("".join(html))
        if not CHROME.exists():
            sys.exit(f"Google Chrome is needed to print the PDF and was not found at {CHROME}.")
        OUT.parent.mkdir(exist_ok=True)
        subprocess.run([str(CHROME), "--headless", "--disable-gpu", "--no-pdf-header-footer", f"--print-to-pdf={OUT}", page.as_uri()],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print(f"{OUT}: cover and {n} screens, {OUT.stat().st_size // 1024} KB")


if __name__ == "__main__":
    main()
