# Agent Jam Sticky — Agent Deck

How the agent deck's screens are built on the Sticky. It covers the model and the mock day, the startup screen and the carousel that own home, the needs-you list, the request and the question, the closed-request page, the settings and the Wi-Fi page. It covers standby and the off frame, the focus walk, and what is left to the link. People read it before they change a deck screen or port the link. Coding agents read it before they touch `components/agent_deck`. Source of truth: `components/agent_deck/`, the code. Related: [APP_ARCHITECTURE §7](APP_ARCHITECTURE.md#7-screens-routes-and-focus) for the home seam and the router, [DESIGN.md](../DESIGN.md) for every value and rule, [STICKY_DESIGN_TOKENS §13](STICKY_DESIGN_TOKENS.md#13-claudes-mascot) and [§14](STICKY_DESIGN_TOKENS.md#14-the-agent-deck-ports-additions) for the mascot and the kit's deck additions.

**Stability.** Code comments cite this doc's `§n`. Do not renumber; add new material under the next free number. `AGENT_DECK n` in a comment is the agent deck's own doc, section n, in its repo (`claude-agent-deck-3`, read only). The Sticky's screens are drawn from its elements, words and order.

| § | Section | Look here for |
| --- | --- | --- |
| 1 | [The shape](#1-the-shape) | The parts and which owns what |
| 2 | [Rules](#2-rules) | What the screens keep |
| 3 | [The model and the mock day](#3-the-model-and-the-mock-day) | The records, the observers, the day the mock plays |
| 4 | [The screens](#4-the-screens) | The startup screen, the carousel, the list, the request, the question, the closed page, the settings, the Wi-Fi page, standby, the off frame, the stepped lines |
| 5 | [Leaving, routes and the bench](#5-leaving-routes-and-the-bench) | Where each screen leaves to, the routes, how to reach each by the console's `key` word |
| 6 | [The mascot and its sounds](#6-the-mascot-and-its-sounds) | The move each state plays, how it is heard |
| 7 | [Decisions](#7-decisions) | Why the walk, the stop and the closed page are shaped so |
| 8 | [Traps](#8-traps) | Symptoms and their causes |
| 9 | [Open items](#9-open-items) | What the person or the next stage settles |
| 10 | [The link](#10-the-link) | The bridge's records in and the answers out on the cable: the line, the protocol, the role, the lost link, the mock |
| 11 | [The battery, the settings kept and the clock](#11-the-battery-the-settings-kept-and-the-clock) | The gauge read, the settings in NVS, the RTC in UTC and the time zone, setting the time |
| 12 | [Wi-Fi](#12-wi-fi) | Joining the Mac's network from the deck on the cable, the network kept and rejoined, the joined page's facts, SNTP, the constants; the pairing and the link over Wi-Fi |
| 13 | [Auto sleep](#13-auto-sleep) | When the deck light-sleeps on battery, how it settles, what wakes it, the waking press, the board's pins through sleep |

---

## 1. The shape

**The deck is one feature, `components/agent_deck`, that claims home and registers six routes; every screen reads one model, and the link to the bridge writes it (§10), the radio its Wi-Fi record (§12), the mock day only from the console.**

```mermaid
flowchart LR
  L[deck_link: the bridge on the cable] -->|SetAgent, OpenRequest…| D[deck_model]
  M[deck_mock: the day, from the console] -.->|the same calls| D
  F[deck_wifi: the radio, the bridge's Wi-Fi records] -->|SetWifi| D
  D -->|observers| H[home: splash, carousel]
  D -->|observers| W[deck.waiting]
  D -->|observers| R[deck.request, deck.question]
  H -->|flow| R
  W -->|flow| R
  R -->|Answer, AnswerQuestion| D
```

| File | Holds |
| --- | --- |
| `agent_deck.cpp` | `Install()`: claims home (`app_hooks::ClaimHome`), registers the routes and the deck's sounds in a `kBoardUp` step, and starts the link and the radio in `kReady` steps: the queue off the cable's reader task and its drain on LVGL's (§10.1), then Wi-Fi (§12) |
| `deck_wifi.h`, `.cpp` | The Wi-Fi page on the real radio: the page's asks, the bridge's Wi-Fi records and `components/wifi_station`, the network kept and rejoined, SNTP; the pairing, and `components/net_server` started and stopped with the network (§12) |
| `deck_store.h`, `.cpp` | The settings kept in NVS and the time zone's TZ (§11) |
| `deck_link.h`, `.cpp` | The link to the bridge: the line's framing and CRC, the hello, each record into the model, the answers out and their resends, the lost link (§10) |
| `deck_model.h`, `.cpp` | The records, the queue, the observers, the settings, the battery, the Wi-Fi record and its asks, the standby page's state |
| `deck_rules.h` | The rules with no LVGL: the words, the page order, the count, the moves, where a request leaves to, the battery's words, the zones, the standby page's words, the list avatars' pick |
| `deck_mock.h`, `.cpp` | The deck's made-up day as C structs, played on one `lv_timer`; the battery's readings; the radio and the Mac that answer the Wi-Fi page and Connect |
| `deck_flow.h`, `.cpp` | The routes' ids, which request opens from where, where it leaves to |
| `settings_screen.cpp`, `wifi_screen.cpp` | The settings; the Wi-Fi page in each of its stages |
| `home_screen.cpp` | The startup screen, then the carousel: the overview and a page per agent, or the standby page in their place |
| `waiting_screen.cpp`, `answer_screens.cpp`, `closed_page.cpp` | The needs-you list and its avatars' idle cycle; the request and the question; the closed-request page |
| `off_frame.h`, `.cpp` | The frame the glass keeps while the deck is off (§4.10) |
| `deck_stage.cpp`, `deck_clock.cpp`, `deck_ui.h` | A page's mascot and its voice; the clock; the shared places and containers, and `Step`, the stepped line (§4.11) |
| `logo.c`, `make_logo.py`, `agent_jam_logo.png` | The startup logo at one bit, its regeneration script and its art |

The mascot's voice (`components/mascot_voice`) and the way the board leaves (`components/power_leave`, §4.10) are shared components, so the deck includes no other feature's header (APP_ARCHITECTURE §2, E4). The home seam is `app_hooks::ClaimHome` (APP_ARCHITECTURE §7).

---

## 2. Rules

- **Every control is the kit's** — a screen builds layout with plain objects and every button, chip, row, card, bar, dot and icon from `components/widgets` (DESIGN → The kit). A screen that needs a control the kit lacks adds it to the kit first; the deck's own additions are the small chip, the link indicator, the stacked status block, words one size down, the swipe page (§4.2).
- **Every value is a token** — a position is a sum of tokens in `deck_ui.h` (`kMascotY`, `kFootTop`, `kDotsTop`, `kAnswersTop`, `kReviewTop`), never a literal.
- **A one-line field too long for its room steps, and stands in whole words once it has made its passes** — `Step` in `deck_ui.h`, or the list row's and the network row's opt-in. Each has a key so a page built again keeps a pass under way (§4.11; DESIGN → Exceptions → Stepped lines on the deck's screens).
- **The mascot is drawn in front of every element of its page** and passes over them; nothing moves out of its way (DESIGN → Exceptions → Claude's mascot on the deck's screens).
- **A covered or left screen stops** — its timers, its subscription and its mascot's loop stop in `OnExit`, and run again in `OnEnter` (DESIGN → Motion → Waits and things that update on their own).
- **Nothing updates faster than `motion.self-update`** — the state chip counts its time on every 5 s; the clock follows the minute.
- **A screen opens with no ring**, except where a control appears — the overview's count, Review — which rings as it appears (§4.2).
- **Holding OK is Dismiss** on the request, the question and the list; the carousel holds nothing (DESIGN → Focus and input).
- **A swipe up or down begun anywhere on a paged screen turns it** — the Wi-Fi page's lists, the settings, the request's text, the question's cards and the needs-you list (one page, so `sound.at-end` answers), from the heading, the empty room or a control, which the swipe does not press (`widgets::ClaimPageSwipe`; DESIGN → Layout → Paging; the person, 2026-11-26).
- **A request ends on the agent that asked** (AGENT_DECK 4.7; §5).
- **Made-up names only** — the mock day's agents and hosts are the deck's own examples.

---

## 3. The model and the mock day

### 3.1 Records and the queue

**The model keeps the deck's records in the shape the link calls: agents, usage, queued requests and questions, the link.** Its calls are AGENT_DECK 6's: `SetAgent`, `RemoveAgent`, `SetUsage`, `OpenRequest`, `OpenQuestion`, `CloseRequest`, `SetLink`. A lost link calls `Forget`: everything forgotten and what is open closed as timed out, standby as it is. The snapshot's `reset` calls `Reset`, which is `Forget` and the deck off standby. The bridge's hello calls `BridgeHello`, which holds the connected cue until `reset` or `standby` says the deck's role; `kLinkAnnounced` is its moment (§10). Agents stand in arrival order, twelve at most; a thirteenth takes the oldest idle agent's place, else the oldest done one's, else is refused. The queue holds four. A fifth `OpenRequest` returns false and is left to the terminal. A screen's answer leaves the queue and goes to the listener the link sets (`SetListeners`). The agents', the queue's and the Wi-Fi record's tables live in PSRAM (`lvgl_display::InPsram`, APP_ARCHITECTURE §2), as do home's and the mock's state: only the LVGL task touches them. `Answer(id, allow)` answers a request. `AnswerQuestion(id, part, chosen)` answers a question, with `chosen` 0 leaving it to the terminal.

### 3.2 Observers

**A screen subscribes in `OnEnter`, unsubscribes in `OnExit` and reads the model again when a change comes or when it enters.** The `Subscribe` call takes a function and a user pointer. `kMaxObservers` is five: only the screen on top listens, since a screen pushed over another takes it out through `OnExit`, so the top screen, one leaving, and the buzzer following the sound setting leave room. A change says its event and the id, and for an agent whether it is new and the state it had. A page covered by a request misses nothing, since it rebuilds from the model as it comes back.

### 3.3 The mock day

**The mock plays AGENT_DECK 18's day — 180 s, looping — as C structs calling the model, on one 100 ms `lv_timer`.** It starts from the console's `mock` word, for the bench and the screens' tests (the person, 2026-11-26), and the day's first step brings the link up. Each step is a record at its time into the day. A step marked `kOpen` is sent only while its request still waits (the timeout or the terminal's answer the bridge would report). A request's id is made unique per loop, so one day never answers another's. An answer from a screen is heard a tick later, as the deck's mock hears it. The agent then goes back to work: on the same tool when allowed, thinking when denied. The battery reads `Charging • 62%` at the start, 73 % at 80 s and `Charged • 84%` from 110 s, off the charger. The day ends on standby. At 158 s the bridge puts the deck on standby, and the next 22 s are the standby page. Connect is answered with the snapshot 3 s on, which begins the day again. Left alone, the loop's own snapshot at 180 s ends it. The Wi-Fi page is answered by the mock's radio and Mac (§4.8). `tests/host/deck_model_lvgl_test.cpp` plays the day on a fake clock, step by step, loop after loop.

---

## 4. The screens

### 4.1 The startup screen

**The mascot says hello in the home view's place — `MascotMove::kHello`, the wave's first hand once, no flapping, the deck's entrance — and under it, centred, the Agent Jam logo, `Designed for Creators` and `ALXV Labs`; once the hello has played, home hands over.** The logo and its line are one group, the line `spacing.md` under the logo; `ALXV Labs` stands `spacing.xl` under the group, between the words' own boxes. The hello and its hold begin when the screen's first frame — a full refresh, about 1.6 s on a V1.0 — is on the glass (`LV_EVENT_REFR_READY`), so the whole hello reaches the glass. The hold is `motion.startup-hold`, 2 s, never less than the hello's `widgets::kMascotHelloMs`, 1.8 s (the person, 2026-11-26: it waves before it goes home, a simple wave without the flapping). The logo is `agent_jam_logo.png` at twice its size, 310 × 70, one bit. `make_logo.py` regenerates `logo.c`, standard library only. The hold pauses while another screen covers home and resumes with what is left. The hand-over builds the carousel in place of the startup screen and asks a full refresh, so the logo leaves no ghost.

### 4.2 The carousel

**One mascot stands in the place the home view gives it; the overview and a page per agent are built from the model around it.** The page is one `widgets::MakeSwipePage` (a sideways swipe turns one page, decided on the lift, and wraps round as the dots do; with the overview alone `sound.at-end` sounds). The clock is top-right. The chip's bottom stands `spacing.md` under the jump's headroom and `spacing.lg` lower than the first mock; a name above it stands `spacing.sm` over it, centred, in `title`. A name, a doing line or an `in <session>` line too long for its room steps along its words instead of ending in dots (§4.11).

| Page | Says |
| --- | --- |
| Overview | The count chip (`1 needs you`, `2 working`, `3 done`, `Connecting…`); `Usage 42%` in `title` over the lead bar, `Weekly 17%` in `caption` over the other, each reset line right-aligned under its bar in quiet words |
| A session | The name over the state chip (`Working for 4m`); under the mascot `Context 63%` in `title` over the lead bar where the overview's Usage window stands, so the bar never shifts between pages; its tokens right-aligned under it in quiet words; then the doing line, `spacing.sm` on, where the overview's Weekly starts |
| A sub-agent | The task over the chip; the doing line, `in <session>`, then its tokens in quiet words, `18.4k tokens used`, `spacing.md` under it, and no line at 0 tokens — not its type, which the bridge most often gives as its name, the title already (the person, 2026-11-27) |
| A Needs you page | Review, the kit's action button, centred in its one place, its ring `spacing.md` over the page dots, only while a request of the agent's is queued |

**The state's time counts on every 5 s** (`motion.self-update`) — seconds under a minute, then minutes, hours and days. The person's "counted in minutes, no faster than the self-update" reads as that: a page never counts faster than 5 s, and past a minute counts in minutes.

**The walk reaches the foot from any page; the page dots, opened with OK, turn the pages.** The focus group holds, in order, the page's stop when it has a control, the page dots' stop, then the foot's four icons. UP and DOWN walk it and never turn a page (the person, 2026-11-27: "I don't like forcing users to go through ALL the pages before they can reach the button icons"):

- DOWN from the page's stop reaches the page dots, then the foot's Wi-Fi icon, the sound toggle, Settings and Power; DOWN from Power wraps to the page's stop, or to the dots on a page with nothing to press, and UP from there to Power. The page does not change (DESIGN → Layout → Paging).
- **The dots work as the range slider does** (the person, 2026-11-27: "users click to \"activate\" it and up and down moves its they click again to escape it"). OK opens them and their ring becomes the slider's, at `spacing.stroke.edit`, `spacing.focus-offset` outside them (the person: "focus ring should behave just like the slider"), reaching 6 px clear of the foot's icons. Open, DOWN turns to the next page and UP to the one before, wrapping round with the tick alone: DOWN on the last page turns to the overview, UP on the overview to the last page (the person, 2026-11-27: "on the last dot it should wrap to the first"). OK closes them on the page they turned to, and holding OK closes them and turns back to the page they opened on. A page turned to from the open dots does not ring its control, nor does a request arriving while they are open: UP reaches it once OK has closed them. The dots' stop is the dots' own box, so the ring stands `spacing.focus-offset` off them all round (the person, 2026-11-27: "the focus offset should be even all around the dots"); closed, it stands `spacing.sm` clear of the foot's icons, and the open ring 6 px. With only the overview the dots and their stop are hidden, and the walk skips them; the dots hidden under the focus, open or not, close and give it to the page's stop, or with none to the foot's Wi-Fi icon (`router::SetHiddenHandingFocus`).
- **The page's stop** stands over its control when the page has one — the overview's count while a request waits, Review — so the ring is the control's, and OK on the stop presses it, the first press only showing the ring. A page with nothing to press has no stop: it is hidden, the walk skips it, and the page dots say where the person is (the person, 2026-11-27, on DOWN from Power landing on an invisible stop). Hidden under the focus, it hands it to the dots with no ring, though the control wore one: the dots' ring shows only once a key moves to them, the first press showing it (the person, 2026-11-27: "it shouldn't be focus until the user navigates with the key"); a page arrived at by the keys or a swipe leaves the focus on the dots. The control itself is out of the group, so the walk's order is the page's own, and a tap on it works as on any button.
- **A control rings as it appears** — a page turned to, a request arriving, home entered or uncovered: one press of OK opens what waits. A touch takes the ring off, as everywhere.

**The foot** is the bridge link, an indicator on the left edge with no box, no hit area and no place in the group. The Wi-Fi, sound, settings and power icon buttons stand flush right, `spacing.sm` apart, Power last at the right edge. The page dots stand centred `spacing.md` over it, hidden while only the overview shows. The sound toggle is the same tonal tile on and off, its glyph alone the state — the speaker with waves or with a slash (the person, 2026-11-26: "it shouldn't change color"). It flips `model::SoundOn` — the setting the settings' Sound row shares — and the whole buzzer follows it. Off, `devices::SetMuted` silences every sound: the press tick, the ten words and the mascot's voice. Wi-Fi and Settings push `deck.wifi` and `deck.settings` (§4.7, §4.8). **Power** is the same tonal icon button as they are, named `Turn off`, a stop in the foot's walk, and turns the deck off at once with no confirmation (§4.10).

**Events the mascot answers**, where the person is looking. A skip answers an agent that joins (the overview, never the first). A celebrate answers a session finishing (the overview). A dust jump answers a sub-agent finishing (its session's page). A spin answers the 5-hour share crossing 50 % (the overview) and an answer given on the deck — Allow, Deny or a question's answer, never a Dismiss — on the asking agent's page as home comes back (§5.1).

### 4.3 The needs-you list

**`Needs you` in `title` heads the list, `4 sessions` tight under it in `caption` in quiet words, and Dismiss stands centred at the answers' place.** The rows are the kit's list rows on cards (the light dither, `layout::CardFace`), four a page. Each holds the agent's mascot at 6 px a cell and its name 30 px semibold. Under it, what it asks and how long it has waited are in `caption` (DESIGN → The kit → List row). The agent with the oldest request is first. A row opens that agent's oldest request over the list. **A name or facts line too long for its room steps** (§4.11). The two lines of a row move together, and rest at their start after their passes, in whole words, a row being a control. The count line is `caption` under the heading's 30 px semibold, a step in size and in grey, on its 32 px line. The list follows the queue: a request closed in the terminal takes its agent off, and one arriving joins. The ring stays on the same agent's row while it waits, else on the row that took its place or the one before. With nothing left it goes on to home. Dismiss and holding OK leave for the overview. **The avatars play the deck's idle cycle** (AGENT_DECK 4.7; DESIGN → Exceptions → Claude's mascot on the deck's screens): at rest, and every `rules::kAvatarIdleEveryMs`, 3 s, one avatar is picked at random, never the one before while there is another (`rules::PickAvatar`, a hash of the clock). It plays one cycle and comes home. The cycle is the idle's lean (`widgets::kMascotIdleCycleMs`, 5 s) or the look-around (`kMascotLookCycleMs`, 5.6 s) at even odds from the pick's hash, neither walking nor skipping out of the avatar's place. **The avatars stand on a layer of their own over the whole page**, made after the rows and Dismiss and placed over each row's slot, `spacing.md` in and centred on the row. A lean or a look carries an avatar past its row, and no row, ring or button clips it or draws over it: the mascot is in front of everything on the page (the person, 2026-11-26). The list never pages, four rows for four requests at most, so the slots never move. The screen looks every 100 ms. A cycle is longer than the 3 s between picks, so two may move at once. One alone on the list is not picked again until it is home, so its cycles stand 6 s apart. The cycle runs through the list's 5 s rebuilds (the rows keep it by agent). It stops when a request covers the list or the list is left, and begins again from 3 s when the list is entered. The avatars are heard as the home view's mascot is, through one `mascot_voice::Voice`: the moments, never the music. A blink two of them share is heard once (`kSameBlinkMs`, 110 ms). **What it costs:** every frame of a cycle is a partial refresh, about 2 a second, counting toward the twenty. A lean changes the glass 6 to 8 frames and a look-around 9 to 11 on the host's render, in a box of about 68 × 52 px. With picks every 3 s and cycles of 5 s or more, the list is never at rest while it is up. Two avatars at once make the window the box round both. By arithmetic, with rows 96 px apart, it is 148 px tall for neighbours and about 340 for the first and the last of four.

### 4.4 The request

**The tool in `title` (stepping along itself when too long, §4.11), the agent in quiet words and its place in the queue (`1 of 3`, solid black) on one line `spacing.md` apart. The body stands in the kit's text view between them and the answers, its scroll indicator in the glass's right margin. Deny, the outline, and Allow, the black action, stand in two halves at the answers' place, Allow last (DESIGN → Button).** There is no Dismiss button: holding OK leaves the request waiting. It opens with no ring on Deny, so the first press rings it. A body the bridge cut ends in `... Read the full text in the terminal`. An answer leaves the queue, sends the decision and leaves (§5).

### 4.5 The question

**The header in `title`, the agent and count as the request's, and the question in `caption`. The question stands `spacing.lg` over its first answer, a step above the answers' own `spacing.md` (the person, 2026-11-26; DESIGN → Layout → Spacing). The answers are the kit's choice cards — a ring for one, a box for several — whose names come down to `caption-strong` over their details in `caption-regular`, bold over regular at one size. Each name and its detail stand `pair-sm` apart: the regular comes up 2 px to close its leading of 10 (STICKY_DESIGN_TOKENS §14). Dismiss and Send stand in two halves, Send never disabled.** A pick is not the answer: it leaves the page where it is. Send sends a bit for each card chosen. Pressed with nothing picked, it sends nothing: `sound.error` says so and the ring goes to the first answer, its page turned into view (DESIGN → Components → States → Disabled: explain rather than disable; the person, 2026-11-26). Dismiss and holding OK send 0, leaving it to the terminal, which asks it too.

When the question and its cards run past the room they turn by page together, whole items a page. The band is cut to the page's first and last items, so the next page's first item never shows in what is left. A card turns its page as it takes the focus, and a swipe up or down turns one. The kit's scroll indicator stands in the right margin.

### 4.6 The closed-request page

**The mascot in the home view's place and under it the stacked status block — `Answered` / `in the terminal`, `Timed out` / `before an answer came`; no control, no clock.** It appears in place of the request on view, as one change of the glass, when the request closes elsewhere; the route `deck.closed` shows it alone. A request answered in the terminal while home or the needs-you list is on view pushes that route, `Answered`, over them, and it goes back to what it covered (`ShowAnsweredElsewhere` in `agent_deck.cpp`; the person, 2026-11-29). Over the settings, the Wi-Fi page, an open sheet or home's page dots open for turning, nothing interrupts (`home::OnView`). The spin begins so that it ends on the rest pose as the page leaves, `motion.answered-hold`, 2.3 s, after it appears. The look-around from its start is asked to rest so the eyes are home as it leaves at `motion.timed-out-hold`, 1.8 s (DESIGN → Exceptions → Timed leaves). A press and a hold do nothing meanwhile. It leaves where §5 says. A close in the terminal sets no allow, so no second spin follows.

### 4.7 The settings

**`Settings` in `title` at the heading's place, the clock top-right, no status bar; under it the kit's controls in one column `spacing.md` apart, every control's words in `caption`, the Sound label's size. The title, the words that take no ring and every card stand on the content's edge, x 24; Back stands at the answers' place.** The foot's Settings icon opens it (`deck.settings`); it opens with no ring on Sound.

**Entering or leaving the settings is always one full refresh**, from home or Wi-Fi. The partials' ghosting is cleaned on the way in and on the way out (`lvgl_display::RequestFull` in `OnEnter` and `OnExit`; the person, 2026-11-28: "when we enter or leave settings there should always be a full refersh"). A time zone's select sheet takes the field's role, `caption`, for every option, the chosen one marked by its band and its check (DESIGN → Components → The kit).

| Row | Control | Says |
| --- | --- | --- |
| Sound | The kit's toggle row | `On` or `Off` — the setting the foot's sound button shares (`model::SoundOn`) |
| Invert screen | The kit's toggle row | `On` or `Off`, off at first — the whole glass white on black, drawn as one full refresh (`model::InvertOn`; DESIGN → Colors → Inverted) |
| Wi-Fi | The kit's toggle row | `On` or `Off`; off, the radio leaves its network and the link is told |
| The network | The kit's network row as a card (`NetworkLook::kCard`): the light dither with no edge, `Connected`, the lock and the signal, every word black — never black-filled | OK opens the Wi-Fi page. Joining, the same card says `Connecting…`; not joined, it is a value row on a card, `Network` / `Not joined`; with the switch off, `Network` / `Wi-Fi off`, disabled and never hidden. These, the Wi-Fi page's `Wi-Fi off` and the battery's `On battery` and `Low battery` words are the deck's own, approved by the ux-content-writer for the person (2026-11-26) |
| Time zone | The kit's dropdown on a card | Opens the kit's select sheet of the fifteen zones (`rules::kTimeZones`); there is no Time zone page |
| Auto sleep | A `caption` name over the kit's range slider | 5 to 60 min in steps of five, 30 at first |
| Battery | The kit's value row as a reading and a stop on page 2 alone, with no action on OK, its words on the content's edges (the person, 2026-11-28: Battery takes the focus) | `Charged • 84%`, `Charging • 62%` while it charges; from the deck's own words `On battery •` under 80 % and `Low battery •` under 20 % |

**The title's edge:** the title, Sound's, Invert screen's, Wi-Fi's and Auto sleep's names and Battery stand on the content's edge, x 24, and Battery's value on the right one, 456. Their rings go round the toggle or the slider; Battery's goes round its whole row, the one row on the edge a ring goes round. The rows whose ring goes round them whole — the network and Time zone — are cards on the light dither (`layout::CardFace`), their box on the edge and their words `spacing.md` inside, so a ring always stands in the margin round a box (DESIGN → Layout → Spacing; STICKY_DESIGN_TOKENS §14.9). The scroll indicator's lane stays clear of both pages. The walk is Sound, Invert screen, Wi-Fi, the network, Time zone, Auto sleep (its slider), Battery, Back; holding OK goes back. The three toggles stand together, `spacing.md` apart, and Auto sleep below Time zone (the person, 2026-11-27). **The rows page**, whole rows a page, as the kit's lists: they run past Back's ring, so page 1 runs from Sound to Auto sleep and page 2 from Wi-Fi to Battery. A band the editing ring's reach round the rows (`kEditRingReach`, 10 px) shows one page and clips the rest, so every row stays in the walk (the group skips hidden objects); the walk turns the page — Battery focused shows page 2, Sound or Invert screen page 1; the slider stands on both — and the kit's scroll indicator stands in the rows' right margin. Back is the outline button `spacing.button-back` wide. The page is built again when the network row's words change (the Wi-Fi page's answer, the switch), the walk and the page keeping their place; a sheet or dialog open holds that off until it closes.

### 4.8 The Wi-Fi page

**`Wi-Fi` in `title` and one of the record's nine stages, or `Wi-Fi off` while the settings' switch is off, drawn from the model's Wi-Fi record; every button asks the radio (`model::AskWifi`, §12) and the page changes when the answer is written (`SetWifi`).** The foot's Wi-Fi icon and the settings' network row open it (`deck.wifi`). A change of stage, of the switch, of the link or of the cable builds the page again, and the control the stage offers rings as it appears. The words are the agent deck's (AGENT_DECK 4.9); the stages the real radio added — the Mac asked, a network saved, the failures, Connect without the bridge — are the person's yes on the draft `wifi3a_draft.html`, 2026-11-27, rendered by this page's code on the host; the table below holds what it showed.

| Stage | Content | Buttons |
| --- | --- | --- |
| Joined | The network row (a control, a card on the light dither as the settings' is: OK opens the kit's destructive dialog `Forget Studio?` on Cancel; its name in `caption-strong` over `Connected` in `caption`), its facts as the kit's detail rows five a page on one card, the page's stop, on the network card's edges, each label in `caption-strong` over its value in `caption`, the scroll indicator in the right margin | Back (outline) \| Disconnect (action, black: the page's primary, the person 2026-11-28) in two halves; no Forget button |
| Not connected | The stacked status — the Wi-Fi mark over `Not connected` and its line — centred across the glass and on its height. A disabled Connect or Retry names that line as what says why (`widgets::LinkDisabledReason`). Without the bridge on the cable, the link-off mark and the line says what to do: `Plug the deck into your Mac to connect.` with no cable (`model::CablePlugged`), `Start the bridge on your Mac to connect.` with the cable in and no bridge heard | Back \| Connect (action); without the bridge, Connect disabled and Back focused |
| Wi-Fi off | The same, `Wi-Fi off`, `Turn Wi-Fi on in Settings to connect.` | Back; Connect disabled |
| Saved | Laid out as Networks: `Wi-Fi` and `Saved, not connected.` in quiet words, the network as the list's card at the list's place, its bars unlit (no signal is known until it joins). OK on the card opens the joined page's Forget dialog, so the page holds two buttons (DESIGN → Components → The kit → Button; the person, 2026-11-27) | Back \| Connect (action), focused: Connect rejoins it from the deck alone |
| Check your Mac | `Step 1 of 3` over `Check your Mac` in `title`, `spacing.pair-sm` apart, one head, and `spacing.pair-md` under it `Type your Mac password into its prompt.` in quiet words, wrapping, the step bar with the first step running, centred on the glass's height | Cancel, centred |
| Networks | `Networks` and `Pick the Mac's network` in quiet words, the Mac's networks strongest first, four a page, each a card at rest, the one being joined the chosen inversion | Cancel \| Scan |
| Joining | `Step 2 of 3` over `Joining <network>` (stepping when the name is long, §4.11), one head, `pair-sm` apart; `This takes a few seconds.` in quiet words `spacing.pair-md` under it; the step bar (one done, one running), centred on the glass's height; a saved network's rejoin too | Cancel, centred |
| Pairing bridge | `Step 3 of 3` over `Pairing bridge` in `title`, one head, `pair-sm` apart; `Your Mac keeps the pairing.` in quiet words `spacing.pair-md` under it; the step bar (two done, one running), centred on the glass's height — the person's yes on the draft `pairing_draft.html`, 2026-11-27; the line is the agent deck's, shortened to stand on one line (§12.6) | Cancel, centred |
| A step failed | The stacked status and the step bar, the failed step hollow. The Mac's step: `Network not found` — `Your Mac's network is out of reach or 5 GHz.`; `Cancelled on Mac` — `The prompt on your Mac was closed.`; `No saved password` — `Your Mac keeps no password for it.`; `No answer` — `Your Mac did not answer in time.`. The network's step: `Wrong password` — `The network refused your Mac's password.`; `Network not found`. The bridge's step: `Pairing failed` — `Your Mac's bridge did not confirm in time.`, the deck still joined (§12.6). A saved network's own join says `The network refused the saved password.` and `The saved network is out of reach or 5 GHz.`. The Wi-Fi mark for the network's failures, link-off for the Mac's; without the bridge on the cable, link-off and `Plug the deck into your Mac to retry.` or `Start the bridge on your Mac to retry.` | Cancel \| Retry, on Retry; without the bridge Retry disabled and Cancel focused — but a saved network's own join needs neither the Mac nor the cable |
| Paired | The check, `Bridge paired`, `Your Mac reaches the deck over Wi-Fi now.`, the three steps done; held until Done | Done, centred |

Holding OK is the stage's Cancel or Done where it has one, else back. The step bar does not creep: nothing on the page animates. **The mock's radio and Mac** answer a tick after each ask. Connect asks the Mac for 3 s, then brings four networks; Scan brings them at once. A pick joins for 3 s, pairs for 2 s (step 3) and is paired. The first join of `Studio-Upstairs-Guest-5G` is refused (wrong password) and its Retry pairs. Done joins the picked network with the facts of the day. Disconnect and Cancel leave it saved, and Connect then rejoins it for 3 s, with no pairing; Forget leaves nothing saved. The deck starts joined to Studio.

### 4.9 Standby

**When the bridge says another deck is the active one, home shows the standby page in place of the overview and the agents' pages.** The state stands in the chip where every page's chip stands, the mascot idles in its column, the line is centred under it in black, Connect, the page's one call to action in black, stands where Review stands, and the foot has no page dots. It is home's own state (AGENT_DECK 4.13), not a route, so the foot's icons — Power too — and the settings work from it. The model's `SetStandby(true)` forgets the agents and the usage. It closes a request on view with no closed page and no cue (the screens above home leave for it). Only `Reset`, the snapshot's reset, takes the deck off standby.

| State | Chip | Line | Connect |
| --- | --- | --- | --- |
| Standby | `On standby` | `Another deck is active.` | Outline, ringed as it appears |
| Connecting | `Connecting` | `Asking your Mac to make this deck active.` | Disabled, no ring |
| Timed out | `On standby` | `Your Mac did not answer. Try again.` | Live, ringed again |
| Refused | `On standby` | `Another deck is on the cable.` | Live |

Connect asks the link and the page says it is connecting; `kConnectWaitMs`, 15 s (AGENT_DECK 4.13) with no snapshot, and it is timed out; a `standby` that comes while it waits is the refusal. The mascot plays `kIdleInPlace` — the leans and the look-around, never a walk or a skip across Connect — and is silent.

### 4.10 Power and the off frame

**Power turns the deck off at once, with no confirmation (the person, 2026-11-26).** The foot's last icon, `Turn off`, asks `power_leave::LeaveSoon(kPowerOff, BuildOffFrame)`. The frame the glass keeps is the standby layout with the chip `Off`, the mascot at rest, and `Hold OK to turn on.` in `caption`, black, centred under it, with no clock, no buttons and no foot. It is the same icon button as Wi-Fi and Settings (DESIGN → Exceptions → The icon button). It is `IconAction::kPower` with BYTE-90's `power.png`, 34 px of ink on the 40 px glyph box, through `marks/make_marks.py`. It stands on home's foot, and on standby's too. `components/power_leave` is the sequence, which takes the frame it leaves on from its caller (APP_ARCHITECTURE §1). It silences the buzzer, clears the RTC wake, replaces the screens above home with the frame, draws it in full, puts the panel to sleep, then calls `board::PowerOff`, with deep sleep when the rail does not fall (STICKY_HARDWARE_SPECS §5.3). It runs from a 50 ms timer, not inside the click that asked, so the press has finished. A second press meanwhile is the same leave. `off_frame.cpp` draws the frame from the home view's own places: the chip's row (`layout::StateChip`), the mascot's place and the facts' place. It is built as the person's draft showed it, and the person has seen it on the glass (2026-11-27: "its fine").

### 4.11 Stepped lines

**A one-line field too long for its room rests, then steps along its words, and after its passes stands at its start in whole words, no dots (the person, 2026-11-26: the deck's marquee, stepped for e-paper; DESIGN → Exceptions → Stepped lines on the deck's screens).** The widget is `widgets::MakeMarquee` (STICKY_DESIGN_TOKENS §14.6). A screen builds a line with `layout::Step(parent, role, text, key, align)` and a row with an opt-in. The table lists each field.

| Field | Where | How |
| --- | --- | --- |
| An agent's name over the chip | An agent's page | `Step`, centred, the content wide; a name that fits stands centred |
| The doing line, `in <session>` | An agent's page; the sub-agent's leads its facts | `Step`, `caption`, the facts column wide |
| The tool | The request's heading | `Step`, `title` |
| `Joining <network>` | The Wi-Fi page, joining | `Step`, `title` |
| A row's name and facts | The needs-you list | `MakeListRow(…, ListRowFit::kSteppedCounting, key, Type::kCaption)`: the name 30 px semibold (`Type::kTitle`), the facts `caption` and counting the wait |
| A network's name | The joined row on the Wi-Fi page, the Mac's networks, the settings' network row | `MakeNetworkRow(…, NetworkName::kStepped, key)`, in `caption-strong` |

Body text, which wraps, and every other line keep what they had: the state chip, a button's label and a value row's value keep their words or their dots.

**The rhythm** (the draft the person approved, A): a line rests `motion.marquee-rest`, 4 s, with its start in view. Then it moves `spacing.marquee-step`, 48 px, every `motion.marquee-step`, 1 s, round three passes, its words coming round after a gap of three spaces. The last step lands on the start and the line stands there, as many whole words as fit its room, with no dots and no half word (the person, 2026-11-28: "it shouldn't truncate if it's scrolling what's the point then"; "Start, cut at a word"). **Every line stands at its start after its passes** (the person, 2026-11-26: "Stop after 3 passes"; WCAG 2.2.2, DESIGN → Accessibility). Standing, it draws a plain label's pixels for those words and makes no frame. Begun again, it holds its words twice and steps. **A line in a control** — a list row, a network row — begins again when it is set again with other words, focused or pressed. **A reading** — the page's own lines — begins again, resting first, when its words change or its page is turned to or shown again: a carousel page turned to, a screen entered or uncovered, a page built again with new words. The same words set again do nothing: a pass under way goes on, a line standing stays standing. **A line that fits stands still**, centred in place.

**A page built again keeps a pass under way.** Home builds its page again on every record, and the list every `motion.self-update`. Each line carries a key (`MarqueeKey(scope, owner, field)`). The scope is `kScopeHome`, `kScopeList`, `kScopeRequest`, `kScopeWifi` or `kScopeSettings`, the owner is an agent's, request's or network's place, and the field is the line's own. So a line made again with the same words takes the old one's pass over. A record that changes another agent leaves this page's passes where they are, or its lines standing; a new doing line starts from its start. The list's facts line counts the wait, so its words change every rebuild: it is made to carry its pass on through new words. A covered screen's lines (an overlay, a pushed screen) stand still and rest again when it is uncovered, a reading that had stopped beginning again as its page is shown again (STICKY_DESIGN_TOKENS §14.7).

**What it costs.** A step is one partial refresh and counts toward the twenty (STICKY_DESIGN_TOKENS §5). While a long line moves that is about one a second. A pass is the words and the gap in steps of 48 px. So a 62-character doing line in `caption` (744 px, a pass of 780 px) moves for 17 steps a pass, 51 s for three, and then stands. A 39-character name in `title` moves for about 48 s, then stands. Every line on the screen steps on one clock, so a name and a doing line, a row's two lines and four rows all step in the same frame and cost one refresh a second, not one each. The step is a change of state on LVGL's timer and the glass draws it with the next frame. So while the mascot is playing — on the carousel's pages, the startup and standby screens, the closed page and the list's avatars, about two frames a second — a step rides a frame already due. Where nothing else changes that second the step is a refresh of its own. A long reading on a page at rest is one a second for its three passes, a full refresh about every 20 s of moving, and then nothing. A line that has made its passes stands at its start in whole words and draws nothing until its page is turned to or shown again or its words change. A session page's 62-character doing line is 51 s of steps, about 51 partial refreshes, then 0 a second. So a page left alone costs about 51 partials a visit, then none from its lines. That the step rides a mascot frame is by construction and not measured on the glass. The panel's standby after 1 s idle (`kStandbyAfterMs`, `components/lvgl_display/display.cpp`) falls between steps 1 s apart, so a step may wake it; the person noticed no flicker or delay from it on the V2.0, and the full refresh about every 20 s while a line moves is fine (2026-11-27). Its cost in battery is not measured.

---

## 5. Leaving, routes and the bench

### 5.1 Where a request leaves to

**A request or question ends on the agent that asked** (AGENT_DECK 4.7). `rules::LeaveFor(opened_from_list, others)` decides, `others` being the requests still waiting besides the one that ended — for Dismiss, one fewer than the queue holds, since the dismissed one waits too.

| | Leaves to |
| --- | --- |
| No other waiting | Home, on the asking agent's page; an answer given there — Allow, Deny or a question's answer, never a Dismiss — plays the spin (the person, 2026-11-29: "Every answer") |
| Others waiting, opened from home | The needs-you list, in place of the request |
| Others waiting, opened from the list | Back to the list; with none left, home on the agent's page |
| Answered in the terminal, pushed over home or the list (§4.6) | Back to what it covered |

Home reads what is left for it (`flow::TakeReturn`) as it comes back, so an agent's page the person never asked for is never shown.

### 5.2 Routes

**The deck adds six routes, each opening one screen.** A route takes the param the last column names.

| Route | Screen | Param |
| --- | --- | --- |
| `deck.waiting` | The needs-you list | none |
| `deck.request` | A permission request | the id, or `<id>/list` from the list |
| `deck.question` | A question | the same |
| `deck.closed` | The closed-request page | `answered` or `timed-out` |
| `deck.settings` | The settings | none |
| `deck.wifi` | The Wi-Fi page | none |

A param that names no request or question waiting is refused, and the glass does not change. The stack is home, then at most three screens (`router::kMaxDepth`, four): the list, a request opened from it, nothing over that.

### 5.3 Reaching each screen with the console's `key` word

The deck's home is the root. A fresh screen's first `key` only shows the ring (APP_ARCHITECTURE §7), and the day's times are the mock's (§3.3): send `mock` first, with no bridge on the cable.

| To reach | Do |
| --- | --- |
| The startup screen | Boot; it stays for its first frame and the hello's 2 s, about 3.6 s on a V1.0 |
| The overview | Wait 2 s past boot |
| An agent's page | `key down` until the page dots are ringed, `key ok` to open them, `key down` once per page, `key ok` to close them |
| A Needs you page and Review | The dots opened, `key down` to its page, `key ok` to close them, then `key up` to Review: `key ok` opens its request |
| A request | At 18.1 s into the day the overview's count is ringed: `key ok` |
| The needs-you list | At 114.6 s four agents ask: the count says `4 need you`; `key ok` |
| A question | At 32.1 s agent-deck-studio asks; with web-shop's request also waiting, the count opens the list; its row opens the question |
| A closed page | Leave a request open: at 48 s it times out; at 103 s request 3 is answered in the terminal |
| The foot | DOWN past the page dots: Wi-Fi, sound, Settings, Power |
| The settings | The foot's Settings icon: `key down` past the dots to it, `key ok` twice (the first only rings); `key down` to Battery turns to page 2 |
| The Wi-Fi page | The foot's Wi-Fi icon, or the settings' network row. Joined at first; Disconnect (saved), Connect (rejoined in 3 s), then Forget on the network's card, Connect (the Mac asked for 3 s), a network, then (3 s) Done or Retry walk every stage |
| Standby | At 158 s into the day, with 22 s to press Connect (3 s to the snapshot) before the loop's own ends it |
| The off frame | The foot's Power icon, `key ok` twice (the first only rings): the board leaves on it. On the host, `power_leave` is stubbed and the frame is built by the screens test |
| Stepped lines | From 3 s into the day, agent-deck-studio's page (`key down` to the dots, `key ok`, `key down`, `key ok`): its doing line is a full file path, then at 11 s a longer one, at 58 s a build command. From 110 s, `docs-site-api-reference-migration`'s page: its name over the chip and its doing line both step; from 114.6 s its row in the needs-you list does too |

---

## 6. The mascot and its sounds

**A page's mascot plays its state's move, looping, in front of everything; the overview's stands for every agent.** The overview plays the needs-you move while anyone needs you (the person, 2026-11-29), else types while anyone works, else idles. A page plays by state. Working types. Needs you hops or waves in turns. Done finishes or celebrates by a coin the page keeps (a turn the plan's limit ended idles). Idle and a previous chat idle in the faded greys (`rules::OverviewMove`, `rules::AgentMove`). A page turned to starts its move from its start; a record on the page asks for the next move and the one playing finishes first; a reaction plays once between. While a move plays, the stage drifts the mascot with the dither's phase (`lvgl_display::DitherPhase`), one of `layout::kMascotDrift`'s four offsets, a pixel at most, as the move's frames run; a mascot at rest, or on a covered screen, is back in its place — the closed page's after its spin (STICKY_DESIGN_TOKENS §4.1; the person, 2026-11-27).

**A walk or a skip stays on the glass** (the person, 2026-11-28, on the V2.0: "Looks great"): from home the way it picked at random to a wall half a cell inside the glass's edge, a stop, a look back and a turn, across to the other wall, the same, and home — `route_at` in `mascot.cpp`. The walk is 8.3 s and the skip 6.2 s (`kMascotWalkMs`, `kMascotSkipMs`). The skip no longer trips: the trip's reach does not fit between the walls (`kMascotTrips` off).

**A new move is judged where it plays, on the deck's screens, brought by `mock`** (the person, 2026-11-28).

**On standby it idles in its column, silent** (`kIdleInPlace`: no walk and no skip across Connect, and none of its moments is told to the buzzer).

**Heard by its moments and its music, outside the ten words** (DESIGN → Motion → Sound): `mascot_voice::Voice` tells each moment to `devices::QueueMoment` as its frame is drawn. It keeps the music (the typing, the spin, the success, the wave, the thinking) in time with the move. The sound toggle turns the voice off. **The needs-you list's avatars are heard the same way**, by their moments and no music, through one voice for the list (§4.3).

**The deck's news has four sounds of its own, heard wherever the glass is** (DESIGN → Motion → Sound). A request or question joining the queue sounds `sound.attention`. The link coming up sounds `sound.link-up`, once a `reset` makes this deck the active one (§10.2). A usage record naming a limit sounds `sound.usage-limit`. An agent starting work, new or back from idle or done, sounds `sound.agent-start`, but not in the snapshot's first second (§10.2). `agent_deck.cpp` hears every change through one model observer, installed at `kBoardUp`, and `rules::EventSoundFor` picks the sound. The link and the limit sound as they come, never again for a record that repeats them, and a question's later parts, which share its id, are silent. A request closed and sent again, as a snapshot after a Reset does, sounds again. On standby none sounds, as the mascot is silent there. The deck still keeps what it heard, so the link and the limit are current when standby ends. `rules::EventSoundCuts` keeps a lower one from cutting a higher one still sounding, in that rank, attention highest, so a snapshot's agents starting do not drown the link coming up. While one sounds, `devices` drops the mascot's moments (`sound::Leads`). The sound toggle mutes them with the rest. They are the deck's own cues moved into the buzzer's band, chosen by the person from the draft (2026-11-26).

---

## 7. Decisions

**Each decision below is held for the reason beside it, with the alternatives that do not work.**

| Decision | Why | Alternatives that don't work, and why |
| --- | --- | --- |
| The agent deck's Battery page (its water), its Dither page and its sound volume are not ported; Battery is a reading on its settings row, and Sound is on or off | The person's decision, 2026-11-29: "it makes sense not to port these because of the e-ink display and no speaker" — water that moves would be a refresh a frame, the dither page is the LCD's, and the buzzer plays at one level | A page of moving water, which the glass draws only as ghosting partials; a volume the buzzer cannot give |
| The kit's widgets no deck screen uses — the checkbox and radio rows, the roller, the horizontal pager, the carousel and the rest — stay in `components/widgets` | The person's decision, 2026-11-29: "they are part of our ui kit and can be used in future features" | Removing them with the hardware test, which would leave a future feature to build them again |
| The mascot and the needs-you list's avatars loop while their screen is up and rest when the device sleeps | The person's decision, 2026-11-26: "it will rest during when the device sleeps"; the glass is judged on the V2.0 at its sign-off for the sheet and the swipe, and on a V1.0 ("V1 is fine glass looks fine"). The cost stands: the list's avatars make about 6 to 11 frames a cycle, a cycle begun every 3 s, so a full refresh about every 11 s on the V1.0 while the list is up (§4.3) | A rest after a time takes the mascot's life off a screen the person is looking at; a rest only at sleep needs no timer of its own |
| A stepped line rests `motion.marquee-rest`, 4 s, before its first step | The person's decision, 2026-11-26: "let's do 4s", as the token and the approved draft's text say | 5 s, as the draft's GIF held, makes the first step a beat late against its words |
| The question's Send is never disabled; pressed with no pick it sounds `sound.error` and rings the first answer | The person's decision, 2026-11-26: DESIGN → Components → States → Disabled asks a reason in words, and the footer has no room for one under Send | A disabled Send with no reason breaks that rule; a reason line under Send runs off the glass; a reworded question line is not the deck's |
| The deck's four event sounds rank attention, usage limit, link up, agent start, and a lower one is dropped while a higher one sounds | The buzzer has one voice, and a snapshot brings the link up and its agents working in one moment | Each cutting the last plays only the final boop of a snapshot; queueing them plays news late |
| The title, bare words and every card stand on the content's edge; a row whose ring goes round it whole is a card | The person's decision, 2026-11-26: "title and cards should all align at the edges. left and right padding would allow for focus ring"; the question screen is the reference | Words at 40 with no box sit off the title's edge; bare words at 24 under a whole-row ring put the ring 8 px from them |
| The home is claimed through `app_hooks::ClaimHome`, four plain functions | The deck has no status bar, so the shell's home cannot be added to; `app_hooks` carries no router type (E2) | A `router::Screen` in `app_hooks` breaks E2; a flag in the shell naming the deck breaks E1 |
| The page's stop is a proxy standing over the control, and the page dots a stop of their own that OK opens for editing, as a range slider | The foot is one or two presses from any page, never past every page, and the dots turn as the kit's open controls do (the person, 2026-11-27); the walk keeps the router's ring rule (the first press rings, moves nothing), holding OK puts back the page as it puts back a slider's value, and the group skips the dots' stop while it is hidden | Guards that turn the page as the walk steps onto them make the foot as far as the last page; OK on the dots turning the next page, wrapping, is a control of the deck's own that no other screen has |
| The page dots are made again with every page | A pill's width follows its state, and a state changed before the dots' first frame is not laid out | Flipping `SetPageDot` in place shows the old pill until a later layout |
| The closed page takes the request screen's place in one change | One refresh instead of three (pop, push, pop) | Pushing `deck.closed` over the request holds both in internal RAM and leaves through the stack twice |
| The startup screen and the carousel share one root | Home is the stack's bottom and never popped | A second root cannot replace the first; pushing the carousel over the splash draws home once for nothing |
| Standby is home's own state, not a route | The deck's page is built in place of the carousel (AGENT_DECK 4.13); the foot and the settings stay reachable and the stack keeps its depth | A pushed route holds home and standby together and leaves through the stack |
| The settings' rows page in a clipping band, Battery on page 2 | The rows run past Back's ring, so whole rows turn by page, and a clipped row stays in the walk where a hidden one would not | Every row on one page pushes Back off the glass or squeezes the rings; hiding the other page's rows takes them out of the walk |
| The Wi-Fi page asks the radio and waits for its answer | The radio (§12) and the mock each answer on their next tick, never from inside the click that asked, which would delete the button it came from | A page that moves its own stage shows what the link has not done |
| Wi-Fi comes in two parts: joining first (§12), then the pairing and the link over Wi-Fi | The person's decision, 2026-11-27 ("3a, then 3b"): each part is seen on the board before the next, and the join stands on its own — a deck on the network with its clock set | One change holds the radio, TLS and mDNS together, larger to review and a fault harder to place |
| The network's password, and later the pairing's key and the TLS key, are kept in NVS unencrypted | The person's decision, 2026-11-27 ("NVS, unencrypted"), as the agent deck keeps them: NVS encryption on the ESP32-S3 needs an eFuse key burned for good, which the guard denies. Anyone holding the board can read them off its flash | Encrypted NVS or flash encryption burns eFuses, which cannot be undone |
| A list stands on a column as wide as the glass | The kit's scroll indicator stands in the right margin, past a content-wide column, which clips it | A list in the content column hides the indicator |
| Power turns the deck off with no confirmation | The person's decision, 2026-11-26 (DESIGN → Exceptions → The icon button): the press is the intent, and the frame says what happened and how to turn it on | A dialog before the off adds a step the person declined |
| The way the board leaves is a component of its own, `power_leave`, with the frame passed in | The sequence carries the buzzer's, the RTC's and the panel's safety order once, and a feature may not include another (E4) | A feature keeping its own copy lets copies drift apart; one feature including another's header breaks E4 |
| The list's avatars play the deck's cycle at the deck's numbers | The person's decision, 2026-11-26, "you are missing the animations idle animations on the mascots in the agent list": the cycle is the deck's, unchanged | A still avatar leaves the list a row of statues, as the deck's developer put it; fewer or slower picks change the deck's numbers |
| A long line steps on one clock, and a key carries a pass across a page built again | The person's decision, 2026-11-26 (DESIGN → Exceptions → Stepped lines on the deck's screens): the deck's marquee, stepped for the glass; home and the list build their pages again on every record and every 5 s, and a line made new each time would never get past its first step | A clock per line costs a refresh each and drifts; a line made again that starts from its start never moves on; a longer step or a smooth scroll is the draft's other letter and a motion the glass cannot show |
| The 15 s Connect wait, the snapshot's 1 s quiet (`kSnapshotQuietMs`) and the mock's 3 s answers stay the model's, the rules' and the mock's own constants, not DESIGN tokens | The person's decision, 2026-11-27: "this doesn't need to be design tokens". They time the link and the mock day, not anything that moves on the glass | A motion token for each puts timings that no screen animates among DESIGN's motion |
| Names, headings and figures sit on `title`'s own 36 px line box | The role is the kit's call and a gap is measured between its own boxes | A hand-set 40 px box is a size no token names |

---

## 8. Traps

**Each trap is a symptom, its cause and its fix; the first group shows on the screens, the second in the host tests.**

### 8.1 On the screens

- **The board restarts as the Wi-Fi page's Disconnect shows the saved network** → LVGL's task runs out of stack drawing the frame.
  The draw recurses once per level of the object tree, and the network's card in its list is about ten deep, with a label's glyphs
  at the bottom → `lvgl_display::kTaskStackBytes`, 12 KB. 8 KB overflows; after the Wi-Fi page's every stage the deck has used
  9.2 KB, 3,088 B left unused (the V2.0, 2026-11-27). The router's push log says how much of it stays unused. ESP-IDF's
  end-of-stack watchpoint (`CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK`, in a debug build) names the frame that overflows.
- **The page dots show the old pill after a turn** → a state flipped in place before the dots' first frame → the dots are made again with every page (§4.2).
- **A closed page crashes the next tick** → the request screen's clock label went with the page it replaced → `ShowClosed` resets the clock and stops the tick.
- **A control rings and then does not** → `router::Focus` after `router::Ring` on the same stop takes the ring off when no button has been read → the walk focuses first, then the page turns and rings.
- **Home opens with a ring nobody asked for** → the group focuses the first member added, and rings it → `BuildCarousel` focuses the page's stop and takes the ring off, once the walk's stops are added.
- **The Wi-Fi page's scroll indicator does not show** → the list stands in a column the content's width, which clips the lane that stands in the margin → the lists stand in a host as wide as the glass (`ListHost`).
- **A button deleted by its own click** → a page rebuilt from inside the click's handler → Connect, and every Wi-Fi ask, answer on the next pass (the mock's tick, `lv_async_call`).
- **The startup screen goes home mid-wave, the wave hardly seen on the glass** → its hold and the wave's clock began before its first frame. That frame is a full refresh that holds the glass about 1.6 s on a V1.0 → the hello and the hold begin at that frame's `LV_EVENT_REFR_READY`, and the hold outlasts the hello (§4.1). A move a screen must show whole starts when the screen is on the glass.
- **A stepped line stands still and does not move again** → it has made its three passes, and nothing has started it since → it begins again when its page is turned to or shown again, its words change, or, in a control, it is focused or pressed (§4.11).
- **A long line never gets past its first step** → each rebuild of the page makes a new line → give it a key, and `carry` where its words count a time (§4.11).
- **A stepped line's first letter is a column thin** → a stem stands 1 px left of its cell, past the clip → the window reaches 1 px left (STICKY_DESIGN_TOKENS §14.6).
- **The startup screen flaps both hands for 5.4 s where the draft waved one** → the build took "the mascot waves" as `kWave`, the move by that name. The approved draft's code plays `kHello` → a screen's mascot plays the move its approved draft's code calls, read from the draft, never chosen from a description of it.

### 8.2 In the host tests

- **The host test crashes after the settings, one screen on** → a layout forced on the settings page in `OnCreate`, before the screen is loaded → nothing forces a layout there.
- **The standby mascot is a fragment at the glass's right edge in the host render** → the idle in place is pixel-style frames, which the host renderer does not draw → the frame on the glass is the person's to judge.
- **A mascot in the startup screen shows only its legs in the host render** → the wave and the work are the pixel style's frames, which the host renderer does not draw (the draft's note says the same); the move on the glass is the person's to judge.
- **The host test segfaults in a closed page's destructor, only with `DECK_DUMP`** → a screen's LVGL objects are deleted before the router frees the screen object. The stage's `lv_obj_is_valid(root)` read the freed mascot → the stage keeps its root through `router::Hold`, which LVGL clears on delete, and checks that. `lv_obj_is_valid` is no guard for a pointer that may already be freed.
- **The deck screens test draws no startup frame, then segfaults, after a helper is added** → the helper sat outside the test file's anonymous namespace. The firmware's sources are linked into the test, and a helper with outside linkage sharing a name with one of theirs is one function to the linker (the likely cause, not proven) → every helper of a host test stays in its anonymous namespace.
---

## 9. Open items

**Each item below is open until the person or the glass settles it, as its last column names.**

| Item | Status | Unblocked by |
| --- | --- | --- |
| The pairing and the link over Wi-Fi (§12.6, §12.7) on a V1.0, and the handshake's own time on the Sticky | Open | A pairing on a V1.0; the server's log of a handshake |
| Auto sleep's light sleep (§13) beyond what the V2.0 showed on battery — the deck stays on through it, a button and moving it wake it, the sleep mark shows (the person, 2026-11-28: "can confirm auto sleep and motion works") `[SEEN]`: a request waking the deck over Wi-Fi, the session kept through a sleep, a desk knocked not waking it, what it saves, and all of it on a V1.0 | Open | The deck left on battery with Auto sleep at 5 min, on the V2.0 and a V1.0, a request sent while it sleeps |

---

## 10. The link

**The deck reads the bridge's records off the USB cable and writes the person's answers back, in the agent deck's own protocol, unchanged: one line a record, `@deck <crc32> <json>`.** The bridge on the Mac (`alxvlabs-agent-bridge`) speaks it as it does to the agent deck; the bridge's own design doc, in its sections on the link, is the protocol's home, and `deck_link.h` lists every record. The cable is UART0 through the CH343P at 115200 baud, which the bench console shares (STICKY_HARDWARE_SPECS §2).

```mermaid
flowchart LR
  U[uart_line: UART0] -->|"@deck" lines| Q[queue, PSRAM]
  U -->|"mock"| Q
  U -->|every other line| C[bench console]
  Q -->|every 20 ms, LVGL's task| K[deck_link: Take]
  K -->|SetAgent, OpenRequest, Reset, SetStandby…| D[deck_model]
  D -->|Answer, AnswerQuestion| K
  K -->|decision, answer, hello, use, wifi_join, wifi_pick| U
```

### 10.1 The line on UART0

- **One reader owns UART0** — `components/uart_line` installs the driver and moves the log onto it. It hands each line to the reader whose prefix it starts with: `@deck ` to the link, `mock` to the mock day, the rest to the bench console. The console runs its commands on its own task, wipes its copy and never echoes a line back.
- **A line can be 50 KB**, a 16 KB request body escaped. Its buffer is PSRAM and wiped at each line's end, since a line can carry a password.
- **Lines cross to LVGL's task through a queue** — `agent_deck.cpp` copies each line into PSRAM off the reader's task, and a 20 ms LVGL timer takes them in order into `link::Take`, which runs on LVGL's task like every model call. The queue holds 32 lines; a burst past it is dropped and logged, its record lost until the bridge's next snapshot. A line wrong in its CRC, deeper than two levels of JSON, or of a type the deck does not know is dropped and logged. Every copy is wiped before it is freed.

### 10.2 The hello and the deck's role

- **The hello says who the deck is** — version 5, its id (the Wi-Fi MAC's last two bytes in hex), the board `sticky`, the link — `usb`, or `wifi` while it goes on a session over Wi-Fi (§12.7) — the 16 KB body it takes, and `name`, the 120 characters of an agent's name it keeps (`model::kNameChars`). The bridge cuts a name longer than a deck's `name` with three full stops, and to 40 for a deck that names none; so a session's title reaches the glass whole, and its stepped line shows every word of it (§4.11; the person, 2026-11-28, after a title stood at "Porting UI layer from claude-agent-d..."). It goes out at boot, when the link is lost, and when the bridge says hello.
- **The bridge's hello holds the connected cue** — `model::BridgeHello` marks the deck's role pending; a `reset` (the snapshot's first line) makes it the active deck and announces the link (`kLinkAnnounced`, `sound.link-up`), a `standby` keeps it silent on the standby page. With no hello pending, a link that comes up is announced at once.
- **The snapshot's first second is quiet** — the bridge sends everything again after a `reset`, so an agent starting within `rules::kSnapshotQuietMs`, 1 s, of the link coming up or of any `reset` makes no `sound.agent-start`. With the link down, an agent record makes none either: the bridge's first line after boot or a lost link is its snapshot's `reset`.

### 10.3 Answers, the lost link and Connect

- **Answers go out until acknowledged** — a decision or a question's answer is sent at once and again every `kResendMs`, 1 s, until the bridge's `ack`, ten sends at most; a question's later part takes its earlier part's place. A question the full queue cannot hold is answered 0 at once, left to the terminal, since the bridge holds it for an answer.
- **The link is lost after `kLostMs`, 8 s, with no good line** — four of the bridge's 2 s pings: the deck forgets what it said (`model::Forget`, standby kept), shows `Connecting…` and says hello again. Only a `reset` takes the deck off standby.
- **The standby page's Connect sends `use` once** — the bridge answers with its hello and a snapshot, or a `standby` (refused); with no answer in 15 s the page times out.

### 10.4 The mock and the test

- **The mock day plays only from the console** — `mock` starts it, for the bench and for reaching the screens with `key` (§5.3); the deck otherwise shows the real link from boot (§3.3).
- **The host test** (`tests/host/deck_link_lvgl_test.cpp`) plays the bridge's records into the real model: the framing and CRC, every record, the lines dropped, the role, the resends and acks, the question with no room, the lost link `[HOST]`.
- **On the board, the link works with the bridge on the Mac** — on a V1.0, the deck shows the live data, the connected cue sounds with no agent-start, answers from the deck reach the terminal, and a lost link returns to `Connecting…` (the person, 2026-11-26).
- **A bridge has been seen to keep a port that is gone and never open the next one** — on 2026-11-26 it held the unplugged V2.0's port, its `/health` said `"deck": false`, and the V1.0 waited on `Connecting…`. Restarting the bridge brought the link; restarting the deck did not (`tests/bench/boardport.py` notes it with the bench's own traps).

---

## 11. The battery, the settings kept and the clock

**The deck reads the gauge every 30 s, keeps its five settings in NVS, and tells the time from the RTC, which keeps UTC, through the
settings' time zone.** `agent_deck.cpp` loads the settings in its `kBoardUp` step, before anything is drawn. Its `kReady` step watches
them and starts the battery's timer. The clock's place is empty until the time is known (the person, 2026-11-26).

### 11.1 The battery

- **Every `kBatteryReadMs`, 30 s, the gauge's percent and the charger's state go into the model** — `devices::ReadBattery` reads the
  BQ27220, and its `charging` is the BQ25616's `STAT` low (STICKY_HARDWARE_SPECS §5.4). The Battery row words them (§4.7).
- **With no gauge or a missed read, the last reading stands** — `--%` until the first one.
- **While the mock day plays, its own readings stand** — `mock::Playing()` holds the gauge's off.

### 11.2 The settings kept

- **Sound, Invert screen, Auto sleep, the time zone and the Wi-Fi switch are kept, a byte each, in NVS namespace `deck`** — keys
  `sound`, `invert`, `auto_sleep`, `time_zone` and `wifi` (`deck_store.cpp`). The pairing's key and the server's identity share the
  namespace, `pair_key`, `tls_key` and `tls_cert` (§12.6, §12.7). Invert screen reaches the display before the first
  frame, so the deck starts as it was left. The network kept shares the namespace, `wifi_name` and `wifi_pass`
  (§12.1).
- **A change is written `store::kSaveDelayMs`, 1 s, after the last one** — a run of presses is one flash write. The write runs on
  LVGL's task, whose stack is internal RAM, as a flash write needs.
- **Power writes a change still waiting at once** — `store::Flush()` runs before the leave frame, so the last press is kept.
- **A value kept off its range loads as the nearest one the setting offers** — Auto sleep to its step of five, the zone to the list's
  last; one never kept starts as the model's own.
- **Auto sleep sets the quiet after which the deck light-sleeps on battery** (§13).

### 11.3 The clock

- **The RTC keeps UTC** (the person, 2026-11-26). `devices::Init` sets the system's clock from it at boot; `time()` and
  `localtime_r()` then run, local by the TZ (STICKY_HARDWARE_SPECS §4).
- **The time zone is a POSIX TZ** — `rules::kTimeZonePosix`, fifteen rules. Each changes to and from summer time at its region's own
  hour, which a rule must name when it is not 02:00 local: all of Europe changes at once, 01:00 UTC, and Australia's summer ends at
  03:00 local. `store::ApplyZone` sets it at load and as the setting changes.
- **A time before `devices::kKnownAfter`, 2023-11-14, is no time at all** — an RTC never set, or one that lost its supply, leaves the
  clock's place empty (`devices::ReadLocalTime` returns `ESP_ERR_NOT_FOUND`).
- **An RTC set before the deck kept UTC holds local time, and reads shifted by the zone's offset** — Pacific by 8 hours. Setting
  the time once, by the `time` word, puts it right.
- **From the Mac, the console's `time <unix seconds>` sets it**:
  `python3 tests/bench/console_word.py "time $(date +%s)"`. Once the deck joins a network, SNTP sets it (§12.3).
- **The host tests** — `utc_time_test.cpp` checks the RTC's calendar as UTC seconds against Python's `calendar.timegm`;
  `deck_model_lvgl_test.cpp` checks each zone's local time on both sides of its 2026 changes against Python's `zoneinfo`;
  `deck_screens_lvgl_test.cpp` checks the store's write, load and ranges, the zone's TZ, and the battery's reads `[HOST]`.

---

## 12. Wi-Fi

**Connect on the Wi-Fi page asks the Mac for its network over the cable; the deck joins it, keeps it in NVS and rejoins it by
itself.** Once it is joined, SNTP sets the clock. `deck_wifi.cpp` ties the page's asks, the bridge's Wi-Fi records (§10) and the radio
(`components/wifi_station`) together on LVGL's task, and writes the model's Wi-Fi record the page draws (§4.8). It is the original
agent deck's `wifi_join`, the pairing with it (§12.6). The bridge on the Mac answers these records
already, for any deck.

```mermaid
sequenceDiagram
  participant D as Deck
  participant B as Bridge
  participant M as macOS
  D->>D: Wi-Fi page: Connect
  D->>B: wifi_join, the networks the deck can see
  B->>M: the Mac's saved networks
  opt several both know
    B->>D: wifi_choose
    D->>B: wifi_pick
  end
  B->>M: the network's password, behind the admin prompt
  B->>D: wifi: the name, the password, a key
  D->>D: joins, keeps the network, SNTP
```

### 12.1 Joining from the deck

- **Connect with nothing saved scans, then sends the scan on the cable** — `wifi_join`, up to `link::kMaxWifiScan` networks, each its
  name, signal and whether it asks a password. The bridge crosses them with the Mac's saved networks and reads the password from the
  Keychain behind macOS's admin prompt. It answers `wifi_choose` (several: the page offers them strongest first, and a pick sends
  `wifi_pick`), `wifi` (the network and its password) or `wifi_error` (`cancelled`, `no_password`, `not_in_reach`).
- **Connect asks only with the bridge on the cable** — the page offers it only then, and the bridge answers a `wifi_join` only from
  the cable, so nothing on the network can make it read the Keychain.
- **The bridge's `wifi` carries the pairing's key**, kept with the network once joined (§12.6). The line, the parse tree's
  password and key, and the reply are wiped once read (§10.1).
- **A network from the bridge is kept once the network gives the deck an address** — `wifi_name` and `wifi_pass` in NVS namespace
  `deck`, unencrypted (§7), with the pairing's key (§12.6). Forget erases all three. A network the flash will not keep is joined for now and never asked for again — not
  when it is lost, after Disconnect or after a restart — and a Forget the flash refuses leaves the network shown saved.
- **A network kept is joined from the deck alone, the Mac not asked** — at boot with the switch on, as the switch goes on, every
  `kRejoinMs` while it is lost, and by Connect on the saved page. Disconnect leaves it, kept; Cancel rests the page on it; the switch
  off turns the radio off. A kept network whose password has changed is asked for as long as it is lost, as the original agent deck
  does: the page shows it joining until Cancel or Forget.
- **A join fails as the agent deck's does** — a password refused outright is `Wrong password` at once; the key handshake timing out
  `kJoinTries` times is `Wrong password`, a weak signal times it out too; any other `kJoinTries` misses, or no address within
  `kJoinMs`, is `Network not found`. The Mac's step fails with the bridge's `wifi_error`, with nothing in reach, with no answer in
  `kAnswerMs`, or at once when the bridge leaves the cable (`No answer`).
- **Nothing logs a network's name or its password** — the Wi-Fi library's own log, which names the network it joins at INFO, is held
  to warnings (`wifi_station::Init`). The host name is `agentdeck-<id>`, the hello's id (§10.2).

### 12.2 The joined page and the cable

- **The joined page's facts are the network's** — `IP`, `Host` (`agentdeck-<id>`, the deck's DHCP name), `Bridge` (`Cable` while the
  bridge is heard, else `None`), `Router`, `Subnet` and `MAC`; the network's bars from its signal (`rules::SignalBars`: three from
  -60 dBm, two from -75, else one).
- **They are read again every `kRefreshMs`** and written to the model only when they change, so no screen rebuilds for nothing.
- **The cable is looked at every `kCableLookMs`** — `devices::UsbPresent()`, VIN through its divider (STICKY_HARDWARE_SPECS §5.4) —
  so the page can say whether the cable or the bridge is missing.

### 12.3 The clock from SNTP

- **Once joined, SNTP asks the zone's server** — `time.windows.com`, or `ntp.aliyun.com` in China's zone (`rules::kTimeZoneChina`),
  as the agent deck asks; the zone moving to or from China's starts it again with the other server. It stops as the network is left.
- **Each sync's time is kept in the RTC** — the sync's flag, set on lwIP's task, is taken on LVGL's, which calls `devices::SetUtc`,
  so the next boot knows the time (§11.3).

### 12.4 The constants

| Constant | Value | Why |
| --- | --- | --- |
| `wifi::kAnswerMs` | 150 s | How long Connect waits for the bridge: the person types an admin password on the Mac |
| `wifi::kJoinTries` | 3 | Joins in a row that fail before an error; one handshake timed out is not enough to call the password wrong |
| `wifi::kJoinMs` | 20 s | How long a join may take to be given an address |
| `wifi::kRejoinMs` | 5 s | A network kept is asked for again this often while it is lost |
| `wifi::kRefreshMs` | 5 s | The joined network's signal and facts read again |
| `wifi::kCableLookMs` | 1 s | The cable looked at, for the page's words |
| `link::kMaxWifiScan` | 10 | The networks a `wifi_join` carries, strongest first, one each by name, plain ASCII only |
| `uart_line::kMaxWrite` | 1 KB | The longest line out: a `wifi_join` of ten names, each escaped at worst to twice its 32 bytes; past `kStackWrite`, 256 B, built on the heap |

### 12.5 Memory, the mock and the tests

- **Internal RAM is kept for the radio** — `sdkconfig.defaults` moves the Wi-Fi library's hot paths out of IRAM and holds six static
  RX buffers, as the agent deck does. The deck logs the internal RAM free when the radio is prepared and each time it joins.
- **While the mock day plays, its radio answers the page** — `deck_wifi` writes nothing to the model then, and the mock keeps the
  page's asks until a restart.
- **The host test** (`tests/host/deck_wifi_lvgl_test.cpp`) drives `deck_wifi` with the real model and link over a stand-in station,
  NVS and SNTP `[HOST]`. It covers the rejoin at boot, Connect through a pick to the network kept, the facts and their refresh, and
  the network lost and rejoined. It covers the saved page, every failure, Forget, the switch, SNTP's server and the RTC, the cable
  and the longest scan.
  `deck_screens_lvgl_test.cpp` checks each stage the page draws.
- **On the V2.0 it works** (the person, 2026-11-27): Connect through the Mac's prompt, the joined page, SNTP setting the clock and
  the RTC, a restart rejoining by itself, Disconnect to the saved page and Connect from it, Cancel while joining, and Forget. The
  radio up leaves 75.6 KB of internal RAM free at boot and 69.4 KB joined, its largest block 31.7 KB. Not yet seen on a V1.0.

### 12.6 The pairing

**A join the bridge gave on the cable brings the pairing's key; joined with it, the deck serves the bridge over Wi-Fi (§12.7), tells
it where on the cable, and the page shows step 3 until the bridge says it kept the pairing.** It is the agent deck's own, its protocol
unchanged, so the bridge on the Mac needs nothing new; the bridge's design doc is the protocol's home. `deck_wifi.cpp` runs it.

```mermaid
sequenceDiagram
  participant D as Deck
  participant B as Bridge
  D->>B: wifi_join (cable)
  B->>D: wifi: the name, the password, a new key (cable)
  D->>D: joins, keeps name, password and key; serves TLS, announces mDNS
  D->>B: wifi_status: id, host, address, port, fingerprint (cable)
  B->>B: keeps key and fingerprint in the Keychain
  B->>D: wifi_paired (cable)
  Note over D: Bridge paired
  B->>D: TLS to port 8443, the certificate pinned
  D->>B: agentdeck-challenge <nonce>
  B->>D: agentdeck-answer <HMAC-SHA256 of the nonce under the key>
  D->>B: agentdeck-ok, then @deck lines both ways
```

- **The key is the pairing's shared secret, not a TLS key** — 32 random bytes from the bridge in 64 lowercase hex digits, new with
  every network it sends, taken whole or not at all (`link::kPairKeyChars`). It is kept as `pair_key` beside the network and wiped
  from RAM once kept. A join without a key leaves a pairing kept before.
- **Step 3 waits for the bridge's word** — the page shows `Pairing bridge` (§4.8) until `wifi_paired`, or until a session answers
  the challenge, which an older bridge that never says `wifi_paired` still does. Past `kJoinMs`, 20 s, it shows `Pairing failed`,
  the deck still joined. Retry sends `wifi_status` on the cable again and waits again, the Mac not asked; Cancel leaves the network,
  saved. `Bridge paired` holds until Done.
- **Only a paired deck serves** — the server starts once joined with a key kept, again each time the network comes back, and is
  started again every `kRejoinMs` while joined if it ended; it stops when the network goes, on Disconnect, Forget and the switch.
  Forget erases the key with the network and keeps the certificate, so a new pairing pins the same one.
- **The tests** — `deck_wifi_lvgl_test.cpp` drives the pairing over a stand-in server (`tests/host/stubs/net_server_fake.cpp`)
  `[HOST]`. It checks the key kept and given to the server, `wifi_status` on the cable and step 3. It checks `Bridge paired` by the
  bridge's word and by a session, its failure and Retry, the server stopped and started again with the network, Forget, and `use`
  raised.
  `deck_screens_lvgl_test.cpp` checks the page's two new states. The handshake itself, mDNS and the cable handing over to Wi-Fi are
  the board's (§9).

### 12.7 The session over Wi-Fi, mDNS and the cable

**Joined and paired, the deck serves the bridge over TLS on port 8443, announced on mDNS as `agentdeck-<id>._agentdeck._tcp`. The
same `@deck` lines run over the session as over the cable, and the cable wins while the bridge is on it.** `components/net_server` is
the agent deck's `net_server`, ported unchanged but for its names; `agent_deck.cpp` carries the session's lines.

- **The deck is the TLS server and signs its own certificate** — an ECDSA P-256 key and a self-signed certificate (`CN=agentdeck`),
  made once and kept in NVS as `tls_key` and `tls_cert`; the bridge pins the certificate's SHA-256 and trusts no CA. TLS 1.2, one
  session at a time. A session's lines reach the deck only after its challenge is answered with the key, within 5 s
  (`net_server::kAuthMs`); a wrong or late answer closes it.
- **mDNS** — the host `agentdeck-<id>.local` (the Wi-Fi MAC's last two bytes, as the hello's `id`), the service `_agentdeck._tcp` on
  8443, its instance the host's name, and one TXT item, `use=<n>`. The standby page's Connect pressed with no link up raises `use`, and
  the bridge's browse takes the change as the deck asking to be active. It counts from 0 at boot. An unpaired deck runs no mDNS.
- **The cable wins** — the bridge counts as on the cable while one of its lines came there within 5 s (the CH343P shows a USB host
  for any computer, so only the bridge's own lines show it). A line goes out, and the hello names its link, on the cable while the
  bridge is on it and has spoken there since the session came up; else on the session, while one is up; else on the cable
  (`agent_deck.cpp` `OnCable`). Over Wi-Fi only `@deck` lines are taken; the console shares the cable alone.
- **The Wi-Fi page's Bridge row** says `Wi-Fi` while a session is up, `Cable` while the bridge is heard, else `None`.
- **Memory** — `sdkconfig.defaults` adds mbedTLS's certificate writer and its dynamic buffers, freed after the handshake, as the
  agent deck sets them: with static buffers its handshake failed for want of internal RAM. The server's task has an 8 KB stack in
  internal RAM, since it reads NVS; a session's decrypted lines, up to 50 KB, wait in PSRAM and are wiped once taken.
- **What the agent deck measured, on its own board** — the 8 KB stack held through 117 handshakes, each 0.5 to 2.6 s (median
  0.8 s), TLS 1.2 with `ECDHE-ECDSA-AES256-GCM-SHA384`; the certificate is 302 B of DER. Its signing, slowed to 40 MHz by light
  sleep, would overrun the 5 s handshake, so the server holds the CPU at full speed for the handshake and the challenge — a lock
  that does nothing here, where power management is off. The handshake's times are not yet measured on the Sticky (§9).
- **On the V2.0 it works** (the person, 2026-11-27): a pairing on the cable, the bridge reaching the deck over Wi-Fi once the cable
  is out, the cable put back taking the link again, and a pairing made again after Forget. The deck joined with 63,399 B of internal
  RAM free, its largest block 31,744 B, and a TLS 1.2 session from the Mac reached the challenge. A bridge whose process has lost
  its local network fails every connect with `No route to host` while the deck answers; restarting the bridge restores it.

## 13. Auto sleep

**On battery, once Auto sleep's quiet has passed with no agent working or waiting on the person, the deck brings its mascot to rest,
draws the glass in full and light-sleeps with its Wi-Fi link kept; a button wakes it, as do moving it, the cable and a request or
question over Wi-Fi.**
The glass keeps its frame with nothing driving it, as e-paper does, so the deck says it is asleep by a still mascot (the person,
2026-11-27) and, on home, the sleep mark `spacing.md` to the right of the link indicator, the follow-up Sticky's `sleep.png` on the
40 px glyph box through `marks/make_marks.py` (`widgets::MakeSleepIndicator`; the person, 2026-11-28). It is the agent deck's idle mode without the backlight's dim. `deck_idle.cpp` runs it; `rules::SleepDue` is its
rule.

### 13.1 The quiet and settling

- **The quiet** — no key and no touch (LVGL's own count), and no news that counts: a request or question, the link announced, an
  agent added. An agent's record resent, usage and the settings do not count. The deck looks once a second (`idle::kLookMs`).
- **Never on the cable** — no power on the USB cable (`devices::UsbPresent`, VIN read through its divider) and the bridge not heard
  on it within 5 s; an agent working or waiting on the person, or a request waiting, keeps it up too, and so does an open overlay — a dialog, a select sheet — since sleep never loses work (DESIGN → Accessibility).
- **Settling** — the quiet passed, the mascot goes to its rest pose and the sleep mark shows (`home::Rest`), the glass is drawn in full, and after at
  least `idle::kSettleMs`, 1.5 s, with the panel resting (`lvgl_display::GlassAtRest`), or 10 s at most, the deck sleeps. A key, a
  touch or news meanwhile keeps it up.

### 13.2 Asleep and waking

- **Asleep** — the deck's awake lock let go, LVGL's timers and tick stopped and its task suspended, the input watcher parked
  (`lvgl_display::Pause`), and power management sleeps the chip from the idle task between wakes. A watcher task looks every 50 ms
  (`idle::kWatchMs`) for a button down, the deck moved, the bridge on the cable, a line queued or the radio's news, and reads the cable's voltage
  every second.
- **What wakes it** — a button, whose press reaches nothing, its release included (DESIGN → Focus and input): the input watcher
  takes a button still down at the wake whole, and the GT911 is reset, silent after light sleep otherwise. Moving the deck wakes it
  with nothing to take: the IMU's wake-up detector, armed as the deck sleeps (`devices::ArmMotionWake`, STICKY_HARDWARE_SPECS §6),
  read by the watcher at each look; without the IMU the buttons alone wake it (the person, 2026-11-28). The cable wakes it and
  keeps it up. A line or the radio wakes LVGL's task only: a request or question wakes the deck through its news, anything else lets
  the deck sleep again after the settle (`idle::kSettleMs`), the glass drawn in full again first if a partial refresh drew on it.
- **Waking, the page is right at once** (the person, 2026-11-27: the times "should come from realtime clock") — the elapsed words, a
  state's time and a request's wait, count from `model::NowMs()`, which the deck gives esp_timer's clock: it runs on through light
  sleep, where LVGL's tick stands still. A wake that counts redraws the page and reads the clock from the RTC at once
  (`home::Rest(false)`), not at the next 5 s tick, and the sleep mark goes with that first frame. While asleep, the glass keeps the
time and the link's face it last drew.
- **The bridge's pings are dropped while asleep** (`agent_deck.cpp` `OnSessionLine`): each would wake LVGL's task for nothing, and
  in a minute they would fill the queue the next request needs. LVGL's tick stands still asleep, so the link is not taken for gone.

### 13.3 Power management and the board

- **Power management** — `sdkconfig.defaults` sets `CONFIG_PM_ENABLE` and tickless idle; `esp_pm_configure` runs at kReady, 240 MHz
  to 40 MHz with light sleep, its `deck_awake` lock held whenever the deck is awake, so the CPU stays at 240 MHz and nothing sleeps
  until the deck lets it. The watcher's stack is in PSRAM, so it never sleeps the chip itself. The CPU stays powered in light sleep
  (`CONFIG_PM_POWER_DOWN_CPU_IN_LIGHT_SLEEP` off): powering it down needs about 18 KB of internal RAM for its retention, and on the
  V2.0 its set-up failed with the radio and TLS in it. The ring buffer's interrupt-side functions run from flash
  (`CONFIG_RINGBUF_PLACE_ISR_FUNCTIONS_INTO_FLASH`, as the agent deck sets it; the UART's interrupt is not in IRAM): it frees 2.8 KB
  of internal RAM, more than power management's own 1.7 KB (`idf.py size`, DIRAM, 2026-11-27).
- **The board through sleep** — the latch is driven high by its own sleep configuration (`gpio_sleep_sel_en`), as measured: let go,
  it would drop the board's power on battery (STICKY_HARDWARE_SPECS §6). The panel's and the touch panel's power, the shared bus's
  chip selects and the other outputs keep their awake level (`gpio_sleep_sel_dis`); `board::PrepareLightSleep` does both. The three buttons are armed to wake it, any low, for each sleep and disarmed after.
- **The tests** — `deck_link_lvgl_test.cpp` checks `rules::SleepDue`, `SettleDone`, `IsPing`, and what ended a sleep and whether it wakes the deck (`rules::WokeBy`, `WakesDeck`) `[HOST]`; the host has no power management, so the deck there
  never sleeps. The sleep itself is left to the board: §9's open item.

