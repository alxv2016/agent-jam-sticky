---
name: launchpad-dist
description: Prepares a release of Agent Jam for Claude Code for flashing from the browser with esptool-js (ESP Launchpad's picker has no CH343P) — make_dist.py builds the reTerminal Sticky's one image (V1.0 and V2.0) with idf.py build in build/, refuses a dirty firmware tree, a flash-encryption or secure-boot build and a secret, copies the bootloader, the partition table and the app from build/flasher_args.json into dist/sticky/ as three parts (never a merged image, so NVS at 0x9000 with the Wi-Fi password, the pairing and the settings is never covered), writes dist/sticky.toml (chip esp32s3, the parts as raw.githubusercontent.com URLs), dist/manifest.json with each part's offset, size and SHA-256, dist/README.md with the steps in esptool-js — the three files at their offsets with Erase all unticked, which keeps the settings — and the repo README's Flash from the browser section between its marks, then --check against the manifest. Use when preparing a release for browser flashing, after a firmware change that dist/ should carry, when dist/ fails its check, or when asked for the browser-flashing steps; flashing a board from a clone is build-run-test's.
metadata:
  scope: project
---

# Package Agent Jam for the browser

How an agent turns a clean commit into `dist/`: the files esptool-js writes to flash the reTerminal Sticky from the
browser, served from the public repo `alxv2016/agent-jam-sticky` on `main`. `make_dist.py` holds the steps — the
build, the refusals, the copies, the TOML, the manifest, the READMEs — and this skill holds when to run it, what to
check, and what to hand the person. Source of truth:
[APP_ARCHITECTURE §9](../../../docs/APP_ARCHITECTURE.md#9-browser-flashing) (`dist/`, esptool-js and Launchpad, the offsets, why
three parts, which way erases). A flash from a clone and a change to verify before hand-over are
[build-run-test](../build-run-test/SKILL.md)'s. The docs win if this skill and a doc disagree — fix the skill.

## When to use

- A release is wanted: the person asks for Agent Jam to be flashable from the browser, or for the flashing steps.
- A firmware change landed and `dist/` should carry it (`make_dist.py --check` says stale).
- `dist/` fails `--check`, or a browser flash fails on a file.

## Rules

### Do

1. **Run `git status` first** — `make_dist.py` refuses uncommitted changes to what the firmware is built from
   (`components/`, `main/`, `CMakeLists.txt`, `sdkconfig.defaults`, `partitions.csv`, `dependencies.lock`); commit
   them, so the dist matches a commit. Docs, the kit and `dist/` itself do not change the image.
   The image is built from the untracked `sdkconfig`, so the script also refuses one where any option
   `sdkconfig.defaults` sets reads otherwise, and names the first.
2. **Package one image for both revisions** — V1.0 (SSD1677) and V2.0 (SSD2677) run the same build; the bench
   console is always built in, so there is no other build to refuse.
3. **Keep the three parts** — `bootloader.bin`, `partition-table.bin`, `agent-jam.bin` at the offsets
   `build/flasher_args.json` gives; the manual option writes them with nothing erased, so NVS stays.
4. **Run `--check` before every commit of `dist/`** — `verify.py run` runs it too, as its `dist` check, whenever
   `dist/`, the script or `README.md` changes.
5. **Say what erases** — esptool-js's **Erase Flash**, or **Erase all** ticked, erases the whole device: the Wi-Fi
   network and password, the bridge's pairing and the settings go (APP_ARCHITECTURE §9); the three files written with
   it unticked erase nothing.

### Never

- **Edit the README between its `launchpad-dist` marks** — `make_dist.py` writes that section from the manifest, and
  `--check` fails on any other text there.
- **Write a merged image, or any part over the nvs partition** — NVS at `0x9000` holds the Wi-Fi password, the
  pairing key, the device's TLS key and its settings (APP_ARCHITECTURE §9); `make_dist.py` refuses a part that would
  cover the range `partitions.csv` gives.
- **Publish a secret** — `dist/` holds no NVS image, no `sdkconfig` and no log; the script refuses a Wi-Fi name or
  password in a Kconfig value and a PEM private key in a part ([secrets-handling](../secrets-handling/SKILL.md)).
- **Edit `dist/` by hand** — its hashes are the manifest's; run the script again.
- **Commit a `--allow-dirty` dist** — its version says `-dirty` and it matches no commit.
- **Push** — the person's word, every time; the link works only once `dist/` is on `main` of the public repo.
- **Flash a board** — packaging writes nothing to a board.
- **Claim the CH343P needs a driver** — the docs do not say macOS lacks one; say "if no port appears, install WCH's
  CH34x driver".

## Procedure

Paths are from the repo root; `SP` is your scratchpad.

1. `git status --short` — firmware paths clean, or stop and ask.
2. `python3 .agents/skills/launchpad-dist/scripts/make_dist.py --log-dir $SP/build-logs` — it sources
   `~/.espressif/tools/activate_idf_v6.1.1.sh` and runs `idf.py build` through `quiet.py`. A full build takes
   minutes: run it in the background. It ends with its own `--check`.
3. Read its lines: the version, the three parts with size and offset, `make_dist --check: OK`.
   A refusal says why; fix the cause, never the check.
4. `python3 .agents/skills/launchpad-dist/scripts/make_dist.py --check` once more if anything touched `dist/` since.
5. Commit `dist/` and `README.md` with the [commit-message](../commit-message/SKILL.md) skill (area `dist`), once
   `verify.py run` passes.
6. Hand the person the steps, as `dist/README.md` gives them: the three files from `dist/sticky/` (or a local
   `dist/`), [esptool-js](https://espressif.github.io/esptool-js/) in Chrome or Edge, **Connect** and "USB Single
   Serial", the first row's Flash Address changed from `0x1000` to `0x0` with `bootloader.bin`, **Add File** `0x8000`
   `partition-table.bin`, **Add File** `0x10000` `agent-jam.bin` (each new row starts at `0x1000`), **Erase all**
   unticked, **Program**; nothing erased, the settings kept.
7. Report:

   ```text
   ## Packaged
   - reTerminal Sticky: <version> (commit <hash>), ESP-IDF <v>; bootloader.bin <n> B @0x0,
     partition-table.bin <n> B @0x8000, agent-jam.bin <n> B @0x10000; <the dist/README.md page>
   - Check: make_dist --check OK
   - Not done: push (the person's), a browser flash on the device with esptool-js (the person's, in Chrome or Edge)
   ```

## Checks

- [ ] (script) `make_dist.py --check` prints `OK`
- [ ] (script) `make_dist.py --test` prints `OK` after a change to the script
- [ ] (script) `verify.py run` passes, its `dist` check included
- [ ] `dist/sticky.toml` says `chip = "esp32s3"` and `image.esp32s3.addresses` match `build/flasher_args.json`
- [ ] The commit carries `dist/` whole — `sticky.toml`, `manifest.json`, `README.md` and `sticky/` — with `README.md`

## Traps

- **A stale `dist/` after a firmware change** → `--check` fails `stale — the firmware changed since <commit>` → run
  `make_dist.py` from the new commit and commit `dist/` again. `verify.py run` runs the `dist` check only when
  `dist/`, this skill or `README.md` changes, not on a firmware change, so a firmware commit passes with `dist/`
  stale; staleness shows at the next `--check`, the next change to those paths or the next release run.
- **A local menuconfig change** → `sdkconfig` reads otherwise than `sdkconfig.defaults` and the image would ship a
  setting no commit holds → `make_dist.py` refuses and names the option; put the change in `sdkconfig.defaults`, or
  delete `sdkconfig` and run again. An option only `sdkconfig` sets, which the defaults never name, is not caught:
  delete `sdkconfig` before a release to be sure.
- **`dist/` refused by the pre-commit hook or ignored by git** → `dist/` listed in `GENERATED` or `.gitignore` → it is
  committed on purpose here, so neither lists it.
- **Launchpad's chip key** → it lowercases `chip` and reads `image.<chip>.parts`, comparing the chip it finds with
  the hyphens dropped (`ESP32-S3` → `esp32s3`) → `chip = "esp32s3"`, the ESP-IDF target name.
- **Launchpad says "No compatible devices found"** → its port picker asks the browser only for the USB chips it
  lists (`src/lib/serial.ts` in espressif/esp-launchpad), and the CH343P, `1a86:55d3`, is not one of them — on its
  one-click page and its DIY page alike → esptool-js, which asks for any serial port.
- **esptool-js wipes the Wi-Fi network, the pairing and the settings** → **Erase Flash** pressed, or **Erase all**
  ticked → leave both alone for an update; after an erase the device makes a new TLS certificate, so the bridge pairs
  again.
- **A download link 404s** → raw.githubusercontent.com serves a private repo's files to nobody without a sign-in →
  the repo public and `dist/` on `main`; until then, a local `dist/`.
- **The log stops at "Hard resetting via RTS pin..." and the device never starts** → seen after a good flash on a
  V1.0; the likely cause is the CH343P's reset lines while the browser holds the port (APP_ARCHITECTURE §9) →
  **Disconnect**, then a replug or the reset pinhole.
- **esptool-js's rows start at `0x1000`** → the original ESP32's bootloader address → `0x0` for `bootloader.bin` on
  the ESP32-S3, and each other row set to its own address; a bootloader at `0x1000` leaves the device silent.
- **No port appears** → a charge-only cable, or no CH34x driver for the WCH CH343P → a data cable; then install WCH's
  CH34x driver ([STICKY_HARDWARE_SPECS §8.3](../../../docs/STICKY_HARDWARE_SPECS.md#83-power-battery-and-boot)).
- **`make_dist.py` refuses on uncommitted firmware changes** → the dist would match no commit → commit, or
  `--allow-dirty` only for a local try, never committed.
- **The app's name changed** → `flasher_args.json` names an app other than `agent_jam_sticky.bin` and the script
  refuses → set `APP_FILE` in the script to the project's new name.

## Sources

| Topic | Where |
| --- | --- |
| `dist/`, Launchpad, the offsets, why three parts, which way erases | [APP_ARCHITECTURE §9](../../../docs/APP_ARCHITECTURE.md#9-browser-flashing) |
| What NVS keeps | [STICKY_AGENT_DECK §11.2](../../../docs/STICKY_AGENT_DECK.md#112-the-settings-kept), [§12](../../../docs/STICKY_AGENT_DECK.md#12-wi-fi) |
| The partition table | [`partitions.csv`](../../../partitions.csv) |
| The CH343P, UART0 and download mode | [STICKY_HARDWARE_SPECS §1.1](../../../docs/STICKY_HARDWARE_SPECS.md#11-pins-and-boot), [§2](../../../docs/STICKY_HARDWARE_SPECS.md#2-firmware-facts) |
| The build and a flash from a clone | [build-run-test](../build-run-test/SKILL.md) |
| ESP Launchpad's minimal flasher | [espressif/esp-launchpad](https://github.com/espressif/esp-launchpad): `config/minimal_launchpad_config.toml`, `src/lib/tomlConfig.ts`, `minimal-launchpad/hooks/useMinimalFlow.ts`, `src/components/tabs/DiyTab.tsx` |
