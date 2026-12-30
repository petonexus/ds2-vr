"""The compiled shaders one session leaves for the next, so the game does not compile the same ones at every opening.

A private profile starts with a copy of the last kept cache. After a clean close the session's own cache is copied to
<lab>/shaders/kept/<game>-<driver>/<time> when it holds something new, and the older ones go. Its manifest.json is written
last: a folder without one was cut short and is never used. Nothing here reads or writes the player's own cache, and no
failure here stops a session: without a kept cache it starts from the lab's checked copy (play_home.seed_shaders) as before.

A game that ends while it enters, on a kept cache, puts that cache aside: <lab>/shaders/aside/<game>-<driver>/<time>, with
why.json beside it. While why.json is there nothing is kept or used for that game and driver.
"""
import contextlib
import json
import os
import re
import shutil
import sqlite3
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from urllib.parse import quote

import gpu_meter
import machine
import play_home
import saves
import simulator

SWITCH = "DS2VR_KEPT_SHADERS"  # 1 or 0 in the environment of whoever opens the game; without it, ON
ON = True  # since four openings in a row were good on 23 December 2026. The end while entering of 22 December is unexplained
ENTERED = "first person ready"  # the mod's log says it once the world is there
TOPS = ("D3DSCache", "NVIDIA/DXCache")
# Without the -shm beside a database: it only indexes the -wal while a program has both open, and the next one makes its own.
CACHE = re.compile(r"D3DSCache/[0-9a-f]+/[\w&-]+\.dxcache(?:-wal)?|NVIDIA/DXCache/[0-9a-f]+\.nvph", re.IGNORECASE | re.ASCII)
MOST = 4 * 1024**3  # bytes of one kept cache; the game's whole list takes 1.9
ROOM = machine.LOW_DISK  # bytes that stay free on the disk after a copy
WAIT = 60  # seconds for another session that copies
FEW = 1000  # new entries that are not worth writing it all again: the game makes them in ten seconds
CLEAN = ("already exited", "exited after close request")  # a game that was ended can also leave the code 0
PROBLEMS = (OSError, ValueError, sqlite3.Error, saves.Failed, machine.Failed)


def say(text):
    print("shaders:", text, flush=True)


def on():
    return {"1": True, "0": False}.get(os.environ.get(SWITCH), ON)


def cached(root):
    """{path: bytes} of the cache files below a profile's local folder or a kept cache. Links are refused."""
    found = {}
    for top in TOPS:
        if (Path(root) / top).is_dir():
            for rel, info in saves.scan(Path(root) / top)[0].items():
                if CACHE.fullmatch(f"{top}/{rel}"):
                    found[f"{top}/{rel}"] = info.st_size
    return found


def copy(source, target, names):
    """Copy these files, side by side since two of them hold it all, and return {path: sha256} of what was read."""
    for name in names:
        (target / name).parent.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(4) as pool:
        return dict(zip(names, pool.map(lambda name: saves.copy_hashed(source / name, target / name), names)))


def database_uri(path):
    # as_uri() drops the Windows extended path prefix. Keep it as part of SQLite's
    # filename and escape the question mark before adding the read-only options.
    if os.name == "nt" and str(path).startswith("\\\\?\\"):
        return "file:" + quote(str(path), safe=":")
    return path.resolve().as_uri()


def entries(folder):
    """How many entries the Direct3D databases hold, once SQLite has found every page of them whole."""
    total = 0
    for path in sorted((folder / "D3DSCache").rglob("*.dxcache")):
        with contextlib.closing(sqlite3.connect(f"{database_uri(path)}?mode=ro", uri=True)) as database:
            if database.execute("pragma quick_check(1)").fetchone() != ("ok",):
                raise sqlite3.DatabaseError(f"{path.name} is damaged")
            total += database.execute("select count(*) from keys").fetchone()[0]
    return total


def merged(folder):
    """The entries of a session's databases without what is still only in their logs, or -1. It writes nothing beside them."""
    total = 0
    for path in (Path(folder) / "D3DSCache").rglob("*.dxcache"):
        try:
            with contextlib.closing(sqlite3.connect(f"{database_uri(path)}?mode=ro&immutable=1", uri=True)) as database:
                total += database.execute("select count(*) from keys").fetchone()[0]
        except sqlite3.Error:
            return -1
    return total


def room(lab, size):
    if shutil.disk_usage(lab).free - size < ROOM:
        raise machine.Failed(f"the disk would have less than {machine.gib(ROOM)} free")


def kept(home):
    """(folder, manifest) of the whole caches kept here, newest first."""
    for folder in sorted(home.iterdir(), reverse=True) if home.is_dir() else ():
        with contextlib.suppress(*PROBLEMS, KeyError, TypeError, AttributeError):
            manifest = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
            found = cached(folder)
            stray = {name for name in found.keys() - manifest["files"].keys() if not found[name] and name.endswith("-wal")}
            if type(manifest["entries"]) is int and manifest["files"] and found.keys() - stray == manifest["files"].keys():
                yield folder, manifest


def place(lab, game, driver, shelf="kept"):
    # The game hash, driver, timestamp and device-specific filenames can push an
    # otherwise short lab past MAX_PATH. Keep the existing archive layout.
    root = Path(lab)
    if os.name == "nt":
        name = os.path.abspath(root)
        if not name.startswith(("\\\\?\\", "\\\\.\\")):
            root = Path("\\\\?\\UNC\\" + name[2:] if name.startswith("\\\\") else "\\\\?\\" + name)
    return root / "shaders" / shelf / f"{game}-{driver}"


def waits(lab, game, driver):
    """Why nothing is kept or used for this game and driver: what doubt() wrote, else None."""
    try:
        return json.loads((place(lab, game, driver, "aside") / "why.json").read_text(encoding="utf-8"))
    except FileNotFoundError:
        return None


def facts(lab, game, driver):
    """What the launcher shows: the kept cache that the next session starts with, and whether one is aside."""
    aside = (place(lab, game, driver, "aside") / "why.json").exists()
    folder, manifest = (None, None) if aside else next(kept(place(lab, game, driver)), (None, None))
    return {"driver": driver, "aside": aside, "entries": manifest["entries"] if folder else None,
            "day": time.strftime("%Y-%m-%d", time.localtime(int(folder.name) / 1e9)) if folder else None}


def note(run, **facts):
    with contextlib.suppress(OSError):  # a full disk must not end the session
        saves.write_atomic(Path(run) / "shaders.json", json.dumps(facts, indent=2, sort_keys=True))


def seed(lab, game, run, local):
    """Give a fresh private profile the last cache kept for this game and driver, else the lab's checked copy. Returns what
    `keep` has to know. A cache only saves time: whatever is wrong with it, the session opens without."""
    local, own = Path(local), os.environ.get("LOCALAPPDATA")
    if own and Path(own).resolve() == local.resolve():
        raise machine.Failed("shaders go into a private profile only")
    start = {"driver": gpu_meter.version(), "from": None, "entries": 0, "on": on()}
    began = time.monotonic()
    if any((local / top).exists() for top in TOPS):
        say("the profile already has some, so none is copied")
        note(run, game=game, start=start)
        return start
    try:
        if not start["on"]:
            raise machine.Failed("the last session's are not used")
        if not start["driver"]:
            raise machine.Failed("the driver's version is unknown")
        if waits(lab, game, start["driver"]):
            raise machine.Failed("a game ended while entering on the kept ones, so they are aside")
        with machine.exclusive(Path(lab) / "shaders.lock", timeout=WAIT):
            for folder, manifest in kept(place(lab, game, start["driver"])):
                room(lab, sum(cached(folder).values()))
                if copy(folder, local, manifest["files"]) == manifest["files"]:
                    start.update({"from": folder.name, "entries": manifest["entries"]})
                    break
                say(f"the cache {folder.name} is damaged and goes")  # or no later one would hold more than it claims
                empty(local)
                simulator.remove(folder)
    except Exception as problem:
        empty(local)
        say(f"the game compiles them again: {problem}")
        start.update({"from": None, "entries": 0})
    else:
        say(f"{start['entries']} entries ready in {time.monotonic() - began:.1f}s" if start["from"]
            else f"none kept for driver {start['driver']}, so the game compiles them")
    if not start["from"] and (count := play_home.seed_shaders(Path(lab) / "shaders" / game, local)):
        print("private shader cache files", count, flush=True)
    note(run, game=game, start=start)
    return start


def empty(local):
    """Take a half copy out of the private profile."""
    for top in TOPS:
        with contextlib.suppress(OSError):
            simulator.remove(Path(local) / top)


def doubt(lab, game, run, local, start):
    """After a game that ended by itself or by force before the world was there, put the kept cache that it began with aside,
    whole, and use none until somebody asks for it. The cache may be innocent. The session is over: this only tells."""
    record = Path(run) / "exit.json"
    if not start["from"] or not record.is_file():  # without a record the game never ran
        return
    try:
        ended = json.loads(record.read_text(encoding="utf-8"))
        log = Path(local) / "ds2vr/ds2vr.log"
        if clean(ended) or log.is_file() and ENTERED in log.read_text(encoding="utf-8", errors="replace"):
            return
        shelf = place(lab, game, start["driver"], "aside")
        with machine.exclusive(Path(lab) / "shaders.lock", timeout=WAIT):
            shelf.mkdir(parents=True, exist_ok=True)
            saves.write_atomic(shelf / "why.json", json.dumps({"run": Path(run).name, "exit": ended, "cache": start["from"]}))
            used = place(lab, game, start["driver"]) / start["from"]
            if used.exists():  # else a session beside this one has put a newer one in its place
                used.rename(shelf / start["from"])
        say(f"the game ended while entering, so the cache {start['from']} is aside")
    except Exception as problem:
        say(f"the cache could not be put aside: {problem}")


def clean(ended):
    return ended["code"] == 0 and ended["close"] in CLEAN


def keep(lab, game, run, local, start):
    """Make the cache of a session that closed cleanly the next one's start. The session is over: this only tells."""
    if not start["on"]:
        return
    began = time.monotonic()
    try:
        kind, count = take(Path(lab), game, Path(run), Path(local), start)
    except Exception as problem:
        kind, count = f"not kept: {problem}", None
    say(f"{kind} ({time.monotonic() - began:.1f}s)")
    note(run, game=game, start=start, end={"entries": count, "result": kind})


def take(lab, game, run, local, start):
    ended = json.loads((run / "exit.json").read_text(encoding="utf-8"))
    if not clean(ended):
        raise machine.Failed("the game did not close by itself")
    if not start["driver"] or gpu_meter.version() != start["driver"]:
        raise machine.Failed("the driver is unknown or changed")
    if waits(lab, game, start["driver"]):
        raise machine.Failed("the kept ones are aside")
    files = cached(local)
    size = sum(files.values())
    if not any(name.endswith(".dxcache") for name in files):
        raise machine.Failed("the session left none")
    if size > MOST:
        raise machine.Failed(f"{machine.gib(size)} is over the limit of {machine.gib(MOST)}")
    home = place(lab, game, start["driver"])
    if start["from"] and (home / start["from"]).is_dir() and 0 <= (more := merged(local) - start["entries"]) < FEW:
        return f"not copied again for {more} new ones", start["entries"] + more
    with machine.exclusive(lab / "shaders.lock", timeout=WAIT):
        for half in [path for path in home.parent.glob("*/*") if not (path / "manifest.json").exists()]:
            simulator.remove(half)
        room(lab, size)
        last = next(kept(home), None)
        # The driver may also drop entries, so a cache that came from the last one replaces it on any difference.
        # Another one, such as a short session that began without it, has to hold more.
        same = last and start["from"] == last[0].name
        stored, count = store(home, local, files, lambda count: last and (
            count == last[1]["entries"] if same else count <= last[1]["entries"]))
    if not stored:
        return "nothing new", count
    new = f", {count - start['entries']} of them new" if start["from"] else ""
    return f"kept {count} entries{new}, {machine.gib(size)}", count


def store(home, local, files, idle):
    """Make these files the kept cache, unless `idle(entries)` says that it brings nothing. Returns whether, and the entries.
    The caller holds the lock."""
    new = home / f"{time.time_ns():020d}"
    try:
        sums = copy(local, new, files)
        count = entries(new)
        if idle(count):
            simulator.remove(new)
            return False, count
        for name in saves.scan(new)[0].keys() - files.keys():  # SQLite's own, left by the check
            (new / name).unlink()
        saves.write_atomic(new / "manifest.json", json.dumps({"entries": count, "files": sums}, indent=1))
        if next(kept(home), (None,))[0] != new:  # before the older ones go
            raise machine.Failed("the next session would not take the copy")
    except BaseException:
        simulator.remove(new)
        raise
    with contextlib.suppress(OSError):  # they go next time
        for old in [path for path in home.parent.glob("*/*") if path != new]:
            simulator.remove(old)
    return True, count


def left(lab, game, driver):
    """The profile of the newest session that ended well with this game and driver and still has its cache, or None."""
    runs = lab / "evidence/game"
    for run in sorted(runs.iterdir(), reverse=True) if runs.is_dir() else ():
        with contextlib.suppress(*PROBLEMS, KeyError, TypeError):
            told = json.loads((run / "shaders.json").read_text(encoding="utf-8"))
            local = run / "profile/AppData/Local"
            if (told["game"] == game and told["start"]["driver"] == driver
                    and clean(json.loads((run / "exit.json").read_text(encoding="utf-8")))
                    and any(name.endswith(".dxcache") for name in cached(local))):
                return local
    return None


def prepare(lab, game):
    """The launcher's button. Checks every byte of the kept cache, takes that of the last good session when it holds more, and
    allows a kept one again after a crash put one aside, when there is one to use. Returns facts()."""
    lab, driver = Path(lab), gpu_meter.version()
    if not driver:
        raise machine.Failed("the driver's version is unknown")
    home = place(lab, game, driver)
    with machine.exclusive(lab / "shaders.lock", timeout=WAIT):
        most = 0
        for folder, manifest in list(kept(home)):
            if most or any(saves.digest(folder / name) != total for name, total in manifest["files"].items()):
                simulator.remove(folder)
            else:
                most = manifest["entries"]
        if local := left(lab, game, driver):
            files = cached(local)
            size = sum(files.values())
            if size <= MOST:
                room(lab, size)
                store(home, local, files, lambda count: count <= most)
        if next(kept(home), None):
            (place(lab, game, driver, "aside") / "why.json").unlink(missing_ok=True)
    return facts(lab, game, driver)
