# Agent Jam for Claude Code

Agent Jam for Claude Code, by ALXV Labs, is a fun way to keep an eye on Claude Code from your desk, on a 3.97-inch
e-paper screen. It shows your Claude sessions and sub-agents as they work, your plan's usage and when it resets, and
lets you answer Claude's permission requests and questions right on the reTerminal Sticky. Connect it over a USB-C cable, or
wirelessly over Wi-Fi, so you can follow your sessions without sitting next to your computer.

Claude's mascot lives on the reTerminal Sticky's e-paper screen: it types while an agent works, hops and waves when one needs you, spins when you
answer, celebrates a finished task, and fills the quiet moments with its own little routines. Each is a pixel animation
drawn as a few-frame flipbook for e-paper, with its own 8-bit sound on the buzzer.

<p align="center">
  <img src="docs/images/overview.png" width="240" alt="The overview: the mascot, the agents working, the plan's usage and when it resets">
  <img src="docs/images/needs_you.png" width="240" alt="The needs-you list: each session waiting on you, with its tool and how long it has waited">
  <img src="docs/images/subagent.png" width="240" alt="A sub-agent at work: its name, what it is doing, its session and the tokens it has used">
</p>

The repo also carries skills and agents that help you develop and extend Agent Jam with a coding agent — a new screen,
a widget, a fix — and even design new animations for the mascot just by describing them in a prompt.

## The reTerminal Sticky

Agent Jam runs on Seeed Studio's [reTerminal Sticky](https://www.seeedstudio.com/sticky/), V1.0 or V2.0, from one firmware image. The board is an ESP32-S3R8
with 8 MB of PSRAM and 32 MB of flash, a 3.97-inch 800 × 480 e-paper panel held in portrait, touch, three buttons (up,
down and OK), a buzzer, a motion sensor, a fuel gauge and a 750 mAh battery. The firmware is ESP-IDF 6.1.1 in C++ with
LVGL 9.

| Board | Panel | Connects | USB-C |
| --- | --- | --- | --- |
| V1.0 | SSD1677, glossy panel | USB-C cable, or Wi-Fi once paired; battery and light sleep | A WCH CH343P USB-serial chip, `/dev/cu.wchusbserial*` on a Mac |
| V2.0 | SSD2677, matte panel | The same | The same |

The firmware reads which panel it has at boot. On battery it light-sleeps after a quiet spell and wakes on a button, on
being picked up or on the cable.

<p align="center">
  <img src="docs/images/sticky_appearance.png" width="420" alt="Seeed Studio's diagram of the reTerminal Sticky: the AI Voice, Page Up and Page Down buttons on the right side, the SD card slot on the left, and on the bottom edge from left to right the reset pinhole (1), the microphone (2), the lanyard hole (3), the charging LED (4) and the USB-C port (5); on the back, four magnets and a metal ring">
</p>

The reset pinhole is ① on the bottom edge, at the far left beside the microphone; press it with a pin to restart the
reTerminal Sticky. On the right side, Seeed's AI Voice button is the deck's OK, and the two below it are its up and
down. Diagram: Seeed Studio. With more than one deck, one is active and the others wait on a standby page until you
switch.

## The bridge

Agent Jam needs the agent bridge running on your Mac. It takes Claude Code's sessions, usage, requests and questions to
the reTerminal Sticky, and your answers back to Claude Code. It is a Claude Code plugin,
[alxv2016/alxvlabs-agent-bridge](https://github.com/alxv2016/alxvlabs-agent-bridge).

Inside Claude Code, install it with:

```text
/plugin marketplace add alxv2016/alxvlabs-agent-bridge
/plugin install alxvlabs-agent-deck@alxvlabs
```

Then plug in the reTerminal Sticky. The bridge starts by itself with the next thing Claude Code does, finds the reTerminal Sticky on its
USB port, and the reTerminal Sticky leaves `Connecting...` within a few seconds. To use it over Wi-Fi, join your Mac's network and pair
it once on the cable from its Wi-Fi page; after that the bridge reaches it over the network. Updating, running the
bridge by hand and troubleshooting are in the bridge's README.

## Flash from the browser

No tools to install: Espressif's [esptool-js](https://espressif.github.io/esptool-js/) flashes the reTerminal Sticky from the browser
with the files in [dist/](dist/), each release's shipping build.

Agent Jam is also submitted to Seeed's Sticky Playground, for a one-click install from its card there:
[pull request #159](https://github.com/Seeed-Projects/reterminal-sticky-playground-registry/pull/159).

[//]: # (launchpad-dist: written by make_dist.py from dist/manifest.json, not edited by hand, to the end mark)

Chrome or Edge on a desktop computer. Versions and checksums: [dist/manifest.json](dist/manifest.json).

Open [esptool-js](https://espressif.github.io/esptool-js/), click **Connect** and pick "USB Single Serial". Add these three files at
their addresses, the first row changed from `0x1000` to `0x0`. Leave Flash Mode, Frequency and Size at
**keep** and **Erase all** unticked, and click
**Program**. Nothing is erased, so the reTerminal Sticky keeps its Wi-Fi, its pairing and its settings. The app goes
at **`0x10000`**, never `0x1000`. When the log stops at "Hard resetting via RTS pin...", click
**Disconnect** and unplug and replug the reTerminal Sticky to start it —
[the steps](dist/README.md#flash-with-esptool-js).

| Flash Address | File | Download | Size |
| --- | --- | --- | --- |
| `0x0` | [dist/sticky/bootloader.bin](dist/sticky/bootloader.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/bootloader.bin) | 22,096 B |
| `0x8000` | [dist/sticky/partition-table.bin](dist/sticky/partition-table.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/partition-table.bin) | 3,072 B |
| `0x10000` | [dist/sticky/agent-jam.bin](dist/sticky/agent-jam.bin) | [raw](https://raw.githubusercontent.com/alxv2016/agent-jam-sticky/main/dist/sticky/agent-jam.bin) | 2,344,848 B |

[//]: # (launchpad-dist: end)

## Build

Build the firmware with ESP-IDF 6.1.1, installed with Espressif's
[EIM](https://docs.espressif.com/projects/idf-im-ui/en/latest/), and flash it with the bench scripts.

From the repo root:

```sh
. ~/.espressif/tools/activate_idf_v6.1.1.sh   # once per terminal
idf.py build
python tests/bench/flash.py                   # writes the app alone at 0x10000, never an erase; the settings stay
python tests/bench/boot_check.py              # resets and reads the boot log: exit 0 is a clean boot, naming the panel
```

The bench scripts find the reTerminal Sticky by its USB ID and ask the agent bridge to lend them the port, then give it back.
Anything else that opens the port — `idf.py monitor`, a terminal — asks the bridge to release it first:

```sh
curl -s -X POST -d '{"seconds": 600}' http://127.0.0.1:8737/release
```

## Try the screens without a reTerminal Sticky

The host tests build the firmware's screens, rules and link on your computer, with LVGL's real renderer and the real
fonts, and check them.

Run them with:

```sh
bash tests/host/run.sh                # every test
bash tests/host/run.sh deck_screens   # one, by name
DECK_DUMP=<folder> bash tests/host/run.sh deck_screens   # and a picture of each screen, as the reTerminal Sticky draws it
```

## Test on the reTerminal Sticky

The firmware keeps a small serial console for the bench. Type a word into a monitor, or send one with
`tests/bench/console_word.py <word>`.


| Word | Does |
| --- | --- |
| `shot` | Sends a screenshot of the reTerminal Sticky's screen (read it with the script below) |
| `key up\|down\|ok\|hold [n]` | Presses a button `n` times through the real input path |
| `mock` | Plays a scripted day of sessions, requests and questions, with no bridge |
| `speed [n]` | Picks the partial refresh's tuning, or lists them |
| `clean [n] [dither]` | Clears image retention from the reTerminal Sticky's screen with full refreshes |
| `sound [name\|band\|ab]` | Lists, plays or measures the buzzer's sounds |
| `time <unix seconds>` | Sets the clock until the network does |
| `help` | Lists them |

```sh
python tests/bench/screenshot.py -o shot.png   # the reTerminal Sticky's screen as a 480 × 800 portrait PNG
```

## Custom mascot animations

Claude's mascot can learn new moves: describe one in a prompt, and a coding agent drafts it, plays it to you, and builds
it into the firmware once you say yes. Two pieces of the repo's kit do this, and any coding agent working in the repo can
use them:

- **The [mascot-animation](.agents/skills/mascot-animation/SKILL.md) skill** holds how the mascot is made and how it
  moves. The mascot is drawn in code on its pixel grid, never from artwork. Every move follows the same motion
  principles: a wind-up, a squash on landing, an elastic settle, feet that stay planted. Every movement has its own
  8-bit sound. On the reTerminal Sticky's e-paper a move is a few-frame flipbook, each key pose one partial refresh.
- **The [mascot-animator](.agents/agents/mascot-animator.md) agent** follows that skill in three modes: draft, build and
  review.

How a new move goes:

1. **Describe it.** For example: "when a session finishes a long task, the mascot does a little dance, then bows". Name
   when it plays, how long, and what it should feel like.
2. **The draft.** The agent writes the move's key poses as data and renders them with the skill's `mascot_preview.py`:
   a contact sheet of every beat, GIFs at real pace and half speed, and a WAV of its sounds. It reports where the move
   reaches on the screen, and how many frames and partial refreshes it costs on e-paper. Nothing in the firmware changes
   yet.
3. **Your yes.** Say yes to the GIF by name, or ask for changes and get a new draft. No move is built without it.
4. **The build.** The agent adds the move to `components/widgets/src/mascot.cpp`, with the numbers you approved
   unchanged, and its sounds to the buzzer's moments. It wires the move to the state or event it answers, updates the
   docs and runs the checks.
5. **On the reTerminal Sticky.** The bench runner flashes it, and the move plays on the deck's own screens, brought up by the
   console's `mock` day. You judge it there: its pace, its landing, its sound. It's done when you say it's right.

The same agent can retime a move, give it a different sound, add a prop or an expression, or review a change to the
mascot against the skill's rubric. Its moves today are the idle, typing, the hop, the wave, the skip and its trip, the
spin, the celebration, the finish, the dust jump and the faceplant.

## Working with a coding agent

The repo gives a coding agent — Claude Code, Codex and others — skills and agents for screens and widgets, the
mascot's animations and their sounds, the reTerminal Sticky's hardware, builds and flashing, docs and reviews. A change runs
through the same loop each time: the checks, review agents scoring it against their rubrics, the reTerminal Sticky, and your eyes
on its screen ([AGENTS.md](AGENTS.md), [.agents/README.md](.agents/README.md)). To add a mascot move, describe it; the
mascot animator drafts it as GIFs for your yes before anything is built.

Agents work behind a guard ([AGENTS.md](AGENTS.md) → Harness). One thing only you can do, in your own terminal:

```sh
git config core.hooksPath .agents/githooks     # once per clone: the pre-commit hook
```

Agents flash and reset the reTerminal Sticky without asking. What would lose data on it asks first — erasing, or a write below
the app partition — and burning eFuses stays denied. `python3 .agents/skills/verify-change/scripts/verify.py doctor`
checks the hooks and the guard are wired.

## Layout

The firmware is in `main/` and `components/`, the release in `dist/`, the knowledge in `docs/` and the agent kit in
`.agents/`.

| Path | Contents |
| --- | --- |
| [main/](main/) | The entry point and `app_features.def`, the features built in |
| [components/](components/) | The firmware: `app_shell`, `app_hooks` and `router` (the app's structure), `board` and the display drivers (`epaper`, `ssd1677`, `ssd2677`), `devices`, `lvgl_display`, `ui` and `widgets` (the design system's kit), `agent_deck` (the screens and the link to the bridge), `bench_console`, `mascot_voice`, `chiptune`, `uart_line`, `wifi_station`, `net_server`, `power_leave` and `design_tokens` |
| [dist/](dist/) | Each release's shipping build for flashing from the browser: three parts, `manifest.json`, the steps; written by the launchpad-dist skill |
| [tests/host/](tests/host/) | The host tests: the screens, rules and link on your computer |
| [tests/bench/](tests/bench/) | The reTerminal Sticky scripts: `flash.py`, `boot_check.py`, `console_word.py`, `screenshot.py`, `boardport.py` (the port, lent by the bridge) |
| [docs/](docs/) | The hardware, the e-paper refresh, the design tokens, the app's architecture, the agent deck |
| [STICKY_assets/](STICKY_assets/) | Seeed's files for the reTerminal Sticky: the schematic and the block diagram |
| [.agents/](.agents/) | The agent kit: skills, agents, rubrics, hooks and the project's settings |

## Documentation

Each doc holds one topic: read the one the task matches.

| Doc | Holds |
| --- | --- |
| [AGENTS.md](AGENTS.md) | Instructions for coding agents: the project, the rules for every change, the skills and agents, the harness, validation, safety |
| [DESIGN](DESIGN.md) | Agent Jam's design system for e-ink, to Google's DESIGN.md spec: brand, principles and every token — colour, type, layout, motion, voice, components, focus, the mascot, the exceptions |
| [APP_ARCHITECTURE](docs/APP_ARCHITECTURE.md) | How the firmware is put together: `main`, `app_shell`, `app_hooks`, the board, the devices, LVGL on the e-paper screen, the features; the layering rules, boot order and versions |
| [STICKY_HARDWARE_SPECS](docs/STICKY_HARDWARE_SPECS.md) | The reTerminal Sticky as firmware sees it: constraints, the ESP32-S3R8, the e-paper panel, every pin, the buses and devices, power, sleep and wake, bring-up order, traps |
| [STICKY_EPAPER_WAVEFORMS](docs/STICKY_EPAPER_WAVEFORMS.md) | How the reTerminal Sticky's e-paper is refreshed on V1.0 (SSD1677) and V2.0 (SSD2677): the waveforms, the speed presets, their measured times, the panel's safety rules |
| [STICKY_DESIGN_TOKENS](docs/STICKY_DESIGN_TOKENS.md) | How the firmware implements DESIGN.md on the reTerminal Sticky's e-paper: each colour role on a full and a partial refresh, fonts and glyphs, the token header, the refresh policy, enforcement |
| [STICKY_AGENT_DECK](docs/STICKY_AGENT_DECK.md) | The agent deck on the reTerminal Sticky: its model and mock day, every screen and its routes, where each leaves to, the mascot's moves and sounds, the link, the battery and settings, Wi-Fi and pairing, auto sleep |
| [AGENT_HARNESS](docs/AGENT_HARNESS.md) | What an agent harness is and how each part of this repo's works: the rules, the loop, the guard, the reviewers, the design gates, memory |
| [Documentation guidelines](.agents/skills/docs-authoring-and-sync/references/guidelines.md) | How docs in this repo are written and kept true — kept in the docs-authoring-and-sync skill |
| [.agents/README.md](.agents/README.md) | The agent kit in plain words: each skill and agent, what it is for, portable or this project's, and the guides each skill carries |
| [.agents/HARNESS.md](.agents/HARNESS.md) | This repo's harness: what the guard denies, allows and asks about, the checks each change calls for, the hand-over gate |
| [.agents/skills/](.agents/skills/), [.agents/agents/](.agents/agents/) | The skills (the loop, the design system and UI, the mascot's animation, the hardware, build and test, docs, commits, the browser release) and the agents (designers, writers, reviewers, the bench runner) |
| [.agents/rubrics/](.agents/rubrics/), [.agents/evals/](.agents/evals/) | What the judge agents score a change against, and how often they agreed with the person |

## License

GPL-3.0 — see [LICENSE](LICENSE).
