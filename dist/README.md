# Agent Jam for Claude Code firmware

Ready-to-flash firmware for Agent Jam for Claude Code, by ALXV Labs, on the reTerminal Sticky (V1.0 and V2.0, one image), flashed
from the browser with [ESP Launchpad](https://espressif.github.io/esp-launchpad/). Written by
`.agents/skills/launchpad-dist/scripts/make_dist.py` from a commit — never edited by hand. Once flashed, the
reTerminal Sticky needs the agent bridge on your Mac: [alxv2016/alxvlabs-agent-bridge](https://github.com/alxv2016/alxvlabs-agent-bridge).

- **Chrome or Edge** on a desktop computer: Launchpad talks to the reTerminal Sticky over Web Serial, which Safari
  and Firefox lack.
- **The reTerminal Sticky's USB port is a WCH CH343P,** `/dev/cu.wchusbserial…` on a Mac. If no port appears,
  install WCH's CH34x driver; a charge-only USB-C cable shows no port either.
- **An update keeps the settings — by Option 2.** The reTerminal Sticky keeps them in NVS at `0x9000`: its Wi-Fi
  network and password, the bridge's pairing and its settings (Sound, Invert screen, Auto sleep, the time
  zone). Option 2 writes three files and erases nothing, so they stay — the reason the firmware is three
  files, not one merged image. Option 1 erases the whole reTerminal Sticky first, as Launchpad's one-click
  flasher always does: right for a first install; set up Wi-Fi and pair with the bridge again after.
- The version and each file's SHA-256: [manifest.json](manifest.json).

## Option 1: one click

[Open Agent Jam for Claude Code in ESP Launchpad](https://espressif.github.io/esp-launchpad/minimal-launchpad/?flashConfigURL=https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky.toml), from its config [sticky.toml](sticky.toml).

Click **Connect**, pick the reTerminal Sticky's port, and wait: Launchpad erases the reTerminal Sticky, writes its three
files and restarts it into Agent Jam. The link reads `dist/` from GitHub, so it works once the repo is
public and `dist/` is on `main`.

## Option 2: by hand, files from your computer

Works with nothing published: the files come from your computer.

1. Download the three files below (the Download link saves the file; the file's own page on GitHub has a
   download button too), or take them from a local `dist/`.
2. Open [ESP Launchpad](https://espressif.github.io/esp-launchpad/) and choose **DIY** in its menu ("Choose your own built firmware
   image from local storage to flash and use"). Plug the reTerminal Sticky in.
3. Click **Connect** and pick the reTerminal Sticky's port: the WCH one (`cu.wchusbserial…` on a Mac).
4. **Change the first row's Flash Address from `0x1000` to `0x0`** — `0x1000` is the original ESP32's
   bootloader address; on the ESP32-S3 the bootloader is at `0x0` — and drop `bootloader.bin` in it.
5. **Add File**, set `0x8000` and drop `partition-table.bin`; **Add File** again, set `0x10000` (a new row
   starts at `0x8000`) and drop `agent-jam.bin`.
6. Click **Program** and wait for it to finish. The reTerminal Sticky restarts into Agent Jam; if it does not,
   press its reset button or unplug it and plug it back in.

Leave **Erase Flash** alone for an update: it wipes the Wi-Fi network, the pairing and the settings. Use it
only for a reTerminal Sticky that does not boot after Program, then Program again.

## The files

The addresses are the build's own (`flasher_args.json`), the same for both options.

reTerminal Sticky, version `dffbf43`, ESP-IDF v6.1.1:

| Flash Address | File | Download | Size |
| --- | --- | --- | --- |
| `0x0` | [sticky/bootloader.bin](sticky/bootloader.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/bootloader.bin) | 22,096 B |
| `0x8000` | [sticky/partition-table.bin](sticky/partition-table.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/partition-table.bin) | 3,072 B |
| `0x10000` | [sticky/agent-jam.bin](sticky/agent-jam.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/agent-jam.bin) | 2,344,848 B |

## From a clone

With the repo and ESP-IDF 6.1.1, `idf.py build` then `python tests/bench/flash.py` writes the same three
parts with nothing erased, keeping the settings (the repo's README).
