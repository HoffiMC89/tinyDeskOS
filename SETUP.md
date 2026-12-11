# Setting up a display

This takes a new Guition JC8012P4A1C from its factory state to a working tinyDeskOS display with your
own accounts. Plan about an hour; most of it is waiting for downloads and builds.

You can follow it by hand, or open this folder in Claude Code and type `/setup`. Claude then goes
through the same steps with you, checks each result, and explains anything that goes wrong.

Every step is safe to repeat. `./deskos doctor` shows at any time what is done and what is next.

## What you need

- The board: **Guition JC8012P4A1C** (10.1 inch, ESP32-P4 with an ESP32-C6 for Wi-Fi). Other boards
  will not work.
- A **USB-C data cable**. Many cables only charge; if the board is not found, try another cable.
- A **Mac** with about 6 GB of free space, and `git` and Python 3 (both come with Apple's command
  line tools: `xcode-select --install`).
- Your **Wi-Fi name and password**.

## The steps

### 1. See where you stand

```
./deskos doctor
```

It lists what is ready and what is missing, and names the next command. It changes nothing.

### 2. Get the build tools

```
./deskos toolchain
```

Downloads ESP-IDF and its compilers into `toolchain/` inside this folder, about 4 GB. Nothing is
installed elsewhere on your Mac. If you already have ESP-IDF 6.1, set `IDF_PATH` to it and skip this.

*If it fails:* run it again; it carries on where it stopped, and an interrupted download is the
usual cause. If it keeps failing, install ESP-IDF 6.1 with Espressif's own installer
(docs.espressif.com, "Get Started", macOS), then `export IDF_PATH=~/esp/esp-idf` and run
`./deskos doctor`. tinyDeskOS works with any ESP-IDF 6.1 it is pointed at.

### 3. Back up the factory firmware

Plug the board in.

```
./deskos backup
```

Reads the board's whole memory into `backup/` (about three minutes). This is your way back:
`./deskos restore` puts it on the board again at any time. **Do this before step 6.** After the
first install the factory firmware exists only in this file, so keep a second copy somewhere.

*If it fails:* the command retries by itself at a slower speed (about 25 minutes). If that fails
too, change the cable and plug it straight into the Mac. Next, put the board into download mode:
hold BOOT, press and release RESET, let go of BOOT, and run the command again. As a last resort,
`./deskos install --without-backup` installs without one. It makes you type "no backup" first,
because the factory firmware can then never be put back. tinyDeskOS itself can always be
reinstalled over USB.

### 4. Create your signing key

```
./deskos key
```

Your display will only accept updates signed with this key. It is created once, in `owner/keys/`,
and never leaves your Mac. Back it up: without it the display can only be updated over USB, and
anyone who has it could update your display.

*If it fails:* the command already tries two ways. By hand, the same key is made with
`mkdir -p owner/keys && openssl genrsa -out owner/keys/signing.pem 3072 && chmod 600 owner/keys/signing.pem`.

### 5. Build the Wi-Fi chip's firmware

```
./deskos wifi-chip
```

The board's Wi-Fi runs on a second chip that needs its own small firmware. Built once, a few minutes.

*If it fails:* check `./deskos doctor` (this build needs ESP-IDF). Then start it clean: remove
`coprocessor/build`, `coprocessor/managed_components` and `coprocessor/sdkconfig`, and run it
again. If it still fails, `./deskos install --without-wifi-chip` goes on without it: the board keeps
the Wi-Fi chip firmware it came with, which may or may not work with tinyDeskOS. If the display then
does not get onto Wi-Fi, fix this step later and run `./deskos usb-update`, which adds it.

### 6. Install

```
./deskos install
```

It asks for your Wi-Fi name, the password (typed hidden) and your timezone, builds tinyDeskOS,
wipes the board and installs it. The display restarts, joins your Wi-Fi and shows the dashboard.
Clock, weather and markets work straight away. The other tiles say "not set up".

From now on updates go over Wi-Fi with `./deskos deploy`.

*If it fails:* the tool checks everything before it asks for your Wi-Fi or touches the board, so a
stop at the start means nothing was changed. If it fails while writing, run it again; the board
cannot be damaged by an interrupted install. If the display stays dark afterwards,
`./deskos restore` puts the factory firmware back.

### 7. Make it yours (optional, any time)

Create a folder called `owner` and copy the examples into it:

| Copy | To | For |
|---|---|---|
| `config.example.txt` | `owner/config.txt` | your weather places, focus areas, market symbols, sales pipelines, your own theme |
| `appearance.example.txt` | `owner/appearance.txt` | theme, your name or logo at the top, what the two views are called |
| `portfolio.example.txt` | `owner/portfolio.txt` | your holdings |

After changing a weather place, run `python3 tools/make_maps.py` once; it redraws the rain maps.
Then `./deskos deploy` sends everything to the display. Theme and names can also be changed on the
display itself, under Settings, Appearance.

The `owner` folder is yours alone. It is never committed.

### 8. Connect your services (each optional)

Each command asks for what it needs with hidden input and hands it to the display over USB. The
keys and links are stored on the display only, not in a file on your Mac.

| Service | Command | Have ready |
|---|---|---|
| Calendar | `./deskos calendar` | The private address of your calendar. Google Calendar: Settings, your calendar, "Secret address in iCal format". Apple Calendar: share the calendar as a public calendar and copy its link. |
| Tasks | `./deskos slack` | A Slack app token that may read canvases, and the link to the canvas that holds your task list (Share, Copy link). |
| Sales pipeline | `./deskos hubspot` | A HubSpot private app key with read access to deals. The pipeline and stage ids go into `owner/config.txt` first. |
| Personal calendar | `./deskos personal-calendar` | A second private calendar address, shown on the personal view only. |
| Portfolio | none | Only the file `owner/portfolio.txt` from step 7. |

A private calendar address lets anyone who has it read that calendar. Treat it like a password.

### 9. Check

```
./deskos status
```

Shows the version the display runs. On the display, Settings, Data lists every source with the
time of its last update, or "Not set up".

## If something goes wrong

| What you see | What to do |
|---|---|
| "No display found on USB" | Use a data cable and plug it straight into the Mac, not into a hub. |
| The install stops with "No complete factory backup" | Run step 3 first. The tool refuses to wipe a board without a backup. |
| The display stays dark after the install | Unplug and plug in again. If it stays dark, `./deskos restore` puts the factory firmware back. |
| The display does not join Wi-Fi | `./deskos settings` enters the Wi-Fi name and password again. |
| A tile stays on "is connected, waiting" | Settings, Data on the display shows whether the source answered. `./deskos log` shows the display's log on your Mac. |
| You want to undo everything | `./deskos restore`. |
| Nothing here helps | `./deskos report` writes `setup-report.txt`: the checks and the last build errors, with no passwords or keys in it. Read it, then attach it to a new issue at github.com/HoffiMC89/tinyDeskOS/issues. |

## For Claude Code

When a person asks for help setting up, work through the steps above in order and keep to these rules:

- Start with `./deskos doctor` and let its output decide the next step. Run it again after each step.
- Ask before each step that downloads something or changes the board: steps 2, 3, 6 and
  `./deskos restore`.
- **Never run the commands that ask for a secret yourself**: `./deskos install`,
  `./deskos settings`, `./deskos calendar`, `./deskos personal-calendar`, `./deskos slack`,
  `./deskos hubspot`. They prompt for passwords, keys and private links. Tell the person to run the
  command in their own terminal and to come back when it has finished. Do not ask them to paste a
  password, key, token or private link into the chat, and do not write one into a file.
- Never read, print, copy or commit anything in `owner/keys/`.
- Never run `./deskos install` or `./deskos restore` without the person's clear yes: both replace
  everything on the board.
- Do not run `./deskos backup` on a board that already runs tinyDeskOS, and never delete or
  overwrite an existing `backup/` or `owner/keys/`.
- Step 7 is the person's choice. Offer it, ask what they want (places, theme, names), and edit the
  files in `owner/` for them. A weather place is a town centre, never a street address.
- If a step fails, read the error and explain in plain words what happened. Then take the next way
  listed under that step's "If it fails", in the order given. Do not retry the same way more than
  twice without the person.
- The two ways that give something up need the person's own clear yes, after you have said what is
  given up: `./deskos install --without-backup` (the factory firmware can never be put back) and
  `./deskos install --without-wifi-chip` (Wi-Fi may not work until the step is repeated). Never
  suggest `--without-backup` before the backup has failed with another cable and in download mode.
  Both are run by the person, like every install.
- When the listed ways are used up, run `./deskos report`, show the person the file, and help them
  open an issue with it. Do not improvise further changes to the board.
- At the end, run `./deskos status`, say which services are connected and which are not, and remind
  the person to keep copies of `backup/` and `owner/keys/`.
