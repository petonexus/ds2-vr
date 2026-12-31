"""One attended game session. Approval comes from Marco in chat, never from a queue entry."""
import contextlib
import ctypes
import datetime as dt
import json
import math
import os
import re
import subprocess
import time
from pathlib import Path

import game
from game_exit import close, has_window, report_exit
import install
import jobs
import machine
import ofxr
import play_home
import run_files
import saves
import shaders
import signatures
import simulator

CLOSE_RESERVE = 29  # 1 s camera, 15 s WM_CLOSE, 10 s fallback, 1 s polling margin, and 2 s of slack
FIRST_DURATION = 300 - CLOSE_RESERVE
REST = 4  # the mod waits up to 3 s for the headset and the renderer to let go
GRACE = 10  # the owner asks the window to close, and ends the game after this long: 4 + 1 + 10 + 10 s in all
QUIET = "DS2VR_QUIET"  # asks the development host to silence the game; only the owner sets it
EXIT_WAIT = 10  # a game that closed its window has this long to leave before it is ended


def allowed(settings, approval=None, *, first=False, interactive=False, serve=False):
    if not settings.get("lab_dir") or not settings.get("screen_lock"):
        raise machine.Failed("set lab_dir and screen_lock first")
    if serve:
        # Marco's standing permission is for the owner alone. It never opens a first run or an attended one.
        if first or interactive:
            raise machine.Failed("the standing permission is only for game serve")
        return machine.standing_release(settings["lab_dir"], settings["screen_lock"], approval)
    if isinstance(approval, dict) and approval.get("standing"):
        raise machine.Failed("the standing permission is only for game serve")
    if approval is None:
        try:
            approval = json.loads((Path(settings["lab_dir"]) / "window.json").read_text(encoding="utf-8"))
        except (OSError, ValueError):
            raise machine.Failed("no window from Marco for this run") from None
    if not isinstance(approval, dict) or not isinstance(approval.get("words"), str) or not approval["words"].strip():
        raise machine.Failed("missing Marco's words")
    end = approval.get("end")
    if type(end) not in (float, int) or not math.isfinite(end) or time.time() >= end:
        raise machine.Failed("no current window")
    if "open_only" in approval:
        if first or not interactive or not machine.open_release(settings["screen_lock"], approval):
            raise machine.Failed("this release needs game open and the original screen reservation")
        return approval
    held = machine.lock_holder(settings["screen_lock"])
    if approval.get("first") and (not first or approval.get("reopens")):
        raise machine.Failed("the owner released only one first session")
    if held and not (first and machine.first_release(settings["screen_lock"], approval)):
        raise machine.Failed("screen held by " + held[0])
    return approval


def attempts(approval):
    return 1 + min(3, max(0, int(approval.get("reopens", 0))))


def file_key(path):
    """A directory entry on Windows can report a zero ID and creation time in place of change time."""
    with path.open("rb") as file:
        info = os.fstat(file.fileno())
        change = info.st_ctime_ns
        if os.name == "nt":
            import msvcrt
            # FILE_BASIC_INFO: creation, access, write and change times, then attributes and padding.
            basic = (ctypes.c_int64 * 5)()
            handle = ctypes.c_void_p(msvcrt.get_osfhandle(file.fileno()))
            if ctypes.windll.kernel32.GetFileInformationByHandleEx(handle, 0, ctypes.byref(basic), ctypes.sizeof(basic)):
                change = (basic[3] - 116444736000000000) * 100 if basic[3] else None
            else:
                change = None
        return [info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, change]


def file_set(folder):
    files, dirs = saves.scan(folder)
    return {name: file_key(folder / name) for name in files}, dirs


ARCHIVES = (".core", ".stream")


def snapshot(folder, archives=None):
    """Use a cross-run digest only for unchanged game data packs. Always check names and directories twice."""
    cached = {}
    for _ in range(3):
        try:
            files, dirs = file_set(folder)
            for name, key in files.items():
                if name in cached and cached[name][0] == key:
                    continue
                reusable = (archives is not None and name.lower().endswith(ARCHIVES)
                            and key[1] and key[-1] is not None)
                item = archives.get(name) if reusable else None
                if (isinstance(item, list) and len(item) == 2 and item[0] == key
                        and isinstance(item[1], str) and saves.SHA.fullmatch(item[1])):
                    cached[name] = item
                else:
                    cached[name] = [key, saves.digest(folder / name)]
            check, current_dirs = file_set(folder)
        except FileNotFoundError:
            continue
        if dirs == current_dirs and files == check:
            if archives is not None:
                archives.clear()
                archives.update({k: cached[k] for k in files if k.lower().endswith(ARCHIVES)})
            return dirs, {name: cached[name][1] for name in files}
    raise machine.Failed("folder still changing after three scans; comparison is inconclusive")


def inventory(folder, path, cache):
    started = time.monotonic()
    try:
        saved = json.loads(cache.read_text(encoding="utf-8"))
    except (FileNotFoundError, ValueError):
        saved = {}
    archives = saved if isinstance(saved, dict) else {}
    previous = archives.copy()
    dirs, files = snapshot(folder, archives)
    saves.write_atomic(path, json.dumps({"dirs": sorted(dirs), "sha256": files}, sort_keys=True))
    saves.write_atomic(cache, json.dumps(archives, sort_keys=True))
    reused = sum(1 for k, entry in archives.items() if previous.get(k) is entry)
    print(f"{path.stem} inventory: {len(files)} files, {reused} archive hashes reused in "
          f"{time.monotonic() - started:.2f}s", flush=True)
    return dirs, files


def steam_restart(log):
    return log.is_file() and "[Steam] Restarting." in log.read_text(encoding="utf-8", errors="replace")


def verify_steam(log):
    if steam_restart(log):
        raise machine.Failed("Steam took over startup; no further launch is authorized")
    if not log.is_file() or "[Steam] Successfully initialized." not in log.read_text(encoding="utf-8", errors="replace"):
        raise machine.Failed("the private profile has no fresh Steam startup confirmation")


def private_log(profile, record):
    name = Path(record["game"]["save_dir"]).name
    return Path(profile["USERPROFILE"]) / "Documents" / name / (name + ".log")


def private_saves(run, record):
    """The folder the game of this run lists its saves from: its private copy, restored by play_home.prepare."""
    return Path(run) / "profile/Documents" / Path(record["game"]["save_dir"]).name


def steam_index(save, record):
    """How many files Steam's local index matches now, or why it does not. None for a game without a Steam app."""
    if "steam_app" not in record["game"]:
        return None
    try:
        return play_home.steam(save, record["game"]["steam_app"])
    except machine.Failed as problem:
        return str(problem)


def moved(before, after):
    """What differs between two readings of the graphics key: {name: [was, is]}."""
    before, after = before or {}, after or {}
    return {name: [before.get(name), after.get(name)] for name in sorted(before.keys() | after.keys())
            if before.get(name) != after.get(name)}


def settle(settings, record, run, backup, manifest, before, graphics):
    """Take the mod out and compare what a test must never change: the installation, the real saves, Steam's index and the
    graphics options. Every comparison goes to audit.json. A difference, or a comparison that could not be made, raises."""
    lab, folder = Path(settings["lab_dir"]), Path(settings["game_dir"])
    save = Path(record["game"]["save_dir"]).expanduser()
    audit = {"backup": backup}
    try:
        try:
            if install.command("remove", machine):
                raise machine.Failed("removal failed, inspect install status")
            same = before == inventory(folder, run / "after.json", lab / "game-archives.json")
        except (machine.Failed, OSError, install.Refused, saves.Failed) as cleanup:
            # A failed uninstall or game inventory must not hide a separate change to the player's saves.
            audit["installation"] = f"not compared: {cleanup}"
            try:
                changes = saves.plan(manifest, save)
            except (OSError, saves.Failed) as problem:
                audit["saves"] = f"not compared: {problem}"
                raise machine.Failed(f"{cleanup}. Save comparison failed ({problem}), backup {backup}") from cleanup
            audit["saves"] = changes if any(changes.values()) else "same"
            state = "saves changed" if any(changes.values()) else "saves unchanged"
            raise machine.Failed(f"{cleanup}. {state}, backup {backup}") from cleanup
        differences = saves.plan(manifest, save)
        index, options = steam_index(save, record), moved(graphics, machine.graphics(record))
        audit.update(installation="same" if same else "differs", saves=differences if any(differences.values()) else "same",
                     steam_index=index, graphics=options or "same")
    except BaseException:
        saves.flag(lab / "saves", backup).touch()
        raise
    finally:
        with contextlib.suppress(OSError):  # a full disk must not hide what went wrong
            saves.write_atomic(run / "audit.json", json.dumps(audit, indent=2, sort_keys=True))
    if not same or any(differences.values()) or isinstance(index, str) or options:
        saves.flag(lab / "saves", backup).touch()
        raise machine.Failed(f"folders differ: game changed={not same}, saves={differences}, steam index={index}, "
                             f"graphics={options}, backup {backup}")


class Memory:
    """How little Windows could still promise while the game ran. Once it has died its own share is free again."""
    def __init__(self):
        left, everything = machine.room()
        self.least, self.when = left, time.strftime("%H:%M:%S")
        print(f"memory: {left / 2**30:.1f} of {everything / 2**30:.1f} GB left to promise", flush=True)

    def look(self):
        left = machine.room()[0]
        if left < self.least:
            self.least, self.when = left, time.strftime("%H:%M:%S")

    def tell(self):
        print(f"memory: lowest {self.least / 2**30:.1f} GB left at {self.when}, now {machine.room()[0] / 2**30:.1f} GB", flush=True)


@contextlib.contextmanager
def prepared(settings, record, guard, run, session_approval=None, kind="loader"):
    """Use the same installer and backup store as the CLI. Never restore saves automatically."""
    guard()
    lab, folder = Path(settings["lab_dir"]), Path(settings["game_dir"])
    save = Path(record["game"]["save_dir"]).expanduser()
    options = install.session_options(settings, record, session_approval, kind)
    if (lab / "install.json").exists() or options is None:
        raise machine.Failed("the session needs a clean install state")
    if saves.overlaps(folder, lab) or saves.overlaps(save, lab):
        raise machine.Failed("the lab must be separate from the game and saves")
    if "steam_app" in record["game"]:
        if install.digest_of(folder / install.STEAM_HINT) is not None:
            raise machine.Failed("a Steam development file already exists; nothing installed")
        print("matched Steam index", play_home.steam(save, record["game"]["steam_app"]), flush=True)
    cache = lab / "game-archives.json"
    before = inventory(folder, run / "before.json", cache)
    graphics = machine.graphics(record)
    saves.write_atomic(run / "graphics.json", json.dumps(graphics, sort_keys=True))
    guard()
    backup, manifest, _, _ = saves.backup(save, lab / "saves", lambda: machine.running(record["game"]["processes"]))
    env = play_home.prepare(run, lab / "saves", backup, os.environ)
    compiled = lab, before[1][record["game"]["exe"]], run, Path(env["LOCALAPPDATA"])
    env.pop(shaders.SWITCH, None)
    start = shaders.seed(*compiled)
    check, memory = play_home.watch(save, manifest), Memory()

    def observe():
        memory.look()
        check()

    observe()
    saves.write_atomic(run / "backup.json", json.dumps({"backup": backup}))
    print("verified backup", backup, flush=True)
    guard()
    if not install.built_files(record, machine.build_dir(machine.ROOT, settings), kind):
        raise machine.Failed(f"no built DLL for the game folder ({kind})")
    options |= ({"session_approval": session_approval} if session_approval else {}) | ({"player": True} if kind == "player" else {})
    if "steam_app" in record["game"]:
        old = private_log(env, record)
        if old.is_file():
            old.rename(run / "previous-launcher.log")
        hint = run / install.STEAM_HINT
        hint.write_bytes(str(record["game"]["steam_app"]).encode("ascii"))
        options["steam_hint"] = hint
    if install.command("install", machine, **options):
        raise machine.Failed("installation refused")
    try:
        guard()
        yield env, observe
    finally:
        try:
            settle(settings, record, run, backup, manifest, before, graphics)
        finally:
            memory.tell()
            shaders.doubt(*compiled, start)
        private = Path(env["USERPROFILE"]) / "Documents" / save.name
        changed = play_home.changes(manifest, private)
        print("game and saves unchanged; private profile differences:", changed, flush=True)
    shaders.keep(*compiled, start)  # only after a normal end and a comparison that found nothing


def offline(program):
    """Check an existing all-profile outbound block before process creation. Never change firewall settings."""
    query = r"""
$ErrorActionPreference = 'Stop'
$profiles = @(Get-NetFirewallProfile -PolicyStore ActiveStore)
if ($profiles.Count -lt 3 -or ($profiles | Where-Object Enabled -ne 'True')) {exit 1}
$rules = Get-NetFirewallApplicationFilter -PolicyStore ActiveStore -Program $env:DS2VR_CHECK_PROGRAM |
    Get-NetFirewallRule | Where-Object {
        $_.Enabled -eq 'True' -and $_.Direction -eq 'Outbound' -and $_.Action -eq 'Block' -and
        $_.Profile -eq 'Any' -and $_.PrimaryStatus -eq 'OK' -and $_.InterfaceType -in @('Any',$null)
    }
foreach ($rule in $rules) {
    $port = $rule | Get-NetFirewallPortFilter
    $addr = $rule | Get-NetFirewallAddressFilter
    if ($port.Protocol -eq 'Any' -and $addr.RemoteAddress -eq 'Any' -and $addr.LocalAddress -eq 'Any' -and
        ($rule | Get-NetFirewallServiceFilter).Service -eq 'Any' -and
        ($rule | Get-NetFirewallInterfaceFilter).InterfaceAlias -eq 'Any' -and
        ($rule | Get-NetFirewallInterfaceTypeFilter).InterfaceType -eq 'Any') {exit 0}
}
exit 1
"""
    verify = subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", query],
                            env={**os.environ, "DS2VR_CHECK_PROGRAM": str(program)}, timeout=30)
    if verify.returncode:
        raise machine.Failed("no verified outbound firewall block for the game; nothing opened")


def left_behind(pid, names):
    """The programs with these names that the game which was `pid` left: what it started, what those started, and what has
    lost the program that started it. The helpers of a game that somebody else plays still have theirs."""
    parents = machine.parents(names)
    mine = {pid}
    while more := {p for p, parent in parents.items() if p not in mine and (parent in mine or machine.process_created(parent) is None)}:
        mine |= more
    return mine - {pid}


def sweep(pid, record, patience=15, polite=3):
    """After a crash the crash reporters of the game stay open, and Steam takes them for the game: nothing could open again.
    Windows also keeps a copy of the game for a moment, and that holds the mod's file. Ends the reporters and waits for the
    copy."""
    began = time.monotonic()
    while time.monotonic() - began < patience:
        helpers = left_behind(pid, record["game"].get("helpers", []))
        if not helpers and not machine.pids(record["game"]["processes"]):
            return
        if time.monotonic() - began >= polite:  # after a normal close it goes by itself
            for helper in helpers:
                machine.stop_process(helper, machine.process_created(helper))
        time.sleep(0.2)


class Closed(Exception):
    """The session ends on purpose; the text says why."""


def startup_summary(log):
    """Summarize UI transitions separately from visual confirmation. Never include raw log text."""
    result = {"result": "no trace", "events": 0, "frames_sampled": False}
    title = 0x25  # Page ID in the startup telemetry, see the hook map.
    if not log.is_file():
        return result
    for line in log.read_text(encoding="utf-8", errors="replace").splitlines():
        event = re.search(r"\] startup ui: (splash|skip|returned|frame|updated) (.*)", line)
        if not event:
            continue
        fields = {k: int(v) for k, v in re.findall(r"\b(\w+)=(-?\d{1,10})\b", event[2])}
        if not {"ms", "top", "next"} <= fields.keys():
            continue
        result["events"] += 1
        ms, top = fields["ms"], fields["top"]
        if event[1] == "skip":
            result.setdefault("skip_ms", ms)
            result["sample_after_skip"] = False
        if event[1] in ("frame", "updated"):
            result["frames_sampled"] = True
            if "skip_ms" in result:
                result["sample_after_skip"] = True
        result["last_ms"] = ms
        result["last_top"] = top
        if not 0 <= fields.get("depth", 0) <= 16:
            result["result"] = "controller unavailable"
            continue
        if fields["next"] == title:
            result.setdefault("pending_ms", ms)
        if top == title:
            result.setdefault("title_ms", ms)
        if "title_ms" in result:
            result["result"] = "title on stack" if top == title else "title left top"
        elif "pending_ms" in result:
            result["result"] = "title pending" if fields["next"] == title else "queue cleared without observed title"
        else:
            result["result"] = "skip requested" if "skip_ms" in result else "splash observed"
    if result.get("sample_after_skip") is False:
        result["result"] = "no sample after request"
    return result


def verify_first(stats, log, exe, version, count):
    """Only the technical part. A person still has to see the title screen."""
    if (stats["samples"] < 2 or stats["last_frame"] <= stats["first_frame"] or stats["faults"] or
            stats["exit"] != 0 or stats["seconds"] > 300):
        raise machine.Failed("first session needs advancing counters, a clean exit and at most five minutes")
    text = log.read_text(encoding="utf-8") if log.is_file() else ""
    expected = [f"ready: {exe} is build {version} (", f"found all {count} places in the game", "version 1 is running"]
    if (not all(item in text for item in expected) or
            any(item in text for item in ("the mod faulted", "VR stays off", "did not start", "unknown build"))):
        raise machine.Failed("the log did not confirm a clean first start")


def monitor(child, guard, stats=None, observe=None):
    """Follow the game until it ends or stalls. `observe(status)` sees every answer; returning True says it spent a long
    time on something of its own, so that time is not a stall. A game that exits while it is asked ends the wait at once,
    and one that closed its window but does not leave is ended after EXIT_WAIT seconds, as if it had left."""
    progress, frames, shown, closed = time.monotonic(), -1, False, None
    while child.poll() is None:
        guard()
        now = time.monotonic()
        if now - progress >= jobs.STALL:
            raise jobs.Stalled("75 seconds without progress")
        windowed = has_window(child.pid)
        shown, closed = shown or windowed, None if windowed else (closed or now)
        if shown and closed is not None and now - closed >= EXIT_WAIT:
            print("game monitor: window gone past exit grace; terminating process", flush=True)
            child.terminate()
            with contextlib.suppress(subprocess.TimeoutExpired):
                child.wait(timeout=10)
            return "window timeout"
        if child.pid in game.running():
            try:
                # A normal reload can hold the DLL path lock longer than a short camera read.
                deadline = progress + jobs.STALL
                status = jobs.wait(lambda: game.ask(["status"], child.pid, patience=deadline - time.monotonic()),
                                   guard, deadline, child)
                if stats is not None:
                    stats["faults"] = status["faults"]
                    if status["faults"] or status["version"] > 1:
                        raise machine.Failed("the mod faulted or changed during the first session")
                    if status["running"]:
                        stats.setdefault("first_frame", status["frames"])
                        stats["last_frame"] = status["frames"]
                        stats["samples"] += 1
                if status["frames"] > frames:
                    frames, progress = status["frames"], time.monotonic()
                if observe is not None and observe(status):
                    progress = time.monotonic()
            except jobs.Exited:
                break
            except game.PipeClosed:
                if not jobs.exited_after_disconnect(child, guard, deadline):
                    raise
                break
        time.sleep(0.25)
    if child.returncode:
        raise jobs.Stalled("game exited with " + str(child.returncode))
    return "natural exit"


def publish_child(active, approval, child, run, first, started):
    """Bind attended evidence to this particular Windows process, not merely a reusable PID."""
    stamps = [ctypes.c_uint64() for _ in range(4)]
    if not ctypes.windll.kernel32.GetProcessTimes(ctypes.c_void_p(int(child._handle)),
                                                 *(ctypes.byref(t) for t in stamps)):
        raise machine.Failed("cannot identify the session process")
    until = time.monotonic() + approval["end"] - time.time() - CLOSE_RESERVE
    info = dict(pid=child.pid, created=stamps[0].value, first=first, run=run.name,
                until=min(until, started + FIRST_DURATION) if first else until)
    saves.write_atomic(active, json.dumps(dict(approval, child=info)))


def unpublish_child(active, approval, stop):
    # Keep the session reservation until the owner completes cleanup.
    try:
        stop.touch()
    except OSError as problem:
        print("could not signal session closure:", problem, flush=True)
    try:
        saves.write_atomic(active, json.dumps(approval))
    except OSError as problem:
        print("could not remove camera ownership from active.json:", problem, flush=True)


def rest(child):
    """Let the mod give back the headset and the renderer while the game still runs, so closing finds nothing held."""
    try:
        reply = jobs.wait(lambda: game.ask(["vr", "rest"], child.pid), lambda: None, time.monotonic() + REST, child)
        if not reply.get("ok"):
            print("could not confirm VR rest:", reply.get("why"), flush=True)
    except (game.NoGame, jobs.Stalled, jobs.Exited) as problem:
        print("could not confirm VR rest:", problem, flush=True)


def finish_child(child, active, approval, stop, serve, app_log, first_report, *, exit_path="cleanup", exit_record=None):
    """Give back active XR before the camera and window. Still record an exit that beat the monitor."""
    headset = bool(approval.get("headset"))
    close_result = "close incomplete"
    try:
        try:
            try:
                if child.poll() is None:
                    if serve or headset:
                        rest(child)
                    if child.poll() is None:
                        reply = game.ask(["viewpoint", "end"], child.pid, patience=1)
                        if not reply.get("ok"):
                            print("could not confirm viewpoint release:", reply.get("why"), flush=True)
            except game.NoGame as problem:
                print("could not confirm viewpoint release:", problem, flush=True)
            finally:
                unpublish_child(active, approval, stop)
        finally:
            if serve or (headset and approval.get("end", 0) - time.time() < CLOSE_RESERVE):
                close_result = close(child, GRACE)  # leave room for XR rest inside the existing deadline
            else:
                close_result = close(child)
        if first_report is not None:
            first_report()
    finally:
        report_exit(exit_record, exit_path, close_result, child)
        if app_log is not None and steam_restart(app_log):
            print("Steam restart requested. Watch for the launcher, exit without playing and keep "
                  "the offline block until all game processes have closed.", flush=True)
            raise machine.Failed("Steam took over startup, no further launch is authorized")


def render_trial(env, record, version, dual, *, native=False, headset=False):
    """Only the supervised development child can request the static secondary-view preparation."""
    key = "DS2VR_DUAL_VIEW_BUILD"
    advanced = env.pop("DS2VR_ADVANCED_GRAPHICS", None) == "1"
    env.pop(key, None)
    env.pop("DS2VR_NATIVE_GRAPHICS", None)
    if native and not dual:
        raise machine.Failed("native graphics require an explicit dual-view trial")
    if dual:
        builds = [b for b in record["build"] if b["version"] == version]
        if len(builds) != 1 or not re.fullmatch("[a-f0-9]{64}", builds[0]["sha256"]):
            raise machine.Failed("a dual-view trial requires one exact recognized executable")
        env[key] = builds[0]["sha256"]
        if native:
            env["DS2VR_NATIVE_GRAPHICS"] = env[key]
            if headset and advanced:
                env["DS2VR_ADVANCED_GRAPHICS"] = env[key]


class Wearing:
    """Reach the scene, enable VR when the headset is ready and record its reports."""

    def __init__(self, scene, run, guard, child, *, requested_dll=None, progress=None):
        self.scene, self.run, self.guard, self.child = scene, run, guard, child
        self.requested_dll = requested_dll
        self.since = time.time()  # no report from an earlier process with this PID
        self.there, self.looked, self.state = False, 0.0, None
        self.checklist = run / "profile/AppData/Local/ds2vr/checklist.json"
        self.progress = progress
        self.marks = None
        self.incidents()  # marks already on the list are not observations in this opening

    def incidents(self):
        """Read the private copy at telemetry cadence. A missing or unfinished write is not a cleared mark."""
        try:
            checklist = run_files.load(self.checklist)
        except machine.Failed:
            return []
        if self.progress is not None:
            self.progress.sync(checklist)
        marks = {item["id"]: item["mark"] for item in checklist["items"]}
        previous, self.marks = self.marks or {}, marks
        return [key for key in marks if key in previous and marks[key] == "not ok" and previous[key] != "not ok"]

    def ask(self, *words):
        return jobs.wait(lambda: game.ask(list(words), self.child.pid), self.guard, time.monotonic() + jobs.STALL, self.child)

    def observe(self, status):
        """Sees every answer of the running game. True when it spent a long time on its own, which is no stall."""
        if not (status["running"] and status["frames"] > 0):
            return False
        say = lambda text: print(time.strftime("%H:%M:%S"), text, flush=True)
        if not self.there:
            import scenes
            scenes.enter(self.ask, say, time.monotonic() + 300)
            try:
                if self.scene:
                    scenes.travel(scenes.load(self.run.parents[2], self.scene), private_saves(self.run, machine.game_record()),
                                  self.ask, say, time.monotonic() + 300)
            except machine.Failed as why:  # he is waiting with the headset on: better here than not at all
                say(f"not in the scene ({why}); staying where the game opened")
                self.scene = None
                scenes.leave(self.ask, say, time.monotonic() + 60)
            self.there = True
            say("the game is ready: put the headset on")
            return True
        if time.monotonic() - self.looked < 2:
            return False
        self.looked = time.monotonic()
        vr = self.ask("vr", "status")
        if vr.get("state") in ("off", "failed"):  # no headset yet, or it went to sleep
            why = ofxr.conflict()
            vr = {"state": "off", "why": why} if why else self.ask("vr", "on") | {"why": vr.get("why")}
        with (self.run / "headset.jsonl").open("a", encoding="utf-8") as out:
            out.write(json.dumps({"at": time.time(), "version": status["version"], "faults": status["faults"],
                                  "card": ofxr.card(pid=self.child.pid), "ofxr": ofxr.rates(pid=self.child.pid, since=self.since), "start_scene": self.scene,
                                  "checkout": machine.ROOT.name, "requested_dll_sha256": self.requested_dll,
                                  "incidents": self.incidents()} | vr) + "\n")
        now = (vr.get("state"), vr.get("why"))
        if now != self.state:
            self.state = now
            say(f"VR: {now[0]}" + (f", {now[1]}" if now[1] else ""))
        return False


def wear(run, profile):
    omit = ("XR_RUNTIME_JSON", "XRSIM_DIR", "OFXR_BRIDGE_PROFILE_DIR", ofxr.LAUNCHER_CHOICE, ofxr.FLOW,
            "XR_API_LAYER_PATH", "DS2VR_EXPLICIT_OFXR", "DS2VR_EXPLICIT_FOVEA")
    env = {k: v for k, v in profile.items() if k.upper() not in omit}
    return env | ofxr.headset_profile(run) | {"DS2VR_HEADSET": str(Path(run).resolve()), QUIET: "1"}


def session(settings, first=False, *, dual=False, native=False, headset=False, scene=None):
    """One attended game, holding the turn until close when Marco uses the headset."""
    if headset:
        import session as bench  # built on this module, so it cannot be imported at the top
        return bench.headset(settings, scene)
    return attended(settings, first, dual=dual, native=native)


def attended(settings, first=False, *, dual=False, native=False, headset=False, scene=None, approval=None, refresh=None):
    if first and (dual or native):
        raise machine.Failed("dual views require an attended interactive game")
    approval = allowed(settings, approval, first=first, interactive=not first)
    if headset != bool(approval.get("headset")):
        raise machine.Failed("a window for the headset is for game open --headset alone, and that needs one")
    record, lab = machine.game_record(), Path(settings["lab_dir"])
    program, base = Path(settings["game_dir"]) / record["game"]["exe"], machine.build_dir(machine.ROOT, settings) / "dev"

    def require_dlls():
        if not install.built_files(record, base.parent) or not (base / "mod/ds2vr_mod.dll").is_file():
            raise machine.Failed("build both DLLs first")

    if refresh is None:
        require_dlls()
    active, stop = lab / "active.json", lab / "close"
    if first and attempts(approval) != 1:
        raise machine.Failed("no reopens on the first run")
    if active.exists():
        raise machine.Failed("a session is already marked active")
    offline(program)
    runtime = simulator.home(lab)
    if not headset and (not simulator.is_ready(runtime) or simulator.is_ignored(runtime)):
        raise machine.Failed("no usable simulator; check the simulator in a normal terminal")

    stats = {"samples": 0, "faults": 0, "title": "requires observation"} if first else None
    started = None

    def guard():
        if approval["end"] - time.time() <= CLOSE_RESERVE:
            if started is None:
                raise machine.Failed("not enough session time to close the game safely")
            raise Closed("the approved time is nearly over")
        if first and started is not None and time.monotonic() - started >= FIRST_DURATION:
            raise Closed("the first session reached five minutes")
        if stop.exists():
            raise Closed("close was requested")
        allowed(settings, approval, first=first, interactive=not first)
        if headset and started is None and (why := ofxr.conflict()):
            raise machine.Failed(why)

    # On Windows rename never replaces an existing target. Consume the permission once, including after failures.
    if headset and allowed(settings, interactive=True) != approval:
        raise machine.Failed("window changed")
    (lab / "window.json").rename(active)
    try:
        if json.loads(active.read_text(encoding="utf-8")) != approval:
            raise machine.Failed("window changed")
        try:
            guard()
            if refresh is not None:
                refresh(settings, guard)
                require_dlls()
            run = machine.new_run("game")
            with prepared(settings, record, guard, run, approval if first or approval.get("open_only") else None) as (profile, observe):
                env = wear(run, profile) if headset else simulator.environment(runtime, run, profile)
                env["DS2VR_MOD"] = str(base / "mod/ds2vr_mod.dll")
                if not headset:
                    env.pop(QUIET, None)  # an attended game makes its sound
                pictures = Path(profile["LOCALAPPDATA"]) / "ds2vr"
                app_log = private_log(profile, record) if "steam_app" in record["game"] else None

                def supervise():
                    guard()
                    observe()

                offline(program)
                supervise()
                version = machine.identify_exe(program, record)
                if not version:
                    raise machine.Failed("the executable changed after installation")
                render_trial(env, record, version, dual, native=native, headset=headset)
                supervise()
                if "steam_app" in record["game"]:
                    marker = program.parent / install.STEAM_HINT
                    if install.digest_of(marker) != install.sha256(run / install.STEAM_HINT):
                        raise machine.Failed("Steam development file changed before launch")
                def first_report():
                    stats["startup"] = startup_summary(pictures / "ds2vr.log")
                    print("startup:", stats["startup"]["result"], flush=True)
                    stats.update(seconds=time.monotonic() - started, exit=child.returncode, pid=child.pid)
                    saves.write_atomic(run / "first.json", json.dumps(stats, indent=2))

                if headset:
                    import bench_data
                    progress = run_files.bring_in(lab, pictures, run_files.sign(machine.ROOT))
                    requested_dll = bench_data.digest(env["DS2VR_MOD"])  # before launch, not proof of a later hot reload
                guard()
                started = time.monotonic()
                child = subprocess.Popen([program, "-nolauncher"], cwd=program.parent, env=env)
                exit_path = "failure"
                try:
                    publish_child(active, approval, child, run, first, started)
                    observer = Wearing(scene, run, supervise, child, requested_dll=requested_dll, progress=progress) if headset else None
                    exit_path = monitor(child, supervise, stats, observer.observe if observer else None)
                except Closed:
                    exit_path = "controller stop"
                finally:
                    try:
                        finish_child(child, active, approval, stop, False, app_log, first_report if first else None,
                                     exit_path=exit_path, exit_record=run / "exit.json")
                        sweep(child.pid, record)
                    finally:
                        if headset:  # the profile stays after the close, and what the player marked and changed must not be lost
                            run_files.take_out(lab, run, pictures, progress)
                if app_log is not None:
                    verify_steam(app_log)
                    if first:
                        stats["steam_initialized"] = True
                        saves.write_atomic(run / "first.json", json.dumps(stats, indent=2))
                if first:
                    verify_first(stats, pictures / "ds2vr.log", program.name, version,
                                 len(signatures.read_table(machine.ROOT / signatures.TABLE)))
        except (game.NoGame, jobs.Stalled) as error:
            raise machine.Failed(str(error)) from error
    except Closed:
        if first:
            raise machine.Failed("first session cancelled before opening") from None
    finally:
        if not headset or started is not None or (active.exists() and json.loads(active.read_text(encoding="utf-8")) == approval):
            stop.unlink(missing_ok=True)
            active.unlink(missing_ok=True)
    return {"ok": True, "observed": stats} if first else {"ok": True}


def standing(lab, words, until=None, *, game_offline=False):
    """Write Marco's standing permission with his own words and today's date, or take it away with `off`."""
    path = Path(lab) / machine.STANDING
    if words == "off" and until is None:
        path.unlink(missing_ok=True)
        return {"ok": True, "standing": False}
    if until is None and words.strip().casefold() in ("help", "-h", "--help", "/?"):
        return {"ok": True, "usage": "game standing <words> [--until END [--game-offline]] | off"}
    record = machine.standing_record(words, until, game_offline=game_offline)
    saves.write_atomic(path, json.dumps(record))
    return {"ok": True, "standing": record}


def command(action, *args):
    settings = machine.local_settings()
    try:
        lab = Path(settings["lab_dir"])
        if action == "window" and len(args) in (2, 3):
            end = dt.datetime.fromisoformat(args[0])
            interactive = len(args) == 3 and args[2] in ("--open-only", "--headset")
            count = int(args[2]) if len(args) == 3 and not interactive else 0
            if end.tzinfo is None or count not in range(4) or not args[1].strip() or end.timestamp() <= time.time():
                raise machine.Failed("give a future time with zone, Marco's words and 0 to 3 approved reopenings")
            approval = {"words": args[1], "end": end.timestamp(), "reopens": count}
            if interactive:
                if (lab / "active.json").exists() and args[2] != "--headset":  # that one waits for its turn
                    raise machine.Failed("finish the active session before granting another release")
                approval.update(open_only=True, reservation=machine.reservation_id(settings["screen_lock"]))
                if args[2] == "--headset":
                    approval["headset"] = True
                allowed(settings, approval, interactive=True)
            with (lab / "window.json").open("x", encoding="utf-8") as out:
                json.dump(approval, out)
            return {"ok": True, "until": end.isoformat()}
        if action == "close" and not args:
            if not (lab / "active.json").exists():
                raise machine.Failed("no owned session")
            (lab / "close").touch()
            return {"ok": True, "requested": "close"}
        if action == "standing" and (len(args) == 1 or (len(args) >= 3 and args[1] == "--until" and args[3:] in ((), ("--game-offline",)))):
            return standing(lab, args[0], args[2] if len(args) >= 3 else None, game_offline=len(args) == 4)
        scene = len(args) == 2 and args[0] == "--scene" and re.fullmatch(r"[\w-]{1,48}", args[1])
        if action == "serve" and (not args or scene):
            import owner  # built on this module, so it cannot be imported at the top
            return owner.serve(settings, args[1] if args else None)
        if action == "open" and args == ("--dual-view",):
            return session(settings, dual=True)
        if action == "open" and args == ("--dual-view", "--native-graphics"):
            return session(settings, dual=True, native=True)
        if action == "open" and args[:1] == ("--headset",) and (len(args) == 1 or len(args) == 3 and args[1] == "--scene"):
            return session(settings, headset=True, scene=args[2] if len(args) == 3 else None)
        if action in ("first", "open") and not args:
            return session(settings, action == "first")
        raise machine.Failed("game window <end> <words> [reopens|--open-only|--headset], standing <words> [--until END [--game-offline]]|off, first, open, "
                             "serve [--scene NAME] or close")
    except (OSError, KeyError, ValueError, saves.Failed, install.Refused, subprocess.SubprocessError) as error:
        raise machine.Failed(str(error)) from error
