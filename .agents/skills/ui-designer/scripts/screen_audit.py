#!/usr/bin/env python3
"""The screen audit: builds and runs tests/host/screen_audit_lvgl_test.cpp — every screen of the agent deck (home's startup
screen, carousel pages and standby, the needs-you list, a request, a question, the closed-request page, the settings, the
Wi-Fi page in each stage) a page at a time, and its overlays, drawn by the firmware's own code on LVGL's renderer — and prints
what it measured for the ui-designer judge (hierarchy, spacing, consistency, balance, state, medium) and the ux-designer judge
(flow).

    python3 .agents/skills/ui-designer/scripts/screen_audit.py              # the change: the screens it touched
    python3 .agents/skills/ui-designer/scripts/screen_audit.py --all        # every screen: the whole-product audit
    python3 .agents/skills/ui-designer/scripts/screen_audit.py --no-build   # summarise the last run's JSON
    python3 .agents/skills/ui-designer/scripts/screen_audit.py --every      # every metric, not only those outside
    python3 .agents/skills/ui-designer/scripts/screen_audit.py --self-test

A review scores the change, an audit the product. Bare, the audit keeps only the metrics of the screens whose sources the
change touched (against HEAD): each screen is mapped to the files in components/agent_deck/ that build it, and to the names
elsewhere that decide whether it opens — the routes table, the closed page's factory (SCREENS). A screen is touched when a
function or a declared name in one of its files is, or a root is; a function is touched when the change wrote in it or it
calls one that is — across files by the names the touched one's own header declares (button.cpp's button.h; any header for
a source with none of its stem), so a widget change touches every screen that uses that widget, a change to the deck's
shared code (deck_ui.h, the stage, the clock, the model, the flow) every screen that calls what changed, and a screen's
own methods (OnCreate, Build) stay its own. A change to the shared foundation (EVERY_SCREEN: ui, lvgl_display, router, the tokens) touches every
screen; a change to no UI source touches none, and the program is not even built — no UI cap applies. With --all, every
metric is kept.

The program writes .cache/harness/proxies/ui-designer.json and ux-designer.json — `{"judge", "at", "scope": "change" |
"product", "screens": [...], "metrics": [{"dimension", "name", "value", "range": [lo, hi], "ok", "where", "screens"}]}` —
and a one-bit PNG of each view to build/host/audit/, and of each ringed stop to build/host/audit/rings/. A metric
outside its range caps its dimension's score; it never fails the run. Exit 0 when the audit ran, 1 when it could not
build or run, or a fixture — two labels at known gaps, rings cut, let out and doubled, a disabled button's reason
far above it, linked and not, or an off-scale padding's exemptions (a picture's room excused, words, an off-scale
picture, an empty room and a tall foot outside a band not) — misread, or a swipe on one of the deck's lists turned or pressed what it should not.
Bare, each metric also carries `base`: its value at the same place — dimension, name, view, quoted words — when HEAD
draws every screen (null: no such place there), so verify.py caps only what the change made worse
(.agents/HARNESS.md §12.5). HEAD's audit is run once per commit in a git worktree under .cache/harness/worktrees/, which
shares this tree's managed_components and compiled LVGL (about 15 s), then cached in .cache/harness/proxies/base/
<commit>/ and the worktree removed; --no-base leaves it out.
The first run compiles LVGL into build/host/lvgl (about half a minute); later runs take about 10 s. Python 3.9+, standard
library only.
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import re
import shutil
import subprocess
import sys
import tempfile
import time
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(subprocess.run(["git", "rev-parse", "--show-toplevel"], capture_output=True, text=True).stdout.strip()
            or ".")
PROXIES = ROOT / ".cache/harness/proxies"
JUDGES = ("ui-designer", "ux-designer")
_spec = importlib.util.spec_from_file_location("code_proxies", ROOT / ".agents/skills/verify-change/scripts/code_proxies.py")
code_proxies = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(code_proxies)  # its C/C++ function reader, comments and strings blanked

# --- Which screens a change touched -------------------------------------------------------------------------------------

DECK = "components/agent_deck/"
ROUTES = DECK + "agent_deck.cpp"  # the deck's routes table, kRoutes, and the closed page's factory


def own(*names: str) -> tuple:
    """A deck screen's own source and header, by their stem."""
    return tuple(DECK + n + ext for n in names for ext in (".cpp", ".h"))


# Home's states are the startup screen and the carousel, home_screen.cpp, which app_shell's screen_home builds as the root.
HOME = own("home_screen") + ("components/app_shell/screen_home.cpp", "components/app_shell/screen_home.h")
# Each screen the audit names (its views, routes and overlays, tests/host/screen_audit_lvgl_test.cpp) → the files that build it
# ("files": touched when a function or a declared name in one is) and the names elsewhere that decide whether or how it opens
# ("roots": (file, name) — the routes table registers each route's screen, and ClosedRoute makes the closed page from its param).
# The deck's shared code — deck_ui.h's layout, the stage, the clock, the model, the flow, the rules — reaches a screen through the
# calls its files make: a change there touches every screen whose code names what changed.
SCREENS = {
    "startup": {"files": HOME + (DECK + "logo.c",)},
    "home": {"files": HOME}, "session page": {"files": HOME}, "sub-agent page": {"files": HOME},
    "needs-you page": {"files": HOME}, "standby": {"files": HOME},
    "needs you": {"files": own("waiting_screen"), "roots": ((ROUTES, "kRoutes"),)},
    "request": {"files": own("answer_screens"), "roots": ((ROUTES, "kRoutes"),)},
    "question": {"files": own("answer_screens"), "roots": ((ROUTES, "kRoutes"),)},
    "closed answered": {"files": own("closed_page"), "roots": ((ROUTES, "kRoutes"), (ROUTES, "ClosedRoute"))},
    "closed timed out": {"files": own("closed_page"), "roots": ((ROUTES, "kRoutes"), (ROUTES, "ClosedRoute"))},
    "request closed": {"files": own("answer_screens", "closed_page"), "roots": ((ROUTES, "kRoutes"),)},  # its status block
    "settings": {"files": own("settings_screen"), "roots": ((ROUTES, "kRoutes"),)},
    "time zone sheet": {"files": own("settings_screen"), "roots": ((ROUTES, "kRoutes"),)},
    **{f"wifi {stage}": {"files": own("wifi_screen"), "roots": ((ROUTES, "kRoutes"),)}
       for stage in ("joined", "not connected", "no bridge", "off", "saved", "asking", "networks", "joining", "pairing",
                     "failed", "paired")},
    "forget dialog": {"files": own("wifi_screen"), "roots": ((ROUTES, "kRoutes"),)},
}
# The foundation every screen stands on: a change here touches them all.
EVERY_SCREEN = ("components/ui/", "components/lvgl_display/", "components/router/", "components/design_tokens/",
                "components/app_hooks/", "components/widgets/marks/")
# The sources whose functions are read for who calls whom; the headers' names are what one file may call in another.
UI_SOURCES = (DECK, "components/app_shell/screen_", "components/widgets/")
C_EXT = (".c", ".cc", ".cpp", ".h", ".hpp")
DECLARED = re.compile(r"([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*(?:[=\[({;:]|$)")


def is_ui_source(path: str) -> bool:
    return path.endswith(C_EXT) and path.startswith(UI_SOURCES + EVERY_SCREEN)


def declared_on(line: str) -> str | None:
    """The name a declaration line declares: the last identifier before its first `=`, `[`, `(`, `{`, `;` or `:`."""
    head = re.split(r"[=\[({;]", line, maxsplit=1)[0]
    names = [n for n in re.findall(r"[A-Za-z_]\w*", head) if n not in ("const", "constexpr", "static", "inline", "struct",
                                                                      "class", "enum", "namespace", "typedef", "using")]
    return names[-1] if names else None


def names_on_lines(code: str, lines: set, inside: list) -> tuple[set, bool]:
    """The names the changed lines outside every function declare — a line inside an initializer gives the name of the
    array or struct it fills — and whether a changed line could not be placed (then the whole file is taken)."""
    rows = code.split("\n")
    names, lost = set(), False
    for n in sorted(lines):
        if not 1 <= n <= len(rows) or any(a <= n <= b for a, b in inside):
            continue
        text = rows[n - 1].strip()
        if not text or text in ("{", "}", "};", "});"):
            continue  # blank, a comment (blanked) or a brace: nothing drawn changes
        name = declared_on(text) if re.match(r"[A-Za-z_]", text) else None
        k = n
        while name is None and k > 1 and n - k < 400:  # inside an initializer: the declaration that opens it
            k -= 1
            up = rows[k - 1].rstrip()
            if up.endswith("{") and re.match(r"\s*[A-Za-z_]", up):
                name = declared_on(up.strip())
        if name is None:
            lost = True
        else:
            names.add(name)
    return names, lost


def touched_screens(sources: dict, changes: dict) -> tuple[set, str]:
    """The screens a change touched, and why. `sources` {path: text} holds the UI sources; `changes` {path: changed
    lines, or None for a new file} holds every file the change wrote."""
    ui = sorted(f for f in changes if is_ui_source(f))
    if not ui:
        return set(), "no UI source changed — no screen is in the change's scope"
    base = [f for f in ui if f.startswith(EVERY_SCREEN)]
    if base:
        return set(SCREENS), f"{base[0]} is the foundation every screen stands on"
    fns, names, public = [], set(), defaultdict(set)  # fns: (path, short name, body's identifiers); public: by header stem
    for path, text in sources.items():
        code = code_proxies.blank(text)
        if path.endswith((".h", ".hpp")):
            public[stem(path)].update(re.findall(r"[A-Za-z_]\w*", code))
        found = code_proxies.functions(text)
        rows = code.split("\n")
        for name, first, last, _ in found:
            short = name.split("::")[-1]
            # its own name on its first line is no call: a class's OnCreate is not every OnCreate's caller
            fns.append((path, short, set(re.findall(r"[A-Za-z_]\w*", "\n".join(rows[first - 1:last]))) - {short}))
            lines = changes.get(path, set()) if path in changes else set()
            if path in changes and (lines is None or any(first <= n <= last for n in lines)):
                names.add((path, short))
        if path in changes:
            spans = [(a, b) for _, a, b, _ in found]
            lines = changes[path]
            if lines is None:
                names.update((path, n.split("::")[-1]) for n, *_ in found)
                continue
            declared, lost = names_on_lines(code, lines, spans)
            names.update((path, n) for n in declared)
            if lost:
                names.update((path, n.split("::")[-1]) for n, *_ in found)
    touched = called_by(fns, names, public)
    # A new file, or one whose functions were not read, is touched whole.
    paths = {path for path, _ in touched} | {f for f, lines in changes.items() if lines is None or f not in sources}
    hit = {s for s, spec in SCREENS.items()
           if any(f in paths for f in spec["files"]) or any(r in touched for r in spec.get("roots", ()))}
    return hit, f"{len(touched)} function(s) and name(s) touched in {', '.join(ui[:3])}"


def stem(path: str) -> str:
    return path.rsplit("/", 1)[-1].rsplit(".", 1)[0]


def exported(path: str, name: str, public: dict) -> bool:
    """Whether a name `path` defines is seen by other files: declared in its own header — the header itself, or one of the
    same stem (button.cpp's button.h) — or, for a source with no header of its stem, in any header. A screen's class
    methods (OnCreate, Build), declared in no header of the screen's, stay its own."""
    everywhere = set().union(*public.values()) if public else set()
    if path.endswith((".h", ".hpp")):
        return name in everywhere
    return name in public.get(stem(path), everywhere)


def called_by(fns: list, names: set, public: dict) -> set:
    """Every (path, name) the touched names reach upward: a function is touched when it names a touched one — in its
    own file, or in another by a name the touched one's header declares (`exported`). `public` holds each header's
    names by its stem."""
    touched = set(names)
    grew = True
    while grew:
        grew = False
        by_name: dict = defaultdict(set)
        for path, n in touched:
            by_name[n].add(path)
        for path, short, idents in fns:
            if (path, short) in touched:
                continue
            for n in idents & set(by_name):
                if path in by_name[n] or any(exported(p, n, public) for p in by_name[n]):
                    touched.add((path, short))
                    grew = True
                    break
    return touched


def git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, errors="replace").stdout


def change_against_head() -> dict:
    """{path: the new file's changed lines, or None when the file is new} for every file the change wrote."""
    out = {}
    for f in set(git("diff", "--name-only", "HEAD").split()):
        out[f] = code_proxies.changed_lines(f) if (ROOT / f).is_file() else set()
    for f in git("ls-files", "--others", "--exclude-standard").split():
        out[f] = None
    return out


def ui_sources() -> dict:
    names = set(git("ls-files").split()) | set(git("ls-files", "--others", "--exclude-standard").split())
    return {f: (ROOT / f).read_text(errors="replace") for f in sorted(names)
            if f.startswith(UI_SOURCES) and f.endswith(C_EXT) and (ROOT / f).is_file()}


def in_scope(metric: dict, screens: set) -> bool:
    """A metric belongs to the change when a screen it measured was touched; one naming a screen the audit does not map
    belongs to any change that touched a screen."""
    named = set(metric.get("screens") or ())
    return bool(screens) and (not named or bool(named & screens) or bool(named - set(SCREENS)))


def scope_to_change(data: dict, screens: set, why: str) -> dict:
    kept = [m for m in data.get("metrics", []) if in_scope(m, screens)]
    return {**data, "scope": "change", "screens": sorted(screens), "in_scope": sorted(screens), "why": why,
            "scope_what": "the screens whose sources (screens, widgets, tokens, routes) the change touched",
            "metrics": kept}


def write(judge: str, data: dict) -> None:
    PROXIES.mkdir(parents=True, exist_ok=True)
    (PROXIES / f"{judge}.json").write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n")


# --- The base: every screen as HEAD draws it, so verify.py caps only what the change made worse --------------------

BASE_DIR = PROXIES / "base"
WORKTREES = ROOT / ".cache/harness/worktrees"


def metric_key(m: dict) -> tuple:
    """A metric's place, kept across an edit elsewhere: its dimension, its name, its view — a paged screen's page number
    dropped, since a page added before it renumbers the rest — and the words it quotes."""
    where = str(m.get("where", ""))
    view = re.sub(r"\s+p\d+$", "", where.split(":", 1)[0].strip())
    return m.get("dimension"), m.get("name"), view, tuple(re.findall(r"'([^']*)'", where))


def masked(m: dict) -> tuple:
    """A metric's place with the words it quotes masked: its dimension, its name and its `where` — a paged screen's
    page number dropped — with each quoted text `''`, so the px and the layout words it reads must stay as they were."""
    view, _, rest = str(m.get("where", "")).partition(":")
    return m.get("dimension"), m.get("name"), re.sub(r"\s+p\d+$", "", view.strip()), re.sub(r"'[^']*'", "''", rest)


def parts(m: dict) -> list:
    """The places a metric's `where` lists after its view, `a; b` — each as written."""
    _, _, rest = str(m.get("where", "")).partition(":")
    return [p.strip() for p in rest.split("; ") if p.strip()]


def outside(m: dict) -> float:
    lo, hi = m["range"]
    return max(lo - m["value"], m["value"] - hi, 0)


def with_base(data: dict, base: dict) -> dict:
    """Each metric with `base`, its value at the same place at the base — the one with the same `where`, else the
    farthest out of those left at its key — or null when the base has no such place left. Each base metric is matched
    once: a second violation at a key the base held once is new, even on a renumbered page.
    A place renamed — the words it quotes changed, as a label reworded — is the same place when the base has an
    offender of the same metric on the same view left unmatched whose `where` reads the same once the quoted words are
    masked (the same px, the same layout words), out of range by as much or more: matched one to one, the
    farthest-out offender here first, each to the nearest such base offender, so its value then decides. An old one
    fixed while a new one at another gap appears, a second new place, or one farther out finds none and stays new
    (.agents/HARNESS.md §12.5). Places split across a page break that moved — the base's `a; b` on one page of a screen, here
    `a` on it and `b` on the next — are carried when the base's offenders left on the view held each, word for word."""
    index = defaultdict(list)
    for b in base.get("metrics", []):
        index[metric_key(b)].append(b)
    picks: dict = {}
    for k, m in enumerate(data["metrics"]):  # the same `where` first, so a place that stayed keeps its own base
        found = index.get(metric_key(m), [])
        same = next((b for b in found if b.get("where") == m.get("where")), None)
        if same is not None:
            picks[k] = same
            found.remove(same)
    for k, m in enumerate(data["metrics"]):
        if k not in picks:
            found = index.get(metric_key(m), [])
            pick = max(found, key=outside, default=None)
            if pick is not None:
                found.remove(pick)
            picks[k] = pick
    # A renamed place: an offender here with no base left at its key, matched to an offender left on the same view
    # that reads the same with its quoted words masked.
    renamed: dict = {}
    left = defaultdict(list)
    for found in index.values():
        for b in found:
            if b.get("ok") is False:
                left[masked(b)].append(b)
    for k in sorted((k for k, m in enumerate(data["metrics"]) if picks[k] is None and m.get("ok") is False),
                    key=lambda k: -outside(data["metrics"][k])):
        m = data["metrics"][k]
        pool = left.get(masked(m), [])
        pick = min((b for b in pool if outside(b) >= outside(m)), key=outside, default=None)
        if pick is not None:
            pool.remove(pick)
            picks[k], renamed[k] = pick, pick.get("where")
    # A page split: a page's places moved across a page break, as a row grown above them pushes one onto the
    # next page. An offender here with no base yet, counting one per place it lists (`a; b`), is carried when the base
    # offenders left on the same view, of the same metric, held each of those places word for word — each base place
    # taken once.
    places = defaultdict(list)
    for pool in left.values():
        for b in pool:
            for part in parts(b):
                places[masked(b)[:3]].append((part, b.get("where")))
    for k, m in enumerate(data["metrics"]):
        if picks[k] is not None or m.get("ok") is not False:
            continue
        mine, pool = parts(m), places.get(masked(m)[:3], [])
        if not mine or m.get("value") != len(mine):
            continue
        taken = []
        for part in mine:
            hit = next((i for i, (p, _) in enumerate(pool) if p == part and i not in taken), None)
            if hit is None:
                break
            taken.append(hit)
        else:
            sources = list(dict.fromkeys(pool[i][1] for i in taken))
            for i in sorted(taken, reverse=True):
                pool.pop(i)
            picks[k], renamed[k] = {"value": m["value"]}, "; ".join(sources)
    for k, m in enumerate(data["metrics"]):
        m["base"] = picks[k]["value"] if picks[k] else None
        if k in renamed:
            m["base_where"] = renamed[k]  # the place as the base named it, before its words changed
    return {**data, "base_commit": base.get("commit")}


def drop_worktree(wt: Path) -> None:
    """The base's worktree gone: its links into this tree removed first, so nothing is deleted through them."""
    for link in (wt / "managed_components", wt / "build/host/lvgl"):
        if link.is_symlink():
            link.unlink()
    # Only this worktree: a repo-wide `git worktree prune` could drop another worktree's records.
    subprocess.run(["git", "worktree", "remove", "--force", str(wt)], cwd=ROOT, capture_output=True)
    shutil.rmtree(wt, ignore_errors=True)


def base_results(commit: str) -> tuple:
    """({judge: every screen's results at `commit`}, how they were had). Cached by the commit's hash in
    .cache/harness/proxies/base/; else audited once in a git worktree of that commit under .cache/harness/worktrees/,
    which shares this tree's managed_components and compiled LVGL, so only the audit and its fonts compile. The worktree
    is removed after. ({}, why) when the base cannot be had — then each metric caps as before."""
    cache = BASE_DIR / commit
    got = {j: load(cache / f"{j}.json") for j in JUDGES}
    if all(got.values()):
        return got, f"the base {commit[:9]}, from the cache"
    if not (ROOT / "managed_components/lvgl__lvgl/src").is_dir():
        return {}, "no managed_components/lvgl__lvgl to build the base with — run a firmware build once"
    t0, wt = time.time(), WORKTREES / f"base-{commit[:12]}"
    drop_worktree(wt)
    WORKTREES.mkdir(parents=True, exist_ok=True)
    # -f: a record of this path left by a run that died is taken over, not refused
    if subprocess.run(["git", "worktree", "add", "-f", "--detach", "--quiet", str(wt), commit], cwd=ROOT,
                      capture_output=True).returncode != 0:
        return {}, f"git worktree add at {commit[:9]} failed"
    try:
        (wt / "managed_components").symlink_to(ROOT / "managed_components", target_is_directory=True)
        (wt / "build/host").mkdir(parents=True, exist_ok=True)
        if (ROOT / "build/host/lvgl").is_dir():
            (wt / "build/host/lvgl").symlink_to(ROOT / "build/host/lvgl", target_is_directory=True)
        (wt / ".cache/harness/proxies").mkdir(parents=True, exist_ok=True)
        proc = subprocess.run(["bash", "tests/host/run.sh", "screen_audit"], cwd=wt, capture_output=True, text=True,
                              errors="replace")
        got = {j: load(wt / ".cache/harness/proxies" / f"{j}.json") for j in JUDGES}
        if proc.returncode != 0 or not all(got.values()):
            return {}, f"the audit at the base {commit[:9]} failed (exit {proc.returncode})"
        shutil.rmtree(BASE_DIR, ignore_errors=True)  # one base kept: this one
        cache.mkdir(parents=True)
        for j, d in got.items():
            (cache / f"{j}.json").write_text(json.dumps({**d, "commit": commit}, indent=1, ensure_ascii=False) + "\n")
        return got, f"the base {commit[:9]}, audited once in a worktree in {time.time() - t0:.0f} s"
    finally:
        drop_worktree(wt)


def build_and_run() -> tuple[int, str]:
    """Runs the host test runner on the audit alone; (exit, the lines that are not compiler chatter)."""
    proc = subprocess.run(["bash", "tests/host/run.sh", "screen_audit"], cwd=ROOT, capture_output=True, text=True,
                          errors="replace")
    keep = [line for line in (proc.stdout + proc.stderr).splitlines()
            if line.strip() and "Include public headers" not in line and "#warning" not in line
            and not line.lstrip().startswith(("^", "|")) and not line.lstrip()[:1].isdigit()]
    return proc.returncode, "\n".join(keep)


def load(path: Path) -> dict | None:
    try:
        data = json.loads(path.read_text())
    except (OSError, ValueError):
        return None
    return data if isinstance(data, dict) and isinstance(data.get("metrics"), list) else None


def problems(data: dict) -> list:
    """The ways a proxy file breaks the contract, empty when it keeps it."""
    out = []
    for key in ("judge", "at", "metrics"):
        if key not in data:
            out.append(f"no {key}")
    for i, m in enumerate(data.get("metrics", [])):
        for key, kind in (("dimension", str), ("name", str), ("value", (int, float)), ("range", list), ("ok", bool),
                          ("where", str)):
            if not isinstance(m.get(key), kind):
                out.append(f"metric {i}: {key} missing or not {getattr(kind, '__name__', 'a number')}")
        if isinstance(m.get("range"), list) and len(m["range"]) != 2:
            out.append(f"metric {i}: range is not [lo, hi]")
    return out


def summarise(data: dict, show_all: bool, limit: int = 12) -> list:
    """The summary's lines: per dimension, how many metrics and how many outside, then the outside ones."""
    by_dim = defaultdict(lambda: [0, 0])
    for m in data["metrics"]:
        by_dim[m["dimension"]][0] += 1
        by_dim[m["dimension"]][1] += 0 if m["ok"] else 1
    outside = [m for m in data["metrics"] if not m["ok"]]
    lines = [f"{data['judge']}: {len(data['metrics'])} metrics, {len(outside)} outside their range (at {data['at']})"]
    for dim, (n, bad) in sorted(by_dim.items()):
        lines.append(f"  {dim:<12} {n:>4} measured  {bad:>3} outside" + ("  -> caps the dimension at 2" if bad else ""))
    shown = data["metrics"] if show_all else outside
    for m in shown[: None if show_all else limit]:
        lo, hi = m["range"]
        lines.append(f"  {'ok ' if m['ok'] else 'OUT'} {m['dimension']}: {m['name']} = {m['value']:g} "
                     f"(range {lo:g}–{hi:g}) — {m['where'][:160]}")
    if not show_all and len(outside) > limit:
        lines.append(f"  … {len(outside) - limit} more outside: --every, or {PROXIES.relative_to(ROOT)}/{data['judge']}.json")
    return lines


def self_test() -> int:
    failures = []
    checks[0] = 8

    def check(ok: bool, what: str):
        if not ok:
            failures.append(what)

    good = {"judge": "ui-designer", "at": "2026-11-23T00:00:00Z", "metrics": [
        {"dimension": "hierarchy", "name": "type sizes on the view", "value": 2, "range": [1, 3], "ok": True,
         "where": "home"},
        {"dimension": "spacing", "name": "spacing values off the token scale", "value": 1, "range": [0, 0], "ok": False,
         "where": "settings p9: 28 px"},
    ]}
    check(problems(good) == [], "a well-formed file keeps the contract")
    check(problems({"judge": "x", "metrics": [{"dimension": "d"}]}) != [], "a file missing keys breaks it")
    lines = summarise(good, show_all=False)
    check(lines[0].startswith("ui-designer: 2 metrics, 1 outside"), "the head line counts metrics and outside ones")
    check(any("spacing" in line and "caps" in line for line in lines), "a dimension with one outside is capped")
    check(not any("type sizes" in line for line in lines), "a metric in its range is not listed without --all")
    check(any("type sizes" in line for line in summarise(good, show_all=True)), "--every lists every metric")
    with tempfile.TemporaryDirectory() as tmp:
        p = Path(tmp) / "x.json"
        p.write_text(json.dumps(good))
        check(load(p) == good, "a proxy file loads")
        p.write_text("not json")
        check(load(p) is None, "a broken file loads as nothing")
    scope_checks(check)
    for f in failures:
        print(f"FAIL  {f}")
    print(f"screen_audit self-test: {checks[0] - len(failures)} of {checks[0]} checks pass")
    return 1 if failures else 0


checks = [0]


def scope_checks(check) -> None:
    """Which screens a change touches, on a deck of the test's own; and the real deck's files and roots are there, and every
    screen named here is one the audit program emits."""
    ui_h = """namespace agent_deck::layout {
inline constexpr int32_t kChipTop = 140;
inline lv_obj_t *Words(lv_obj_t *parent, const char *text)
{
    return ui::NewLabel(parent, text);
}
}  // namespace agent_deck::layout
"""
    home = """namespace agent_deck::home {
namespace {
class Home {
public:
    void Place(lv_obj_t *root)
    {
        lv_obj_t *chip = widgets::MakeChip(root, "1 needs you");
        lv_obj_set_y(chip, layout::kChipTop);
        layout::Words(root, "Usage");
        stage_.Start();
    }
    Stage stage_;
};
Home s_home;
}  // namespace
void Create(lv_obj_t *root, lv_group_t *) { s_home.Place(root); }
}  // namespace agent_deck::home
"""
    settings = """namespace agent_deck {
namespace {
class Settings final : public router::Screen {
public:
    void OnCreate(lv_obj_t *root, lv_group_t *) override
    {
        layout::Words(root, "Settings");
        back_ = widgets::MakeButton(root, "Back");
    }
    void Start()
    {
        lv_obj_invalidate(back_);
    }
    // a comment

private:
    lv_obj_t *back_ = nullptr;
};
}  // namespace
std::unique_ptr<router::Screen> SettingsScreen() { return std::make_unique<Settings>(); }
}  // namespace agent_deck
"""
    deck = """namespace agent_deck {
namespace {
std::unique_ptr<router::Screen> ClosedRoute(const char *param)
{
    return ClosedScreen(param != nullptr);
}
constexpr router::Route kRoutes[] = {
    {flow::kRouteSettings, router::NoParam<SettingsScreen>},
    {flow::kRouteClosed, ClosedRoute},
};
}  // namespace
}  // namespace agent_deck
"""
    button = "namespace widgets {\nlv_obj_t *MakeButton(lv_obj_t *p, const char *t)\n{\n    return Face(p, t);\n}\n}\n"
    chip = "namespace widgets {\nlv_obj_t *MakeChip(lv_obj_t *p, const char *t)\n{\n    return nullptr;\n}\n}\n"
    header = "namespace widgets {\nlv_obj_t *MakeButton(lv_obj_t *, const char *);\nlv_obj_t *MakeChip(lv_obj_t *, const char *);\n}\n"
    stage_h = "namespace agent_deck {\nclass Stage {\npublic:\n    void Start();\n};\n}  // namespace agent_deck\n"
    stage = "namespace agent_deck {\nvoid Stage::Start()\n{\n    voice_.Start();\n}\n}  // namespace agent_deck\n"
    settings_h = "namespace agent_deck {\nstd::unique_ptr<router::Screen> SettingsScreen();\n}  // namespace agent_deck\n"
    ui_path, home_path, settings_path = DECK + "deck_ui.h", DECK + "home_screen.cpp", DECK + "settings_screen.cpp"
    src = {ui_path: ui_h, home_path: home, settings_path: settings, ROUTES: deck, DECK + "deck_stage.h": stage_h,
           DECK + "deck_stage.cpp": stage, DECK + "settings_screen.h": settings_h,
           "components/widgets/src/button.cpp": button, "components/widgets/src/chip.cpp": chip,
           "components/widgets/include/widgets/button.h": header}
    line = lambda text, needle: {next(k for k, ln in enumerate(text.split("\n"), 1) if needle in ln)}  # noqa: E731
    homes = {s for s, spec in SCREENS.items() if home_path in spec["files"]}
    settings_views = {"settings", "time zone sheet"}
    routed = {s for s, spec in SCREENS.items() if (ROUTES, "kRoutes") in spec.get("roots", ())}
    cases = [
        ("a change to one screen's create touches that screen and its overlay", {settings_path: line(settings, "MakeButton")},
         settings_views),
        ("a widget change touches every screen that uses it", {"components/widgets/src/button.cpp": {4}}, settings_views),
        ("another widget, the screens that use it", {"components/widgets/src/chip.cpp": {4}}, homes),
        ("a shared helper in deck_ui.h touches each screen that calls it", {ui_path: line(ui_h, "return ui::NewLabel")},
         homes | settings_views),
        ("a constant a screen reads touches it", {ui_path: line(ui_h, "kChipTop = 140")}, homes),
        ("a row in the routes table touches every routed screen", {ROUTES: line(deck, "kRouteSettings")}, routed),
        ("the closed page's factory touches the closed pages", {ROUTES: line(deck, "return ClosedScreen")},
         {"closed answered", "closed timed out"}),
        ("the stage's code touches the screens that hold one", {DECK + "deck_stage.cpp": {4}}, homes),
        ("a screen's own method, named as another's header names one, touches that screen only",
         {settings_path: line(settings, "lv_obj_invalidate")}, settings_views),
        ("a comment touches no screen", {settings_path: line(settings, "// a comment")}, set()),
        ("a new file of a screen's touches it whole", {DECK + "waiting_screen.h": None}, {"needs you"}),
        ("the foundation touches every screen", {"components/router/router.cpp": {1}}, set(SCREENS)),
        ("home's own file touches home's states", {"components/app_shell/screen_home.cpp": {3}}, homes),
        ("no UI source, no screen", {".agents/skills/x/SKILL.md": {1}, "docs/A.md": None}, set()),
    ]
    for name, changes, want in cases:
        checks[0] += 1
        got, _ = touched_screens(src, changes)
        check(got == want, f"{name}: {sorted(got)}, want {sorted(want)}")
    m = lambda *screens: {"screens": list(screens)}  # noqa: E731
    checks[0] += 3
    check(in_scope(m("settings"), {"settings"}) and not in_scope(m("request"), {"settings"}),
          "a metric is kept for its screens only")
    check(in_scope(m("deck.unmapped"), {"settings"}) and not in_scope(m("settings"), set()), "an unmapped screen goes with any "
          "UI change; nothing touched keeps nothing")
    # The base: a place is matched by its key — a page renumbered is the same place; new words are a new one.
    off = {"dimension": "spacing", "name": "spacing values off the token scale", "value": 1, "range": [0, 0],
           "ok": False, "where": "settings p10: 28 px between blocks, above at 'Brightness'"}
    edges = {"dimension": "balance", "name": "left edges", "value": 5, "range": [1, 3], "ok": False,
             "where": "settings p18: 24 px 'Sound'; 39 px 'Status'"}
    base = {"commit": "abc",
            "metrics": [off, edges, dict(edges, value=4, where="settings p18: 2 px 'Sound'; 3 px 'Status'")]}
    data = {"metrics": [dict(off, where="settings p11: 28 px between blocks, above at 'Brightness'"), dict(edges),
                        dict(edges, where="settings p19: 9 px 'Sound'; 8 px 'Status'"),
                        dict(off, where="settings p12: 20 px between blocks, above at 'Contrast'")]}
    got = [m["base"] for m in with_base(data, base)["metrics"]]
    checks[0] += 3
    check(got == [1, 5, 4, None], f"each metric's base is the value at its place, else the farthest out left at its "
          f"key, none at a new place: {got}")
    twice = {"metrics": [dict(off, where="settings p11: 28 px between blocks, above at 'Brightness'"),
                         dict(off, where="settings p14: 28 px between blocks, above at 'Brightness'")]}
    got = [m["base"] for m in with_base(twice, {"metrics": [off]})["metrics"]]
    check(got == [1, None], f"a second violation at a place the base held once is new, not carried: {got}")
    # A renamed place: "Wrong password" → "Wrong key", the failed Wi-Fi step's two off-scale gaps unchanged.
    failed = dict(off, value=2, screens=["wifi failed"], where="wifi failed: 40 px between blocks, above at 'Wrong password'; "
                                                              "80 px between blocks, above at 'Retry'")
    renamed = lambda v: dict(failed, value=v, where=failed["where"].replace("'Wrong password'", "'Wrong key'"))  # noqa: E731
    checks[0] += 3
    got = with_base({"metrics": [renamed(2)]}, {"metrics": [failed]})["metrics"][0]
    check(got["base"] == 2 and got.get("base_where") == failed["where"],
          f"a renamed place with the same value is carried, its base's place named: {got.get('base')}")
    got = with_base({"metrics": [renamed(3)]}, {"metrics": [failed]})["metrics"][0]
    check(got["base"] is None, f"a renamed place farther out than the base's is new: {got['base']}")
    other = dict(off, where="settings p12: 20 px between blocks, above at 'Contrast'")
    got = [m["base"] for m in with_base({"metrics": [dict(off, where="settings p11: 28 px between blocks, above at 'Hue'"),
                                                     other]}, {"metrics": [off]})["metrics"]]
    check(got == [1, None], f"one renamed place takes the base's one offender; an extra place stays new: {got}")
    old = dict(off, where="settings p3: 28 px between blocks, above at 'Old'")
    checks[0] += 2
    got = with_base({"metrics": [dict(off, where="settings p9: 36 px between blocks, above at 'New'")]},
                    {"metrics": [old]})["metrics"][0]
    check(got["base"] is None, f"an old place fixed and a new one at another gap on the view is new, not a rename: "
                               f"{got['base']}")
    got = with_base({"metrics": [dict(off, where="settings p4: 28 px between blocks, above at 'New'")]},
                    {"metrics": [old]})["metrics"][0]
    check(got["base"] == 1, f"the same px with its words changed, on a renumbered page, is a rename: {got['base']}")
    # A page split: settings p13's two off-scale gaps, pushed onto p13 and p14 by a page break that moved.
    a, b = "28 px between blocks, above at 'Networks in range'", "19 px between blocks, above at 'Wrong password'"
    both = dict(off, value=2, where=f"settings p13: {a}; {b}")
    split = [dict(off, where=f"settings p13: {a}"), dict(off, where=f"settings p14: {b}")]
    checks[0] += 3
    got = with_base({"metrics": [dict(x) for x in split]}, {"metrics": [both]})["metrics"]
    check([m["base"] for m in got] == [1, 1] and got[1].get("base_where") == both["where"],
          f"places split across a page break are carried, the base's page named: {[m['base'] for m in got]}")
    got = with_base({"metrics": [dict(x) for x in split] + [dict(off, where=f"settings p15: {a}")]},
                    {"metrics": [both]})["metrics"]
    check([m["base"] for m in got] == [1, 1, None], f"a base place taken once: a third copy is new: "
                                                    f"{[m['base'] for m in got]}")
    got = with_base({"metrics": [dict(off, value=2, where=f"settings p14: {b}; 36 px between blocks, above at 'New'")]},
                    {"metrics": [both]})["metrics"][0]
    check(got["base"] is None, f"a split page with a place the base did not hold is new: {got['base']}")
    check(with_base({"metrics": []}, base)["base_commit"] == "abc", "the results name the base they were held against")
    # The real deck: every screen's files and roots are there, and every screen named here is one the audit program emits.
    checks[0] += 2
    gone = sorted({f for spec in SCREENS.values() for f in spec["files"] if not (ROOT / f).is_file()})
    for path, name in sorted({r for spec in SCREENS.values() for r in spec.get("roots", ())}):
        text = (ROOT / path).read_text(errors="replace") if (ROOT / path).is_file() else ""
        defined = {n.split("::")[-1] for n, *_ in code_proxies.functions(text)}
        if name not in defined and not re.search(rf"\b{name}\s*(\[[^\]]*\])?\s*=", code_proxies.blank(text)):
            gone.append(f"{path}: {name}")
    check(not gone, f"every screen's file and root is in the deck: missing {gone}")
    audit = ROOT / "tests/host/screen_audit_lvgl_test.cpp"
    emitted = set(re.findall(r'"([a-z][a-z -]*)"', audit.read_text(errors="replace"))) if audit.is_file() else set(SCREENS)
    check(set(SCREENS) <= emitted, f"every screen mapped is one the audit names: {sorted(set(SCREENS) - emitted)} are not")


def main(argv: list) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--all", action="store_true", help="every screen: the whole-product audit, not the change")
    parser.add_argument("--no-build", action="store_true", help="summarise the last run's JSON only")
    parser.add_argument("--every", action="store_true", help="list every metric, not only those outside their range")
    parser.add_argument("--no-base", action="store_true", help="leave out the base's values: every metric out of "
                                                               "range then caps")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args(argv)
    if args.self_test:
        return self_test()
    screens, why = set(SCREENS), "every screen (--all)"
    if not args.all:
        screens, why = touched_screens(ui_sources(), change_against_head())
        print(f"scope: the change — {why}; screens: {', '.join(sorted(screens)) or 'none'}")
        if not screens:
            at = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
            for judge in JUDGES:
                write(judge, {"judge": judge, "at": at, "scope": "change", "screens": [], "in_scope": [], "why": why,
                              "scope_what": "the screens whose sources (screens, widgets, tokens, routes) the change "
                                            "touched", "metrics": []})
            print("no UI cap applies: nothing measured, nothing built")
            return 0
    if not args.no_build:
        t0 = time.time()
        code, out = build_and_run()
        if code != 0:
            print(f"screen audit: the host build, its fixture or its run failed (exit {code}):\n{out[-3000:]}")
            return 1
        print(f"screen audit ran in {time.time() - t0:.0f} s; PNGs of each view in build/host/audit/, of each ringed stop in rings/")
    base: dict = {}
    if not args.all and not args.no_base:
        base, how = base_results(git("rev-parse", "HEAD").strip())
        print(f"base: {how}" + ("" if base else " — no base values: each metric out of range caps as before"))
    status = 0
    for judge in JUDGES:
        data = load(PROXIES / f"{judge}.json")
        if data is None:
            print(f"{judge}: no {PROXIES.relative_to(ROOT)}/{judge}.json — run without --no-build")
            status = 1
            continue
        bad = problems(data)
        if bad:
            print(f"{judge}: the file breaks the proxy contract: {'; '.join(bad[:5])}")
            status = 1
            continue
        if not args.all:
            data = scope_to_change(data, screens, why)
            data = with_base(data, base[judge]) if base.get(judge) else data
            write(judge, data)
        print("\n".join(summarise(data, args.every)))
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
