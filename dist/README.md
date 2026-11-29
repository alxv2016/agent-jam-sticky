# Agent Jam for Claude Code firmware

Ready-to-flash firmware for Agent Jam for Claude Code, by ALXV Labs, on the reTerminal Sticky (V1.0 and V2.0, one image), flashed
from the browser with Espressif's [esptool-js](https://espressif.github.io/esptool-js/). Written by
`.agents/skills/launchpad-dist/scripts/make_dist.py` from a commit — never edited by hand. Once flashed, the
reTerminal Sticky needs the agent bridge on your Mac: [alxv2016/alxvlabs-agent-bridge](https://github.com/alxv2016/alxvlabs-agent-bridge).

- **Chrome or Edge** on a desktop computer: esptool-js talks to the reTerminal Sticky over Web Serial, which Safari
  and Firefox lack.
- **The reTerminal Sticky's USB port is a WCH CH343P** (`1a86:55d3`), "USB Single Serial" in the browser and
  `/dev/cu.wchusbserial…` on a Mac. If no port appears, install WCH's CH34x driver; a charge-only USB-C cable
  shows no port either.
- **An update keeps the settings.** The reTerminal Sticky keeps them in NVS at `0x9000`: its Wi-Fi network and
  password, the bridge's pairing and its settings (Sound, Invert screen, Auto sleep, the time zone). The three
  files erase nothing, so they stay — the reason the firmware is three files, not one merged image.
- The version and each file's SHA-256: [manifest.json](manifest.json).

## Flash with esptool-js

1. Download the three files below (the Download link saves the file; the file's own page on GitHub has a
   download button too), or take them from a local `dist/`.
2. Open [esptool-js](https://espressif.github.io/esptool-js/) in Chrome or Edge, and plug the reTerminal Sticky in.
3. Click **Connect** and pick the reTerminal Sticky's port: "USB Single Serial", the WCH one, `cu.wchusbserial…` on a Mac.
4. In the file table, set the first row's Flash Address to `0x0` and choose `bootloader.bin`. Click
   **Add File**, set `0x8000` and choose `partition-table.bin`; **Add File** again, set `0x10000` and choose
   `agent-jam.bin`. A new row starts at `0x1000`, the original ESP32's bootloader address: change each. The
   app goes at **`0x10000`**, four zeros after the 1; at `0x1000` it overwrites the bootloader, the partition
   table and the settings, and the reTerminal Sticky will not start until it is erased and flashed again.
5. Leave **Flash Mode**, **Flash Frequency** and **Flash Size** at **keep**: the files already carry the
   build's own settings. Leave **Erase all** unticked, and click **Program**. Wait for it to finish.
6. The log ends at "Hard resetting via RTS pin..." and stays there. Click **Disconnect**, then unplug the
   reTerminal Sticky and plug it back in, or press the reset pinhole on its bottom edge
   ([where it is](../docs/images/sticky_appearance.png)). The reTerminal Sticky restarts into Agent Jam.

**Erase Flash**, or **Erase all** ticked, wipes the Wi-Fi network, the pairing and the settings. Use it only
for a reTerminal Sticky that does not boot after Program, then Program again; set up Wi-Fi and pair with the bridge
after.

## The files

The addresses are the build's own (`flasher_args.json`).

reTerminal Sticky, version `c2ee54e`, ESP-IDF v6.1.1:

| Flash Address | File | Download | Size |
| --- | --- | --- | --- |
| `0x0` | [sticky/bootloader.bin](sticky/bootloader.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/bootloader.bin) | 22,096 B |
| `0x8000` | [sticky/partition-table.bin](sticky/partition-table.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/partition-table.bin) | 3,072 B |
| `0x10000` | [sticky/agent-jam.bin](sticky/agent-jam.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/agent-jam.bin) | 2,344,848 B |

## ESP Launchpad

[ESP Launchpad](https://espressif.github.io/esp-launchpad/)'s port picker lists only the USB chips Espressif names, and the CH343P is
not one of them: with the reTerminal Sticky plugged in it says "No compatible devices found", on its one-click page
and its DIY page alike. [sticky.toml](sticky.toml) is kept for the day it lists `1a86:55d3`.

## From a clone

With the repo and ESP-IDF 6.1.1, `idf.py build` then `python tests/bench/flash.py` writes the same three
parts with nothing erased, keeping the settings (the repo's README).
