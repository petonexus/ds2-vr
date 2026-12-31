"""Put the mod's files in the game folder and take them out again, by hash. Nothing else may touch that folder.

    python tools/vrdev.py install    copy what the last build produced (refuses unless every check passes)
    python tools/vrdev.py install player    the same with the DLL that players get: VR turns on by itself, without tools
    python tools/vrdev.py remove     delete the files that are still byte for byte ours, and nothing else
    python tools/vrdev.py status     what is installed (reads only)

The record of what was done is <lab_dir>/install.json. It is written before the first file is created or renamed, so an
install that was killed half way can be undone by `remove`. It lists each name and its hash, including the verified
Player to put back after an opted-in simulator session. Only plain files directly in the game folder are touched.
"""
import contextlib
import hashlib
import json
import os
import re
import secrets
import shutil
import stat
import sys
import time
from collections import namedtuple
from pathlib import Path

try:
    import msvcrt
except ImportError:  # the mod and its tools are Windows only; this keeps the import harmless elsewhere
    msvcrt = None

# game: folder with the executable. lab: where install.json lives. record: game.toml. screen_lock: path or None.
# machine: what vrdev knows about this computer (identify_exe, running, lock_holder).
Place = namedtuple("Place", "game lab record screen_lock machine")

REPARSE_POINT = getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0)
NOT_PLAIN = "not a plain file"  # what digest_of returns for a folder, symlink or junction
STEAM_HINT = "steam_appid.txt"
DEVICE = re.compile(r"(con|prn|aux|nul|com\d|lpt\d)(\..*)?", re.I)
SUFFIXES = ("ds2vr-tmp", "ds2vr-old")  # a copy being staged, and our previous file kept until the rename is done


class Refused(Exception):
    """Why nothing happened (or why everything was undone). The message is for the person running the command."""


def sha256(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def plain_name(name):
    """A file name that cannot leave the game folder or reach a stream, a drive or a device."""
    bad = (not isinstance(name, str) or name in ("", ".", "..") or re.search(r'[\\/:*?"<>|\x00-\x1f]', name)
           or name != name.strip() or name.endswith(".") or DEVICE.fullmatch(name))
    if bad:
        raise Refused(f"{name!r} is not a plain file name (no folders, drives, streams or reserved names)")
    return name


def digest_of(path):
    """The sha256 of a plain file, None when there is none, NOT_PLAIN for anything else. Links are never followed."""
    try:
        info = os.lstat(path)
    except FileNotFoundError:
        return None
    if not stat.S_ISREG(info.st_mode) or getattr(info, "st_file_attributes", 0) & REPARSE_POINT:
        return NOT_PLAIN
    return sha256(path)


def leftovers(game, names):
    """Plain files of ours that an interrupted install left beside the targets: <name>.<16 hex>.ds2vr-tmp or -old."""
    if not names:
        return []
    pattern = re.compile(rf"(?:{'|'.join(map(re.escape, names))})\.[0-9a-f]{{16}}\.(?:{'|'.join(SUFFIXES)})", re.I)
    with os.scandir(game) as entries:
        found = [Path(entry.path) for entry in entries if pattern.fullmatch(entry.name)]
    return [path for path in found if digest_of(path) not in (None, NOT_PLAIN)]


# --- the record ------------------------------------------------------------------------------------------------------

def state_file(place):
    return Path(place.lab) / "install.json"


def read_state(place):
    path = state_file(place)
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        for entry in data["files"]:
            plain_name(entry["name"])
            if not re.fullmatch(r"[0-9a-f]{64}", entry["sha256"]) or not isinstance(data["game_dir"], str):
                raise ValueError(entry)
            if "restore" in entry and (entry["name"].lower() != "version.dll" or
                                      entry["restore"] != entry.get("was") or
                                      not re.fullmatch(r"[0-9a-f]{64}", entry["restore"]) or
                                      type(entry.get("modified_ns")) is not int):
                raise ValueError(entry)
    except FileNotFoundError:
        return None
    except (OSError, ValueError, KeyError, TypeError, Refused):
        raise Refused(f"{path} cannot be read. Nothing was changed; check what it says before deleting it") from None
    return data


def write_state(place, data):
    path = state_file(place)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    os.replace(temporary, path)


def hashes_of_ours(state):
    """name (lower case, Windows ignores case) -> every hash recorded as ours: the current and the one it replaced."""
    return {entry["name"].lower(): {entry["sha256"], entry.get("was")} - {None} for entry in (state or {}).get("files", [])}


@contextlib.contextmanager
def exclusive(place):
    Path(place.lab).mkdir(parents=True, exist_ok=True)
    with open(Path(place.lab) / "install.lock", "a+b") as lock:
        if msvcrt:
            try:
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError:
                raise Refused("another install or remove is running") from None
        yield


# --- checks ----------------------------------------------------------------------------------------------------------

def check_machine(place, installing, session_approval=None):
    """Refuse unless the folder is the right game, closed, and (to install) not in use by another tool."""
    machine, game = place.machine, Path(place.game)
    if not game.is_dir():
        raise Refused(f"{game} is not a folder; set game_dir in local.toml")
    if installing:
        exe = game / place.record["game"]["exe"]
        if not exe.is_file():
            raise Refused(f"{exe} does not exist, so this is not the game folder")
        if machine.identify_exe(exe, place.record) is None:
            raise Refused(f"{exe} is not a build listed in game.toml; the mod has no hook map for it")
    open_now = machine.running(place.record["game"]["processes"])
    if open_now:
        raise Refused(f"the game is running ({', '.join(open_now)}); close it first")
    held = machine.lock_holder(place.screen_lock) if installing and place.screen_lock else None
    if installing and session_approval and (held or session_approval.get("open_only") or session_approval.get("standing")):
        active = Path(place.lab) / "active.json"
        if session_approval.get("standing"):
            def validate(lock, approval):
                try:
                    return bool(machine.standing_release(place.lab, lock, approval))
                except machine.Failed:
                    return False
        else:
            validate = machine.open_release if session_approval.get("open_only") else machine.first_release
        if (active.is_file() and json.loads(active.read_text(encoding="utf-8")) == session_approval and
                validate(place.screen_lock, session_approval)):
            return
        raise Refused("no matching screen release for this installation")
    if held:
        raise Refused(f"the screen is held by {held[0]}; do not touch the game now")


def stage(path, source, digest):
    """Copy to a new name beside the target, then read it back: the rename never publishes a damaged file."""
    with open(source, "rb") as original, open(path, "xb") as copy:
        shutil.copyfileobj(original, copy)
    if sha256(path) != digest:
        raise Refused(f"the copy {path.name} does not match its source; the disk or another program interfered")


def discard(paths):
    for path in paths:
        with contextlib.suppress(OSError):
            path.unlink()


def rollback(done):
    """Put back what the renames changed, newest first. Returns the files that could not be put back."""
    failed = []
    for target, backup in reversed(done):
        try:
            os.replace(backup, target) if backup else target.unlink(missing_ok=True)
        except OSError:
            failed.append(target.name)
    return failed


# --- temporarily use a known Player installation for an owned simulator run ------------------------------------------

def known_player(path, digest):
    """Use the same size and hash pairs as the Player updater. A local setting alone cannot approve a new DLL."""
    header = Path(__file__).parent / "player/previous_builds.h"
    entries = re.findall(r'^\s*\{"[^"]+", (\d+), "([0-9a-f]{64})"\},', header.read_text(encoding="utf-8"), re.M)
    return (str(path.stat().st_size), digest) in entries


def timed_owner(approval):
    return bool(approval and approval.get("standing") and approval.get("owner") and approval.get("run") and
                approval.get("until", 0) > time.time())


def session_options(settings, record, approval, kind):
    """None refuses the session. An empty folder needs no special installer options."""
    loader = Path(settings["game_dir"]) / record["mod"]["loader"]
    digest = digest_of(loader)
    if digest is None:
        return {}
    if (kind == "loader" and timed_owner(approval) and loader.name.lower() == "version.dll" and
            digest != NOT_PLAIN and digest == settings.get("simulator_player_sha256") and known_player(loader, digest)):
        return {"borrow": digest}
    return None


def player_backup(place, digest):
    return Path(place.lab) / f"simulator-player-{digest}.dll"


def preserve_player(place, target, digest):
    if digest_of(target) != digest or not known_player(target, digest):
        raise Refused("the installed Player no longer matches the verified build")
    backup = player_backup(place, digest)
    if digest_of(backup) is None:
        temporary = backup.with_suffix(f".{secrets.token_hex(8)}.tmp")
        try:
            stage(temporary, target, digest)
            os.rename(temporary, backup)
        finally:
            discard([temporary])
    if digest_of(backup) != digest:
        raise Refused("the saved Player copy does not match the installed Player")
    return target.stat().st_mtime_ns


def restore_player(place, entry, current):
    target, digest = Path(place.game) / entry["name"], entry["restore"]
    if current == digest:
        return
    if current is not None and current != entry["sha256"]:
        raise Refused("the simulator DLL changed, leaving the current file and Player recovery record untouched")
    backup = player_backup(place, digest)
    if digest_of(backup) != digest or not known_player(backup, digest):
        raise Refused("cannot verify the Player backup, keeping the recovery record")
    copy = target.with_name(f"{target.name}.{secrets.token_hex(8)}.{SUFFIXES[0]}")
    try:
        stage(copy, backup, digest)
        os.utime(copy, ns=(backup.stat().st_atime_ns, entry["modified_ns"]))
        if digest_of(target) != current:
            raise Refused("the simulator DLL changed during recovery")
        os.rename(copy, target) if current is None else os.replace(copy, target)
        if digest_of(target) != digest:
            raise Refused("the restored Player differs from its backup")
    finally:
        discard([copy])


# --- commands --------------------------------------------------------------------------------------------------------

def install(place, files, session_approval=None, *, borrow=None):
    """Copy `files` (target name -> source path) into the game folder. Returns {"installed": [...], "unchanged": [...]}."""
    if not files:
        raise Refused("there is nothing to install yet: no build produces files for the game folder")
    sources = {plain_name(name): Path(source) for name, source in files.items()}
    if len({name.lower() for name in sources}) != len(sources):
        raise Refused("two targets differ only by case")
    missing = [str(source) for source in sources.values() if not source.is_file()]
    if missing:
        raise Refused(f"the build did not produce {', '.join(missing)}")
    check_machine(place, installing=True, session_approval=session_approval)
    if borrow is not None and (not timed_owner(session_approval) or not re.fullmatch(r"[0-9a-f]{64}", borrow)):
        raise Refused("temporarily replacing a Player requires a timed simulator session")
    with exclusive(place):
        return install_files(place, sources, borrow, owned=bool(session_approval and session_approval.get("standing")))


def install_files(place, sources, borrow=None, *, owned=False):
    game, state = Path(place.game), read_state(place)
    if state and (owned or any("restore" in entry for entry in state["files"])):
        raise Refused("finish the previous installation with remove before starting another")
    if borrow is not None and "version.dll" not in sources:
        raise Refused("no Player target in this build")
    if state and Path(state["game_dir"]) != game:
        raise Refused(f"the record in {state_file(place)} belongs to {state['game_dir']}; remove it there first")
    mine, plan = hashes_of_ours(state), []
    for name, source in sources.items():
        digest, current = sha256(source), digest_of(game / name)
        if name.lower() == STEAM_HINT and current is not None:
            raise Refused(f"{name} already exists; never take ownership of a Steam development file")
        if current == NOT_PLAIN:
            raise Refused(f"{name} is a folder, symlink or junction in the game folder; it is never replaced")
        if owned and name.lower() == "version.dll" and current != borrow:
            raise Refused("the installed Player changed before the simulator could start")
        if current and current not in mine.get(name.lower(), set()) | {digest} and not (name == "version.dll" and current == borrow):
            raise Refused(f"{name} is already in the game folder and is not ours (sha256 {current[:12]}); "
                          "another mod owns that name, so nothing was changed")
        plan.append((name, source, digest, current))

    files = {entry["name"].lower(): entry for entry in (state or {}).get("files", [])}
    for name, _, digest, current in plan:
        files[name.lower()] = {"name": name, "sha256": digest, "replaced": False,
                               "was": current if current and current != digest else None}
        if name == "version.dll" and borrow is not None:
            stamp = preserve_player(place, game / name, borrow)
            files[name].update(restore=borrow, was=borrow, modified_ns=stamp)
    write_state(place, {"game_dir": str(game), "status": "installing", "files": list(files.values())})

    token, staged, done, copies = secrets.token_hex(8), [], [], {}
    todo = [item for item in plan if item[3] != item[2]]
    try:
        for name, source, digest, current in todo:
            copy = game / f"{name}.{token}.{SUFFIXES[0]}"
            backup = game / f"{name}.{token}.{SUFFIXES[1]}" if current else None
            staged += [path for path in (copy, backup) if path]
            stage(copy, source, digest)
            if backup:
                stage(backup, game / name, current)
            copies[name] = (copy, backup)
        for name, source, digest, current in todo:
            target, (copy, backup) = game / name, copies[name]
            if digest_of(target) != current:
                raise Refused(f"{name} changed while the install ran")
            os.replace(copy, target)
            done.append((target, backup))
            if sha256(target) != digest:
                raise Refused(f"{name} does not match its hash after the rename")
    except BaseException as error:
        failed = rollback(done)
        discard(staged)
        if failed:
            raise Refused(f"{error}. Could not put back {', '.join(failed)}; run remove to finish the undo") from error
        if state:
            write_state(place, state)
        else:
            state_file(place).unlink(missing_ok=True)
        raise
    discard(path for path in staged if path.name.endswith(SUFFIXES[1]))
    write_state(place, {"game_dir": str(game), "status": "installed", "files": list(files.values())})
    return {"installed": [name for name, *_ in todo], "unchanged": [name for name, _, digest, current in plan
                                                                    if current == digest]}


def remove(place):
    """Delete the recorded files that are still ours, and our leftovers. Returns {"removed", "left", "cleaned"}."""
    check_machine(place, installing=False)
    game, result = Path(place.game), {"removed": [], "left": {}, "cleaned": []}
    if not state_file(place).exists():
        return result  # nothing was installed, so there is nothing to lock either
    with exclusive(place):
        state = read_state(place)
        if state is None:
            return result
        if Path(state["game_dir"]) != game:
            raise Refused(f"the record in {state_file(place)} belongs to {state['game_dir']}; point game_dir "
                          "in local.toml back at that folder to remove the mod")
        for entry in state["files"]:
            name, mine = entry["name"], {entry["sha256"], entry.get("was")} - {None}
            # Windows can keep the image mapped briefly after the child exits. Each attempt must
            # establish ownership again. A persistent lock leaves install.json for recovery.
            for delay in (0.1, 0.2, 0.4, 0.8, 1.6, 2, 2, 0):
                try:
                    current = digest_of(game / name)
                    if "restore" in entry:
                        restore_player(place, entry, current)
                        break
                    if current is None:
                        break
                    if current not in mine:
                        result["left"][name] = ("it is a folder, symlink or junction" if current == NOT_PLAIN
                                                else f"it was changed after the install (sha256 {current[:12]})")
                        break
                    (game / name).unlink()
                    result["removed"].append(name)
                    break
                except PermissionError:
                    if not delay:
                        raise
                    time.sleep(delay)
                    check_machine(place, installing=False)
        for path in leftovers(game, [entry["name"] for entry in state["files"]]):
            path.unlink()
            result["cleaned"].append(path.name)
        state_file(place).unlink()
    return result


def status(place):
    """Lines of (state, what, detail). Reads only."""
    game, record, lines = Path(place.game), place.record, []
    exe = game / record["game"]["exe"]
    version = place.machine.identify_exe(exe, record) if exe.is_file() else None
    lines.append(("ok" if version else "WARN", "Game", version or f"{exe} is missing or not a build in game.toml"))
    open_now = place.machine.running(record["game"]["processes"])
    lines.append(("WARN" if open_now else "ok", "Game process", "running" if open_now else "closed"))
    state = read_state(place)
    if state is None:
        return lines + [("--", "Install", "nothing installed")]
    if state.get("status") != "installed":
        lines.append(("WARN", "Install", "an install was interrupted; python tools/vrdev.py remove undoes it"))
    for entry in state["files"]:
        current = digest_of(game / entry["name"])
        ours = {entry["sha256"], entry.get("was")} - {None}
        what = ("missing" if current is None else "not a plain file" if current == NOT_PLAIN
                else "ours" if current in ours else "changed by someone else; it is left alone")
        lines.append(("ok" if what == "ours" else "WARN", entry["name"], what))
    if game.is_dir():
        lines += [("WARN", path.name, "leftover of an interrupted install") for path in
                  leftovers(game, [entry["name"] for entry in state["files"]])]
    return lines


def built_files(record, build, kind="loader"):
    """Target name -> path of every file the last build made for the game folder. Empty before the first build.
    `kind` is "loader", development's host, or "player", the DLL that players get."""
    loader = record["mod"]["loader"]
    built = Path(build) / "dev" / kind / loader
    return {loader: built} if built.is_file() else {}


def command(name, machine, before_install=None, *, session_approval=None, steam_hint=None, player=False, borrow=None):
    """The vrdev commands install, remove and status. `machine` is vrdev (or a stand-in in the tests)."""
    root, settings, record = machine.ROOT, machine.local_settings(), machine.game_record()
    try:
        kind = {"kind": "player"} if player else {}
        files = built_files(record, machine.build_dir(root, settings), **kind) if name == "install" else None
        if name == "install" and not files:
            print("[  --] nothing to install yet: run python tools/vrdev.py check first")
            return 0
        if "game_dir" not in settings:
            raise Refused("game_dir is not set in local.toml (see local.example.toml)")
        place = Place(Path(settings["game_dir"]), machine.lab_dir(root, settings), record, settings.get("screen_lock"),
                      machine)
        if name == "status":
            for state, what, detail in status(place):
                print(f"[{state:>4}] {what}: {detail}")
        elif name == "install":
            if before_install:
                before_install(settings)
            if steam_hint is not None:
                app = record["game"].get("steam_app")
                if not (Path(place.lab) / "active.json").is_file():
                    raise Refused("a Steam hint requires an active session")
                if type(app) is not int or app <= 0 or steam_hint.read_bytes() != str(app).encode("ascii"):
                    raise Refused("Steam hint does not match game.toml")
                files = {**files, STEAM_HINT: steam_hint}
            if borrow is not None and (player or borrow != settings.get("simulator_player_sha256")):
                raise Refused("the simulator Player setting changed")
            done = install(place, files, session_approval, borrow=borrow)
            print(f"[  ok] installed {', '.join(done['installed']) or 'nothing new'}; "
                  f"already in place: {', '.join(done['unchanged']) or 'none'}")
        else:
            done = remove(place)
            print(f"[  ok] removed {', '.join(done['removed']) or 'nothing'}; cleaned {len(done['cleaned'])} leftover(s)")
            for left, why in done["left"].items():
                print(f"[WARN] left {left} in place: {why}")
    except (Refused, OSError) as failure:
        print(f"[FAIL] {failure}", file=sys.stderr)
        return 1
    return 0
