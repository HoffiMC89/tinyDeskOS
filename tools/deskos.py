#!/usr/bin/env python3
"""deskos: manage the tinyDeskOS desk display from this Mac.

  deskos doctor      check that this Mac has everything needed, and say what is missing (changes nothing)
  deskos toolchain   download ESP-IDF into toolchain/ (about 4 GB), if you have no ESP-IDF yet
  deskos backup      save the board's factory firmware to backup/ over USB, before the first install
  deskos key         create this display's own signing key in owner/keys/ (once)
  deskos wifi-chip   build the firmware for the board's Wi-Fi chip (once, and after an ESP-IDF change)
  deskos report      write setup-report.txt (checks and build errors, no secrets) to attach when asking for help
  deskos install     first-time USB install: wipes the board, flashes tinyDeskOS, asks for Wi-Fi settings
  deskos flash       USB install without asking for settings (wipes the board)
  deskos usb-update  reflash tinyDeskOS over USB but keep the saved settings
  deskos status      ask the running display for its version and touch health (changes nothing)
  deskos settings    change Wi-Fi / timezone over USB (keeps the firmware)
  deskos build       build the signed firmware
  deskos deploy      build, then serve the update over Wi-Fi until the display has fetched it
  deskos preview     render the screens on this Mac into previews/ (no board needed)
  deskos calendar    connect your calendar with its private link (read-only); the link goes to the display over USB
  deskos hubspot     connect HubSpot with a read-only service key (deals only); the key goes to the display over USB
  deskos personal-calendar   connect a second, personal calendar link (personal view only)
  deskos slack       connect the Slack canvas with your tasks; the key goes to the display over USB
  deskos google      alternative: connect Google Calendar by signing in (needs your own Google sign-in app)
  deskos focus-export  copy the record of focus sessions from the display to focus/focus-sessions.csv
  deskos log         show the display's log over Wi-Fi as it comes in (also saved in logs/)
  deskos monitor     show the display's log over USB
  deskos restore     put the factory firmware back from backup/

Setting a display up from scratch is described step by step in SETUP.md.
Source and licence (GPL 3.0 or later): https://github.com/HoffiMC89/tinyDeskOS
"""
import csv
import getpass
import hashlib
import http.server
import json
import os
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FW = ROOT / "firmware"
BUILD = FW / "build"
IDF = Path(os.environ.get("IDF_PATH") or ROOT / "toolchain" / "esp-idf")
IDF_VERSION = "v6.1.1"                          # the ESP-IDF release this project is built and tested with
KEY = ROOT / "owner" / "keys" / "signing.pem"   # this display's update-signing key: private, never committed
BACKUP = ROOT / "backup" / "factory-full-16MB.bin"
PROJECT_URL = "https://github.com/HoffiMC89/tinyDeskOS"
HUB_PORT = 8787
BAUD = "460800"

TIMEZONES = {
    "1": ("US Eastern (New York, Miami)", "EST5EDT,M3.2.0,M11.1.0"),
    "2": ("US Central (Chicago)", "CST6CDT,M3.2.0,M11.1.0"),
    "3": ("US Mountain (Denver)", "MST7MDT,M3.2.0,M11.1.0"),
    "4": ("US Pacific (Los Angeles)", "PST8PDT,M3.2.0,M11.1.0"),
    "5": ("UK (London)", "GMT0BST,M3.5.0/1,M10.5.0"),
    "6": ("Central Europe (Berlin, Amsterdam)", "CET-1CEST,M3.5.0,M10.5.0/3"),
    "7": ("UTC", "UTC0"),
}


def run(cmd, **kw):
    print("$", " ".join(str(c) for c in cmd))
    return subprocess.run(cmd, check=True, **kw)


def find_port():
    ports = sorted(Path("/dev").glob("cu.usbserial-*")) + sorted(Path("/dev").glob("cu.usbmodem*"))
    if not ports:
        sys.exit("No display found on USB. Plug it in with a data cable.")
    return str(ports[0])


def esptool(*args):
    run([sys.executable, "-m", "esptool", "--chip", "esp32p4", "--port", find_port(), "--baud", BAUD, *args])


def partitions():
    """Return {name: (offset, size)} from the built partition table."""
    out = subprocess.run(
        [sys.executable, str(IDF / "components/partition_table/gen_esp32part.py"),
         str(BUILD / "partition_table/partition-table.bin")],
        check=True, capture_output=True, text=True).stdout
    parts = {}
    for row in csv.reader(l for l in out.splitlines() if l and not l.startswith("#")):
        name, _, _, off, size = (c.strip() for c in row[:5])
        to_int = lambda v: int(v[:-1]) * (1024 * 1024 if v.endswith("M") else 1024) if v[-1] in "MK" else int(v, 0)
        parts[name] = (to_int(off), to_int(size))
    return parts


def mac_hub_address():
    name = subprocess.run(["scutil", "--get", "LocalHostName"], capture_output=True, text=True).stdout.strip()
    return f"{name}.local:{HUB_PORT}"


def ask_settings():
    print("\nWi-Fi for the display (2.4 GHz or 5 GHz both work).")
    ssid = input("  Network name: ").strip()
    password = getpass.getpass("  Password (hidden, leave empty for an open network): ")
    print("\nTimezone:")
    for k, (label, _) in TIMEZONES.items():
        print(f"  {k}) {label}")
    tz = TIMEZONES.get(input("  Choose [1]: ").strip() or "1", TIMEZONES["1"])[1]
    return {"wifi_ssid": ssid, "wifi_pass": password, "tz": tz, "hub": mac_hub_address()}


def flash_settings(values):
    """Write the settings into the display's NVS partition over USB."""
    nvs_off, nvs_size = partitions()["nvs"]
    with tempfile.TemporaryDirectory() as tmp:
        os.chmod(tmp, 0o700)
        csv_path, bin_path = Path(tmp) / "nvs.csv", Path(tmp) / "nvs.bin"
        with open(csv_path, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["key", "type", "encoding", "value"])
            w.writerow(["deskos", "namespace", "", ""])
            for k, v in values.items():
                w.writerow([k, "data", "string", v])
        run([sys.executable, str(IDF / "components/nvs_flash/nvs_partition_generator/nvs_partition_gen.py"),
             "generate", str(csv_path), str(bin_path), hex(nvs_size)], stdout=subprocess.DEVNULL)
        esptool("write-flash", hex(nvs_off), str(bin_path))
    # the temp dir (with the Wi-Fi password) is deleted here


def idf(*args):
    env_sh = ROOT / "tools" / "env.sh"
    run(["/bin/zsh", "-c", f'. "{env_sh}" >/dev/null 2>&1 && cd "{FW}" && idf.py {" ".join(args)}'])


CONFIG = FW / "config"          # generated headers: the active one, and public/ with the defaults


def read_config(path):
    """One display's built-in values from a config file (see config.example.txt)."""
    c = {"places": [], "areas": [], "markets": [], "pipes": [], "colours": {}, "name": "Indigo", "radius": 20, "views": ("Work", "Sam"), "delivery": "Delivery", "sample": False, "sourceless": False}
    for n, raw in enumerate(Path(path).read_text().splitlines(), 1):
        line = raw.split("#")[0].strip()
        if not line:
            continue
        key, _, rest = line.partition(" ")
        f = [x.strip() for x in rest.split("|")]
        try:
            if key == "place":
                c["places"].append((f[0], float(f[1]), float(f[2]), f[3].upper()))
            elif key == "areas":
                c["areas"] = [a.strip() for a in rest.split(",") if a.strip()]
            elif key == "market":
                c["markets"].append((f[0], f[1], f[2], f[3] == "index"))
            elif key == "pipeline":
                c["pipes"].append((f[0], f[1], []))
            elif key == "stage":
                c["pipes"][-1][2].append((f[0], [i.strip() for i in f[1].split(",") if i.strip()]))
            elif key == "theme_name":
                c["name"] = rest.strip()
            elif key == "theme_radius":
                c["radius"] = int(rest)
            elif key == "theme_colour":
                c["colours"][f[0]] = (int(f[1], 16), int(f[2], 16))
            elif key in ("sample_data", "tiles_without_source") and rest.strip() in ("on", "off"):
                c["sample" if key == "sample_data" else "sourceless"] = rest.strip() == "on"
            elif key == "delivery_name":
                c["delivery"] = rest.strip()
            elif key == "preview_views":
                c["views"] = (f[0], f[1])
            else:
                raise ValueError
        except (IndexError, ValueError):
            sys.exit(f"{Path(path).name} line {n} is not understood: {raw.strip()}")
    bad = (not 1 <= len(c["places"]) <= 2 and "one or two places") or (not 1 <= len(c["areas"]) <= 12 and "1 to 12 focus areas") or \
          (not 1 <= len(c["markets"]) <= 6 and "1 to 6 markets") or \
          ((not 1 <= len(c["pipes"]) <= 2 or any(len(p[2]) != 5 for p in c["pipes"])) and "one or two pipelines with five columns each") or \
          (any(len(a) > 23 for a in c["areas"]) and "focus areas of at most 23 characters")
    if bad:
        sys.exit(f"{Path(path).name} needs {bad}.")
    return c


def owner_config_path():
    own = ROOT / "owner" / "config.txt"
    return own if own.exists() else ROOT / "config.example.txt"


def _config_header(c, public):
    q = lambda t: '"' + t.replace("\\", "\\\\").replace('"', '\\"') + '"'
    tokens = re.search(r"enum \{ (P_BG.*?), P_COUNT \}", (FW / "main" / "ui_theme.h").read_text(), re.S).group(1).split(",")
    tokens = [t.strip()[2:].lower() for t in tokens]
    missing = [t for t in tokens if t not in c["colours"]]
    if missing:
        sys.exit("The theme in the config file lacks these colours: " + ", ".join(missing))
    pipes = ", \\\n    ".join(
        "{ %s, %s, { %s } }" % (q(n), q(i), ", ".join("{ %s, { %s } }" % (q(sn), ", ".join(q(x) for x in ids)) for sn, ids in st))
        for n, i, st in c["pipes"])
    out = ["// Generated by tools/deskos.py from " + ("config.example.txt" if public else "owner/config.txt") + ". Do not edit.",
           "#pragma once", "", f"#define OWN_IS_PUBLIC {1 if public else 0}",
           "#define OWN_FOCUS_AREAS " + q("".join(a + "\n" for a in c["areas"])).replace("\n", "\\n"),
           "#define OWN_MARKETS " + ", ".join("{ %s, %s, %s, %s }" % (q(a), q(b), q(n), "true" if x else "false") for a, b, n, x in c["markets"]),
           f"#define OWN_PIPES_N {len(c['pipes'])}",
           "#define OWN_PIPES \\\n    " + pipes,
           f"#define OWN_LOOK_NAME {q(c['name'])}", f"#define OWN_LOOK_RADIUS {c['radius']}",
           "#define OWN_LOOK_LIGHT { " + ", ".join(f"0x{c['colours'][t][0]:06X}" for t in tokens) + " }",
           "#define OWN_LOOK_DARK { " + ", ".join(f"0x{c['colours'][t][1]:06X}" for t in tokens) + " }",
           f"#define OWN_DEMO_DEFAULT {1 if c['sample'] else 0}", f"#define OWN_SOURCELESS_TILES {1 if c['sourceless'] else 0}",
           f"#define OWN_DELIVERY_NAME {q(c['delivery'])}",
           f"#define OWN_PREVIEW_WORK {q(c['views'][0])}", f"#define OWN_PREVIEW_ME {q(c['views'][1])}", ""]
    return "\n".join(out)


def gen_owner():
    """The built-in values as C headers: firmware/config/ for this display, firmware/config/public/ for the defaults."""
    for folder, path, public in ((CONFIG, owner_config_path(), not (ROOT / "owner" / "config.txt").exists()),
                                 (CONFIG / "public", ROOT / "config.example.txt", True)):
        folder.mkdir(parents=True, exist_ok=True)
        text, target = _config_header(read_config(path), public), folder / "owner_config.h"
        if not target.exists() or target.read_text() != text:
            target.write_text(text)


def _portfolio_header(src, sample):
    asof, cash, holds, buys = "2026-12-06", 0.0, [], []
    for n, raw in enumerate(src.read_text().splitlines(), 1):
        line = raw.split("#")[0].split()
        if not line:
            continue
        try:
            if line[0] == "asof":
                asof = line[1]
            elif line[0] == "cash":
                cash = float(line[1])
            elif line[0] == "buy":
                freq = {"daily": "D", "weekly": "W", "biweekly": "B", "monthly": "M"}[line[3]]
                y, m, d = (int(x) for x in line[4].split("-"))
                buys.append((line[1].upper(), float(line[2]), freq, y, m, d))
            else:
                holds.append((line[0].upper(), float(line[1])))
        except (IndexError, ValueError, KeyError):
            sys.exit(f"{src.name} line {n} is not understood: {raw.strip()}")
    if len(holds) > 24:
        sys.exit(f"{src.name}: at most 24 holdings fit on the display.")
    ay, am, ad = (int(x) for x in asof.split("-"))
    out = ["// Generated by tools/deskos.py from portfolio.txt. Do not edit; edit that file instead.", "#pragma once", "",
           f"#define PF_SAMPLE {1 if sample else 0}", f"#define PF_ASOF_Y {ay}", f"#define PF_ASOF_M {am}", f"#define PF_ASOF_D {ad}",
           f"#define PF_CASH {cash!r}", "",
           "static const struct { const char *sym; double shares; } PF_HOLD[] = {"]
    out += [f'    {{ "{s}", {q!r} }},' for s, q in holds]
    out += ["};", "", "static const struct { const char *sym; double usd; char freq; int y, m, d; } PF_BUY[] = {"]
    out += [f'    {{ "{s}", {u!r}, \'{f}\', {y}, {m}, {d} }},' for s, u, f, y, m, d in buys]
    out += ['    { "", 0, 0, 0, 0, 0 },   // end marker', "};", ""]
    return "\n".join(out)


# ---------------------------------------------------------------- first-time setup: checks, toolchain, backup, key

def _idf_version():
    try:
        return subprocess.run(["git", "-C", str(IDF), "describe", "--tags"], capture_output=True, text=True).stdout.strip()
    except OSError:
        return ""


def _usb_ports():
    return sorted(Path("/dev").glob("cu.usbserial-*")) + sorted(Path("/dev").glob("cu.usbmodem*"))


def cmd_doctor():
    """Everything a first install needs, one line each. Reads only; the board is not touched."""
    import importlib.util, platform
    rows, todo = [], []

    def row(ok, what, detail, fix=None):
        rows.append(("ok     " if ok else "MISSING", what, detail))
        if not ok and fix:
            todo.append(fix)

    row(platform.system() == "Darwin", "macOS", platform.mac_ver()[0] or platform.system(), "The tools are written for macOS.")
    have_idf = (IDF / "export.sh").exists()
    ver = _idf_version() if have_idf else ""
    elsewhere = next((d for d in (Path.home() / "esp" / "esp-idf", Path.home() / "esp-idf") if (d / "export.sh").exists()), None)
    row(have_idf, "ESP-IDF", f"{ver or 'found'} in {IDF}" if have_idf else "not found",
        f"export IDF_PATH={elsewhere}      (an ESP-IDF is installed there; then run ./deskos doctor again)" if elsewhere else
        "./deskos toolchain      (downloads ESP-IDF, about 4 GB; or set IDF_PATH to one you have)")
    if have_idf and ver and not ver.startswith(IDF_VERSION[:4]):
        rows.append(("NOTE   ", "ESP-IDF version", f"{ver}; this project is tested with {IDF_VERSION}"))
    row(importlib.util.find_spec("esptool") is not None, "esptool", "ready" if importlib.util.find_spec("esptool") else "not in this Python",
        "esptool comes with ESP-IDF: run ./deskos toolchain first")
    row(KEY.exists(), "Signing key", "owner/keys/signing.pem" if KEY.exists() else "none yet",
        "./deskos key            (creates this display's own key)")
    row(BACKUP.exists() and BACKUP.stat().st_size == 16 * 1024 * 1024, "Factory backup", "backup/factory-full-16MB.bin" if BACKUP.exists() else "none yet",
        "./deskos backup         (with the board on USB, before the first install)")
    c6 = ROOT / "coprocessor" / "build" / "deskos_wifi_c6.bin"
    row(c6.exists(), "Wi-Fi chip firmware", "built" if c6.exists() else "not built yet", "./deskos wifi-chip      (builds it; a few minutes)")
    own = (ROOT / "owner" / "config.txt").exists()
    rows.append(("ok     ", "Configuration", "owner/config.txt" if own else "the defaults from config.example.txt (fine to start with)"))
    ports = _usb_ports()
    rows.append(("ok     " if ports else "-      ", "Board on USB", ports[0].name if ports else "not plugged in (needed for backup and install)"))
    hooks = subprocess.run(["git", "-C", str(ROOT), "config", "core.hooksPath"], capture_output=True, text=True).stdout.strip()
    rows.append(("ok     " if hooks else "-      ", "Commit check", "on" if hooks else "off (only matters if you commit: git config core.hooksPath tools/git-hooks)"))
    for state, what, detail in rows:
        print(f"  {state}  {what:<20} {detail}")
    if todo:
        print("\nNext, in this order:")
        for t in todo:
            print("  " + t)
    else:
        print("\nEverything a first install needs is here. Next: ./deskos install")


def _failed(step, lines):
    """One way did not work: say so plainly, give the other ways, and stop. Nothing is half-done silently."""
    print(f"\n{step} did not work. Nothing on the board was changed by this step.\nOther ways to get there:")
    n = 0
    for line in lines:                                 # a line that starts with spaces continues the one before
        n += 0 if line.startswith(" ") else 1
        print(f"     {line.strip()}" if line.startswith(" ") else f"  {n}. {line}")
    print("If none of them works: ./deskos report writes a file (no passwords or keys in it) to attach when asking for help at\n"
          f"  {PROJECT_URL}/issues")
    sys.exit(1)


def cmd_toolchain():
    """Download ESP-IDF and its compilers into toolchain/. Nothing is installed outside this folder."""
    target = ROOT / "toolchain" / "esp-idf"
    tools_dir = ROOT / "toolchain" / "espressif"
    other = ["Run ./deskos toolchain again: it carries on where it stopped (downloads are the usual cause).",
             "Install ESP-IDF " + IDF_VERSION + " yourself with Espressif's own installer (docs.espressif.com, \"Get Started\", macOS),",
             "   then tell tinyDeskOS where it is, for example:  export IDF_PATH=~/esp/esp-idf   and run ./deskos doctor.",
             "By hand, the same two steps this command runs:",
             f"   git clone --depth 1 --branch {IDF_VERSION} --recursive --shallow-submodules https://github.com/espressif/esp-idf.git toolchain/esp-idf",
             "   IDF_TOOLS_PATH=\"$PWD/toolchain/espressif\" toolchain/esp-idf/install.sh esp32p4,esp32c6"]
    cloned = (target / "export.sh").exists()
    if cloned and (tools_dir / "python_env").exists():
        sys.exit(f"ESP-IDF is already in {target} ({_idf_version() or 'version unknown'}).")
    print(f"This downloads ESP-IDF {IDF_VERSION} and its compilers from github.com/espressif into toolchain/ (about 4 GB).")
    if input("Go ahead? [y/N] ").lower() != "y":
        sys.exit("Nothing downloaded.")
    try:
        if not cloned:
            if target.exists():
                sys.exit(f"{target} exists but is incomplete, probably from an interrupted download. Remove that folder and run this again.")
            target.parent.mkdir(parents=True, exist_ok=True)
            run(["git", "clone", "--depth", "1", "--branch", IDF_VERSION, "--recursive", "--shallow-submodules",
                 "https://github.com/espressif/esp-idf.git", str(target)])
        else:
            print("ESP-IDF itself is there; fetching what is missing.")
            run(["git", "-C", str(target), "submodule", "update", "--init", "--recursive", "--depth", "1"])
        run([str(target / "install.sh"), "esp32p4,esp32c6"], env=dict(os.environ, IDF_TOOLS_PATH=str(tools_dir)))
    except (subprocess.CalledProcessError, OSError):
        _failed("Getting the build tools", other)
    print("\nESP-IDF is ready. Check with: ./deskos doctor")


def cmd_backup():
    """Read the whole flash (16 MB) into backup/ so the factory firmware can be put back. Never overwrites."""
    if BACKUP.exists():
        sys.exit(f"There already is a backup: {BACKUP}. It is kept as it is.\n"
                 "If the board already runs tinyDeskOS, a new read would save tinyDeskOS, not the factory firmware.")
    print("This reads the board's whole memory over USB (about 3 minutes, longer at the slow speed) and changes nothing on it.\n"
          "Do it BEFORE the first install: afterwards the factory firmware is gone from the board.")
    BACKUP.parent.mkdir(exist_ok=True)
    part = BACKUP.with_suffix(".part")
    for baud in (BAUD, "115200"):                      # a cable or hub that fails at full speed often works slowly
        try:
            part.unlink(missing_ok=True)
            run([sys.executable, "-m", "esptool", "--chip", "esp32p4", "--port", find_port(), "--baud", baud,
                 "read-flash", "0", "0x1000000", str(part)])
            if part.stat().st_size == 16 * 1024 * 1024:
                break
            print("The read came out short.")
        except (subprocess.CalledProcessError, OSError):
            pass
        if baud == BAUD:
            print("\nThat did not work at full speed. Trying once more, slowly (about 25 minutes)...")
    else:
        part.unlink(missing_ok=True)
        _failed("Reading the factory firmware", [
            "Use another USB-C cable (many only charge) and plug it straight into the Mac, not into a hub or a screen.",
            "Hold the board's BOOT button, press and release RESET, let go of BOOT, then run ./deskos backup again.",
            "As a last resort you can install without a backup: ./deskos install --without-backup . The factory firmware can then",
            "   never be put back on this board; tinyDeskOS itself can always be reinstalled over USB."])
    part.rename(BACKUP)
    digest = hashlib.sha256(BACKUP.read_bytes()).hexdigest()
    BACKUP.with_suffix(".sha256").write_text(f"{digest}  {BACKUP.name}\n")
    print(f"\nSaved {BACKUP} (sha256 {digest[:16]}...). Keep a copy somewhere else too.")


def _make_key(path):
    """An RSA-3072 key in PEM form: with ESP-IDF's own tool, or with openssl, which makes the same kind of key."""
    ways = ([sys.executable, "-m", "espsecure", "generate-signing-key", "--version", "2", "--scheme", "rsa3072", str(path)],
            ["openssl", "genrsa", "-out", str(path), "3072"])
    for cmd in ways:
        try:
            path.unlink(missing_ok=True)
            subprocess.run(cmd, check=True, capture_output=True)
            if path.exists() and b"PRIVATE KEY" in path.read_bytes()[:64]:
                return cmd[0] if cmd[0] == "openssl" else "espsecure"
        except (subprocess.CalledProcessError, OSError):
            pass
    path.unlink(missing_ok=True)
    return None


def cmd_key():
    """Create this display's signing key. The display only accepts updates signed with it."""
    if KEY.exists():
        sys.exit(f"There already is a key: {KEY}. It is kept as it is: a new key could not update a display installed with the old one.")
    KEY.parent.mkdir(parents=True, exist_ok=True)
    os.chmod(KEY.parent, 0o700)
    how = _make_key(KEY)
    if not how:
        _failed("Creating the signing key", [
            "By hand:  mkdir -p owner/keys && openssl genrsa -out owner/keys/signing.pem 3072 && chmod 600 owner/keys/signing.pem",
            "If openssl is missing too, install Apple's command line tools:  xcode-select --install"])
    os.chmod(KEY, 0o600)
    print(f"Created {KEY} (with {how}). Back it up somewhere safe and never share or commit it:\n"
          "without it this display can only be updated over USB, and with it anyone could update it.")


def cmd_wifi_chip():
    """Build the ESP32-C6 firmware that gives the board Wi-Fi (flashed along with the first install)."""
    cp, env_sh = ROOT / "coprocessor", ROOT / "tools" / "env.sh"
    first = "" if (cp / "sdkconfig").exists() else "idf.py set-target esp32c6 && "
    try:
        run(["/bin/zsh", "-c", f'. "{env_sh}" >/dev/null 2>&1 && cd "{cp}" && {first}idf.py build'])
    except (subprocess.CalledProcessError, OSError):
        _failed("Building the Wi-Fi chip's firmware", [
            "Run ./deskos doctor: this build needs ESP-IDF, and a missing or different ESP-IDF is the usual cause.",
            "Start it clean: remove the folders coprocessor/build and coprocessor/managed_components and the file coprocessor/sdkconfig,",
            "   then run ./deskos wifi-chip again.",
            "Go on without it: ./deskos install --without-wifi-chip . The board keeps the Wi-Fi chip firmware it came with. If the",
            "   display then does not get onto Wi-Fi, come back to this step and afterwards run ./deskos usb-update, which adds it."])
    print("\nWi-Fi chip firmware built.")


def cmd_report():
    """What a helper needs to see: the checks, versions and the ends of the build logs. No settings, keys or passwords."""
    import io, contextlib, platform
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        print(f"tinyDeskOS setup report\nmacOS {platform.mac_ver()[0]} on {platform.machine()}, Python {platform.python_version()}")
        print("firmware version in this folder:", (FW / "version.txt").read_text().strip())
        print("git:", subprocess.run(["git", "--version"], capture_output=True, text=True).stdout.strip())
        print()
        cmd_doctor()
        for name, log in (("firmware build", FW / "build" / "log"), ("Wi-Fi chip build", ROOT / "coprocessor" / "build" / "log")):
            files = sorted(log.glob("idf_py_stderr_output_*"), key=lambda f: f.stat().st_mtime) if log.exists() else []
            if files and files[-1].stat().st_size:
                print(f"\n--- last errors of the {name} ---")
                print("\n".join(files[-1].read_text(errors="replace").splitlines()[-40:]))
    text = buf.getvalue().replace(str(Path.home()), "~")            # no account name in the paths
    out = ROOT / "setup-report.txt"
    out.write_text(text)
    print(text)
    print(f"Written to {out}. Read it once before you share it.")


def _need_key():
    if not KEY.exists():
        sys.exit("This display has no signing key yet. Create it once with: ./deskos key")


def gen_portfolio():
    """The holdings as C headers: firmware/config/ for this display, firmware/config/public/ with the example."""
    own = ROOT / "owner" / "portfolio.txt"
    for folder, src, sample in ((CONFIG, own if own.exists() else ROOT / "portfolio.example.txt", not own.exists()),
                                (CONFIG / "public", ROOT / "portfolio.example.txt", True)):
        folder.mkdir(parents=True, exist_ok=True)
        text, target = _portfolio_header(src, sample), folder / "pf_config.h"
        if not target.exists() or target.read_text() != text:
            target.write_text(text)


def cmd_config():
    """Only write the generated headers (the preview tool needs them too)."""
    gen_portfolio()
    gen_owner()


def cmd_build():
    _need_key()
    gen_portfolio()
    gen_owner()
    ver = (FW / "version.txt").read_text().split()[0]
    if f'WHATS_NEW_FOR "{ver}"' not in (FW / "main" / "whats_new.h").read_text():
        sys.exit(f"firmware/main/whats_new.h has no notes for {ver}. Write one or two bullets there first.")
    idf("build")


def _wipe_and_flash():
    _preflight_install()
    cmd_build()
    print("\nWiping the board and installing tinyDeskOS...")
    esptool("erase-flash")
    args = json.loads((BUILD / "flasher_args.json").read_text())
    pairs = [x for off, f in args["flash_files"].items() for x in (off, str(BUILD / f))]
    esptool("write-flash", *args["write_flash_args"], *pairs, *_c6_pair())


def _c6_pair():
    """The ESP32-C6 Wi-Fi firmware image, built from ../coprocessor, for the c6fw partition."""
    img = ROOT / "coprocessor" / "build" / "deskos_wifi_c6.bin"
    if not img.exists():
        print("(no Wi-Fi chip firmware built in coprocessor/; skipping)")
        return []
    return [hex(partitions()["c6fw"][0]), str(img)]


def cmd_usb_update():
    """Reflash tinyDeskOS over USB, keeping Wi-Fi settings (nvs is not touched)."""
    cmd_build()
    args = json.loads((BUILD / "flasher_args.json").read_text())
    keep = {"bootloader/bootloader.bin"}  # bootloader never changes between versions
    pairs = [x for off, f in args["flash_files"].items() if f not in keep for x in (off, str(BUILD / f))]
    esptool("write-flash", *args["write_flash_args"], *pairs, *_c6_pair())
    print("Updated over USB. Settings kept.")
    version = json.loads((BUILD / "project_description.json").read_text())["project_version"]
    srv = _hub_start(version, BUILD / "deskos.bin")
    _confirm(version)
    srv.shutdown()


def _preflight_install():
    """Everything an install needs, checked before anything is asked or wiped. Two things can be waived on purpose."""
    opts = sys.argv[2:]
    _need_key()
    if not (BACKUP.exists() and BACKUP.stat().st_size == 16 * 1024 * 1024):
        if "--without-backup" not in opts:
            sys.exit("No complete factory backup in backup/. Refusing to wipe the board. Make one first with: ./deskos backup")
        print("\nYou asked to install WITHOUT a backup of the factory firmware. It can then never be put back on this board.")
        if input('Type "no backup" to go on: ').strip().lower() != "no backup":
            sys.exit("Stopped. Nothing on the board was changed.")
    if not (ROOT / "coprocessor" / "build" / "deskos_wifi_c6.bin").exists() and "--without-wifi-chip" not in opts:
        sys.exit("The Wi-Fi chip firmware is not built yet. Build it once with: ./deskos wifi-chip\n"
                 "(or, if that build fails, go on with: ./deskos install --without-wifi-chip)")
    if not _usb_ports():
        sys.exit("No display found on USB. Plug it in with a data cable, straight into the Mac.")


def cmd_install():
    _preflight_install()
    values = ask_settings()
    _wipe_and_flash()
    flash_settings(values)
    print("\nDone. The display restarts into tinyDeskOS and joins your Wi-Fi.")


def cmd_flash():
    _wipe_and_flash()
    print("\ntinyDeskOS installed without Wi-Fi. Run `./deskos settings` to add Wi-Fi.")


def cmd_settings():
    flash_settings(ask_settings())
    print("Settings written. The display restarts with them.")


class _Hub(http.server.SimpleHTTPRequestHandler):
    manifest = b""
    firmware = Path()
    fetched = threading.Event()
    sent = threading.Event()
    touch = ""              # the display's touch counters: taps.faults.restarts
    look, look_seen = None, None   # appearance settings on offer, and the id the display says it has
    reports = []            # what the display says about itself with each check: (version, state, bad, build, bad build)
    build = ""              # the build on offer

    def do_GET(self):
        import urllib.parse
        url = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(url.query, keep_blank_values=True)
        self.path = url.path
        if "v" in q:
            _Hub.reports.append((q["v"][0], q.get("s", [""])[0], q.get("bad", [""])[0], q.get("b", [""])[0], q.get("bb", [""])[0]))
            _Hub.touch = q.get("t", [""])[0]
            _Hub.look_seen = q.get("l", [""])[0]
        if self.path == "/deskos/manifest.json" and self.manifest:
            body, ctype = self.manifest, "application/json"
        elif self.path == "/deskos/look.txt" and self.look:
            body, ctype = self.look, "text/plain"
        elif self.path == "/deskos/firmware.bin":
            body, ctype = self.firmware.read_bytes(), "application/octet-stream"
            print(f"  display {self.client_address[0]} is downloading the update...")
            self.fetched.set()
        else:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
        if ctype == "application/octet-stream":
            self.sent.set()

    meet_csv = b""          # how meeting warnings were answered, sent right after the focus sessions
    focus_csv = None        # set while `deskos focus-export` waits; the display's answer lands here

    def do_POST(self):  # the one thing the hub accepts: the focus sessions, and only when it asked for them
        n = int(self.headers.get("Content-Length", "0") or 0)
        if self.path not in ("/deskos/focus", "/deskos/meetings") or _Hub.focus_csv is None or not 0 < n <= 2_000_000:
            self.send_error(405)
            return
        if self.path == "/deskos/meetings":
            _Hub.meet_csv = self.rfile.read(n)
        else:
            _Hub.focus_csv = self.rfile.read(n)
        self.send_response(200)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def log_message(self, *a):
        pass


class _Log:
    """The display's log, sent to this Mac over Wi-Fi (UDP, one port above the hub)."""
    lines = []              # (boot id, text) as received
    echo = False
    sock = None

    @classmethod
    def start(cls):
        if cls.sock:
            return
        try:
            cls.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            cls.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            cls.sock.bind(("0.0.0.0", HUB_PORT + 1))
        except OSError as e:
            print(f"(The display's log cannot be received: {e})")
            cls.sock = None
            return
        (ROOT / "logs").mkdir(exist_ok=True)
        threading.Thread(target=cls._run, daemon=True).start()

    @classmethod
    def _run(cls):
        path = ROOT / "logs" / time.strftime("display-%Y-%m-%d.log")
        boot, expect, part, lost = None, 0, "", "0"
        with open(path, "a") as f:
            while True:
                data, sender = cls.sock.recvfrom(4096)
                head, _, body = data.partition(b"\n")
                h = head.decode("ascii", "replace").split()
                if len(h) != 4 or h[0] not in ("DOS1", "DOS2") or not h[2].isdigit():
                    continue
                seq = int(h[2])
                if h[0] == "DOS2":      # the display sends each packet again until it hears this
                    cls.sock.sendto(f"ACK {h[1]} {seq}".encode(), sender)
                out = []
                if h[1] != boot:
                    boot, expect, part, lost = h[1], seq, "", h[3]
                    out.append(f"======== the display started (run {boot}) ========")
                    if seq:
                        out.append(f"== the first {seq} packet(s) of this run went to an earlier listener ==")
                if seq < expect:
                    continue            # a repeat: our receipt was lost, the text is already here
                if seq != expect:
                    out.append(f"== {seq - expect} packet(s) missing here ==")
                if h[3] != lost:
                    lost = h[3]
                    out.append("== older lines were dropped on the display: nobody listened and its memory for them was full ==")
                expect = seq + 1
                text = part + body.decode("utf-8", "replace")
                *whole, part = text.split("\n")
                out += [w.rstrip("\r") for w in whole]
                stamp = time.strftime("%H:%M:%S")
                for line in out:
                    cls.lines.append((boot, line))
                    f.write(f"{stamp} {line}\n")
                    if cls.echo:
                        print(line, flush=True)
                f.flush()

    @classmethod
    def last_run(cls, containing, n=60):
        """The last lines of the newest run whose log mentions `containing` (a version number)."""
        runs = {}
        for boot, line in cls.lines:
            runs.setdefault(boot, []).append(line)
        for boot in reversed(list(runs)):
            if any(containing in l for l in runs[boot][:5]):
                return runs[boot][-n:]
        return []


def cmd_log():
    """Show the display's log as it arrives over Wi-Fi. Changes nothing on the display."""
    _Log.echo = True
    _Log.start()
    print(f"Listening for the display's log (saved in logs/). Needs tinyDeskOS 0.8.1 or newer. Ctrl-C stops.")
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        pass


def _confirm(version, seconds=240):
    """Wait until the display itself says it runs `version` and has kept it. Returns True on yes."""
    print(f"Waiting for the display to confirm {version} (up to {seconds // 60} minutes)...")
    start, seen, told = time.time(), 0, False
    while time.time() - start < seconds:
        new, seen = _Hub.reports[seen:], len(_Hub.reports)
        for v, state, bad, b, bb in new:
            same = (b == _Hub.build) if b and _Hub.build else (v == version)     # displays before 0.8.4 name no build
            failed = (bb == _Hub.build) if b and _Hub.build else (v != version and bad == version)
            if same and state == "kept":
                print(f"\nYES: the display is running {version} and has kept it.")
                print(_touch_line())
                return True
            if same and state == "testing" and not told:
                print(f"  the display restarted into {version} and is testing it for a minute...")
                told = True
            if failed:
                print(f"\nNO: the display tried {version}, went back to {v}, and will refuse this build from now on. "
                      + ("Fix the cause and deploy again; the version number can stay." if b else
                         "Use a new version number or `./deskos usb-update`."))
                time.sleep(2)
                tail = _Log.last_run(f"tinyDeskOS {version} started")
                if tail:
                    print(f"\nThe last {len(tail)} log lines {version} sent before it restarted (all of it is in logs/):")
                    print("\n".join("  " + l for l in tail))
                else:
                    print(f"\nNo log arrived from {version}: it restarted before it was on Wi-Fi, or it cannot send one.")
                return False
        time.sleep(1)
    last = _Hub.reports[-1][0] if _Hub.reports else None
    if last:
        print(f"\nNO: after {seconds // 60} minutes the display still reports {last}, not {version}.")
    else:
        print(f"\nNOT CONFIRMED: the display did not report back within {seconds // 60} minutes. Versions up "
              "to 0.7.0 cannot report; otherwise check that it is on and on the same Wi-Fi.")
    return False


def _touch_line():
    try:
        taps, faults, restarts = (int(x) for x in _Hub.touch.split("."))
    except ValueError:
        return "Touch: this version does not report on touch."
    return (f"Touch since the display started: {taps} taps seen, {faults} chip faults, "
            f"{restarts} chip restarts (a restart every 15 quiet minutes is normal).")


def cmd_status(seconds=75):
    """Ask the running display what it is doing. Changes nothing on it."""
    _Hub.manifest = b""                     # no update on offer: the display only reports in
    _Hub.reports.clear()
    srv = http.server.ThreadingHTTPServer(("0.0.0.0", HUB_PORT), _Hub)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    print("Waiting for the display to report in (it checks every 30 seconds)...")
    start = time.time()
    while time.time() - start < seconds and not _Hub.reports:
        time.sleep(1)
    srv.shutdown()
    if not _Hub.reports:
        print("NO ANSWER: the display did not report in. It is off, not on this Wi-Fi, or frozen.")
        return
    v, state = _Hub.reports[-1][:2]
    print(f"The display is running {v} ({state}).")
    print(_touch_line())


def cmd_focus_export(seconds=90):
    """Copy the display's record of focus sessions to focus/focus-sessions.csv. Changes nothing on the display."""
    _Hub.manifest = json.dumps({"want": "focus"}).encode()     # no update on offer, only this question
    _Hub.reports.clear()
    _Hub.focus_csv = b""
    srv = http.server.ThreadingHTTPServer(("0.0.0.0", HUB_PORT), _Hub)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    print("Asking the display for its focus sessions (it checks every 30 seconds)...")
    start = time.time()
    _Hub.meet_csv = b""
    while time.time() - start < seconds and not _Hub.focus_csv:
        time.sleep(1)
    if _Hub.focus_csv:
        for _ in range(10):         # the meeting record follows within a few seconds (tinyDeskOS 0.9.2 or newer)
            if _Hub.meet_csv:
                break
            time.sleep(1)
    srv.shutdown()
    data, _Hub.focus_csv = _Hub.focus_csv, None
    if not data:
        if _Hub.reports:
            print(f"NOTHING SENT: the display runs {_Hub.reports[-1][0]} and reported in, but sent no sessions. "
                  "Focus mode needs tinyDeskOS 0.9.0 or newer.")
        else:
            print("NO ANSWER: the display did not report in. It is off, not on this Wi-Fi, or frozen.")
        return
    text = data.decode("utf-8", "replace")
    rows = [r for r in text.splitlines()[1:] if r.strip()]
    out = ROOT / "focus"
    out.mkdir(exist_ok=True)
    (out / "focus-sessions.csv").write_text(text)
    minutes = sum(int(r.split(",")[3]) for r in rows if r.split(",")[3].isdigit())
    print(f"{len(rows)} sessions, {minutes // 60} h {minutes % 60:02d} min in all, written to {out / 'focus-sessions.csv'}")
    if rows:
        print(f"First: {rows[0].split(',')[0]}   Last: {rows[-1].split(',')[0]}")
    if _Hub.meet_csv:
        mtext = _Hub.meet_csv.decode("utf-8", "replace")
        mrows = [r.split(",") for r in mtext.splitlines()[1:] if r.strip()]
        (out / "meeting-warnings.csv").write_text(mtext)
        timed = [r for r in mrows if len(r) > 6 and r[6]]
        print(f"{len(mrows)} meetings, on time for {sum(r[6] == 'yes' for r in timed)} of {len(timed)} with an acknowledged countdown, "
              f"written to {out / 'meeting-warnings.csv'}")


def _build_id(fw):
    """The short name the display gives a build: the start of the fingerprint stored in the firmware file."""
    data = fw.read_bytes()[:256]
    if data[32:36] != bytes.fromhex("3254cdab"):
        sys.exit("The firmware file has no description block where it should be; not sending it.")
    return data[176:184].hex()


# ---------------------------------------------------------------- appearance: names, theme and the owner's logo

LOOK_NAMES = ["own", "slate", "forest", "ocean", "sand", "mono"]     # "own": the theme from the config file
LOGO_H, LOGO_W_MAX = 30, 240


def _png_pixels(path):
    """Decode a plain 8-bit PNG (grey, RGB, with or without alpha) into rows of (r, g, b, a)."""
    import struct, zlib
    data = Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit("The logo could not be read as a PNG picture.")
    pos, idat, head = 8, b"", None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    w, h, depth, ctype, _, _, lace = head
    ch = {0: 1, 2: 3, 4: 2, 6: 4}.get(ctype)
    if depth != 8 or ch is None or lace:
        sys.exit("This kind of PNG is not supported. Save the logo as a normal 8-bit PNG (or as a simple SVG) and try again.")
    raw, stride, rows, prev = zlib.decompress(idat), w * ch, [], bytearray(w * ch)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - ch] if i >= ch else 0
            b, c = prev[i], (prev[i - ch] if i >= ch else 0)
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        px = []
        for x in range(w):
            v = line[x * ch:(x + 1) * ch]
            px.append((v[0], v[0], v[0], 255) if ch == 1 else (v[0], v[0], v[0], v[1]) if ch == 2 else
                      (v[0], v[1], v[2], 255) if ch == 3 else tuple(v))
        rows.append(px)
    return rows


def _logo_rows(path):
    """The logo as LOGO_H rows of opacity 0-255. The display draws it in the theme's text colour."""
    path = Path(path).expanduser()
    if not path.is_absolute():
        path = ROOT / path
    if not path.exists():
        sys.exit(f"The logo file {path} does not exist.")
    if path.suffix.lower() == ".svg":
        sys.path.insert(0, str(ROOT / "tools"))
        import svg_to_lvgl_a8 as svg
        vb, polys = svg.parse_paths(path.read_text())
        if not polys:
            sys.exit("No filled shapes found in the SVG. Use a simple SVG with filled paths, or a PNG.")
        _, rows = svg.rasterize(vb, polys, LOGO_H)
    else:
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            small = Path(tmp) / "logo.png"
            r = subprocess.run(["sips", "-s", "format", "png", "--resampleHeight", str(LOGO_H), str(path), "--out", str(small)],
                               capture_output=True)
            if r.returncode or not small.exists():
                sys.exit("The logo picture could not be converted. Use a PNG, JPEG or a simple SVG.")
            px = _png_pixels(small)
        alphas = {p[3] for row in px for p in row}
        if len(alphas) > 1:                                   # a see-through background: the shape is what is opaque
            rows = [[p[3] for p in row] for row in px]
        else:                                                 # a solid background: the shape is what differs from the corner
            lum = [[(p[0] * 3 + p[1] * 6 + p[2]) // 10 for p in row] for row in px]
            bg = lum[0][0]
            span = max(max(abs(v - bg) for v in row) for row in lum) or 1
            rows = [[min(255, abs(v - bg) * 255 // span) for v in row] for row in lum]
    cols = [x for x in range(len(rows[0])) if any(row[x] > 24 for row in rows)]
    if not cols:
        sys.exit("The logo came out empty.")
    rows = [row[cols[0]:cols[-1] + 1] for row in rows]        # no empty margin left and right
    if len(rows[0]) > LOGO_W_MAX:
        sys.exit(f"The logo is too wide: {len(rows[0])} points at {LOGO_H} points high, and {LOGO_W_MAX} fit. Use a more compact version.")
    return rows


def _look_text():
    """appearance.txt as the lines the display takes, and their id. None when there is no such file."""
    src = ROOT / "owner" / "appearance.txt"
    if not src.exists():
        return None, None
    out, corner, logo = [], None, None
    for n, raw in enumerate(src.read_text().splitlines(), 1):
        line = raw.split("#")[0].strip()
        if not line:
            continue
        key, _, value = line.partition(" ")
        value = value.strip()
        limit = {"name": 16, "work_view": 10, "personal_view": 10}.get(key)
        if limit:
            if not value or len(value) > limit or not value.isascii():
                sys.exit(f"appearance.txt line {n}: '{key}' needs 1 to {limit} plain characters.")
            out.append(f"{ {'name': 'brand', 'work_view': 'name_work', 'personal_view': 'name_me'}[key]} {value}")
        elif key == "theme" and value.lower() in LOOK_NAMES:
            out.append(f"look {LOOK_NAMES.index(value.lower())}")
        elif key == "corner" and value in ("logo", "name", "nothing"):
            corner = ("logo", "name", "nothing").index(value)
        elif key == "logo_file":
            logo = value
        else:
            sys.exit(f"appearance.txt line {n} is not understood: {raw.strip()}")
    if corner is not None:
        out.append(f"logo {corner}")
    if logo:
        rows = _logo_rows(logo)
        digits = "".join("0123456789abcdef"[v >> 4] for row in rows for v in row)
        out += [f"logo_w {len(rows[0])}", f"logo_a {digits[:3600]}", f"logo_b {digits[3600:] or '-'}"]
    elif logo == "":
        out += ["logo_w 0", "logo_a -", "logo_b -"]             # `logo_file` with nothing after it: back to the built-in mark
    text = "\n".join(out) + "\n"
    return text.encode(), hashlib.sha256(text.encode()).hexdigest()[:12]


def _look_wait(look_id, seconds):
    start = time.time()
    while time.time() - start < seconds:
        if _Hub.look_seen == look_id:
            return True
        time.sleep(1)
    return False


def cmd_look(seconds=120):
    """Send names, theme and logo from appearance.txt to the display over Wi-Fi."""
    text, look_id = _look_text()
    if not text:
        sys.exit("There is no owner/appearance.txt. Copy appearance.example.txt there, fill it in and run this again.")
    _Hub.look, _Hub.look_seen = text, None
    _Hub.manifest = json.dumps({"look": look_id}).encode()
    _Hub.reports.clear()
    srv = http.server.ThreadingHTTPServer(("0.0.0.0", HUB_PORT), _Hub)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    print(f"Offering the appearance settings to the display (it checks every 30 s; up to {seconds // 60} minutes)...")
    ok = _look_wait(look_id, seconds)
    srv.shutdown()
    if ok:
        print("YES: the display has taken the appearance settings.")
    elif _Hub.reports:
        print(f"NO: the display runs {_Hub.reports[-1][0]} and reported in, but did not take them. They need tinyDeskOS 0.9.6 or newer.")
    else:
        print("NO: the display did not report in. Is it on, and on the same Wi-Fi as this Mac?")


def _hub_start(version, fw):
    _Hub.firmware = fw
    _Hub.reports.clear()
    _Hub.build = _build_id(fw)
    _Hub.manifest = {"firmware": {
        "version": version, "path": "/deskos/firmware.bin", "build": _Hub.build,
        "sha256": hashlib.sha256(fw.read_bytes()).hexdigest()}}
    _Hub.look, look_id = _look_text()          # names, theme and logo ride along with every update
    _Hub.look_seen = None
    if look_id:
        _Hub.manifest["look"] = look_id
    _Hub.manifest = json.dumps(_Hub.manifest).encode()
    srv = http.server.ThreadingHTTPServer(("0.0.0.0", HUB_PORT), _Hub)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    _Log.start()
    return srv


def cmd_deploy(minutes=10):
    cmd_build()
    fw = BUILD / "deskos.bin"
    # the version actually compiled into the binary, so the manifest can never disagree with it
    version = json.loads((BUILD / "project_description.json").read_text())["project_version"]
    srv = _hub_start(version, fw)
    print(f"\nServing tinyDeskOS {version} at http://{mac_hub_address()}  (the display checks every 30 s)")
    print("Remember to bump firmware/version.txt for each new release.")
    if _Hub.fetched.wait(minutes * 60):
        if _Hub.sent.wait(180):  # serve until the whole file has gone out
            time.sleep(3)
            print("Update sent. The display verifies the signature, installs it and restarts.")
            kept = _confirm(version)
            look_id = json.loads(_Hub.manifest).get("look")
            if kept and look_id:
                print("Appearance settings from appearance.txt: " + ("taken by the display." if _look_wait(look_id, 90)
                      else "NOT taken within 90 seconds. Run `./deskos look` to send them again."))
        else:
            print("The download did not finish within 3 minutes. Run deploy again.")
    else:
        print("No display picked up the update. Is it on the same Wi-Fi?")
    srv.shutdown()


def cmd_preview():
    """Render the real UI on this Mac (no board needed) into previews/*.png."""
    pv = ROOT / "tools" / "preview"
    gen_portfolio()
    run(["make", "-s", "-j8", "-C", str(pv)])
    out = ROOT / "previews"
    out.mkdir(exist_ok=True)
    # Fetch the same Open-Meteo answers the display would, so the mockups show real weather.
    import urllib.request
    cache = out / ".cache"
    cache.mkdir(exist_ok=True)
    urls = subprocess.run([str(pv / "build" / "preview"), str(out), "urls"], capture_output=True, text=True).stdout
    for line in urls.splitlines():
        name, url = line.split(" ", 1)
        try:
            (cache / f"{name}.json").write_bytes(urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "desk-dashboard/1.0"}), timeout=15).read())
        except Exception as e:  # offline: the preview falls back to demo weather
            print(f"  fetch failed for {name}: {e}")
    for old in out.glob("*.png"):
        old.unlink()
    run([str(pv / "build" / "preview"), str(out)])
    print(f"Previews in {out}")


GOOGLE_SCOPES = ["https://www.googleapis.com/auth/calendar.events.readonly"]


def _google_sign_in(client_id, client_secret):
    """Browser sign-in on this Mac (loopback redirect, PKCE). Returns the refresh token."""
    import base64, secrets, urllib.parse, urllib.request, webbrowser
    verifier = secrets.token_urlsafe(64)
    challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b"=").decode()
    state = secrets.token_urlsafe(16)
    got = {}

    class Back(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
            if q.get("state", [""])[0] == state:
                got.update(code=q.get("code", [""])[0], error=q.get("error", [""])[0])
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.end_headers()
            self.wfile.write(b"<h2>tinyDeskOS</h2><p>You can close this tab and go back to the terminal.</p>")

        def log_message(self, *a):
            pass

    srv = http.server.HTTPServer(("127.0.0.1", 0), Back)
    redirect = f"http://127.0.0.1:{srv.server_address[1]}"
    url = "https://accounts.google.com/o/oauth2/v2/auth?" + urllib.parse.urlencode({
        "client_id": client_id, "redirect_uri": redirect, "response_type": "code", "scope": " ".join(GOOGLE_SCOPES),
        "access_type": "offline", "prompt": "consent", "state": state,
        "code_challenge": challenge, "code_challenge_method": "S256"})
    print("\nOpening Google in your browser. Sign in and allow read-only calendar access.")
    webbrowser.open(url)
    srv.timeout = 300
    while not got:
        srv.handle_request()
        if not got:
            sys.exit("No answer from Google within 5 minutes.")
    srv.server_close()
    if got.get("error") or not got.get("code"):
        sys.exit(f"Google sign-in was not completed ({got.get('error') or 'no code'}).")
    body = urllib.parse.urlencode({"code": got["code"], "client_id": client_id, "client_secret": client_secret,
                                   "redirect_uri": redirect, "grant_type": "authorization_code",
                                   "code_verifier": verifier}).encode()
    try:
        reply = json.loads(urllib.request.urlopen("https://oauth2.googleapis.com/token", body, timeout=20).read())
    except Exception as e:
        sys.exit(f"Google did not issue a key: {e}")
    if "refresh_token" not in reply:
        sys.exit("Google did not return a long-lived key. Remove DeskOS under myaccount.google.com/permissions and try again.")
    return reply["refresh_token"]


def _send_to_display(values, raw=False):
    """Hand settings to the running display over the USB serial port. Values are never printed."""
    import serial, urllib.parse
    port = serial.Serial()
    port.port, port.baudrate, port.timeout, port.dtr, port.rts = find_port(), 115200, 0.2, False, False
    port.open()
    try:
        for key, value in values.items():
            line = f"@deskos set {key} {value if raw else urllib.parse.quote(value, safe='-._~')}\n".encode()
            deadline, seen = time.time() + 30, b""
            while time.time() < deadline and f"@deskos ok {key}".encode() not in seen:
                port.write(line)          # repeated in case the display was still starting up
                end = time.time() + 2
                while time.time() < end:
                    seen = (seen + port.read(4096))[-4096:]
            if f"@deskos ok {key}".encode() not in seen:
                sys.exit(f"The display did not confirm '{key}'. Is it running tinyDeskOS 0.4.9 or newer?")
            print(f"  stored {key}")
    finally:
        port.close()


def cmd_calendar():
    import urllib.request
    print("Connect your calendar with its private link (read-only).")
    print("Google Calendar: Settings > your calendar > 'Secret address in iCal format' > copy.")
    link = getpass.getpass("  Paste the link (hidden): ").strip()
    if not (link.startswith("https://") and ".ics" in link and " " not in link and len(link) < 380):
        sys.exit("That does not look like a calendar link (it should start with https:// and end in .ics).")
    email = input("  Your email on that calendar (to hide meetings you declined; Enter to skip): ").strip()
    try:
        text = urllib.request.urlopen(urllib.request.Request(link, headers={"User-Agent": "desk-dashboard/1.0"}), timeout=30).read()
    except Exception as e:
        code = getattr(e, "code", None)
        kind = "secret" if "/private-" in link else "public" if "/public/" in link else "unrecognised"
        print(f"The link could not be opened ({'HTTP ' + str(code) if code else type(e).__name__}); it looks like a {kind} address.")
        if kind == "public":
            print("That is the PUBLIC address, which only works for calendars shared with everyone.")
            print("Copy the one below it instead: 'Secret address in iCal format' (click the eye or copy icon).")
        elif code in (403, 404):
            print("Google refused it. Copy the secret address again in full, or your Workspace admin may have")
            print("switched secret addresses off (then the field is missing or empty in Calendar settings).")
        sys.exit(1)
    if b"BEGIN:VCALENDAR" not in text:
        sys.exit("The link opened, but it is not a calendar.")
    print(f"  The link works: {text.count(b'BEGIN:VEVENT')} entries, {len(text) // 1024} KB.")
    if len(text) > 5 * 1024 * 1024:
        sys.exit("This calendar is larger than the display can read (5 MB).")
    print("Sending the link to the display over USB...")
    _send_to_display({"cal_url": link, "cal_me": email or "-"}, raw=True)
    print("Done. The display shows your calendar within about a minute, then refreshes every 10 minutes.")
    print("To disconnect later: in Google Calendar, 'Reset' the secret address.")


def _calendar_link(ask):
    """Asks for one calendar link and checks that it opens. Returns the link, or '' when skipped."""
    import urllib.request
    link = getpass.getpass(ask).strip()
    if not link:
        return ""
    if link == "-":
        return "-"
    if link.startswith("webcal://"):
        link = "https://" + link[9:]
    if not (link.startswith("https://") and " " not in link and len(link) < 380):
        sys.exit("That does not look like a calendar link (it should start with https:// or webcal://).")
    try:
        text = urllib.request.urlopen(urllib.request.Request(link, headers={"User-Agent": "desk-dashboard/1.0"}), timeout=30).read()
    except Exception as e:
        code = getattr(e, "code", None)
        sys.exit(f"The link could not be opened ({'HTTP ' + str(code) if code else type(e).__name__}).")
    if b"BEGIN:VCALENDAR" not in text:
        sys.exit("The link opened, but it is not a calendar.")
    import re
    name = re.search(rb"^X-WR-CALNAME[^:\r\n]*:[ ]*([^\r\n]+)", text, re.M)
    shown = name.group(1).decode("utf-8", "replace").strip()[:11] if name else "no name in the calendar, a standard name is used"
    print(f"    The link works: {text.count(b'BEGIN:VEVENT')} entries, {len(text) // 1024} KB. Shown as: {shown}")
    if len(text) > 3 * 1024 * 1024:
        sys.exit("This calendar is larger than the display can read (3 MB).")
    return link


def cmd_personal_calendar():
    print("Connect your personal calendars with their private links (read-only, shown only in the personal view).")
    print("The display shows up to four calendars together, like the phone does, each in its own colour")
    print("and under the name the calendar has on your phone.")
    print("iPhone: Calendar > Calendars > (i) next to the calendar > Public Calendar on > Share Link.")
    print("Google Calendar: Settings > that calendar > 'Secret address in iCal format'.")
    print("For each: paste the link, press Enter to leave it as it is, or type - to remove it.")
    asks = ["Your own calendar (blue)", "Family calendar (orange)", "Third calendar (violet)", "Fourth calendar (green)"]
    send = {}
    for i, ask in enumerate(asks):
        link = _calendar_link(f"  {ask} link (hidden): ")
        if link:
            send[f"cal{i + 2}_url"] = link
    if not send:
        sys.exit("No link given; nothing changed.")
    print("Sending to the display over USB...")
    _send_to_display(send, raw=True)
    print("Done. The personal view shows the entries within about a minute, then refreshes every 15 minutes.")


def cmd_hubspot():
    import json, urllib.request
    print("Connect HubSpot with a read-only key (the display reads deals, nothing else).")
    print("HubSpot: Settings > Integrations > Service Keys > Create service key,")
    print("tick only the scope crm.objects.deals.read, create it and copy the key.")
    token = getpass.getpass("  Paste the key (hidden): ").strip()
    if not (20 <= len(token) < 150) or " " in token:
        sys.exit("That does not look like a HubSpot key.")
    pv = ROOT / "tools" / "preview"
    run(["make", "-s", "-j8", "-C", str(pv)])
    bodies = subprocess.run([str(pv / "build" / "preview"), ".", "hs"], capture_output=True, text=True).stdout
    cache = ROOT / "previews" / ".cache"
    cache.mkdir(parents=True, exist_ok=True)
    for line in bodies.splitlines():
        name, body = line.split(" ", 1)
        req = urllib.request.Request("https://api.hubapi.com/crm/v3/objects/deals/search", data=body.encode(), method="POST",
                                     headers={"Authorization": "Bearer " + token, "Content-Type": "application/json", "User-Agent": "desk-dashboard/1.0"})
        try:
            reply = urllib.request.urlopen(req, timeout=30).read()
        except Exception as e:
            code = getattr(e, "code", None)
            print(f"HubSpot refused the key ({'HTTP ' + str(code) if code else type(e).__name__}).")
            if code == 401:
                print("The key was not accepted: copy it again in full.")
            elif code == 403:
                print("The key works but may not read deals: add the scope crm.objects.deals.read to it.")
            sys.exit(1)
        (cache / f"{name}.json").write_bytes(reply)      # deal data for `deskos preview`; the key is not saved on this Mac
        if name.startswith("hs_"):
            print(f"  pipeline {int(name[3:]) + 1}: {json.loads(reply).get('total', 0)} deals in the stages shown")
    print("Sending the key to the display over USB...")
    _send_to_display({"hs_token": token}, raw=True)
    print("Done. The display shows your pipelines within about a minute, then refreshes every 10 minutes.")
    print("To disconnect later: delete the service key in HubSpot.")


def _slack(method, token, body):
    import json, urllib.request
    req = urllib.request.Request("https://slack.com/api/" + method, data=json.dumps(body).encode(), method="POST",
                                 headers={"Authorization": "Bearer " + token, "Content-Type": "application/json; charset=utf-8",
                                          "User-Agent": "desk-dashboard/1.0"})
    raw = urllib.request.urlopen(req, timeout=40).read()
    return json.loads(raw), raw


def _slack_tick_test(token):
    """Ticks one item of a throwaway canvas and checks that nothing else changed. Returns (ok, why)."""
    import re
    md = ("# P1\n\n- [ ] Desk test alpha item [source](https://example.com) `note one`\n"
          "- [ ] Desk test bravo item `note two`\n- [ ] Desk test charlie item\n")
    made, _ = _slack("canvases.create", token, {"title": "tinyDeskOS tick test (safe to delete)", "document_content": {"type": "markdown", "markdown": md}})
    if not made.get("ok"):
        return False, f"Slack did not create the test canvas ({made.get('error')})"
    cid = made["canvas_id"]
    try:
        ids = []
        for word in ("Desk test bravo item", "Desk test alpha item"):
            found, _ = _slack("canvases.sections.lookup", token, {"canvas_id": cid, "criteria": {"contains_text": word}})
            sec = found.get("sections") or []
            if not found.get("ok") or len(sec) != 1:
                return False, f"Slack named {len(sec)} places for one item instead of exactly one"
            ids.append(sec[0]["id"])
        if ids[0] == ids[1]:
            return False, "Slack only addresses the whole list, not one item"
        done, _ = _slack("canvases.edit", token, {"canvas_id": cid, "changes": [{"operation": "replace", "section_id": ids[0],
                         "document_content": {"type": "markdown", "markdown": "- [x] Desk test bravo item `note two`\n"}}]})
        if not done.get("ok"):
            return False, f"Slack refused the tick ({done.get('error')})"
        back, _ = _slack("canvases.getContent", token, {"canvas_id": cid})
        lines = [l for l in (back.get("content") or "").split("\n") if re.match(r"\s*[*-] \[[ xX]\] ", l)]
        ticked = [l for l in lines if re.match(r"\s*[*-] \[[xX]\]", l)]
        alpha = [l for l in lines if "alpha" in l]
        if len(lines) != 3 or len(ticked) != 1 or "bravo" not in ticked[0] or "note two" not in ticked[0]:
            return False, "after the tick the list did not look as expected"
        if len(alpha) != 1 or "example.com" not in alpha[0] or "note one" not in alpha[0] or not [l for l in lines if "charlie" in l]:
            return False, "the tick changed a neighbouring item"
        return True, ""
    finally:
        _slack("canvases.delete", token, {"canvas_id": cid})


def cmd_slack():
    import re
    print("Connect the Slack canvas that holds your tasks (lists under the headings P1 to P4).")
    print("Slack: api.slack.com/apps > Create New App > From scratch > OAuth & Permissions >")
    print("User Token Scopes: add canvases:read (and canvases:write if the display may tick tasks) >")
    print("Install to Workspace > copy the 'User OAuth Token' (starts with xoxp-).")
    token = getpass.getpass("  Paste the token (hidden): ").strip()
    if not token.startswith("xox") or not (30 <= len(token) < 150) or " " in token:
        sys.exit("That does not look like a Slack token.")
    link = input("  Link to the canvas (Share > Copy link): ").strip()
    m = re.search(r"\b(F[A-Z0-9]{8,})\b", link)
    if not m:
        sys.exit("No canvas id found in that link (it should contain something like F0C012YBA6B).")
    cid = m.group(1)
    try:
        got, raw = _slack("canvases.getContent", token, {"canvas_id": cid})
    except Exception as e:
        sys.exit(f"Slack could not be reached ({type(e).__name__}).")
    if not got.get("ok"):
        err = got.get("error")
        print(f"Slack refused ({err}).")
        if err == "missing_scope":
            print("The token lacks canvases:read: add it under User Token Scopes and reinstall the app.")
        elif err == "canvas_not_found":
            print("The token's owner cannot see that canvas, or the link is wrong.")
        sys.exit(1)
    sec, n = 0, [0, 0, 0, 0, 0]
    for line in got["content"].split("\n"):
        h = re.match(r"# +(?:P([1234])\b)?", line)
        if h:
            sec = int(h.group(1) or 0)
        elif sec and re.match(r"[*-] \[ \] ", line):
            n[sec] += 1
    print(f"  The canvas opens: {n[1]} open tasks in P1, {n[2]} in P2, {n[3]} in P3, {n[4]} in P4.")
    cache = ROOT / "previews" / ".cache"
    cache.mkdir(parents=True, exist_ok=True)
    (cache / "tasks_0.json").write_bytes(raw)         # task text for `deskos preview`; the token is not saved on this Mac
    write = "0"
    if input("  May the display tick tasks in this canvas? (y/N): ").strip().lower() == "y":
        print("  Testing a tick on a throwaway canvas first (it is deleted again)...")
        try:
            ok, why = _slack_tick_test(token)
        except Exception as e:
            ok, why = False, f"the test did not finish ({type(e).__name__})"
        if ok:
            write = "1"
            print("  The test passed: one item was ticked and nothing else changed.")
        else:
            print(f"  The test failed: {why}.")
            print("  Ticks will stay on the display only; your canvas is not written to.")
    print("Sending the token to the display over USB...")
    _send_to_display({"tk_token": token, "tk_canvas": cid, "tk_write": write}, raw=True)
    print("Done. The display shows your tasks within about a minute, then refreshes every 5 minutes.")
    print("To disconnect later: api.slack.com/apps > your app > OAuth & Permissions > Revoke.")


def cmd_google():
    print("Connect Google Calendar (read-only).")
    print("You need the client ID and client secret of your own Google sign-in app (type: Desktop app).")
    client_id = input("  Client ID: ").strip()
    client_secret = getpass.getpass("  Client secret (hidden): ").strip()
    if not client_id or not client_secret:
        sys.exit("Both are needed.")
    refresh = _google_sign_in(client_id, client_secret)
    print("Signed in. Sending the key to the display over USB...")
    _send_to_display({"g_cid": client_id, "g_secret": client_secret, "g_refresh": refresh})
    print("Done. The display shows your calendar within about a minute.")
    print("To disconnect later: myaccount.google.com/permissions, remove the app.")


def cmd_monitor():
    idf("-p", find_port(), "monitor")


def cmd_restore():
    backup = BACKUP
    if not backup.exists():
        sys.exit("There is no factory backup in backup/, so there is nothing to put back.")
    if input("Put the factory firmware back? This removes tinyDeskOS. [y/N] ").lower() != "y":
        return
    esptool("write-flash", "0x0", str(backup))


def main():
    cmds = {"install": cmd_install, "flash": cmd_flash, "usb-update": cmd_usb_update, "settings": cmd_settings, "build": cmd_build,
            "deploy": cmd_deploy, "look": cmd_look, "config": cmd_config, "doctor": cmd_doctor, "toolchain": cmd_toolchain,
            "backup": cmd_backup, "key": cmd_key, "wifi-chip": cmd_wifi_chip, "report": cmd_report, "google": cmd_google, "calendar": cmd_calendar, "hubspot": cmd_hubspot, "slack": cmd_slack, "personal-calendar": cmd_personal_calendar, "preview": cmd_preview, "monitor": cmd_monitor, "log": cmd_log, "status": cmd_status, "focus-export": cmd_focus_export, "restore": cmd_restore}
    if len(sys.argv) < 2 or sys.argv[1] not in cmds:
        print(__doc__)
        sys.exit(1)
    cmds[sys.argv[1]]()


if __name__ == "__main__":
    main()
