#!/usr/bin/env python3
"""Builds the reTerminal Sticky's firmware into dist/, ready for ESP Launchpad to flash from the browser.

    python3 .agents/skills/launchpad-dist/scripts/make_dist.py --log-dir <scratchpad>   # build and package
    python3 .agents/skills/launchpad-dist/scripts/make_dist.py --check                  # dist/ against its manifest
    python3 .agents/skills/launchpad-dist/scripts/make_dist.py --test                   # the script's own cases
    python3 .agents/skills/launchpad-dist/scripts/make_dist.py --base-url https://…/dist/
    python3 .agents/skills/launchpad-dist/scripts/make_dist.py --seeed ../reterminal-sticky-playground-registry

One board, one image: the reTerminal Sticky, V1.0 (SSD1677) and V2.0 (SSD2677) alike. It builds with `idf.py build`
in build/ (ESP-IDF 6.1.1 activated, through the build-run-test skill's quiet.py), refuses an sdkconfig that reads
otherwise than sdkconfig.defaults on any option the defaults set, a flash-encryption or secure-boot build, an
encrypted part, a Wi-Fi name or password in a Kconfig value and a private key in a part, reads build/flasher_args.json
for the parts and their offsets (never hard-coded) and copies them to dist/sticky/ under stable names: bootloader.bin,
partition-table.bin, agent-jam.bin. It never writes a merged image, and refuses a part that
would land on the nvs partition (partitions.csv): NVS at 0x9000 holds the Wi-Fi network and password, the bridge's
pairing, the device's TLS identity and its settings (APP_ARCHITECTURE §9).

It writes, all under dist/:
  sticky.toml           ESP Launchpad's minimal-flasher config: the parts as raw URLs at their offsets, chip esp32s3
  sticky/launchpad.md   the text Launchpad shows beside the flash (`readme.text`)
  manifest.json         the version, commit, ESP-IDF, each part's offset, size and SHA-256, the Launchpad link
  README.md             the two options — the one-click Launchpad link, the manual DIY page — and the files
and rewrites the repo's README.md between its launchpad-dist marks with the same section, its links relative.

The URLs are `<base>/…`, the base `https://raw.githubusercontent.com/<owner>/<repo>/<ref>/dist/` from the git remote
`origin` and --ref (default main), or --base-url. A dist matches a commit: it refuses uncommitted changes to what the
firmware is built from (FIRMWARE below) unless --allow-dirty, which marks the version `-dirty`; docs, the kit and dist/
itself do not change the image and do not count. --check builds nothing: every part present with the manifest's size
and hash, the TOML parsed with tomllib and matching the manifest, both READMEs as the manifest writes them, the
offsets matching build/flasher_args.json when it exists, no firmware change committed since the dist's commit, and
each part's content scanned again (not over NVS, no private key). With no dist/ at all it passes, the README's marks
present: no release is packaged yet. The build is checked and staged before dist/ is touched, so a refusal leaves
dist/ as it was.

--seeed <clone> builds nothing: it takes the release in dist/, once --check passes, to a clone of Seeed's Sticky
Playground registry as a new version of the entry firmwares/agent-jam (APP_ARCHITECTURE §10): the three parts into
firmware/<PROJECT_VER>/, Seeed's manifest.json beside them (decimal offsets, each part's size and SHA-256, the flash
settings, the erase prompt on a new install), and the version first in firmware.json's flash.versions. A version is
published once, so it refuses one the entry already has: raise PROJECT_VER in CMakeLists.txt and package again. It
refuses a -dirty release and an entry with no firmware.json; the entry itself, its README and its test record are
written by hand.
"""

from __future__ import annotations

import argparse
import contextlib
import csv
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from datetime import date
from pathlib import Path

if sys.version_info < (3, 11):  # tomllib; ESP-IDF 6.1.1's Python has it
    IDF_PYTHON = Path.home() / ".espressif/tools/python/v6.1.1/venv/bin/python"
    if IDF_PYTHON.is_file() and not os.environ.get("MAKE_DIST_REEXEC"):
        os.environ["MAKE_DIST_REEXEC"] = "1"
        os.execv(str(IDF_PYTHON), [str(IDF_PYTHON), __file__, *sys.argv[1:]])
    sys.exit("make_dist: needs Python 3.11 or later (tomllib)")
import tomllib  # noqa: E402

REPO = Path(__file__).resolve().parents[4]
DIST = REPO / "dist"
BUILD = REPO / "build"
QUIET = REPO / ".agents/skills/build-run-test/scripts/quiet.py"
ACTIVATE = Path.home() / ".espressif/tools/activate_idf_v6.1.1.sh"
# idf.py is a shell function once ESP-IDF is activated, so its script is run directly (project.py's build check).
BUILD_CMD = ["bash", "-c", f'. "{ACTIVATE}" >/dev/null 2>&1 && python "$IDF_PATH/tools/idf.py" build']
# What the image is built from: a change here and the dist no longer matches its commit.
FIRMWARE = ["components", "main", "CMakeLists.txt", "sdkconfig.defaults", "partitions.csv", "dependencies.lock"]
BOARD = "sticky"  # dist/sticky/ and dist/sticky.toml
APP_FILE = "agent_jam_sticky.bin"  # the project's name in CMakeLists.txt, as flasher_args.json names the app
# flasher_args.json's role → the stable name in dist/sticky/.
PART_NAMES = {"bootloader": "bootloader.bin", "partition-table": "partition-table.bin", "app": "agent-jam.bin"}
LAUNCHPAD_TEXT = "launchpad.md"  # what Launchpad shows beside the flash (`readme.text`)
# Launchpad's minimal flasher: the TOML named by ?flashConfigURL= (github.com/espressif/esp-launchpad).
LAUNCHPAD = "https://espressif.github.io/esp-launchpad/minimal-launchpad/?flashConfigURL="
LAUNCHPAD_HOME = "https://espressif.github.io/esp-launchpad/"
# Espressif's web flasher: it asks the browser for any serial port, the CH343P among them. Launchpad's picker
# lists only the USB chips it names, and not the CH343P (1a86:55d3).
ESPTOOL_JS = "https://espressif.github.io/esptool-js/"
BRIDGE = "[alxv2016/alxvlabs-agent-bridge](https://github.com/alxv2016/alxvlabs-agent-bridge)"
PRODUCT = "Agent Jam for Claude Code"
TITLE = "reTerminal Sticky"
SECURE = re.compile(r"^CONFIG_SECURE_(FLASH_ENC_ENABLED|BOOT)=y$", re.M)  # an eFuse burned for good on first boot
KCONFIG_CREDENTIAL = re.compile(r'^CONFIG_\w*(SSID|PASSWORD|PASSPHRASE|PSK)="(.+)"$', re.M)
# A PEM private key block: the marker, then its base64 body. mbedTLS keeps the bare markers as string constants for
# its PEM parser, so a marker alone is no key.
KEY_BLOCK = re.compile(rb"PRIVATE KEY-----\r?\n[A-Za-z0-9+/=\r\n]{64,}")
CONSOLE_BAUD = 115200  # UART0 through the CH343P (STICKY_HARDWARE_SPECS §2)
# What NVS keeps (STICKY_AGENT_DECK §11.2, §12), in the words every text below uses.
KEPT = ("its Wi-Fi network and password, the bridge's pairing and its settings (Sound, Invert screen, Auto sleep, "
        "the time zone)")
PORT = "the WCH one, `cu.wchusbserial…` on a Mac"
DRIVER = "Its USB-C goes through a WCH CH343P USB-serial chip; if no port appears, install WCH's CH34x driver."

# The repo's README.md carries its section between these marks — Markdown comments, drawn by no renderer — written
# from the manifest and checked by --check.
SEEED_ID = "agent-jam"  # the entry's folder and id in Seeed's Sticky Playground registry (APP_ARCHITECTURE §10)
SEEED_BAUD = 460800  # the baud Seeed's manifests pass the browser flasher
SEEED_CHANNEL = "experimental"  # a new version's channel; the person moves it to beta or stable in the PR
BEGIN = "[//]: # (launchpad-dist: written by make_dist.py from dist/manifest.json, not edited by hand, to the end mark)"
END = "[//]: # (launchpad-dist: end)"


def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=REPO, capture_output=True, text=True, check=True).stdout.strip()


def default_base(ref: str) -> str:
    try:
        url = git("remote", "get-url", "origin")
    except subprocess.CalledProcessError:
        sys.exit("make_dist: no git remote `origin` to name the base URL — pass --base-url")
    m = re.search(r"github\.com[:/]([^/]+)/([^/]+?)(?:\.git)?/?$", url)
    if not m:
        sys.exit(f"make_dist: origin ({url}) is not a GitHub repo — pass --base-url")
    return f"https://raw.githubusercontent.com/{m[1]}/{m[2]}/{ref}/dist/"


def repo_page(base: str) -> str | None:
    """The GitHub page of dist/README.md for a raw.githubusercontent.com base, for Launchpad's text."""
    m = re.match(r"https://raw\.githubusercontent\.com/([^/]+)/([^/]+)/(.+?)/dist/$", base)
    return f"https://github.com/{m[1]}/{m[2]}/blob/{m[3]}/dist/README.md" if m else None


def firmware_dirty() -> list[str]:
    return git("status", "--porcelain", "--", *FIRMWARE).splitlines()


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def nvs_range(text: str | None = None) -> tuple[int, int]:
    """The nvs partition's [start, end) from partitions.csv."""
    text = (REPO / "partitions.csv").read_text() if text is None else text
    rows = csv.reader(line for line in text.splitlines() if line.strip() and not line.lstrip().startswith("#"))
    for row in rows:
        cells = [c.strip() for c in row]
        if len(cells) >= 5 and cells[2] == "nvs":
            return int(cells[3], 0), int(cells[3], 0) + int(cells[4], 0)
    sys.exit("make_dist: no nvs partition in partitions.csv — read APP_ARCHITECTURE §9 before packaging")


def refuse(why: str) -> None:
    sys.exit(f"make_dist: {why} — nothing written; dist/ left as it was")


def part_problem(role: str, offset: str, data: bytes, nvs: tuple[int, int] | None = None) -> str | None:
    """What makes a part unfit to publish, read from its bytes: over NVS, or a private key."""
    lo, hi = nvs or nvs_range()
    start = int(offset, 16)
    if start < hi and start + len(data) > lo:
        return f"the {role} at {offset} would cover the nvs partition, which holds the Wi-Fi password"
    if KEY_BLOCK.search(data):
        return f"the {role} carries a private key"
    return None


def config_problem(name: str, text: str) -> str | None:
    """What makes a config unfit to ship: eFuse-burning security, or a credential in a Kconfig value."""
    if SECURE.search(text):
        return f"{name} turns on flash encryption or secure boot, which burns eFuses on first boot"
    hit = KCONFIG_CREDENTIAL.search(text)
    if hit:  # the value is never printed
        return (f"{name} sets a Wi-Fi name or password in a Kconfig value ({hit[0].split('=')[0]}) — a secret "
                "would ship in the image (secrets-handling)")
    return None


def kconfig_values(text: str) -> dict[str, str]:
    """Each option a config sets, `# CONFIG_X is not set` read as `n`, as Kconfig writes it."""
    values = {}
    for line in text.splitlines():
        line = line.strip()
        m = re.match(r"^(CONFIG_\w+)=(.*)$", line) or re.match(r"^# (CONFIG_\w+) is not set$", line)
        if m:
            values[m[1]] = m[2] if m.lastindex == 2 else "n"
    return values


def sdkconfig_drift(defaults: str, sdkconfig: str | None) -> str | None:
    """The first option sdkconfig.defaults sets that the build's sdkconfig reads otherwise: the image is built from
    the untracked sdkconfig, so a local menuconfig change would ship under a commit that does not hold it."""
    if sdkconfig is None:
        return "no sdkconfig after the build"
    built = kconfig_values(sdkconfig)
    for name, value in kconfig_values(defaults).items():
        if built.get(name) != value:
            return (f"sdkconfig sets {name}={built.get(name, '(unset)')} where sdkconfig.defaults sets {value} — a "
                    "local menuconfig change would ship; delete sdkconfig, or put the change in sdkconfig.defaults")
    return None


def check_shipping(root: Path = REPO) -> None:
    """The config the image was built from: no eFuse-burning security, no credential, and the committed defaults."""
    texts = {name: (root / name).read_text(errors="replace") if (root / name).is_file() else None
             for name in ("sdkconfig", "sdkconfig.defaults")}
    for name, text in texts.items():
        problem = config_problem(name, text) if text is not None else None
        if problem:
            refuse(problem)
    problem = sdkconfig_drift(texts["sdkconfig.defaults"] or "", texts["sdkconfig"])
    if problem:
        refuse(problem)


def flasher_parts(args: dict | None = None) -> tuple[list[dict], dict, str]:
    """[{role, file, offset}] from build/flasher_args.json (or `args`, its parsed text), its flash settings, and the
    chip. One merged image at 0x0 is refused here: it would be a bootloader with no partition table or app."""
    if args is None:
        path = BUILD / "flasher_args.json"
        if not path.is_file():
            refuse("no build/flasher_args.json — build first")
        args = json.loads(path.read_text())
    roles = {args[r]["offset"].lower(): r for r in PART_NAMES if r in args}
    parts = []
    for offset, file in args["flash_files"].items():
        role = roles.get(offset.lower())
        if role is None:
            refuse(f"flasher_args.json writes {file} at {offset}, a part this script has no name for")
        if str(args[role].get("encrypted", "false")).lower() != "false":
            refuse(f"flasher_args.json marks the {role} encrypted")
        parts.append({"role": role, "file": file, "offset": offset})
    missing = set(PART_NAMES) - {p["role"] for p in parts}
    if missing:
        refuse(f"flasher_args.json writes no {', '.join(sorted(missing))}")
    app = next(p["file"] for p in parts if p["role"] == "app")
    if Path(app).name != APP_FILE:
        refuse(f"flasher_args.json's app is {app}, not {APP_FILE} — set APP_FILE in this script to the project's name")
    return parts, args.get("flash_settings", {}), args.get("extra_esptool_args", {}).get("chip", "")


def check_chip(chip: str, target: str) -> None:
    if chip != target:
        refuse(f"flasher_args.json's chip {chip!r} is not the build's target {target!r}")


def version_of(describe: str, dirty: list[str]) -> str:
    """The dist's version: `git describe`, marked `-dirty` when firmware files are uncommitted."""
    return describe + ("-dirty" if dirty else "")


def dirty_refusal(dirty: list[str], allow: bool) -> str | None:
    if dirty and not allow:
        return "uncommitted changes to what the firmware is built from — commit them, or --allow-dirty:\n" + \
            "\n".join(f"  {line}" for line in dirty[:12])
    return None


def idf_version() -> tuple[str, str, str]:
    """ESP-IDF's version, the target and the app's embedded version, from the build's project description."""
    desc = json.loads((BUILD / "project_description.json").read_text())
    return desc.get("git_revision", "?"), desc.get("target", "?"), desc.get("project_version", "?")


def toml_text(info: dict, base: str) -> str:
    chip = info["chip"]
    parts = ",\n".join(f'    "{p["url"]}"' for p in info["parts"])
    addresses = ", ".join(f'"{p["offset"]}"' for p in info["parts"])
    return f"""# ESP Launchpad's minimal flasher for {PRODUCT} on the {TITLE}, written by
# .agents/skills/launchpad-dist/scripts/make_dist.py — never edited by hand.
#   {info['launchpad']}
# Version {info['version']} (commit {info['commit'][:12]}), ESP-IDF {info['idf']}, chip {chip}.
#
# Three parts at the offsets build/flasher_args.json gives, never one merged image. Launchpad's one-click flasher
# erases the whole flash before it writes, so this link is a fresh install: the {TITLE}'s NVS at 0x9000 is wiped —
# its Wi-Fi network and password, the bridge's pairing and its settings. Writing the same three parts by hand on
# Launchpad's DIY page erases nothing, and NVS stays (dist/README.md; APP_ARCHITECTURE §9).

esp_toml_version = 1.0
supported_apps = ["{info['app_name']}"]
multipart = true
# Launchpad lowercases this and reads image.<chip>.parts and .addresses.
chip = "{chip}"

["{info['app_name']}"]
readme.text = "{base}{BOARD}/{LAUNCHPAD_TEXT}"
console_baudrate = {CONSOLE_BAUD}
image.{chip}.parts = [
{parts}
]
image.{chip}.addresses = [{addresses}]
"""


def launchpad_text(info: dict, base: str) -> str:
    """dist/sticky/launchpad.md, the text Launchpad shows beside the flash; Markdown, so its paragraphs are one line
    each and the sheet wraps them."""
    page = repo_page(base)
    steps = f"[the steps]({page})" if page else "the steps are in dist/README.md"
    return "\n\n".join([
        f"# {PRODUCT}",
        f"{PRODUCT}, by ALXV Labs, on Seeed Studio's {TITLE} (V1.0 or V2.0, one image): your Claude Code sessions "
        "and sub-agents, your plan's usage, and Claude's permission requests and questions to answer on the e-paper "
        "screen — over the USB-C cable, or over Wi-Fi once paired — with Claude's mascot and its 8-bit sounds. It "
        f"needs the agent bridge, a Claude Code plugin, on your Mac: {BRIDGE}.",
        f"Use Chrome or Edge on a computer: the page talks to the {TITLE} over Web Serial. Click Connect, pick the "
        f"{TITLE}'s port, {PORT}, and wait for it to restart into Agent Jam. {DRIVER}",
        f"This one-click flash erases the whole {TITLE} first: {KEPT} go, so set up Wi-Fi and pair with the bridge "
        "again after. To update and keep them, write the three files on Launchpad's DIY page, which erases nothing: "
        f"{steps}.",
        f"Version {info['version']}, ESP-IDF {info['idf']}.",
    ]) + "\n"


def files_table(info: dict, prefix: str) -> list[str]:
    """The three parts: the address, the file linked relative to the page (`prefix` + its name), its raw URL — a
    click downloads it — and its size; the same rows in both READMEs."""
    lines = ["| Flash Address | File | Download | Size |", "| --- | --- | --- | --- |"]
    for p in info["parts"]:
        path = f"{prefix}{p['name']}"
        lines.append(f"| `{p['offset']}` | [{path}]({path}) | [raw]({p['url']}) | {p['size']:,} B |")
    return lines


def readme_text(info: dict) -> str:
    """dist/README.md: the notes, the steps with esptool-js and the files."""
    return "\n".join([
        f"# {PRODUCT} firmware",
        "",
        f"Ready-to-flash firmware for {PRODUCT}, by ALXV Labs, on the {TITLE} (V1.0 and V2.0, one image), flashed",
        f"from the browser with Espressif's [esptool-js]({ESPTOOL_JS}). Written by",
        "`.agents/skills/launchpad-dist/scripts/make_dist.py` from a commit — never edited by hand. Once flashed, the",
        f"{TITLE} needs the agent bridge on your Mac: {BRIDGE}.",
        "",
        f"- **Chrome or Edge** on a desktop computer: esptool-js talks to the {TITLE} over Web Serial, which Safari",
        "  and Firefox lack.",
        f"- **The {TITLE}'s USB port is a WCH CH343P** (`1a86:55d3`), \"USB Single Serial\" in the browser and",
        "  `/dev/cu.wchusbserial…` on a Mac. If no port appears, install WCH's CH34x driver; a charge-only USB-C cable",
        "  shows no port either.",
        f"- **An update keeps the settings.** The {TITLE} keeps them in NVS at `0x9000`: its Wi-Fi network and",
        "  password, the bridge's pairing and its settings (Sound, Invert screen, Auto sleep, the time zone). The three",
        "  files erase nothing, so they stay — the reason the firmware is three files, not one merged image.",
        "- The version and each file's SHA-256: [manifest.json](manifest.json).",
        "",
        "## Flash with esptool-js",
        "",
        "1. Download the three files below (the Download link saves the file; the file's own page on GitHub has a",
        "   download button too), or take them from a local `dist/`.",
        f"2. Open [esptool-js]({ESPTOOL_JS}) in Chrome or Edge, and plug the {TITLE} in.",
        f"3. Click **Connect** and pick the {TITLE}'s port: \"USB Single Serial\", {PORT}.",
        "4. In the file table, set the first row's Flash Address to `0x0` and choose `bootloader.bin`. Click",
        "   **Add File**, set `0x8000` and choose `partition-table.bin`; **Add File** again, set `0x10000` and choose",
        "   `agent-jam.bin`. A new row starts at `0x1000`, the original ESP32's bootloader address: change each. The",
        "   app goes at **`0x10000`**, four zeros after the 1; at `0x1000` it overwrites the bootloader, the partition",
        f"   table and the settings, and the {TITLE} will not start until it is erased and flashed again.",
        "5. Leave **Flash Mode**, **Flash Frequency** and **Flash Size** at **keep**: the files already carry the",
        "   build's own settings. Leave **Erase all** unticked, and click **Program**. Wait for it to finish.",
        "6. The log ends at \"Hard resetting via RTS pin...\" and stays there. Click **Disconnect**, then unplug the",
        f"   {TITLE} and plug it back in, or press the reset pinhole on its bottom edge",
        f"   ([where it is](../docs/images/sticky_appearance.png)). The {TITLE} restarts into Agent Jam.",
        "",
        "**Erase Flash**, or **Erase all** ticked, wipes the Wi-Fi network, the pairing and the settings. Use it only",
        f"for a {TITLE} that does not boot after Program, then Program again; set up Wi-Fi and pair with the bridge",
        "after.",
        "",
        "## The files",
        "",
        "The addresses are the build's own (`flasher_args.json`).",
        "",
        f"{TITLE}, version `{info['version']}`, ESP-IDF {info['idf']}:",
        "",
        *files_table(info, f"{BOARD}/"),
        "",
        "## ESP Launchpad",
        "",
        f"[ESP Launchpad]({LAUNCHPAD_HOME})'s port picker lists only the USB chips Espressif names, and the CH343P is",
        f"not one of them: with the {TITLE} plugged in it says \"No compatible devices found\", on its one-click page",
        f"and its DIY page alike. [{info['toml']}]({info['toml']}) is kept for the day it lists `1a86:55d3`.",
        "",
        "## From a clone",
        "",
        "With the repo and ESP-IDF 6.1.1, `idf.py build` then `python tests/bench/flash.py` writes the same three",
        "parts with nothing erased, keeping the settings (the repo's README).",
        "",
    ])


def root_block(info: dict) -> str:
    """The README's section: the files to flash with esptool-js, the steps in dist/README.md. Its lines are the
    README's own, wrapped as the README wraps them."""
    return "\n".join([
        BEGIN,
        "",
        "Chrome or Edge on a desktop computer. Versions and checksums: [dist/manifest.json](dist/manifest.json).",
        "",
        f"Open [esptool-js]({ESPTOOL_JS}), click **Connect** and pick \"USB Single Serial\". Add these three files at",
        "their addresses, the first row changed from `0x1000` to `0x0`. Leave Flash Mode, Frequency and Size at",
        "**keep** and **Erase all** unticked, and click",
        f"**Program**. Nothing is erased, so the {TITLE} keeps its Wi-Fi, its pairing and its settings. The app goes",
        "at **`0x10000`**, never `0x1000`. When the log stops at \"Hard resetting via RTS pin...\", click",
        f"**Disconnect** and unplug and replug the {TITLE} to start it —",
        "[the steps](dist/README.md#flash-with-esptool-js).",
        "",
        *files_table(info, f"dist/{BOARD}/"),
        "",
        END,
    ])


def marks_in(text: str) -> bool:
    at, end = text.find(BEGIN), text.find(END)
    return at >= 0 and end > at


def root_readme(info: dict, text: str) -> str | None:
    """README.md with its marked section rewritten, or None when the marks are missing."""
    if not marks_in(text):
        return None
    at, end = text.find(BEGIN), text.find(END)
    return text[:at] + root_block(info) + text[end + len(END):]


def stage(base: str, version: str, commit: str, staging: Path) -> dict:
    """Every check on the build and its parts, then dist/ written under `staging` — the real dist/ untouched, so a
    refusal leaves it as it was."""
    check_shipping()
    parts, flash, chip = flasher_parts()
    idf, target, app_version = idf_version()
    check_chip(chip, target)
    data = {p["role"]: (BUILD / p["file"]).read_bytes() for p in parts}
    nvs = nvs_range()
    for p in parts:
        problem = part_problem(p["role"], p["offset"], data[p["role"]], nvs)
        if problem:
            refuse(f"{p['file']}: {problem}")
    meta = {"version": version, "commit": commit, "app_version": app_version, "idf": idf, "chip": chip,
            "flash": flash}
    return write_dist(staging / "dist", base, meta, [(p["role"], p["offset"], data[p["role"]]) for p in parts])


def write_dist(out: Path, base: str, meta: dict, parts: list[tuple[str, str, bytes]]) -> dict:
    """dist/ written under `out` from the checked parts, (role, offset, bytes) each: the parts, the TOML, the
    Launchpad text, the manifest and dist/README.md. Returns the manifest."""
    (out / BOARD).mkdir(parents=True)
    listed = []
    for role, offset, data in parts:
        name = PART_NAMES[role]
        (out / BOARD / name).write_bytes(data)
        listed.append({"name": name, "role": role, "offset": offset, "size": len(data),
                       "sha256": hashlib.sha256(data).hexdigest(), "url": f"{base}{BOARD}/{name}"})
    info = {"generated_by": str(Path(__file__).resolve().relative_to(REPO)), "base_url": base, "board": BOARD,
            "title": TITLE, "app_name": PRODUCT, **meta, "built": date.today().isoformat(), "toml": f"{BOARD}.toml",
            "launchpad": f"{LAUNCHPAD}{base}{BOARD}.toml", "parts": listed}
    (out / BOARD / LAUNCHPAD_TEXT).write_text(launchpad_text(info, base))
    (out / f"{BOARD}.toml").write_text(toml_text(info, base))
    (out / "manifest.json").write_text(json.dumps(info, indent=2) + "\n")
    (out / "README.md").write_text(readme_text(info))
    return info


def seeed_manifest(info: dict) -> dict:
    """Seeed's flash manifest for dist/'s parts, from dist/manifest.json: offsets in decimal, as their schema asks."""
    flash = info.get("flash", {})
    return {"name": PRODUCT, "version": info["app_version"], "flashSize": flash.get("flash_size", "32MB"),
            "flashMode": flash.get("flash_mode", "dio"), "flashFreq": flash.get("flash_freq", "80m"),
            "baudRate": SEEED_BAUD, "new_install_prompt_erase": True,
            "builds": [{"chipFamily": "ESP32-S3",
                        "parts": [{"path": p["name"], "offset": int(p["offset"], 16), "size": p["size"],
                                   "sha256": p["sha256"]} for p in info["parts"]]}]}


def seeed_add_version(firmware: dict, version: str) -> str | None:
    """The version first in firmware.json's flash.versions; why not, when the entry already has it."""
    versions = firmware.setdefault("flash", {}).setdefault("versions", [])
    if any(v.get("version") == version for v in versions):
        return (f"version {version} is already in the entry: a version is published once — raise PROJECT_VER in "
                "CMakeLists.txt and package again")
    versions.insert(0, {"version": version, "channel": SEEED_CHANNEL,
                        "manifestPath": f"firmware/{version}/manifest.json"})
    return None


def cmd_seeed(registry: Path, dist: Path = DIST, checked=None) -> int:
    """dist/'s release into the registry clone's entry as a new version; refuses before writing anything."""
    if (checked or check)(dist) != 0:
        refuse("dist/ fails its check; package the release again first")
    info = json.loads((dist / "manifest.json").read_text())
    version = info.get("app_version", "")
    if info.get("version", "").endswith("-dirty") or not version:
        refuse("dist/ holds a -dirty release or no app version; package a committed one")
    entry = registry / "firmwares" / SEEED_ID
    if not (entry / "firmware.json").is_file():
        refuse(f"no {entry / 'firmware.json'}: the entry is made once, by hand (APP_ARCHITECTURE §10)")
    out = entry / "firmware" / version
    if out.exists():
        refuse(f"{out} exists: a version is published once — raise PROJECT_VER in CMakeLists.txt and package again")
    firmware = json.loads((entry / "firmware.json").read_text())
    problem = seeed_add_version(firmware, version)
    if problem:
        refuse(problem)
    out.mkdir(parents=True)
    for p in info["parts"]:
        shutil.copyfile(dist / BOARD / p["name"], out / p["name"])
    (out / "manifest.json").write_text(json.dumps(seeed_manifest(info), indent=2) + "\n")
    (entry / "firmware.json").write_text(json.dumps(firmware, indent=2, ensure_ascii=False) + "\n")
    print(f"make_dist --seeed: {PRODUCT} {version} ({info['version']}) → {out}")
    print("next: the README's version, origin, hashes and test record by hand; npm test and npm run validate in the "
          "clone; the device test on both boards; then the PR (APP_ARCHITECTURE §10)")
    return 0


def cmd_build(args: argparse.Namespace) -> int:
    readme = REPO / "README.md"
    if not marks_in(readme.read_text()):
        print("make_dist: README.md has no launchpad-dist marks under its Flash from the browser heading — add them")
        return 1
    dirty = firmware_dirty()
    refusal = dirty_refusal(dirty, args.allow_dirty)
    if refusal:
        print(f"make_dist: {refusal}")
        return 1
    commit = git("rev-parse", "HEAD")
    version = version_of(git("describe", "--tags", "--always"), dirty)
    base = args.base_url or default_base(args.ref)
    if not base.endswith("/"):
        base += "/"
    if not ACTIVATE.is_file():
        print(f"make_dist: no {ACTIVATE} — install ESP-IDF 6.1.1 with eim (the build-run-test skill)")
        return 1
    cmd = [sys.executable, str(QUIET), "--name", "make-dist-build"]
    if args.log_dir:
        cmd += ["--log-dir", str(args.log_dir)]
    print(f"make_dist: building the {TITLE}'s firmware with idf.py build", flush=True)
    if subprocess.run(cmd + ["--", *BUILD_CMD], cwd=REPO).returncode:
        print("make_dist: the build failed — dist/ left as it was")
        return 1
    # Checked and staged before dist/ is touched: a refusal (refuse() exits) leaves dist/ as it was.
    (REPO / ".cache").mkdir(exist_ok=True)
    staging = Path(tempfile.mkdtemp(prefix="make_dist-", dir=REPO / ".cache"))  # beside dist/: a rename, not a copy
    try:
        info = stage(base, version, commit, staging)
        if DIST.exists():
            DIST.rename(staging / "dist.old")
        (staging / "dist").rename(DIST)
    finally:
        shutil.rmtree(staging, ignore_errors=True)
    readme.write_text(root_readme(info, readme.read_text()))
    print(f"make_dist: {TITLE} {info['version']} — "
          + ", ".join(f"{p['name']} {p['size']:,} B at {p['offset']}" for p in info["parts"]))
    print(f"  {info['launchpad']}")
    return check()


def firmware_changed_since(commit: str) -> str | None:
    """The firmware files changed between `commit` and HEAD, one a line; None when the commit is not in this clone."""
    try:
        return git("diff", "--name-only", commit, "HEAD", "--", *FIRMWARE)
    except subprocess.CalledProcessError:
        return None


def check(dist: Path = DIST, readme: Path = REPO / "README.md", build: Path = BUILD,
          changed_since=firmware_changed_since, dirty=firmware_dirty) -> int:
    """dist/ against its manifest; the paths and the two git questions are arguments, so --test runs it on a made-up
    dist with no git state."""
    problems, notes = [], []
    root = readme.read_text()
    manifest_path = dist / "manifest.json"
    if not dist.exists():
        if not marks_in(root):
            print("  FAIL README.md lacks its launchpad-dist marks")
            print("make_dist --check: 1 problem(s)")
            return 1
        print("make_dist --check: OK — no release packaged yet (no dist/)")
        return 0
    if not manifest_path.is_file():
        print("make_dist --check: dist/ has no manifest.json — run make_dist.py, never edit dist/ by hand")
        return 1
    try:
        info = json.loads(manifest_path.read_text())
    except json.JSONDecodeError as e:
        print(f"make_dist --check: dist/manifest.json does not parse: {e}")
        return 1
    keys = ("base_url", "version", "commit", "idf", "chip", "toml", "launchpad", "parts")
    lacking = [k for k in keys if k not in info]
    parts_ok = isinstance(info.get("parts"), list) and all(
        isinstance(p, dict) and {"name", "role", "offset", "size", "sha256", "url"} <= p.keys() for p in info["parts"])
    if lacking or not parts_ok:
        what = f"lacks {', '.join(lacking)}" if lacking else "has parts without name, role, offset, size, sha256 or url"
        print(f"  FAIL dist/manifest.json {what} — it is not make_dist.py's; run make_dist.py, never write dist/ by "
              "hand")
        print("make_dist --check: 1 problem(s)")
        return 1
    base = info["base_url"]
    where = dist / BOARD
    expected = {p["name"] for p in info["parts"]} | {LAUNCHPAD_TEXT}
    present = {p.name for p in where.iterdir()} if where.is_dir() else set()
    problems += [f"{BOARD}/{n} missing" for n in sorted(expected - present)]
    problems += [f"{BOARD}/{n} is not in the manifest" for n in sorted(present - expected)]
    top = {p.name for p in dist.iterdir()} - {BOARD, f"{BOARD}.toml", "manifest.json", "README.md"}
    problems += [f"dist/{n} is not the script's" for n in sorted(top)]
    if (where / LAUNCHPAD_TEXT).is_file() and (where / LAUNCHPAD_TEXT).read_text() != launchpad_text(info, base):
        problems.append(f"{BOARD}/{LAUNCHPAD_TEXT} is not what the manifest writes — run make_dist.py")
    nvs = nvs_range()
    for p in info["parts"]:
        f = where / p["name"]
        if f.is_file() and (f.stat().st_size != p["size"] or sha256(f) != p["sha256"]):
            problems.append(f"{p['name']} differs from the manifest's size or SHA-256")
        problem = part_problem(p["role"], p["offset"], f.read_bytes(), nvs) if f.is_file() else None
        if problem:  # a part swapped and hashed again by hand still fails on its content
            problems.append(f"{p['name']}: {problem}")
        if p["url"] != f"{base}{BOARD}/{p['name']}":
            problems.append(f"{p['name']}'s URL is not under {base}")
    toml_path = dist / info["toml"]
    try:
        conf = tomllib.loads(toml_path.read_text())
    except (OSError, tomllib.TOMLDecodeError) as e:
        problems.append(f"{info['toml']} does not parse: {e}")
        conf = None
    if conf is not None:
        if toml_path.read_text() != toml_text(info, base):
            problems.append(f"{info['toml']} is not what the manifest writes — run make_dist.py")
        app_name = (conf.get("supported_apps") or [None])[0]
        app = conf.get(app_name, {}) if app_name else {}
        image = app.get("image", {}).get(str(conf.get("chip", "")).lower(), {})
        if not conf.get("multipart") or conf.get("chip") != info["chip"] or not app:
            problems.append(f"{info['toml']} lacks multipart = true, chip = \"{info['chip']}\" or its app's section")
        if image.get("parts") != [p["url"] for p in info["parts"]]:
            problems.append(f"{info['toml']}'s parts are not the manifest's URLs")
        if image.get("addresses") != [p["offset"] for p in info["parts"]]:
            problems.append(f"{info['toml']}'s addresses are not the manifest's offsets")
        if app.get("readme", {}).get("text") != f"{base}{BOARD}/{LAUNCHPAD_TEXT}":
            problems.append(f"{info['toml']}'s readme.text is not {base}{BOARD}/{LAUNCHPAD_TEXT}")
    if info["launchpad"] != f"{LAUNCHPAD}{base}{info['toml']}":
        problems.append(f"the manifest's Launchpad link does not name {base}{info['toml']}")
    fa = build / "flasher_args.json"
    if fa.is_file():
        files = {o.lower() for o in json.loads(fa.read_text())["flash_files"]}
        if files != {p["offset"].lower() for p in info["parts"]}:
            problems.append(f"the offsets are not build/flasher_args.json's {sorted(files)}")
    else:
        notes.append("no build/flasher_args.json — offsets not compared with a build")
    changed = changed_since(info["commit"])
    if changed is None:
        notes.append(f"commit {info['commit'][:12]} is not in this clone")
    elif changed:
        problems.append(f"stale — the firmware changed since {info['commit'][:12]} "
                        f"({len(changed.splitlines())} file(s)); run make_dist.py again")
    dist_readme = dist / "README.md"
    if not dist_readme.is_file() or dist_readme.read_text() != readme_text(info):
        problems.append("dist/README.md is not what the manifest writes — run make_dist.py, never edit it by hand")
    if root_readme(info, root) != root:
        problems.append("README.md's Flash from the browser section is missing its marks or differs from the "
                        "manifest — run make_dist.py, never edit between the marks")
    if dirty():
        notes.append("uncommitted firmware changes in the tree — the dist is of the last commit, not of them")
    if info["version"].endswith("-dirty"):
        notes.append("the dist was made with --allow-dirty: a local try, never committed")
    for n in notes:
        print(f"  note: {n}")
    for p in problems:
        print(f"  FAIL {p}")
    print(f"make_dist --check: {'OK' if not problems else f'{len(problems)} problem(s)'} — {TITLE} {info['version']}")
    return 1 if problems else 0


def self_test() -> int:
    """The refusals and the generated texts, on made-up input: no build, no dist/ and no README touched."""
    failures = []

    def expect(name: str, ok: bool) -> None:
        if not ok:
            failures.append(name)

    nvs = nvs_range("# Name, Type, SubType, Offset, Size\nnvs, data, nvs, 0x9000, 0x6000\n"
                    "factory, app, factory, 0x10000, 0x100000\n")
    expect("nvs range read", nvs == (0x9000, 0xF000))
    expect("partition table clear of NVS", part_problem("partition-table", "0x8000", b"\0" * 0x1000, nvs) is None)
    expect("a merged image over NVS refused", part_problem("app", "0x0", b"\xff" * 0x20000, nvs) is not None)
    expect("a part ending inside NVS refused", part_problem("bootloader", "0x0", b"\0" * 0x9001, nvs) is not None)
    expect("a part from NVS's end passes", part_problem("app", "0xf000", b"\0" * 16, nvs) is None)
    # The marker built from parts, so the source holds no key header for the secret scan to find.
    marker = b"PRIVATE " + b"KEY-----"
    expect("a PEM key block refused",
           part_problem("app", "0x10000", b"-----BEGIN " + marker + b"\n" + b"A" * 80, nvs) is not None)
    expect("a bare PEM marker passes",
           part_problem("app", "0x10000", b"-----BEGIN " + marker + b"\0-----END " + marker, nvs) is None)
    expect("flash encryption refused", config_problem("x", "CONFIG_SECURE_FLASH_ENC_ENABLED=y\n") is not None)
    expect("secure boot refused", config_problem("x", "CONFIG_SECURE_BOOT=y\n") is not None)
    expect("a Kconfig password refused", config_problem("x", 'CONFIG_EXAMPLE_WIFI_PASSWORD="hunter2"\n') is not None)
    expect("an empty Kconfig password passes", config_problem("x", 'CONFIG_EXAMPLE_WIFI_PASSWORD=""\n') is None)
    expect("a Kconfig password's value never printed",
           "hunter2" not in (config_problem("x", 'CONFIG_X_PASSWORD="hunter2"\n') or ""))
    base = "https://raw.githubusercontent.com/o/r/main/dist/"
    info = {"version": "abc1234", "commit": "abc1234" * 6, "idf": "v6.1.1", "chip": "esp32s3", "app_name": PRODUCT,
            "toml": f"{BOARD}.toml", "launchpad": f"{LAUNCHPAD}{base}{BOARD}.toml",
            "parts": [{"name": n, "role": r, "offset": o, "size": 1, "sha256": "0", "url": f"{base}{BOARD}/{n}"}
                      for (r, n), o in zip(PART_NAMES.items(), ("0x0", "0x8000", "0x10000"))]}
    conf = tomllib.loads(toml_text(info, base))
    image = conf.get(PRODUCT, {}).get("image", {}).get("esp32s3", {})
    expect("TOML parses with its parts", image.get("parts") == [p["url"] for p in info["parts"]])
    expect("TOML's addresses", image.get("addresses") == ["0x0", "0x8000", "0x10000"])
    expect("TOML's readme", conf[PRODUCT]["readme"]["text"] == f"{base}{BOARD}/{LAUNCHPAD_TEXT}")
    text = f"# R\n\n## Flash from the browser\n\n{BEGIN}\n\nplaceholder\n\n{END}\n\n## Build\n"
    written = root_readme(info, text) or ""
    expect("README's section written between the marks", "placeholder" not in written and ESPTOOL_JS in written)
    expect("README's text outside the marks kept", written.startswith("# R\n") and written.endswith("## Build\n"))
    expect("README's section idempotent", root_readme(info, written) == written)
    expect("README without marks left alone", root_readme(info, "# R\n") is None)
    expect("the esptool-js steps' anchor", "## Flash with esptool-js" in readme_text(info))
    expect("Launchpad's text links the steps", repo_page(base) in launchpad_text(info, base))

    def refused(fn, *args) -> str | None:
        """refuse()'s message when `fn` refuses, else None."""
        try:
            fn(*args)
        except SystemExit as e:
            return str(e.code)
        return None

    def fa(**change) -> dict:
        """flasher_args.json as this build writes it, with `change` applied."""
        args = {"flash_files": {"0x0": "bootloader/bootloader.bin", "0x8000": "partition_table/partition-table.bin",
                                "0x10000": APP_FILE},
                "bootloader": {"offset": "0x0", "file": "bootloader/bootloader.bin", "encrypted": "false"},
                "partition-table": {"offset": "0x8000", "file": "partition_table/partition-table.bin",
                                    "encrypted": "false"},
                "app": {"offset": "0x10000", "file": APP_FILE, "encrypted": "false"},
                "extra_esptool_args": {"chip": "esp32s3"}}
        args.update(change)
        return args

    expect("flasher_args read", refused(flasher_parts, fa()) is None and flasher_parts(fa())[2] == "esp32s3")
    app_enc = {"offset": "0x10000", "file": APP_FILE, "encrypted": "true"}
    expect("an encrypted part refused", "encrypted" in (refused(flasher_parts, fa(app=app_enc)) or ""))
    odd = {"0x0": "b.bin", "0x8000": "p.bin", "0x10000": APP_FILE, "0x200000": "storage.bin"}
    expect("an unknown offset refused", "no name for" in (refused(flasher_parts, fa(flash_files=odd)) or ""))
    no_pt = {"0x0": "b.bin", "0x10000": APP_FILE}
    expect("a missing role refused",
           "writes no partition-table" in (refused(flasher_parts, fa(flash_files=no_pt)) or ""))
    other = fa(flash_files={"0x0": "b.bin", "0x8000": "p.bin", "0x10000": "other.bin"},
               app={"offset": "0x10000", "file": "other.bin", "encrypted": "false"})
    expect("a wrong app name refused", APP_FILE in (refused(flasher_parts, other) or ""))
    merged = fa(flash_files={"0x0": "merged.bin"})
    expect("a merged image at 0x0 refused", "writes no" in (refused(flasher_parts, merged) or ""))
    expect("a chip mismatch refused", "target" in (refused(check_chip, "esp32", "esp32s3") or ""))
    expect("a matching chip passes", refused(check_chip, "esp32s3", "esp32s3") is None)
    expect("a clean tree's version", version_of("21dc369", []) == "21dc369")
    expect("a dirty tree's version", version_of("21dc369", [" M main/main.cpp"]) == "21dc369-dirty")
    expect("a dirty tree refused", "--allow-dirty" in (dirty_refusal([" M main/main.cpp"], False) or ""))
    expect("--allow-dirty lets a dirty tree through", dirty_refusal([" M main/main.cpp"], True) is None)
    expect("a clean tree passes", dirty_refusal([], False) is None)
    defaults = "CONFIG_A=y\n# CONFIG_B is not set\nCONFIG_C=\"x\"\n"
    expect("an sdkconfig as its defaults passes",
           sdkconfig_drift(defaults, "CONFIG_A=y\nCONFIG_C=\"x\"\n# CONFIG_B is not set\nCONFIG_D=1\n") is None)
    expect("not set read as n", sdkconfig_drift("CONFIG_B=n\n", "# CONFIG_B is not set\n") is None)
    drift = sdkconfig_drift(defaults, "CONFIG_A=n\n# CONFIG_B is not set\nCONFIG_C=\"x\"\n") or ""
    expect("a menuconfig change refused, named", "CONFIG_A" in drift)
    dropped = sdkconfig_drift("CONFIG_A=y\nCONFIG_C=\"x\"\n", "CONFIG_A=y\n") or ""
    expect("an option dropped from sdkconfig refused", "CONFIG_C" in dropped and "(unset)" in dropped)
    expect("no sdkconfig refused", sdkconfig_drift(defaults, None) is not None)

    # check() on a made-up dist/ in a scratch folder, its git questions answered by the test.
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        meta = {"version": "abc1234", "commit": "abc1234" * 6, "app_version": "abc1234", "idf": "v6.1.1",
                "chip": "esp32s3", "flash": {}}
        parts = [("bootloader", "0x0", b"B" * 64), ("partition-table", "0x8000", b"P" * 64),
                 ("app", "0x10000", b"A" * 256)]
        made = write_dist(tmp / "dist", base, meta, parts)
        readme = tmp / "README.md"
        readme.write_text(root_readme(made, text))
        (tmp / "build").mkdir()

        def run_check(changed: str | None = "") -> int:
            with contextlib.redirect_stdout(io.StringIO()):
                return check(tmp / "dist", readme, tmp / "build", lambda _: changed, lambda: [])

        expect("check passes on a dist it wrote", run_check() == 0)
        expect("check fails a stale dist", run_check("components/x.cpp") == 1)
        expect("check notes a commit not in the clone", run_check(None) == 0)
        app = tmp / "dist" / BOARD / PART_NAMES["app"]
        app.write_bytes(b"X" * 256)
        expect("check fails a tampered part", run_check() == 1)
        app.write_bytes(b"A" * 256)
        extra = tmp / "dist" / "notes.txt"
        extra.write_text("x")
        expect("check fails an extra file in dist/", run_check() == 1)
        extra.unlink()
        (tmp / "dist" / BOARD / "merged.bin").write_bytes(b"M")
        expect("check fails an extra file in dist/sticky/", run_check() == 1)
        (tmp / "dist" / BOARD / "merged.bin").unlink()
        readme.write_text(readme.read_text().replace("Nothing is erased", "Nothing erased"))
        expect("check fails an edited README section", run_check() == 1)
        readme.write_text(root_readme(made, text))
        expect("check passes again once restored", run_check() == 0)

        # --seeed into a made-up registry clone.
        made["app_version"] = "1.2.3"
        (tmp / "dist" / "manifest.json").write_text(json.dumps(made, indent=2) + "\n")
        seeed = seeed_manifest(made)
        expect("Seeed's offsets in decimal", [p["offset"] for p in seeed["builds"][0]["parts"]] == [0, 0x8000, 0x10000])
        expect("Seeed's manifest takes PROJECT_VER", seeed["version"] == "1.2.3")
        entry = tmp / "registry" / "firmwares" / SEEED_ID

        def run_seeed() -> bool:
            try:
                with contextlib.redirect_stdout(io.StringIO()):
                    return cmd_seeed(tmp / "registry", tmp / "dist", lambda _: 0) == 0
            except SystemExit:
                return False

        expect("--seeed refuses a clone with no entry", not run_seeed())
        entry.mkdir(parents=True)
        (entry / "firmware.json").write_text(json.dumps({"id": SEEED_ID, "flash": {"versions": [
            {"version": "1.0.0", "channel": "beta", "manifestPath": "firmware/1.0.0/manifest.json"}]}}))
        expect("--seeed writes a new version", run_seeed())
        written = json.loads((entry / "firmware" / "1.2.3" / "manifest.json").read_text())
        parts_ok = all((entry / "firmware" / "1.2.3" / p["path"]).read_bytes()
                       == (tmp / "dist" / BOARD / p["path"]).read_bytes() for p in written["builds"][0]["parts"])
        expect("--seeed copies dist/'s parts unchanged", parts_ok)
        listed = json.loads((entry / "firmware.json").read_text())["flash"]["versions"]
        expect("--seeed puts the version first", [v["version"] for v in listed] == ["1.2.3", "1.0.0"])
        expect("--seeed refuses a version published once", not run_seeed())
        expect("a version already listed refused", seeed_add_version({"flash": {"versions": [
            {"version": "1.2.3"}]}}, "1.2.3") is not None)
    for name in failures:
        print(f"  FAIL {name}")
    print(f"make_dist --test: {'OK' if not failures else f'{len(failures)} failure(s)'}")
    return 1 if failures else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0],
                                     formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    parser.add_argument("--base-url", help="where dist/ is served, ending in /dist/ (default: "
                                           "raw.githubusercontent.com for the origin remote and --ref)")
    parser.add_argument("--ref", default="main", help="the branch or tag the default base URL names (default main)")
    parser.add_argument("--allow-dirty", action="store_true",
                        help="package uncommitted firmware changes for a local try; the version is marked -dirty")
    parser.add_argument("--log-dir", type=Path, help="quiet.py's log directory; pass the scratchpad")
    parser.add_argument("--check", action="store_true", help="verify dist/ against its manifest; builds nothing")
    parser.add_argument("--test", action="store_true", help="the script's own cases; builds and writes nothing")
    parser.add_argument("--seeed", type=Path, metavar="CLONE",
                        help="dist/'s release into a clone of Seeed's Sticky Playground registry as a new version")
    args = parser.parse_args()
    if args.test:
        return self_test()
    if args.seeed:
        return cmd_seeed(args.seeed.resolve())
    return check() if args.check else cmd_build(args)


if __name__ == "__main__":
    sys.exit(main())
