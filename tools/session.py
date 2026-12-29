"""The way to the open game for the tools that need one: make sure it is open, learn which process it is, say it is in use.

The owner (owner.py) writes <lab>/session.json: {"state": "opening"|"ready"|"busy"|"closing", "pid", "created", "run",
"scene", "why", "commit", "checkout", "owner": {"pid", "created"}}. pid and created name the game; owner names the process
that serves it, so a file left by an owner that was killed is known by its dead process; commit and checkout say where its
host and mod were built. A scene that was not reached leaves the game ready in no scene, with the reason in "why" and the
request in "refused". Busy says a person is using the game's window. When the game may have been closed manually, "hand"
records the cooldown start. Nothing here opens the game except by starting that owner.
"""
import json
import subprocess
import sys
import time
import uuid
from dataclasses import dataclass
from pathlib import Path

import datetime as dt

import machine
import native
import runner
import saves
import turn


@dataclass(frozen=True)
class Session:
    pid: int
    created: int  # Windows creation time of the game's process
    run: Path  # evidence folder of this opening, also the simulator's folder
    scene: str
    commit: str = ""  # of the checkout whose host and mod this game runs, with -dirty when it had uncommitted changes
    checkout: str = ""


def read(settings, name="session.json"):
    """A session marker, or None. A file being replaced can fail one read, so look again."""
    path = Path(settings["lab_dir"]) / name
    for _ in range(3):
        try:
            found = json.loads(path.read_text(encoding="utf-8"))
            return found if isinstance(found, dict) else None
        except FileNotFoundError:
            return None
        except (OSError, ValueError):
            time.sleep(0.05)
    return None


def served(found):
    """Whether the owner that wrote this still lives."""
    owner = found.get("owner") if found else None
    return isinstance(owner, dict) and machine.alive(owner.get("pid"), owner.get("created"))


def current(settings):
    """The open game, only when it is ready and both its process and its owner still live."""
    found = read(settings)
    if (found and found.get("state") == "ready" and served(found)
            and machine.alive(found.get("pid"), found.get("created"))):
        return Session(found["pid"], found["created"], Path(found.get("run", "")), found.get("scene", ""),
                       found.get("commit", ""), found.get("checkout", ""))
    return None


def used(settings):
    """Say the session is in use: one that nobody uses for ten minutes closes by itself."""
    (Path(settings["lab_dir"]) / "session.used").touch()


def build(settings, guard=lambda: None):
    """The host and the mod of this checkout, built now: a build of the mod alone leaves an old version.dll behind."""
    tools, env = machine.toolchain()
    made = native.Build(machine.PRESETS[0], settings, tools, env)
    with made.lock():
        guard()
        made.configure()
        guard()
        made.build(["loader_dll", "mod_dll"])


def start(settings, scene):
    """The owner as a process of its own, with a log of its own in the lab, that outlives whoever asked for it."""
    build(settings)
    lab = Path(settings["lab_dir"])
    words = [sys.executable, str(machine.ROOT / "tools" / "vrdev.py"), "game", "serve"] + (["--scene", scene] if scene else [])
    flags = subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP
    with open(lab / "owner.log", "ab") as log:
        try:
            # Out of the job of the caller, so that its end does not end the game.
            return subprocess.Popen(words, cwd=machine.ROOT, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                    creationflags=flags | subprocess.CREATE_BREAKAWAY_FROM_JOB)
        except OSError:  # the job does not allow it
            return subprocess.Popen(words, cwd=machine.ROOT, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT,
                                    creationflags=flags)


def why(settings, found):
    """What the owner said when it stopped before the game was ready."""
    if found and found.get("why"):
        return found["why"]
    try:
        lines = (Path(settings["lab_dir"]) / "owner.log").read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError:
        lines = []
    return "the owner stopped: " + (next((line for line in reversed(lines) if line.strip()), "") or "see owner.log")


HAND_WAIT = 300  # seconds to wait when a person may have closed the game
FORGET_WAIT = 5  # seconds the owner has to say that it forgot the scene
CLOSING = 90  # seconds a close can take on a busy PC: up to 45 for the game and the comparison, 15 to keep its shaders


def hand_closed(found):
    """Keep the same wait even when the reason for the recent exit is unknown."""
    since = found.get("hand") if found else None
    if type(since) not in (int, float) or time.time() - since >= HAND_WAIT:
        return None
    clock = lambda stamp: dt.datetime.fromtimestamp(stamp).strftime("%H:%M")
    why = found.get("why") or "the game exited (cause unknown)"
    return f"{why} at {clock(since)}; it is not opened again before {clock(since + HAND_WAIT)}"


def forget_scene(settings):
    """Say that the game is no longer known to be in the scene of the session, as when a trial moved the player and the way
    back failed. The owner forgets the scene and says so in session.json, so that the next caller that asks for it has it
    taken there. It waits for that, for a request asked again before the owner read this one would be lost."""
    lab = Path(settings["lab_dir"])
    saves.write_atomic(lab / "scene.json", json.dumps({"scene": ""}))
    end = time.monotonic() + FORGET_WAIT
    while time.monotonic() < end:
        found = read(settings)
        if found and found.get("scene") == "":
            return
        time.sleep(0.1)


def close_open(lab, deadline, active=None):
    """Ask the owner to close, and wait until it has."""
    (lab / "close").touch()
    while served(read({"lab_dir": lab})) or (active and active.exists()):
        if time.monotonic() >= deadline:
            raise machine.Failed("the open session did not close")
        time.sleep(0.25)


def headset_window(settings):
    """Only a usable headset window can take priority over the bench."""
    approval = runner.allowed(settings, interactive=True)
    if approval.get("headset") is not True or approval.get("open_only") is not True:
        raise machine.Failed("game open --headset needs a window for the headset")
    left = approval["end"] - time.time() - runner.CLOSE_RESERVE
    if left <= 0:
        raise machine.Failed("not enough session time to close the game safely")
    return approval, left


def headset(settings, scene):
    """Refresh both DLLs only after the bench has stopped and the runner has taken this click's window."""
    approval, left = headset_window(settings)
    lab = Path(settings["lab_dir"])

    def refresh(settings, guard):
        def check():
            guard()
            if read(settings, "active.json") != approval:
                raise machine.Failed("window changed")

        print("Checking the loader and mod for this opening...", flush=True)
        build(settings, check)
        check()

    with turn.take(lab, "marco:headset", first=True, wait=min(1800, max(1, int(left)))):
        try:
            (machine.ROOT / "src").stat()
        except FileNotFoundError:  # Only a package without sources may use an existing build.
            if (machine.ROOT / ".git").exists():
                raise machine.Failed("src is missing from this checkout")
            refresh = None
        current, left = headset_window(settings)
        if current != approval:
            raise machine.Failed("window changed")
        # The owner claims active.json before publishing session.json and releases it last.
        active = lab / "active.json"
        if served(read(settings, "active.json") if active.exists() else read(settings)):
            close_open(lab, time.monotonic() + min(CLOSING, left), active)
            (lab / "close").unlink(missing_ok=True)
        return runner.attended(settings, dual=True, native=True, headset=True, scene=scene, approval=approval, refresh=refresh)


def ensure(settings, scene=None, wait=180, fresh=False):
    """The open session, or a new one opened by a detached owner. With a scene that is not the open one, the owner takes the
    game to it. `fresh` closes the open session first and opens one with the host and the mod of this checkout, which a
    change in src/core/live.h between checkouts needs. Raises machine.Failed with the reason when it may not or cannot."""
    lab = Path(settings["lab_dir"])
    runner.allowed(settings, serve=True)
    if scene:
        import scenes  # another piece of the bench
        scenes.load(lab, scene)  # an unknown name stops here, before anything is asked of the game
    try:
        hand = "owner" not in json.loads((lab / "active.json").read_text(encoding="utf-8"))
    except FileNotFoundError:
        hand = False
    except (OSError, ValueError):
        hand = True
    if hand:
        raise machine.Failed("a game opened by hand holds the session; finish it first")
    deadline = time.monotonic() + wait
    with machine.exclusive(lab / "session.lock", timeout=wait):  # callers at the same moment take turns
        used(settings)
        if fresh and served(read(settings)):
            close_open(lab, deadline)
        process, asked, run = None, None, None
        while True:
            found = read(settings)
            if served(found):
                if found.get("state") == "busy":
                    raise machine.Failed(found.get("why") or "someone is using the game's window")
                refused = found.get("refused") or {}  # an older one, of somebody else, says nothing about this request
                if scene and refused.get("scene") == scene and (process or asked) and refused.get("asked") == asked:
                    raise machine.Failed(f"scene {scene} was not reached: {found.get('why')}")
                if asked and found.get("run") != run:  # the owner opened the game again for this request
                    run, deadline = found.get("run"), time.monotonic() + wait
                ready = current(settings)
                if ready and scene in (None, ready.scene):
                    return ready
                if ready and not asked:
                    asked, run = uuid.uuid4().hex, found.get("run")
                    saves.write_atomic(lab / "scene.json", json.dumps({"scene": scene, "asked": asked}))
            elif process is None:
                if hand_closed(found):
                    raise machine.Failed(hand_closed(found))
                if asked:  # only an owner already gone before this request may be replaced
                    raise machine.Failed(why(settings, found))
                (lab / "session.json").unlink(missing_ok=True)  # what a dead owner said is not what the new one will say
                process = start(settings, scene)
                deadline = time.monotonic() + wait  # the time to build is not the time to open
            if process is not None and process.poll() is not None:
                raise machine.Failed(why(settings, read(settings)))
            if time.monotonic() >= deadline:
                raise machine.Failed(f"the game was not ready after {wait} s ({(found or {}).get('state', 'no owner')})")
            time.sleep(0.25)
