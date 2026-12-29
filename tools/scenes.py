"""Scenes: named places to start a test from, made of the player's own saves, and the way to them in a running game.

A scene is <lab>/scenes/<name>/scene.json. It names the save files it needs by path and sha256 in the content store
(<lab>/saves) and the backup they came from, which carries a keep mark so that prune never deletes it. Nothing is copied
twice, and nothing about a scene goes into the repository: names and notes are technical and never tell the story.

A served session keeps every save of the backup in its private profile, opens with Continue (`enter`) and goes from
scene to scene with the game's own load list (`switch`). `enter`, `switch`, `rouse` and `leave` press the game's controls
through the mod, one press at a time, only on pages the mod has read. The place of a scene's save in that list is counted
in the session's private copy of the saves as it is when the way begins, never in the backup: the game may have made a save
there since. See docs/SAVES.md.
"""
import contextlib
import json
import math
import re
import time
from dataclasses import dataclass
from pathlib import Path
from typing import NamedTuple

import game
import machine
import saves
import wheel

NAME = re.compile(r"[a-z][a-z0-9-]{0,31}")
SAVE = re.compile(r"(?:autosave|checkpointsave|manualsave)\d+\.dat")
MANUAL = re.compile(r"manualsave\d+\.dat")

# What the root menu showed in the real game (docs/hooks/1.10.89.0.md), as the stacks of page numbers, bottom first.
SPLASH, TITLE, LOADING, RECAP = 38, 37, 12, 26
TERMINAL, SYSTEM, LIST, CARGO = (2, 16, 28), (2, 16, 28, 19), (2, 16, 28, 19, 18), (2, 16, 28, 5)
SYSTEM_ALONE = (SYSTEM[-1],)
SYSTEM_LIST = LIST[-2:]
INTERACTION = ((4,), (10,))  # the interaction screen and its next page in the interior scene
# As `pad status` reports them: the XInput masks.
BUTTONS = {"up": 0x0001, "down": 0x0002, "left": 0x0004, "right": 0x0008, "start": 0x0010, "rb": 0x0200,
           "a": 0x1000, "b": 0x2000, "x": 0x4000, "y": 0x8000}

NEVER = ("x", "y")  # `switch` presses neither: Y deletes a save in the load list

POLL = 0.2         # seconds between two looks at the game
STABLE = 0.4       # a page must stand still this long, with nothing opening or closing, before it is pressed
SETTLE = 1.5       # after a press the game read, how long the page has to change before it may be pressed again
PRESS_MS = 250
READ = 1.2         # the host drops a press the game has not read within a second
CONNECT = 8        # the game looks for a missing controller every two or three seconds
HOLD_MS = 6000
TRIES = 5          # presses on one page that stays as it is
ALONE_WAIT = 20    # seconds for the world to be free after the one B on [19] alone
MOST = 12          # presses in one entry, whatever the pages do
NOTICE_WAIT = 3    # after the first free look at the world: how long a late page may still come. The offline notice
AFTER_LOAD = 10    # came up to 25 s later, but not since every session starts offline (play_home.start_offline). After a load
                   # it is longer: in run S129 a world declared free after 3 s was not free again between 3 and 9 s
                   # later, and the next trial found a menu
QUIET = 4          # after the last notice: how long the world must stay free
UNKNOWN_WAIT = 10  # a page nobody may press can stand this long before it is reported
MOD_WAIT = 20      # a game that has just started may take this long to answer `menu`
UI_WAIT = 8        # how long a step of `switch` waits for the page it expects
STEP = 0.6         # between presses that move a wheel or a cursor and show no page of their own
LIST_STEP = 0.55   # leave the scrolling row time to settle even after the pad has read and released Down
OPEN = 0.8         # for a wheel or a question to open: it has the same pages as before
UNFOLD = 1.5       # for the terminal to unfold after its pages are there: it takes no press before that
PACES = (1, 1.7, 3)  # `travel` takes its waits this many times as long, one try after the other
WHEEL = 3          # tries at the terminal's wheel before it is given up: each wrong one is backed out of with B
BACK = 3           # B presses to get from a wrong entry of the wheel back to the map
STARTS = 3         # presses of Start in one walk when each shows [19] alone. In the log to 23 December 2026 the page stood still
                   # from 0.4 s after Start, and a Start 5 s to 5.6 min later always showed it again: only a new game cured it
FAR = 30           # metres from the place of a scene that still count as being in it
SHOWS = 10         # seconds the game has to show where its camera stands
PLACE_WAIT = 20    # seconds the camera may take to get to the place of the scene. After a load the game shows the player at one
                   # place and, some seconds later, puts it at the saved one: open-ground stands 2051 m from itself that way
                   # (runs S130 and S131), and which one a single look found depended on the moment
STEADY = 10        # first entry: how long the camera must stay within 5 m before that is the place of the scene. It is learned
                   # once, and a look at the player's first place after a load would be kept for good


class Stored(NamedTuple):
    path: str
    sha256: str
    size: int
    mtime_ns: int


@dataclass(frozen=True)
class Scene:
    name: str
    saves: tuple[str, ...]    # relative paths inside the game's save folder, as in the backup manifest
    note: str                 # technical words only
    files: tuple[Stored, ...] = ()   # the same saves, as the backup holds them
    backup: str = ""
    entered: str = ""         # how a person got into it the first time
    when: str = ""
    store: Path | None = None
    home: Path | None = None  # its folder in the lab; none for a save that is not recorded as a scene


@contextlib.contextmanager
def readable():
    """saves.py has its own Failed; whoever asked must see machine.Failed."""
    try:
        yield
    except saves.Failed as error:
        raise machine.Failed(str(error)) from error


def folder(lab):
    return Path(lab) / "scenes"


def names(lab):
    return sorted(path.parent.name for path in folder(lab).glob("*/scene.json"))


def load(lab, name):
    found = names(lab)
    if not NAME.fullmatch(name) or name not in found:
        raise machine.Failed(f"there is no scene named {name}; known: {', '.join(found) or 'none'}")
    store = Path(lab) / "saves"
    try:
        row = json.loads((folder(lab) / name / "scene.json").read_text(encoding="utf-8"))
        files = tuple(Stored(e["path"], e["sha256"], e["size"], e["mtime_ns"]) for e in row["saves"])
        if row["name"] != name or not files or not all(saves.sound(e._asdict()) and SAVE.fullmatch(e.path.rpartition("/")[2])
                                                       for e in files):
            raise ValueError("an entry is missing, malformed or not a save")
        scene = Scene(name, tuple(e.path for e in files), str(row["note"]), files, str(row["backup"]),
                      str(row.get("entered", "")), str(row.get("when", "")), store, folder(lab) / name)
        with readable():
            saves.load(store, scene.backup)  # a scene whose backup is gone has nothing to be checked against
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        raise machine.Failed(f"scene {name} cannot be read: {error}") from error
    saves.flag(store, scene.backup).touch()  # whoever removed the mark, prune must still keep what a scene uses
    return scene


def add(lab, name, backup, paths, note, entered=""):
    """Record a scene from files of a backup, and mark that backup so prune keeps it."""
    if not NAME.fullmatch(name) or (folder(lab) / name).exists():
        raise machine.Failed(f"{name} is not a free scene name (lower case letters, digits and dashes)")
    if not note.strip():
        raise machine.Failed("a scene needs a technical note")
    store = Path(lab) / "saves"
    with readable():
        backup, manifest = saves.intact(store, backup)
    held = {entry["path"]: entry for entry in manifest["files"]}
    missing = [path for path in paths if path not in held or not SAVE.fullmatch(path.rpartition("/")[2])]
    if not paths or missing:
        raise machine.Failed(f"backup {backup} has no save named {', '.join(missing) or '(none given)'}")
    row = {"format": 1, "name": name, "backup": backup, "note": note.strip(), "entered": entered,
           "when": saves.stamp().isoformat(timespec="seconds"),
           "saves": [{key: held[path][key] for key in ("path", "sha256", "size", "mtime_ns")} for path in paths]}
    (folder(lab) / name).mkdir(parents=True)
    saves.write_atomic(folder(lab) / name / "scene.json", json.dumps(row, indent=1))
    return load(lab, name)


# --- from the started game to free movement ----------------------------------------------------------------------------

class Pad:
    """The virtual controller: kept present, and pressed one button at a time, each press read before the next."""

    def __init__(self, ask):
        self.ask, self.until, self.linked, self.last, self.count = ask, 0.0, False, None, 0
        self.last_button = None

    def refresh(self, strict):
        """Keep the controller present. Early in the start the game may not take it yet, and that is not an error."""
        now = time.monotonic()
        if now < self.until - 2:
            return
        reply = self.ask("pad", "hold", str(HOLD_MS))
        if reply.get("ok"):
            if now > self.until:
                self.linked = False  # it was gone, so the game has to look for it again
            self.until = now + HOLD_MS / 1000
        elif strict:
            raise machine.Failed(f"the game refuses the virtual controller: {reply.get('why', reply)}")

    def connect(self):
        """Hold the controller until `pad status` says the game has picked it up. The game looks for a missing controller
        only every two or three seconds, and every press before that is lost."""
        self.refresh(True)
        end = time.monotonic() + CONNECT
        while not self.linked:
            if self.ask("pad", "status").get("connected"):
                self.linked = True
            elif time.monotonic() > end:
                raise machine.Failed(f"the game has not picked up the virtual controller in {CONNECT} s")
            else:
                time.sleep(0.1)

    def press(self, button, gap=0.0, *, expected=None, verify=None):
        """Press once, at least `gap` seconds after the last press began, and wait until the game has read it. False when
        it did not within a second, which means nothing was pressed."""
        self.refresh(True)
        if not self.linked:
            self.connect()
        while self.last is not None and time.monotonic() < self.last + gap:
            time.sleep(0.01)
        # Button status is a sample, not an event. A late poll of the previous
        # Down cannot acknowledge the next Down or permit a choice of save.
        if expected in (SYSTEM, LIST) and self.last_button:
            end = time.monotonic() + READ
            while True:
                state = self.ask("pad", "status")
                if state.get("connected") and state.get("buttons") == 0:
                    break
                if time.monotonic() >= end:
                    raise machine.Failed(f"no release of {self.last_button.upper()} in the save menus. No {button.upper()} sent")
                time.sleep(0.03)
        # Connection and cursor delays can outlive the last page observation.
        current = self.ask("menu")
        if expected == SYSTEM_ALONE:
            if button != "b" or steady(current) != SYSTEM_ALONE:
                raise NoMap("the page changed before backing out of [19]. No input sent")
        elif pages_of(current) == SYSTEM_ALONE:
            raise NoMap(f"the game showed [19] without the map. No {button.upper()} sent")
        elif expected in (SYSTEM, LIST) and steady(current) != expected:
            raise machine.Failed(f"the save menu page changed before {button.upper()}. No input sent")
        if verify is not None:
            verify()
            if steady(self.ask("menu")) != expected:
                raise UnsafeReload(f"the save menu page changed during verification. No {button.upper()} sent")
        self.last = time.monotonic()
        self.last_button = button
        reply = self.ask("pad", button, str(PRESS_MS))
        if not reply.get("ok"):
            raise machine.Failed(f"the game refused the press of {button.upper()}: {reply.get('why', reply)}")
        self.count += 1
        end = time.monotonic() + READ
        while time.monotonic() < end:
            if self.ask("pad", "status").get("buttons", 0) & BUTTONS[button]:
                return True
            time.sleep(0.03)
        return False


def look(ask):
    """(the root menu as the mod reads it, whether the world is free of menus: True, False or None for unknown)."""
    menu = ask("menu")
    if not menu.get("ok"):
        raise machine.Failed(f"the mod has no `menu` command ({menu.get('why', 'no reason given')}): build and let the game take it")
    return menu, free_of_menus(ask, menu)


def free_of_menus(ask, menu):
    """Whether the world is free of menus: True, False or None for unknown. The player's room in the ship has no free movement and
    never counts for the host. There it is a place of the room that waits for a choice, with no page open."""
    clear = ask("viewpoint", "status").get("menu_clear")
    if clear is False and steady(menu) == ():
        return (ask("vr", "status").get("room") or {}).get("place") is not None
    return clear


def pages_of(menu):
    """The stack of open pages, bottom first, when the mod could read it; () is none open; otherwise None."""
    pages = menu.get("pages")
    return tuple(pages) if menu.get("known") and isinstance(pages, list) else None


def steady(menu):
    """The stack when it stands still, nothing opening or closing; otherwise None."""
    return pages_of(menu) if menu.get("ready") else None


class NoMap(machine.Failed):
    """System on its own. Slower navigation through the map cannot help here."""


class UnsafeReload(machine.Failed):
    """The load no longer agrees with the requested scene. Do not navigate again in this attempt."""


def answer(pages, seen, leaving=False):
    """The button that closes this page, or None when nobody may press it. The title takes A, the recap B. Any other
    page counts as the offline notice and takes A, but only after the world has been free once. The logos and the
    loading screen are never pressed, and the terminal's pages only when leaving it, with B: nothing else is pressed
    there, because X and Y delete."""
    top = pages[-1]
    if pages == SYSTEM_ALONE or pages in INTERACTION or TERMINAL[0] in pages or leaving and top in LIST:
        return "b" if leaving else None
    if top in (SPLASH, LOADING):
        return None
    if top == TITLE:
        return None if seen else "a"
    if top == RECAP:
        return "b"
    return "a" if seen else None


class Page:
    """How long the same stack has stood still, and how often, and with what, it has been pressed."""

    def __init__(self):
        self.pages, self.since, self.tries, self.pressed_at, self.sent = None, 0.0, 0, 0.0, []

    def see(self, pages, now):
        if pages != self.pages:
            self.pages, self.since, self.tries, self.sent = pages, now, 0, []

    def due(self, now):
        return now - self.since >= STABLE and (not self.tries or now - self.pressed_at >= SETTLE)

    def pressed(self, now, button):
        self.tries += 1
        self.pressed_at = now
        self.sent.append(button.upper())


def drive(ask, say, deadline, seen, wait, pad, leaving=False, *, system_only=False):
    """Press what may be pressed until the world is free and stays free. `seen`: the world has been free before, so a
    page nobody named is the notice. `wait`: how long a free world may be watched for a notice that has not come.
    `leaving`: close the terminal's pages with B on the way. After NoMap, allow at most one B on System alone."""
    begin = time.monotonic()
    page = Page()
    free = None  # since when the world has looked free without a break
    titled = seen  # no page is open for a moment before the title too, and that is not the world
    notices, recaps, pressed = [], 0, 0
    backed_from_system_list = backed_from_system = False
    heard = silent = None  # whether the game has answered at all, and since when the mod has had no `menu`
    where = "waiting for the first answer"
    while True:
        now = time.monotonic()
        if now > deadline:
            raise machine.Failed(f"no free movement before the deadline: {where}")
        try:
            menu = ask("menu")
        except game.NoGame:
            if heard:
                raise
            where = "waiting for the game's pipe"  # the process has only just started
            time.sleep(POLL)
            continue
        heard = True
        if not menu.get("ok"):
            silent = silent if silent is not None else now
            if now - silent > MOD_WAIT:
                raise machine.Failed(f"the mod has no `menu` command ({menu.get('why', 'no reason given')}): "
                                     "build and let the game take it")
            where = "waiting for the mod's `menu` command"
            time.sleep(POLL)
            continue
        silent = None
        clear = free_of_menus(ask, menu)
        pages = steady(menu)
        if pages_of(menu) == SYSTEM_ALONE:
            if not leaving:
                raise NoMap("the game shows [19] without the map, not an offline notice")
            system_only = True
        if menu.get("known"):
            pad.refresh(False)  # present long before the first press, so that the game has noticed it
        if clear is True and titled:
            if free is None:
                free = now
                say(f"the world is free at {now - begin:.1f} s" + ("" if notices else "; watching for the offline notice"))
            seen = True
            where = "the world is free, waiting to be sure no notice is coming"
            if now - free >= (QUIET if notices else wait):
                say(f"free movement at {now - begin:.1f} s")
                return {"ok": True, "seconds": round(now - begin, 1), "presses": pressed, "notice": notices,
                        "recaps": recaps}
            time.sleep(POLL)
            continue
        free = None
        page.see(pages, now)
        if system_only and pages and page.due(now):
            if backed_from_system:
                raise NoMap(f"after one B on [19] the game shows {list(pages)}. No further input")
            if pages != SYSTEM_ALONE:
                raise NoMap(f"System-only cleanup sees {list(pages)}. No further input")
            if pressed and not (pressed == 1 and backed_from_system_list):
                raise NoMap("the game shows [19] after earlier input. No B sent on [19]")
        button = answer(pages, seen, leaving) if pages else None
        if not pages:
            where = "waiting for the title" if not seen else "waiting for the world to come back"
        elif button:
            where = f"page {pages[-1]} is up and is pressed with {button.upper()}"
            if page.due(now):
                if pages == SYSTEM_ALONE:
                    pad.connect()
                    current = steady(ask("menu"))
                    if current == ():
                        time.sleep(POLL)
                        continue  # it may already have closed; check for free movement
                    if current != SYSTEM_ALONE:
                        raise NoMap("the page changed while connecting the controller. No B sent")
                if pressed >= MOST or page.tries >= TRIES:
                    raise machine.Failed(f"page {pages[-1]} ignored {page.tries} presses ({pressed} in all, "
                                         f"{' '.join(page.sent)}): not pressing more")
                if not pad.press(button, expected=pages):
                    raise machine.Failed(f"the game did not read the press of {button.upper()} within a second: it is not "
                                         "polling the controller (is the window in the background?)")
                page.pressed(time.monotonic(), button)
                pressed += 1
                backed_from_system_list = backed_from_system_list or pages == SYSTEM_LIST
                backed_from_system = backed_from_system or pages == SYSTEM_ALONE
                titled = titled or pages[-1] == TITLE
                if pages[-1] == RECAP and page.tries == 1:
                    recaps += 1
                elif button == "a" and seen and pages[-1] not in notices:
                    notices.append(pages[-1])
                say(f"pressed {button.upper()} on page {pages[-1]} at {time.monotonic() - begin:.1f} s")
        elif pages[-1] in (SPLASH, LOADING):
            where = "waiting for the title" if not seen else f"page {pages[-1]} is up: waiting for the game"
        else:
            where = f"page {pages[-1]} is up and nothing may press it"
            if now - page.since > UNKNOWN_WAIT:
                raise machine.Failed(f"pages {list(pages)} have stood still for {UNKNOWN_WAIT} s and may not be pressed "
                                     f"({'the world was free before' if seen else 'the world is not free yet'})")
        time.sleep(POLL)


def enter(ask, say, deadline):
    """From the started game to free movement, by what the game says and never by a fixed wait. `ask(*words)` answers one
    command of the mod with a dict, `say(text)` reports progress, `deadline` is a time.monotonic() value. Returns what
    happened; raises machine.Failed when the deadline passes, the game stops, a press is not read, or a page that may not
    be pressed stays up.

    The title (page 37) is pressed with A until it goes, and the loading screen (12) is waited out. The world counts as
    free when `viewpoint status` says no menu is open, and from then on only two things are pressed: the story recap
    (26) with B, and the offline notice with A. The notice comes some seconds later, takes the world back from the
    player, and sometimes ignores the first OK. After the last notice the world has to stay free for a while; if none
    comes, the wait for it is bounded. A page counts as the notice only after the world has been free once, only when
    it is not the title, the logos, the loading screen or part of the terminal, and only when it stands still."""
    try:
        return drive(ask, say, deadline, False, NOTICE_WAIT, Pad(ask))
    except game.NoGame as error:
        raise machine.Failed(f"the game stopped answering while entering: {error}") from error


def leave(ask, say, deadline, *, system_only=False):
    """Back out of whatever `switch` left open: B closes the terminal's pages one by one, the recap and the notice are
    answered as in `enter`, and it returns when the world has stayed free for a moment. A page it does not know stops it
    with the pages it saw."""
    try:
        return drive(ask, say, deadline, True, QUIET, Pad(ask), leaving=True, system_only=system_only)
    except game.NoGame as error:
        raise machine.Failed(f"the game stopped answering while leaving the menus: {error}") from error


def manual_saves(copy):
    """{path in the copy: (size, mtime_ns)} of its manual saves, as the disk says now. The copy is the session's own folder of
    saves, restored from a backup (play_home.prepare): nobody but the game changes it."""
    try:
        files, _ = saves.scan(copy)
    except (OSError, saves.Failed):
        raise machine.Failed("the session's copy of the saves cannot be read safely") from None
    return {rel: (info.st_size, info.st_mtime_ns) for rel, info in files.items() if MANUAL.fullmatch(rel.rpartition("/")[2])}


def rank(scene, copy):
    """The scene's zero-based row among the private manual saves, newest first."""
    return slot_in_list(scene, copy)[0]


def slot_in_list(scene, copy, manual=None):
    """Find the manual save by its scene hash and return its rank and timestamp in the current private copy."""
    if scene.store is None or len(scene.files) != 1:
        raise machine.Failed(f"scene {scene.name} needs exactly one save, loaded from a lab, to be found in the list")
    own = scene.files[0]
    slot = own.path.rpartition("/")[2]
    if not MANUAL.fullmatch(slot):
        raise machine.Failed("the scene's file is not a manual save; the load list cannot show it")
    if manual is None:
        manual = manual_saves(copy)
    try:
        held = [path for path, (size, _) in manual.items()
                if size == own.size and saves.digest(Path(copy) / path) == own.sha256]
    except OSError:
        raise machine.Failed("a manual save in the session's copy cannot be read") from None
    if own.path in held:  # the same bytes under another name are a copy of it: the name that was recorded is the save
        held = [own.path]
    if not held:
        raise machine.Failed(f"{slot} is not in the session's copy of the saves: no manual save there has its content "
                             f"(the game may have written it again), so the load list cannot show it")
    if len(held) > 1:
        raise machine.Failed(f"{len(held)} manual saves in the session's copy have the content of {slot}: its place in "
                             f"the list is not certain")
    at = manual[held[0]][1]
    if any(other == at for path, (_, other) in manual.items() if path != held[0]):
        raise machine.Failed("another manual save has the selected slot's time: its place in the list is not certain")
    return sum(other > at for _, other in manual.values()), at


def stands(ask, deadline):
    """Where the game's camera stands in the world, (x, y, z) in metres, or None when it shows none in time. The view probe
    is armed, as the VR session does, and what it holds must come from a frame drawn since: after a load it may still hold
    where the camera stood before."""
    if not ask("view", "start").get("ok"):
        return None
    drawn = ask("view").get("calls", 0)
    end = min(time.monotonic() + SHOWS, deadline)
    while time.monotonic() < end:
        now = ask("view")
        position = ((now.get("last") or {}).get("record") or {}).get("position")
        if now.get("calls", 0) > drawn and isinstance(position, list) and len(position) >= 3:
            return tuple(float(axis) for axis in position[:3])
        time.sleep(POLL)
    return None


def place_of(scene):
    """Where the game stood the first time the scene was entered, from place.json in its folder; None before that."""
    path = scene.home / "place.json"
    try:
        position = tuple(float(axis) for axis in json.loads(path.read_text(encoding="utf-8"))["position"])
        if len(position) != 3:
            raise ValueError("a place is three numbers")
        return position
    except FileNotFoundError:
        return None
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise machine.Failed(f"{path} cannot be read: {error}") from error


def arrived(ask, say, deadline, here, known):
    """Where the camera stands once it is where it is going, looking again for at most PLACE_WAIT seconds: with a `known`
    place, as soon as it is within FAR of it; without one, once it has stayed within 5 m for STEADY seconds. Otherwise the
    last place seen. One look can fall on the player's first place after a load, and the saved one comes some seconds later."""
    began = steady = time.monotonic()
    anchor = here
    while time.monotonic() < min(began + PLACE_WAIT, deadline):
        if known is not None and math.dist(here, known) <= FAR:
            if time.monotonic() - began > 1:
                say(f"the camera reached the place of the scene {time.monotonic() - began:.0f} s after the first look")
            return here
        if known is None and time.monotonic() - steady >= STEADY:
            return here
        time.sleep(POLL)
        again = stands(ask, deadline)
        if again is None:
            return here
        if math.dist(again, anchor) > 5:
            anchor, steady = again, time.monotonic()
        here = again
    return here


def check_place(scene, ask, say, deadline):
    """After a scene was entered: the game's camera must stand near the place that scene had when it was first entered. A
    loaded save that is not the scene's (a Down the game read and did not follow) or a load that did not happen shows in
    no page number, only here. The first time there is nothing to compare with, and where the camera has stayed becomes the
    place of the scene: look at the first picture of a scene before trusting that. A file that says otherwise is the fix.
    Returns where the game stands; raises machine.Failed with what was seen. Scenes that are not recorded have no place."""
    if scene.home is None:
        return None
    try:
        known, here = place_of(scene), stands(ask, deadline)
        if here is not None:
            here = arrived(ask, say, deadline, here, known)
    except game.NoGame as error:
        raise machine.Failed(f"the game stopped answering while its place was looked at: {error}") from error
    if here is None:
        raise machine.Failed(f"the game does not say where its camera stands, so scene {scene.name} cannot be checked")
    shown = lambda position: [round(axis) for axis in position]
    if known is None:
        saves.write_atomic(scene.home / "place.json", json.dumps({
            "position": list(here), "when": saves.stamp().isoformat(timespec="seconds"),
            "note": "where the game stood when this scene was first entered; delete the file to learn it again"}, indent=1))
        say(f"the place of scene {scene.name} is now {shown(here)}: the first time it was entered")
    elif math.dist(here, known) > FAR:
        raise UnsafeReload(f"the game stands at {shown(here)}, {math.dist(here, known):.0f} m from where scene "
                           f"{scene.name} stands ({shown(known)}). No further navigation")
    return here


def travel(scene, copy, ask, say, deadline, starts=None):
    """`switch`, and when that loses its way, back to the world and again, slower each time. A press has no sure effect: a PC
    that is busy building for others drops one or is late to show the page, and a trial may have left a menu open. Opening
    the game again would cost everybody a minute. A load that ends away from the scene's place, changes a manual slot or
    starts without the load list stops immediately. `copy` is the session's private copy of the saves: each attempt checks
    its current slot order. `starts`: how often Start may show [19] alone before NoMap, which also ends the attempts."""
    def recovering(*words):
        # A press may have reached the game even when pad status missed it. Only end-of-trial cleanup may back out.
        reply = ask(*words)
        if words == ("menu",) and pages_of(reply) == SYSTEM_ALONE:
            raise NoMap("the game showed [19] without the map during recovery. No retry")
        return reply

    # Trial cleanup has no progress log. Keep the earlier errors and retry times in the final failure.
    start, history = time.monotonic(), []
    try:
        for number, pace in enumerate(PACES, 1):
            step = f"attempt {number}/{len(PACES)} at {time.monotonic() - start:.1f} s (pace={pace})"
            try:
                done = switch(scene, copy, ask, say, deadline, pace, starts)
                return {**done, "place": list(check_place(scene, ask, say, deadline) or ())}
            except (NoMap, UnsafeReload):
                raise
            except machine.Failed as why:
                if number == len(PACES):
                    raise
                history.append(f"{step} failed at {time.monotonic() - start:.1f} s: {why}")
                step = f"recovery after attempt {number}/{len(PACES)}"
                say(f"{why}; going back to the world to try again")
                for owner in ("vr", "viewpoint"):  # a trial that died may have left them on
                    ask(owner, "off")
                leave(recovering, say, deadline)
    except Exception as final:
        if not history:
            raise
        from stage import Broken
        if not isinstance(final, (machine.Failed, game.NoGame, Broken)):
            raise
        elapsed = time.monotonic() - start
        raise type(final)(f"{final} [{step}, {elapsed:.1f} s of {deadline - start:.1f} s. Earlier: {' | '.join(history)}]") from final


def switch(scene, copy, ask, say, deadline, pace=1, starts=None, *, review=None):
    """Load a scene's save from free movement through the game's own menu, with the game running: Start, the terminal's
    wheel to System, the load list, the manual tab, down to the save, and Load. Every step waits for the page numbers
    that the mod reads (`menu`), and a step that meets any other stops with what was seen and presses no more. There are two
    exceptions. A page the wheel leads to that is not System is backed out of with B, at most three, and tells which entry
    was marked: the wheel is walked to System from there (wheel.py), three tries in all. And [19] alone after Start is
    closed with B and Start pressed again, `starts` times in all. Only the wheel, the tab and the cursor have no page of
    their own, so those presses are spaced by time. X and Y are never pressed: in the list Y deletes a save. VR and first
    person must be off, because the VR session owns the controller.
    The bench cannot see the cursor in System, and A there on Save opens a list with the pages of the load list. So before
    each A in the list it checks what it can: `copy`, the session's private copy of the saves, has made no manual save
    since the walk began, and the pages are the list's own. Either one failing stops the walk without another A.
    `review`, in an attended laboratory attempt, independently verifies System, manual tab, slot and confirmation. It
    receives the phase, expected zero-based row and copied slot timestamp. After the load, handle recap and notices as in `enter`."""
    try:
        return load_scene(scene, copy, ask, say, deadline, pace, starts or STARTS, review)
    except game.NoGame as error:
        raise machine.Failed(f"the game stopped answering while switching: {error}") from error


def over_terminal(pages):
    """Whether the stack is the terminal's map with other pages on it."""
    return pages[:len(TERMINAL)] == TERMINAL and len(pages) > len(TERMINAL)


def load_scene(scene, copy, ask, say, deadline, pace, starts, review):
    begin = time.monotonic()
    at_start = manual_saves(copy)  # before the rank: a save made in between stops the walk, and never shifts it unseen
    row, timestamp = slot_in_list(scene, copy, at_start)
    vr, view = ask("vr", "status"), ask("viewpoint", "status")
    if vr.get("on") or vr.get("first_person") or view.get("flag") is True:
        raise machine.Failed("VR or first person is on and owns the controller: `vr off` and `viewpoint off` first")
    menu, clear = look(ask)
    if pages_of(menu) == SYSTEM_ALONE:
        raise NoMap("the game already shows [19] without the map. No Start sent")
    if clear is not True or pages_of(menu) != ():
        shown = pages_of(menu)
        raise machine.Failed(f"switching starts from free movement, and the game shows "
                             f"{None if shown is None else list(shown)}: run enter first")
    pad = Pad(ask)
    pad.connect()

    def tap(button, gap=STEP * pace, *, expected=None, verify=None):
        if button in NEVER:
            raise machine.Failed(f"{button.upper()} is never pressed here: Y deletes a save in the load list")
        if time.monotonic() > deadline:
            raise machine.Failed("the deadline passed while switching")
        if not pad.press(button, gap, expected=expected, verify=verify):
            raise machine.Failed(f"the game did not read the press of {button.upper()} within a second")

    def reach(wanted, step, within=UI_WAIT * pace, more=lambda pages: False, *, opening=False):
        """Wait until the stack is one of `wanted`, or one that `more` takes, and still; say what was seen when it is not."""
        end = time.monotonic() + within
        first_system = None
        while True:
            current = ask("menu")
            seen = steady(current)
            if seen in wanted or (seen and more(seen)):
                return seen
            pages = pages_of(current)
            if first_system is None and pages == SYSTEM_ALONE:
                first_system = time.monotonic() - pad.last
            if time.monotonic() > end:
                if first_system is not None:
                    detail = (f" (pace={pace}, before pad connection menu_clear={clear}, ready={menu.get('ready')}, "
                              f"Start at {pad.last - begin:.1f} s, first [19] after {first_system:.1f} s, "
                              f"final pages={None if pages is None else list(pages)}, ready={current.get('ready')})") if opening else ""
                    raise NoMap(f"{step}: the game showed [19] without the map. No further navigation{detail}")
                raise machine.Failed(f"{step}: expected {[list(w) for w in wanted]}, the game shows "
                                     f"{None if seen is None else list(seen)}; nothing more was pressed")
            pad.refresh(False)
            time.sleep(0.1)

    def back_out(seen):
        """B until the map shows again. Each B is read and has to change the pages before the next, for a B on the map
        itself closes the terminal."""
        for _ in range(BACK):
            tap("b")
            before = seen
            seen = reach((TERMINAL,), "after B", more=lambda pages: over_terminal(pages) and pages != before)
            if seen == TERMINAL:
                return
        raise machine.Failed(f"after {BACK} B the game still shows {list(seen)}; nothing more was pressed")

    def unchanged(step):
        if manual_saves(copy) != at_start:
            raise UnsafeReload(f"{step}: a manual save changed in the session's copy. No further navigation")

    def checked(phase, step):
        if review is not None and review(phase, row, timestamp) is not True:
            raise UnsafeReload(f"{phase} was not verified. No further navigation")
        if time.monotonic() >= deadline:
            raise UnsafeReload(f"{phase} verification expired. No further navigation")
        unchanged(step)

    def check_list(step):
        """Close a foreign dialog with B. The load question itself shares the list's page numbers."""
        unchanged(step)
        seen = reach((LIST,), step, more=lambda pages: pages[:len(LIST)] == LIST)
        if seen != LIST:
            say(f"{step}: the game shows {list(seen)} over the list; backing out with B")
            back_out(seen)
            raise machine.Failed(f"{step}: the game shows {list(seen)}, a page the load list never shows; backed out with B, "
                                 "no A pressed on it")

    say(f"opening the terminal; the save is number {row} in the list of manual saves, newest first")
    for left in reversed(range(starts)):
        tap("start", 0)
        try:
            reach((TERMINAL,), "after Start", opening=True)
            break
        except NoMap as why:
            if not left:
                raise
            say(f"{why}; back with B to press Start again, {left} more at most")
            try:  # one B, and the world free for a while before the next Start
                drive(ask, say, min(deadline, time.monotonic() + ALONE_WAIT), True, QUIET, pad, leaving=True, system_only=True)
            except machine.Failed as stuck:
                raise NoMap(f"{why}; {stuck}") from stuck
    presses, known = ("up",), None  # after a load that is the way to System; later the wheel stands where it was left
    for attempt in range(WHEEL):
        time.sleep(UNFOLD * pace)
        tap("left")  # opens the wheel; its pages are those of the map
        time.sleep(OPEN * pace)
        for button in presses:
            tap(button)
        tap("a")
        seen = reach((SYSTEM, CARGO), "after A on the wheel", more=over_terminal)
        if seen == SYSTEM:
            break
        say(f"A led to {list(seen)} and not to System{' (or the wheel was not open)' if seen == CARGO else ''}; backing out with B")
        back_out(seen)
        presses, known = wheel.way(seen[len(TERMINAL)], presses, known)
    else:
        raise machine.Failed(f"the wheel did not lead to System in {WHEEL} tries; the last led to {list(seen)}; stopped")
    tap("down", expected=SYSTEM)
    tap("down", expected=SYSTEM)
    tap("a", expected=SYSTEM, verify=lambda: checked("system", "before the A on System"))
    if reach((LIST, (LOADING,)), "after A on System") != LIST:
        raise UnsafeReload("after A on System: loading began before the list. No further navigation")
    time.sleep(OPEN * pace)  # the visible list may still be activating its tabs
    tap("rb", expected=LIST)  # the tab with manual saves only
    time.sleep(OPEN * pace)  # also before A when the wanted save is already the first row
    if review is not None:
        check_list("after the manual tab")
        checked("manual-tab", "after the manual tab")
    for step in range(row):
        tap("down", (OPEN if not step else LIST_STEP) * pace, expected=LIST)
    check_list("before the A on the save")
    tap("a", expected=LIST, verify=lambda: checked("slot", "before the A on the save"))  # opens the question on Cancel
    time.sleep(OPEN * pace)
    check_list("before the question's Left")
    tap("left", expected=LIST)
    tap("a", expected=LIST, verify=lambda: checked("confirm", "before the A that confirms"))
    try:
        reach(((LOADING,),), "after the question")
    except machine.Failed:
        unchanged("after the question")
        raise
    say(f"loading save number {row} at {time.monotonic() - begin:.1f} s")
    done = drive(ask, say, deadline, True, AFTER_LOAD, pad)
    return {**done, "rank": row, "seconds": round(time.monotonic() - begin, 1), "presses": pad.count}


def rouse(ask, say):
    """Stand the character up after the game sat it down to rest, which it does after a few minutes without input: X wakes
    it and then RB stands it up. Only when asked. It presses nothing unless the world is free of menus, and stops if a menu
    appears after a press."""
    try:
        _, clear = look(ask)
        if clear is not True:
            raise machine.Failed("a menu is open or the state is unknown: X and RB are not pressed")
        pad = Pad(ask)
        for button in ("x", "rb"):
            if not pad.press(button):
                raise machine.Failed(f"the game did not read the press of {button.upper()} within a second")
            say(f"pressed {button.upper()}")
            time.sleep(SETTLE)
            if look(ask)[1] is not True:
                raise machine.Failed(f"after {button.upper()} a menu is open or the state is unknown; stopped")
        return {"ok": True, "pressed": ["x", "rb"]}
    except game.NoGame as error:
        raise machine.Failed(f"the game stopped answering while rousing: {error}") from error
