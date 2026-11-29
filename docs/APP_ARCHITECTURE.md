# App Architecture

How the firmware is put together: `main` composes the app, `app_shell` sequences it, features plug in through
`app_hooks`, and `board` brings the hardware up from the hardware spec ([STICKY_HARDWARE_SPECS](STICKY_HARDWARE_SPECS.md)). People read it to know where
new code goes; coding agents read it before they add a feature, a driver or a dependency. Source of truth: the code
in `main/` and `components/`; this doc says why it is shaped so.

**Stability.** Code comments cite this doc's `§n`. Do not renumber; add new material under the next free number.

| § | Section | Look here for |
| --- | --- | --- |
| 1 | [The shape](#1-the-shape) | The parts, and which may depend on which |
| 2 | [Rules](#2-rules) | Where code goes, and what never goes where |
| 3 | [Boot order](#3-boot-order) | What `app_shell::Run()` does, phase by phase |
| 4 | [Adding a feature](#4-adding-a-feature) | The steps, and what the line in `app_features.def` does |
| 5 | [Dependencies and versions](#5-dependencies-and-versions) | ESP-IDF, the managed components, the lock file |
| 6 | [Decisions](#6-decisions) | Why the shell is a component, why a feature is one line |
| 7 | [Screens, routes and focus](#7-screens-routes-and-focus) | The screen stack, a screen's lifecycle, routes, who may call the router |
| 8 | [The technology stack](#8-the-technology-stack) | Each language, framework, library and tool, the part that uses it, why it was chosen and what it is not used for |
| 9 | [Browser flashing](#9-browser-flashing) | `dist/`, esptool-js and ESP Launchpad, the three parts at their offsets, why never one merged image, which way erases, the public repo |
| 10 | [The Sticky Playground](#10-the-sticky-playground) | Agent Jam's entry in Seeed's registry, its files, firmware-only, one version once, the device test before each pull request |

---

## 1. The shape

**`main` composes, `app_shell` sequences, features register with `app_hooks`, and every arrow points at the hooks or
down at the board — never at a feature.**

| Part | Holds | May depend on |
| --- | --- | --- |
| `main/` | `app_main`: the event loop, NVS, then `app_shell::Install()`, each feature's `Install()`, `app_shell::Run()` | `app_shell`, the features listed in `app_features.def` |
| `main/app_features.def` | One `FEATURE(<component>)` line per feature — its whole wiring | — |
| `components/app_shell` | Startup order, what stops the boot, the devices and the glass, the home screen as the router's root — its own, or a feature's that claimed it | `app_hooks`, `board`, `devices`, `lvgl_display`, `router`, `ui` |
| `components/app_hooks` | The registry: boot steps by phase, what features add to home, and a feature's claim of the whole home screen (`ClaimHome`, §7); sealed before the first read | Nothing of the app's |
| `components/board_config` | Every pin and size, from STICKY_HARDWARE_SPECS | Nothing of the app's |
| `components/board` | The bring-up: the power latch, the buses, the panel on either controller, charging, sleep and power-off, in the spec's order | `board_config`, `epaper`, `ssd1677`, `ssd2677` |
| `components/epaper` | The glass as both controllers present it: the `Panel` interface and the SPI bus they share | ESP-IDF's drivers |
| `components/ssd1677`, `components/ssd2677` | Each display controller's driver, in Seeed's command sequences — the refreshes are [STICKY_EPAPER_WAVEFORMS](STICKY_EPAPER_WAVEFORMS.md) | `epaper` |
| `components/devices` | The SHT40, IMU, fuel gauge, RTC (keeping UTC: the time read with `ReadLocalTime`, set with `SetUtc` or `SetLocalTime`, its registers with `ReadClock` and `SetClock`; STICKY_AGENT_DECK §11), buzzer, microphone and card, read as Seeed's demos do; the buzzer's note player, a task of its own that alone drives the LEDC channel, playing DESIGN.md's ten sound words by `sound::Word` (`sounds.h`) or a table in `sound_rules.h`'s format (STICKY_HARDWARE_SPECS §4.2), and the mascot's moments by `sound::Moment`, held by `QueueMoment` and played in turn by `PlayMoments` as a frame goes to the glass (STICKY_DESIGN_TOKENS §5); and the mascot's music under them, kept in time with its move (`PlayMusic`, `StopMusic`); the product's sound setting, `SetMuted`, silencing all of it; the cable's power, `UsbPresent` | `board`, `board_config`, `bq27220`, `pcf8563`, `design_tokens` — the sounds' note type is the tokens' |
| `components/lvgl_display` | LVGL on the glass: LVGL's task, its stack 12 KB in internal RAM (`kTaskStackBytes`, STICKY_AGENT_DECK §8.1); the display, its refresh policy and the SSD1677's scans, touch and the buttons; the press's tick, a widget's sound cue (`PlayCue`) and the frame hook (`SetFrameHook`, run as each rendered frame goes to the glass — the mascot's moments), each through a function the shell sets, so no widget reaches the buzzer; and where the LVGL task's large tables live (`in_psram.h`, §2) | `board`, `board_config`, `design_tokens`, `epaper`, `gt911`, LVGL |
| `components/ui` | DESIGN.md's look in LVGL — the theme: the fonts, the styles, the focus ring, and the regions and text: the status bar, labels and dividers | `lvgl_display`, `design_tokens`, LVGL |
| `components/widgets` | DESIGN.md's kit as LVGL objects, one header and source per widget under `include/widgets/` and `src/`, built from `ui`'s theme as [the agent deck's](STICKY_DESIGN_TOKENS.md#9-the-ring-outside-and-the-ported-widgets) widgets are from its theme, with the deck's three status marks, its Wi-Fi status mark, its Wi-Fi, settings and link glyphs and the choice card's check, at one bit under `marks/`, and the deck port's opt-in additions (STICKY_DESIGN_TOKENS §14), and the deck's Claude's mascot (`mascot.h`, STICKY_DESIGN_TOKENS §13), which tells its moments to a function its page sets: `MakeX(parent, …)` for a styled widget, `X MakeX(…)` with `SetX` / `UpdateX` for a composite; the select sheet, the dialog and the keyboard open as overlays on the router's stack (§7) | `ui`, `design_tokens`, `lvgl_display`, `router`, `board_config` (the mascot's glass size, asserted), LVGL |
| `components/router` | The screen stack, the overlay stack and the routes: each screen's root and each screen's and overlay's focus group, a screen's lifecycle, Push, Pop and GoTo by object or by id, with no transitions (§7) | `lvgl_display`, `design_tokens`, LVGL, ESP-IDF's `esp_common`, `heap` and `log` |
| `components/design_tokens` | DESIGN.md's tokens as one header (STICKY_DESIGN_TOKENS §6) | — |
| `components/mascot_voice` | How a page lets Claude's mascot be heard: its moments told to the buzzer as each frame is drawn and its music kept in time with its move (`mascot_voice.h`), and the rules for the music with no LVGL (`mascot_voice_rules.h`); used by the agent deck's screens | `devices`, `widgets`, LVGL |
| `components/uart_line` | UART0 as text lines: one driver and one reader task own the cable through the CH343P, and each line goes to the reader whose prefix it starts with, else the default — the agent deck's link takes `@deck ` and `mock`, the bench console the rest (`uart_line.h`; STICKY_HARDWARE_SPECS §2, STICKY_AGENT_DECK §10); `WriteLine` sends one line whole, up to 1 KB | ESP-IDF's UART driver |
| `components/wifi_station` | The radio as a Wi-Fi station on 2.4 GHz: a scan, one network joined and left, its addresses and signal, its events handed to the caller's task; generic, it keeps no network and logs no name — the agent deck's Wi-Fi drives it (`wifi_station.h`; STICKY_AGENT_DECK §12) | ESP-IDF's `esp_wifi`, `esp_netif`, `esp_event` |
| `components/net_server` | The deck on the network: its TLS identity made once and kept in NVS, its name on mDNS and a TLS server taking one session at a time, its lines only after the client answers a challenge with the pairing's key; generic, no board and no app — the agent deck's Wi-Fi starts and stops it (`net_server.h`; STICKY_AGENT_DECK §12.7) | ESP-IDF's `esp-tls`, `mbedtls`, `lwip`; `espressif/mdns` |
| `components/power_leave` | How the board leaves: the sequence that silences the buzzer, clears the RTC wake, replaces the screens above home with a frame the caller gives, draws it in full, puts the panel to sleep and then powers off or deep-sleeps (`power_leave.h`; STICKY_HARDWARE_SPECS §5.3), run from a timer and not inside a click; the agent deck's Power button uses it with its own frame | `board`, `devices`, `lvgl_display`, `router`, LVGL |
| `components/chiptune` | The agent deck's 8-bit sounds and its synth (`chiptune.h`), ported unchanged but for the namespace: the deck's notes, which the bench console's `sound ab` plays on the buzzer's note player beside the mascot's tokens (STICKY_HARDWARE_SPECS §4.2) | Nothing of the app's |
| `components/gt911`, `bq27220`, `pcf8563`, `debug_logging` | Seeed's drivers for the touch controller, the fuel gauge and the clock, as Seeed ships them under their MIT licence (`LICENSE` beside each) | ESP-IDF's drivers |
| `components/<feature>` | One feature: its `Install()` and what it registers — `bench_console`, a feature with no screen, the serial console on UART0; `agent_deck`, which claims home and registers the deck's routes ([STICKY_AGENT_DECK](STICKY_AGENT_DECK.md)) | `app_hooks`, `board`, `board_config`, shared components — `router`, `mascot_voice` and `power_leave` among them |

`MINIMAL_BUILD` is on: a component is built only when something requires it, so a feature that is not listed is not
built.

## 2. Rules

**Each part keeps to its job; `verify.py run` (or the `esp-idf-setup` skill's check) fails the layering rules
E1–E5.**

### Do

1. **Register, never act, in `Install()`** — boot steps and home builders with `app_hooks`; no hardware, no tasks,
   nothing drawn.
2. **Bring hardware up in `board`**, in the spec's order, and return the first error so the shell stops the boot.
3. **Take every pin and size from `board_config.h`**, and change the spec before the header.
4. **Start a feature's tasks and services in a `kReady` boot step**, when the board and the shell are up.
5. **Keep a large mutable static in PSRAM** — a table of records or slots of a few hundred bytes or more is a reference bound to
   `lvgl_display::InPsram<T>()` (`in_psram.h`), made once and value-initialised before `app_main`. Internal DIRAM is the scarce
   memory, and the code-reviewer's proxy caps its growth at 1 KiB a change. Never what an ISR or the buzzer's critical sections
   touch: PSRAM is out of reach while the flash cache is off.

### Never

- **Name a feature in `app_shell` or `app_hooks`** — not in their sources, not in their `CMakeLists.txt` (E1, E2).
- **Require a component from `main` other than `app_shell`, ESP-IDF's own and the listed features** (E3).
- **Include a feature's header from outside the feature** — features meet only through `app_hooks` (E4).
- **List a feature that is not a component** (E5).
- **Put driver logic, protocol handling or a feature's loop in the shell.**

## 3. Boot order

**`app_shell::Run()` seals the hooks, then runs each phase's steps in registration order — the core's first.**

1. `app_hooks::Seal()` — a registration after this is logged and ignored.
2. `board::Init()` — the power latch first, then the shared SPI bus, both I2C buses, the charger and the buttons —
   then the `kBoardUp` steps, the core's `devices::Init()` first.
3. `board::InitDisplay()` with the SHT40's temperature for the SSD2677's waveform — `lvgl_display` reads it again
   about once a minute while the glass is idle, through the source the shell gives it; the board reads the controller's
   ID and creates the `ssd1677` or `ssd2677` driver. Then `lvgl_display::Start()` — LVGL's task, the display, touch
   and the buttons — then, under the same LVGL lock, `router::Init()` and home as the router's root. Home is the shell's
   status bar, then each feature's `OnHomeBuilt` builder. When a feature claimed home with
   `ClaimHome`, home is that feature's screen alone, with no status bar of the shell's. Home is drawn as a full refresh (§7).
   A display that does not come up stops the boot.
4. The `kReady` steps — features start their services and tasks.
5. The `kLate` steps — the core logs the firmware's name, version and ESP-IDF version.

## 4. Adding a feature

**A feature is a component with an `Install()` in its own namespace, and one line in `main/app_features.def`; the
`esp-idf-setup` skill holds the steps.**

- **`components/bench_console` is the smallest shape to copy**: a `CMakeLists.txt` that requires only what the feature uses, and a
  `<name>.cpp` whose `<name>::Install()` registers with `app_hooks` — here, two `kReady` boot steps, one noting what started the boot and one starting the console. A feature with screens registers its routes in a `kBoardUp` step instead, as `agent_deck` does.
  A feature that is the app — `agent_deck` — claims home instead (§7).
- **A screen is a route on the router's stack** (§7), built into the root the router makes — styled by `ui::StyleScreen`
  — from `ui`'s `NewStatusBar` and the kit's `widgets` controls, the list row `widgets::MakeListRow` among them. Its
  values come from `design_tokens.h`, never a literal
  (STICKY_DESIGN_TOKENS §6). Its routes are registered in a `kBoardUp` boot step (§3, §7).
- **No header unless another component needs one** — and never another feature, which would break E4.
- **The line is the whole wiring**: `FEATURE(<name>)` makes the component a requirement of `main` and calls its
  `Install()`; deleting the line removes the feature and, under `MINIMAL_BUILD`, everything only it required (§1).

## 5. Dependencies and versions

**ESP-IDF is pinned to the v6.1.1 series; managed components are resolved once and locked.**

- **ESP-IDF** — `idf: '>=6.1.1,<6.2'` in `main/idf_component.yml`. A newer release is adopted on purpose, with
  its migration notes read, never by drifting.
- **Managed components** — declared in `main/idf_component.yml`, resolved into `dependencies.lock` (committed) and
  downloaded into `managed_components/` (not committed). Change a version with `idf.py update-dependencies`.
- **`sdkconfig.defaults`** is the source; `sdkconfig` is generated from it and not committed.
- **LVGL 9 and `espressif/esp_lvgl_port` 2** are the managed components, by major version: LVGL 9.6.0 costs the
  SSD1677's scans 1–5 ms a frame against 9.5.0, and the person keeps the newer LVGL
  ([STICKY_EPAPER_WAVEFORMS §4.2](STICKY_EPAPER_WAVEFORMS.md#42-the-v10-board-ssd1677)). The port runs LVGL's task, tick and lock
  only; the display, touch and the buttons are `lvgl_display`'s, since the port has no e-paper path.
- **Seeed's touch, gauge and clock drivers are kept as Seeed ships them** — `components/gt911`, `bq27220`, `pcf8563`
  and `debug_logging`, from Seeed's `sticky-esp-idf-peripherals` at `4b7f9a1`, with Seeed's MIT `LICENSE` beside each;
  each `CMakeLists.txt` is ours, naming ESP-IDF 6's requirements, since 6's `driver` component no longer brings
  `esp_driver_gpio` and `esp_driver_spi` with it. The display drivers are the firmware's own (`epaper`, `ssd1677`,
  `ssd2677`), written from Seeed's sequences.

## 6. Decisions

- **`app_shell` is a component, not a file in `main/`.** `main/` exports no headers and can include anything in the
  build, so a shell there has no declared dependency surface. As a component, every new dependency is written into
  its `CMakeLists.txt`, and growth shows in review.
- **A feature is one line.** The same `FEATURE(<name>)` lines are read by the preprocessor (to declare and call each
  `Install()`) and by CMake (to require the component), so wiring a feature cannot drift from building it.
- **`app_hooks` tables are fixed-size.** No allocation at registration; an overflow is logged by name, and the fix
  is to raise the size beside the table.

## 7. Screens, routes and focus

**A screen is a `router::Screen` on one stack: the router makes its root and its focus group, drives its lifecycle, and loads
it with no transition — on e-paper the refresh is the motion (DESIGN → Motion).** Home is the root (below); a feature pushes its
screens by route id, and Back and holding OK pop. Over the top screen stand its overlays — a select sheet, a dialog, the
keyboard — each with its own focus group. A screen that can get news reserves a band under its title, which the router draws
the status line into. `components/router` holds it: `router.h`, `screen.h`, `route.h` and `status_rules.h`.

### Home

**Home is the app's first screen and the stack's bottom, and a feature may own all of it.** Without one, the shell draws its status bar, `Agent Jam Sticky`, and each feature's `OnHomeBuilt` builder adds to it. A feature that is the product's face calls `app_hooks::ClaimHome` from its `Install()` with its screen's four calls: `create`, `enter`, `exit` and `covered`. They are plain functions, so `app_hooks` names no router type (E2). The shell makes the root from them (`screen_home::Make`): it styles the root as the glass and places nothing of its own, so the feature draws every region, status bar or none. One claim; a second is logged and ignored. The agent deck claims it (`components/agent_deck`, [STICKY_AGENT_DECK](STICKY_AGENT_DECK.md)). Home is built once and never popped, so a feature that changes what its home shows (the deck's startup screen, then its carousel) changes it in place.

### The lifecycle

| Call | What the router does |
| --- | --- |
| `Init()` | Once, after `lvgl_display::Start` has the display and the buttons up: holding OK becomes the router's, through `lvgl_display::SetBackHandler`, and the router's read hooks see every key and touch read (`SetKeyReadHook`, `SetTouchReadHook`) |
| `SetRoot(screen)` | Once: home, built, loaded and entered — the stack's bottom, never popped |
| `Push(screen)` | Builds the new screen (`OnCreate`), then the top one gets `OnExit`, then the new one is loaded and gets `OnEnter`; the screen under it keeps its objects and its focus |
| `Pop()` | The top gets `OnExit`, the one under it is loaded, its group bound, and gets `OnEnter`; the popped root, group and `Screen` are deleted from an `lv_async_call`, after the event that popped them |
| `PopToRoot()` | Home, in one step; only the top screen gets `OnExit` — the rest had theirs when they were covered |
| `GoTo(screen)` | Replaces every screen above home — deep sleep, power-off, a bench command; with nothing above home it is a `Push` |
| `AttachEscape(fn, user)` | From a screen's `OnCreate` only: what holding OK does on that screen when nothing is open and no overlay is up, in place of going back; kept with the screen's entry, so it goes with the screen |
| `Escape()` | Holding OK, the escape chain, in order: a control open for editing in the bound group hears `LV_EVENT_CANCEL` and editing goes off — it puts back what it had when OK opened it (`ToggleEditingOnKeyClick`'s `opened` keeps it: the range slider's value, the roller's value, the text view's page); else the top overlay closes as its Cancel does; else the top screen's own escape, if its `OnCreate` called `AttachEscape` (the carousel's: it leaves as Skip does, at any depth, the root included); else `Pop` when there is a screen above home; else nothing |

- **A screen change closes the overlays first**: `Push`, `GoTo`, `Pop` and `PopToRoot` begin with `DismissOverlays`, since an
  overlay belongs to the screen it stands on.
- **What `OnEnter` starts, `OnExit` stops** — a timer, a key observer, a refresh preset. A screen is exited whenever it
  stops being the top one, covered or popped, and entered again when it comes back; only the top screen runs.
- **`OnCreate` builds and starts nothing.** A factory may build a screen that a full stack then refuses.
- **The stack stops at `router::kMaxDepth`, four** — home, a screen, a sub-screen and one over it.
  LVGL allocates with the C library's `malloc` (`CONFIG_LV_USE_STDLIB_MALLOC`), whose blocks under 16 KB come from internal
  RAM (`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL`, 16384), so screens kept under one another fill it: each push logs the internal
  heap's free bytes and its largest block, and a push past four is refused. A popped or replaced screen's objects outlive it
  until LVGL's next timer pass, so a `GoTo`, or a `PopToRoot` and a `Push` in one call, holds the old
  screens and the new one together for that moment.
- **Every root is press-locked** (`lv_obj_set_press_lock`): LVGL sets the flag on every object with a parent, and a screen has
  none, so a press that began on the background would otherwise be handed to whatever the finger slides over.

### Focus

- **Each screen has its own group**, bound to the buttons and made LVGL's default group by `lvgl_display::SetGroup` while the
  screen is built and while it is on top — so `lvgl_display::Group()` is that group, and a control made in `OnCreate` joins it.
  Each group wraps.
- **A screen opens with no ring**: after `OnCreate` the router takes `LV_STATE_FOCUS_KEY` off the control the group names, which
  a key press opening the screen would ring (DESIGN → Focus and input).
- **Focus comes back to the opener on every pop**: the covered screen's group is left untouched, so its focused control is the
  one that opened the screen above, ringed only if it is ringed at that moment.
- **The ring is the buttons'** (DESIGN → Focus and input). The key read hook (`focus.cpp`) sees each read after `ReadKeys` has
  filled it. On a press of UP, DOWN or OK, when the bound group is not editing and its focused control wears no
  `LV_STATE_FOCUS_KEY` on the glass, it rings the focused control. The glass test is `lv_obj_is_visible`, read after
  `lv_obj_update_layout` so a screen just pushed counts as laid out. It rings the first control in view when the focused one
  is off the glass, and reports the key up until it comes up, so nothing moves or is pressed. The tick and the key observer have run already, in `ReadKeys`; a held UP or
  DOWN steps on, since each step is a release and a fresh press. The touch read hook (`touch.cpp`): a contact that begins
  takes the ring off and leaves the place. Each records which input came last — a button press, a hold of OK
  (`OnHold`), or a touch — which `Focus` reads when no input is being read. `tests/host/focus_rules_lvgl_test.cpp` drives
  both through LVGL's keypad and pointer.
- **Slide-off** (`touch.cpp`): the control a contact pressed is found as LVGL finds it when the contact begins. At the lift,
  if no scroll took the contact and the finger is past the control's hit area (`lv_obj_get_click_area`) and `spacing.md`,
  the control hears `LV_EVENT_PRESS_LOST` and `lv_indev_reset` makes LVGL forget the contact, so no `LV_EVENT_RELEASED` and
  no `LV_EVENT_CLICKED` reach it (WCAG 2.5.2). It holds for every `lv_button` and every focus stop — the rows, the keys —
  and for what `CancelOnSlideOff` opts in (the range slider), marked with `LV_OBJ_FLAG_USER_1`. Decided at the lift, not
  as the finger moves, so a drag a list view's swipe or the page has not yet claimed stays theirs. The root's press lock
  stays: a press keeps its control however far the finger slides.
- **A widget that moves focus by hand uses the helpers** in `router.h`, so the ring follows one rule:

  | Helper | What it does |
  | --- | --- |
  | `Focus(obj)` | Moves the place to `obj`; ringed when the buttons are the input being read, or with none being read were the last given — the sheet's chosen row, the dialog's first button, the keyboard's first key |
  | `Ring(obj)` | Moves the place and rings it whatever the input, in the bound group only |
  | `ClearRing()` | Takes the ring off the bound group's focused control and keeps the place; not while editing |
  | `SetHiddenHandingFocus(obj, hidden, next)` | Hiding the focused control, or one inside `obj`, hands the place to `next` first, ringed only if it was — the text input's cross |
  | `DeleteHandingFocus(obj, next)` | The same, then deletes `obj` |
  | `Hold(&slot, obj)` | Keeps `obj` in `slot` until LVGL deletes it, when the slot becomes nullptr; the slot outlives the object, or lets go of it first |
| `CancelOnSlideOff(obj)` | Opts a control that is neither a button nor a focus stop into slide-off (below) |

- **Holding OK is the router's alone** — `Init` sets `lvgl_display::SetBackHandler` once and nothing else sets it; what an
  overlay does on a hold is its `escape`, which the chain calls.

### Overlays

**An overlay stands over the top screen and takes the buttons while it is open; it is not a screen, so the screen under it
keeps its objects and timers and hears `OnCovered`, never `OnExit`.** The router keeps the open ones in the order they
opened, up to `router::kMaxOverlays` (four); it builds and draws nothing of them.

| Call | What the router does |
| --- | --- |
| `OpenOverlay(&overlay)` | Notes the group bound now and whether its focused control wore the ring, takes the ring off it (the group still names it), makes the overlay's group — wrapping, bound to the buttons and LVGL's default — and loads `overlay.screen` when it has one; the first overlay that covers tells the screen `OnCovered(true)`. Called before the overlay builds, so its controls join its group as they are made |
| `CloseOverlay(&overlay)` | Off the stack wherever it is; the group it opened over is bound again, the ring put back on its focused control only if it showed when the overlay opened, and the overlay's group deleted. A full-glass overlay (`overlay.screen`) loads the screen it opened over and calls `lvgl_display::RequestFull` — closing the keyboard is a full refresh (DESIGN → Motion). The last covering overlay to close tells the screen `OnCovered(false)`. Called before the overlay deletes its objects |
| `DismissOverlays()` | Each open overlay's `dismiss`, topmost first, answering nothing; one whose `dismiss` leaves it open is closed by the router |
| `OverlayOpen()` | Whether any is open |

- **One closed from under another** hands what it stood on to the one above it, so a dialog over a sheet over a page always
  closes back to the sheet, and the sheet to the page.
- **The widgets on it** are the select sheet and the dialog, built on the screen they cover behind a full-glass catcher that
  eats a touch outside them, and the keyboard, a full-glass overlay with its own screen. Each holds its `router::Overlay` in
  its own state and closes it from that state's delete event too. A screen deleted under it never leaves it on the stack.
- **A covered screen stops what it does on its own**: the deck's home stops the mascot's stage in `OnCovered(true)` and,
  uncovered, starts it again and draws what changed (`home_screen.cpp`).

### The status line

**News that asks nothing — "Card read.", "No card." — is said with `router::Say(kind, words)`, which draws it in the band the
top screen reserved and sounds it by its kind; the router keeps the state and the screen only opts in** (DESIGN → Components →
The kit; DESIGN → Layout → Regions).

| Call | What the router does |
| --- | --- |
| `widgets::MakeStatusLine(parent)` | A screen's opt-in, called in `OnCreate` after its title bar: the band's zone (`spacing.list-row-height`, no stop, no press, no fill), its words label and its lower rule, which it hands to `router::AttachStatusLine`; the router keeps them with the screen's entry. A screen with none has no band |
| `Say(kind, words) -> StatusId` | Replaces the line showing — the newest wins, no queue — with the words copied (cut at `kStatusBytes`) and sets the band: the label's text, the rule shown, one partial refresh. `kSuccess` and `kError` play `lvgl_display::Cue::kSuccess` and `kError` first, as the words are set; `kInfo` is silent. The same words and kind again draw nothing and return the same id, but still sound their kind: a press always hears its outcome. Returns 0, logged, when the top screen has no band or the words are empty |
| `Clear(id)` | Retracts the line that id names, if it is still the one wanted: a stale id, a replaced line or another screen's does nothing. The band goes white, silently |
| `Push`, `Pop`, `GoTo`, `PopToRoot` | Clear the line first — the band of the screen on top is left white, and held news is dropped — then enter the new top's band, so a screen comes back white. No refresh of its own: the screen change is one |

- **An overlay holds the band still.** While any overlay is open `Say` and `Clear` only change the wanted line; when the last one
  closes (`CloseOverlay`) the band is brought to it — drawn and sounded then, not when raised. A line said and retracted under
  an overlay is never drawn nor heard; one said under an overlay that a screen change dismisses is dropped, since the change
  clears before it dismisses.
- **A screen with no band ignores news**, and says so in the log: nothing is drawn and no sound is made for a line never seen.
  The band is a screen's own, not a global one, since DESIGN → Layout → Regions reserves its 80 px only on the screens that can
  get news. `Say` from a screen's `OnCreate`, or from the one leaving in its `OnExit`, returns 0 and logs that no screen is entered.
  The change clears the line before either runs, and the new screen is not on top yet. Say from `OnEnter` or later. The log prints
  the length and kind of a line, never its words.
- **The sound crosses `lvgl_display`**, as the at-end sound does: the router cannot reach `devices` (E1–E5), so it asks
  `PlayCue`, and `app_shell`'s cue player maps `kSuccess` and `kError` to `devices::Play(Word::kSuccess)` and `kError`.
- **The rules need no LVGL**. `status_rules.h` (`StatusState`) holds the wanted and the drawn line, the ids and the copy cap
  (`kStatusMaxChars`, 60, counted in characters). It answers each step as draw, blank or nothing, with the sound.
  `status.cpp` applies it to the band's objects. `tests/host/status_rules_test.cpp` checks the rules.
  `tests/host/status_line_lvgl_test.cpp` checks the band's layout and the router's behaviour on LVGL's real objects.

### Routes

- **A route is an id and a factory** (`route.h`): `{"deck.settings", router::NoParam<SettingsScreen>}`. Ids are lowercase, unique
  and dotted under their feature (`deck.settings`, `deck.wifi`); a factory returns nullptr to refuse a param, and
  `NoParam` refuses any.
- **A feature registers its table in a `kBoardUp` boot step** (§3), so its routes exist before home is drawn. A table with
  a taken or empty id is refused whole. `PushRoute` and `GoToRoute` answer `ESP_ERR_NOT_FOUND` for an unknown id and
  `ESP_ERR_INVALID_ARG` for a refused param, and the glass does not change.

### Who calls it

- **app_shell** calls `Init` and `SetRoot` for home; **features** push and pop their screens, register their routes and say
  their news (`Say`, `Clear`); **widgets** open and close their overlays and make the status line's band. The router reaches `lvgl_display` to bind a group, take holding OK, ask a full
  refresh and sound the status line's news, and never `ui` or `widgets`: a screen styles its own root, an overlay builds its own objects.
- **Never `lvgl_display`, `ui`, `board`, `devices` or `app_hooks`** — `lvgl_display` reaches the router only through the
  back handler and the read hooks it is given (`SetKeyReadHook`, `SetTouchReadHook`), and `app_hooks` carries no router
  type (E2).
- **Every call holds the LVGL lock** — from an LVGL event or timer, which hold it, or between `lvgl_display::Lock()` and
  `Unlock()` on another task, as the bench console's `clean` and `key` words do. The router takes no lock of its own.

---

## 8. The technology stack

**C++ on ESP-IDF 6 with LVGL 9 runs on the board; the host tests build the same UI code with the computer's own
compiler; Python runs the kit and the bench, never the device.** The table names each piece by major version; the
exact one is in the manifest or the tool's pin, never restated here (DOCUMENTATION_GUIDELINES §4.4). Dependency rules and
how a version changes are §5.

| Part | Technology | Version | Why | Not used for |
| --- | --- | --- | --- | --- |
| The firmware's own code (`main/`, `components/`) | C++, the standard ESP-IDF's compiler defaults to | `gnu++26` on GCC 15 (ESP-IDF 6's toolchain) | `constexpr` tokens and tables checked at compile time, classes for screens and widgets, the standard library's containers | Exceptions and RTTI — both off in `sdkconfig`, so a throw is a fault and code returns `esp_err_t` |
| Vendored drivers, generated fonts and marks, LVGL itself | C | `gnu23` | What Seeed's drivers, `lv_font_conv` and LVGL are written in | New firmware code, which is C++ |
| The SDK: build, FreeRTOS, drivers, the component manager | ESP-IDF | 6.1 series (`main/idf_component.yml`) | Espressif's own SDK for the ESP32-S3; its build composes the components | Anything a managed component or our own driver does better — the display has its own drivers (§5) |
| The screens | LVGL | 9 (`main/idf_component.yml`) | Widgets, layout, groups and the input model the router builds on | Driving the glass: `lvgl_display` owns the panel, touch and buttons; and motion, which only the mascot and stepped lines play (DESIGN → Motion) |
| The link's JSON | `espressif/cjson` | 1.7 (`main/idf_component.yml`) | ESP-IDF 6 ships no JSON library; the agent deck's link parses the bridge's records with it (STICKY_AGENT_DECK §10) | Anything but the link's records |
| Wi-Fi and the clock from the network | ESP-IDF's `esp_wifi`, `esp_netif` and its SNTP client | ESP-IDF's | The agent deck joins the Mac's network and sets its clock from it (STICKY_AGENT_DECK §12) | The link to the bridge over the network, which is `net_server`'s |
| The link over Wi-Fi: TLS and the deck's name on the network | ESP-IDF's `esp-tls` and mbedTLS (TLS 1.2, a self-signed ECDSA P-256 certificate the bridge pins); `espressif/mdns` | ESP-IDF's; mdns 1.14 (`components/net_server/idf_component.yml`) | The agent deck's own link, unchanged, so the bridge on the Mac needs nothing new (STICKY_AGENT_DECK §12.7) | A certificate from a CA: the bridge pins this one |
| LVGL's task, tick and lock | `espressif/esp_lvgl_port` | 2 (`main/idf_component.yml`) | The standard way to run LVGL under FreeRTOS | Display, touch and buttons — it has no e-paper path |
| Touch, fuel gauge, clock | Seeed's `gt911`, `bq27220`, `pcf8563` | Seeed's commit (§5) | The vendor's tested drivers for the board's parts | Edits: they are kept as Seeed ships them |
| The e-paper panel | Our `epaper`, `ssd1677`, `ssd2677` | — | Seeed's sequences, with our own plumbing and the scans (STICKY_EPAPER_WAVEFORMS) | — |
| Host tests (`tests/host/`) | C++ with the computer's compiler, LVGL built for the host | C++20 (`tests/host/run.sh`) | The UI and its rules run in seconds with no board | The board's toolchain, timing or glass: a host render is the frame asked for, not the ink |
| Fonts | Bitcount Single, compiled one bit a pixel by `lv_font_conv` | `lv_font_conv` 1.5 (`components/ui/fonts/bitcount/make_fonts.sh`) | The design's typeface at each role's size, in the glass's one bit | Run-time font loading: every size is compiled in |
| The kit, bench and generators | Python | 3.9 or newer, standard library only | Scripts every developer machine already runs: checks, the flash and boot scripts, the marks' and logo's generators | Anything on the device |

## 9. Browser flashing

**A release is three files in `dist/`, written by the `launchpad-dist` skill's `make_dist.py` from a clean commit,
that Espressif's [esptool-js](https://espressif.github.io/esptool-js/) writes to the device from Chrome or Edge over Web
Serial.** Written at their offsets with **Erase all** unticked, they erase nothing, so the device keeps what it holds in
NVS. The script writes the repo README's Flash from the browser section from the release's manifest.

| Path | Holds |
| --- | --- |
| `dist/sticky.toml` | ESP Launchpad's minimal-flasher config: `chip = "esp32s3"`, the three parts as `raw.githubusercontent.com` URLs and their offsets — kept for the day Launchpad lists the CH343P |
| `dist/sticky/bootloader.bin`, `partition-table.bin`, `agent-jam.bin` | The parts, copied from `build/` under stable names; the app is `build/agent_jam_sticky.bin` |
| `dist/sticky/launchpad.md` | The text Launchpad shows beside the flash (`readme.text`) |
| `dist/manifest.json` | The version, the commit, ESP-IDF's version, each part's offset, size and SHA-256, the Launchpad link |
| `dist/README.md` | The steps with esptool-js, the files with their addresses, and why Launchpad cannot see the device |

- **The parts and their offsets are the build's own, read from `build/flasher_args.json`** — the bootloader at
  `0x0`, the partition table at `0x8000`, the app at `0x10000` today; the script never hard-codes them.
- **Never one merged image** — `partitions.csv` puts `nvs` at `0x9000`, between the partition table and the app,
  and a merged image pads that gap, so writing it would wipe NVS. NVS holds the Wi-Fi network and its password, the
  bridge's pairing key, the device's own TLS key and certificate, and its settings — Sound, Invert screen, Auto sleep,
  the time zone and the Wi-Fi switch ([STICKY_AGENT_DECK §11.2](STICKY_AGENT_DECK.md#112-the-settings-kept),
  [§12](STICKY_AGENT_DECK.md#12-wi-fi)). `make_dist.py` refuses a part that would land on the `nvs` range it reads
  from `partitions.csv`.
- **esptool-js, never ESP Launchpad** — Launchpad's port picker asks the browser only for the USB chips it lists
  (`src/lib/serial.ts` in espressif/esp-launchpad), and the device's CH343P, `1a86:55d3`, is not one of them: it shows
  "No compatible devices found" on its one-click page and its DIY page alike. esptool-js asks for any serial port.
- **esptool-js erases nothing unless asked** — the three files at their offsets, each row's address set over its
  default `0x1000` (the ESP32's bootloader address, not the ESP32-S3's), Flash Mode, Frequency and Size at
  **keep** — the files carry the build's own — and **Erase all** unticked. An update keeps everything in NVS. Its
  **Erase Flash** button, or **Erase all** ticked, wipes it: the device then joins Wi-Fi and pairs with the bridge again,
  with a new certificate for the bridge to pin. A clone writes the same three parts with `tests/bench/flash.py`.
- **After Program the device does not start until Disconnect and a replug or the reset pinhole** — the log ends at
  "Hard resetting via RTS pin..." and the glass stays unchanged (seen on a V1.0, 2026-11-29). The likely cause is the
  CH343P's DTR and RTS lines, held in reset while the browser keeps the port open `[D]`. They reach `CHIP_PU` and
  GPIO0 through Q3 and Q4 (`tests/bench/boardport.py`). Whether esptool-js leaves RTS asserted until Disconnect is not
  measured `[?]`.
- **The app goes at `0x10000`** — the build's own offset; at `0x1000`, esptool-js's default for a new row, the app
  lands over the bootloader, the partition table and NVS, and the device does not start until it is erased and flashed
  again (seen on a V1.0, 2026-11-29).
- **The download links work only once the repo is public and `dist/` is on `main`** — they point at
  `raw.githubusercontent.com`, which serves a private repo's files to nobody without a sign-in. Until then, a local
  `dist/`.
- **A release matches a commit** — the script refuses uncommitted changes to `components/`, `main/`,
  `CMakeLists.txt`, `sdkconfig.defaults`, `partitions.csv` and `dependencies.lock`; `--allow-dirty` is for a local try
  and marks the version `-dirty`. The image is built from the untracked `sdkconfig`, so the script also refuses one
  where any option `sdkconfig.defaults` sets reads otherwise, and names the first. `make_dist.py --check`,
  `verify.py run`'s `dist` check, fails a `dist/` whose files differ from the manifest or whose firmware changed since
  its commit. That check runs when `dist/`, the skill or `README.md` changes, not on a firmware change, so a firmware
  commit leaves `dist/` stale until the next release run.
- **No secret ships** — `dist/` holds no NVS image, no `sdkconfig` and no log; the script refuses flash encryption or
  secure boot in the config, a Wi-Fi name or password in a Kconfig value, and a PEM private key in a part. The
  device makes its TLS key once, on the device, and keeps it in NVS, so the image carries none.
- **The device's USB-C is a WCH CH343P** ([STICKY_HARDWARE_SPECS §4.2](STICKY_HARDWARE_SPECS.md#42-devices)), seen on a
  Mac as `/dev/cu.wchusbserial*`; if no port appears, install WCH's CH34x driver. Download mode needs no button: the
  CH343P's DTR and RTS reset the chip into it ([STICKY_HARDWARE_SPECS §1.1](STICKY_HARDWARE_SPECS.md#11-pins-and-boot)).

## 10. The Sticky Playground

**Agent Jam's entry in Seeed's Sticky Playground is the community firmware `agent-jam`: a firmware-only package of the
release in `dist/`, which the Playground's card installs from the browser once Seeed publishes it.** The entry is
`firmwares/agent-jam/` in Seeed's registry,
[Seeed-Projects/reterminal-sticky-playground-registry](https://github.com/Seeed-Projects/reterminal-sticky-playground-registry).
Its first version, 0.1.0, is
[pull request #159](https://github.com/Seeed-Projects/reterminal-sticky-playground-registry/pull/159), opened
2026-11-29. Seeed's rules for an entry are their
[contributing-firmware.md](https://github.com/Seeed-Projects/reterminal-sticky-playground-registry/blob/main/docs/contributing-firmware.md);
the steps for a new version are the
[launchpad-dist](../.agents/skills/launchpad-dist/SKILL.md) skill's.

| File in the entry | Holds | Written by |
| --- | --- | --- |
| `firmware.json` | The card: name, category `productivity`, summary, description, tags, author ALXV Labs, origin, the source, issues and README links, the license `GPL-3.0`, compatibility, the install notes, and each version newest first | By hand once; `make_dist.py --seeed` adds each version |
| `README.md` | What it does, setup with the Agent Bridge, the controls, the package's origin and hashes, the install, the device test record | By hand, each version |
| `assets/preview.jpg` | A photo of the overview on a reTerminal Sticky, 900 x 1200 | By hand, once |
| `firmware/<version>/` | The three parts from `dist/sticky/` and Seeed's `manifest.json`: offsets in decimal, sizes, SHA-256, `flashSize` `32MB`, `dio`, `80m`, the erase prompt on a new install | `make_dist.py --seeed` |

- **Firmware-only, not a source contribution** — the package is the bytes already tested from `dist/`, at the commit
  `dist/manifest.json` names. Seeed's other route copies the project into their repo and builds it in their CI, whose
  image would differ from the one tested and would need the whole tree copied again for each version.
- **A version is published once** — Seeed keeps every version and never replaces one, so a new release raises
  `PROJECT_VER` in `CMakeLists.txt` (the version the boot log and `dist/manifest.json` report as `app_version`)
  before it is packaged; `make_dist.py --seeed` refuses a version the entry already has.
- **The registry clone sits beside this repo** — `../reterminal-sticky-playground-registry`, its `origin` the fork
  `alxv2016/reterminal-sticky-playground-registry` and its `upstream` Seeed's. Pushing and opening a pull request are
  the person's word.
- **Each version is tested on both boards from the package itself before its pull request** — Seeed's template asks
  for first boot, the main workflow, the buttons and touch, a reboot that keeps what is saved, a USB reconnection and
  a second install; the results go in the entry's `README.md`.
- **Seeed's flasher asks to erase on a first install** — `new_install_prompt_erase`; the install note in
  `firmware.json` says to accept it on a first install and skip it on an update, which keeps NVS (§9).
- **The flash size is `32MB`** — the reTerminal Sticky's flash
  ([STICKY_HARDWARE_SPECS §2](STICKY_HARDWARE_SPECS.md#2-firmware-facts)); Seeed's `create:manifest` tool writes
  `16MB` unless told otherwise.
- **The flash mode is `dio`, though the board runs QIO** — when QIO is chosen, ESP-IDF writes `dio` into the image's
  header and the bootloader then switches the flash to QIO (`ESPTOOLPY_FLASHMODE` in its `esptool_py` Kconfig: "dio
  mode for QIO/QOUT, bootloader then upgrades"). `build/flasher_args.json` gives `dio`.
- **The preview carries no EXIF** — a phone's photo holds where and when it was taken and the phone, which a public
  pull request would publish; the preview keeps only the image and its colour profile.
- **Seeed's flasher on the CH343P is not yet seen** `[?]` — ESP Launchpad's picker cannot see the chip (§9), and no
  install through Seeed's flasher has been tried.

**Version 0.1.0 on the target, 2026-11-29:** installed twice on a V1.0 and twice on a V2.0 by
`tests/bench/flash.py`, pointed at the package's three parts and their offsets, with no erase; every boot clean. The
person answered a permission request and a question on each board, and confirmed the buttons, touch and their
settings kept. Each linked to the bridge over USB and, unplugged, over Wi-Fi; the V2.0, paired before its installs,
linked over Wi-Fi after them with no new pairing.
