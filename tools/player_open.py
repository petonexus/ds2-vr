"""One opening of the game with the DLL that players get, in the simulator: python tools/vrdev.py game open --player [--again RUN]

That DLL answers no command, so this looks at it as a player would: what its log says, what the simulated headset shows, and
the buttons of the simulated controllers. Permission, the backup, private saves, the offline check, both inventories and the audit
are the runner's own, and so are `install player` and `remove`, which it calls as vrdev does. Whatever goes wrong after the DLL is
in, also here, ends with the game closed and the DLL out.
--again gives the game the settings that an earlier run left, as the second start of the same player.
--again RUN --check MODE checks recording or card measurement in the private profile.
"""
import json
import os
import re
import shutil
import subprocess
import time
from pathlib import Path

import game_exit
import install
import machine
import player_package
import runner
import saves
import simulator
import stage
import trial
import turn

COUNTED = 130  # seconds for four of the log's counts, one each 30 s
LIMIT = 600  # seconds from the start of the game to its close, whatever happens
START, GUIDE, ENTER = 180, 30, 300  # seconds for VR, for the guide after it, and from there to the world
STEADY = 12  # seconds that the eyes must stay: the game's notices take the world back after some seconds
TITLE = 40  # seconds of A alone, which the title wants; then B in turn with it, which closes the recap
PRESS_EVERY = 4
QUIET = 15  # seconds in which a guide that must stay away would have come
BAD = ("the mod faulted", "did not start", "unknown build", "could not be prepared", "graphics options stay")


class Visit:
    """The game that runs, seen from outside."""

    def __init__(self, child, run, log, guard, judge, sleep=time.sleep):
        self.child, self.run, self.log, self.guard, self.judge, self.sleep = child, Path(run), Path(log), guard, judge, sleep
        self.checks, self.stamp = [], 0.0

    def said(self):
        try:
            return self.log.read_text(encoding="utf-8", errors="replace")
        except OSError:
            return ""

    def state(self):
        """What the log said last about VR: off, waiting, screen, eyes or failed. It is written every 3 s when it changed."""
        found = re.findall(r"VR is (\w+)", self.said())
        return found[-1] if found else ""

    def expect(self, name, ok, detail=""):
        self.checks.append({"name": name, "ok": bool(ok), "detail": str(detail)})
        print(time.strftime("%H:%M:%S"), "ok  " if ok else "FAIL", name, detail, flush=True)
        return bool(ok)

    def beat(self, seconds=0.25):
        self.guard()
        if self.child.poll() is not None:
            raise machine.Failed(f"the game ended with {self.child.returncode}")
        self.sleep(seconds)

    def until(self, what, condition, seconds):
        end = time.monotonic() + seconds
        while not (found := condition()):
            if time.monotonic() >= end:
                raise machine.Failed(f"not within {seconds} s: {what}; VR was {self.state() or 'not named'}")
            self.beat()
        return found

    # --- the simulated headset ---------------------------------------------------------------------------------------

    def simulated(self):
        try:
            return json.loads((self.run / "state.json").read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return {}

    def sim(self, *lines):
        self.guard()
        before = self.until("the simulator", self.simulated, 10)["cmdSeq"]
        temporary = self.run / "next.txt"
        temporary.write_bytes(("\n".join(lines) + "\n").encode("ascii"))
        self.stamp = max(time.time(), self.stamp + 1)  # the simulator takes only a newer file
        os.utime(temporary, (self.stamp, self.stamp))
        self.until("the simulator's command file", lambda: self.replaced(temporary), 5)
        self.until("the simulator to take a command", lambda: self.simulated().get("cmdSeq", before) > before, 10)

    def replaced(self, temporary):
        try:
            os.replace(temporary, self.run / "command.txt")
            return True
        except PermissionError:
            return False

    def picture(self, name):
        """Both eyes as the headset would show them, and what they were made of."""
        folder = self.run / "capture"
        for attempt in range(6):  # a refresh without a picture is composed of nothing
            tag = f"{name}-{attempt}"
            self.sim("capture size 1344 1440", f"capture tag {tag}", "capture next 1")
            files = [folder / f"{tag}{end}" for end in ("_left.png", "_right.png", ".json")]
            self.until("the pictures of both eyes", lambda: all(file.exists() for file in files)
                       and not self.simulated().get("captureFiniteOutstanding", 1), 20)
            record = json.loads(files[2].read_text(encoding="utf-8"))
            if record.get("layerCount"):
                return files[0], files[1], record
        raise machine.Failed(f"the headset showed nothing: {name}")

    # --- what a player sees ------------------------------------------------------------------------------------------

    def start(self, again):
        self.until("VR to turn itself on", lambda: self.state() in ("screen", "eyes"), START)
        self.expect("VR turned on by itself", True)
        opened = lambda: "VR: panel opened" in self.said()
        if again:
            end = time.monotonic() + QUIET
            while time.monotonic() < end and not opened():
                self.beat()
            self.expect("the guide stays away in the second start", not opened())
            return
        self.until("the guide", opened, GUIDE)
        self.picture("guide")
        self.expect("the guide opened by itself", True)
        self.sim("btn b press 200")
        self.until("B to close the guide", lambda: "VR: panel closed" in self.said(), 10)
        fit = self.log.parent / "fit.json"
        self.until("the file that remembers it", lambda: fit.is_file() and '"first_steps": 1' in fit.read_text(encoding="utf-8"), 10)
        self.expect("it was closed with B and is remembered", True)

    def enter(self):
        """From the title to the world with the controllers alone, until both eyes have stayed for a while."""
        began, pressed, since, count = time.monotonic(), 0.0, None, 0
        while (now := time.monotonic()) - began < ENTER:
            if self.state() == "eyes":
                since = since or now
                if now - since >= STEADY:
                    return self.expect("the world is there in both eyes", True, f"{now - began:.0f} s after the title, {count} presses")
            else:
                since = None
                if now - pressed >= PRESS_EVERY:
                    self.sim(f"btn {'b' if now - began > TITLE and count % 2 else 'a'} press 150")
                    pressed, count = now, count + 1
            self.beat()
        raise machine.Failed(f"the world was not reached in {ENTER} s and {count} presses; VR was {self.state()}")

    def world(self):
        for name, yaw in (("ahead", 0), ("aside", 35)):
            self.sim(f"head rot {yaw} 0 0")
            self.beat(3)
            left, right, record = self.picture(name)
            layers = [layer.get("type") for layer in record.get("layers", [])]
            self.expect(f"{name}: each eye has its own picture", "projection" in layers, layers)
            told = trial.judge_one(self.judge, stage.Look(name, left, right, {}, lens=stage.lens_of(record)))
            self.expect(f"{name}: the two eyes are whole and show depth", told["verdict"] == "passed", f"{told['verdict']}: {told['why']}")

    def made(self):
        """The pictures that the mod makes while the head turns, from the log's own counts between two of its lines."""
        self.expect("Native Framegen was selected", "Native Framegen requested" in self.said())
        counted = lambda: [[int(n) for n in row] for row in re.findall(r"generated frames: pairs (\d+), made (\d+), plain (\d+)", self.said())]
        first, end, way = len(counted()), time.monotonic() + COUNTED, 30
        while len(rows := counted()) < first + 3:  # the first of them may hold the seconds in which the card makes ready
            if time.monotonic() >= end:
                raise machine.Failed(f"the log did not count the made pictures: {rows}")
            self.sim(f"head orbit {way} 9000")
            way = -way
            self.beat(3)
        pairs, made, plain = (now - before for now, before in zip(rows[-1], rows[-2]))
        self.expect("two made pictures for each pair of the game", pairs > 0 and 1.5 <= made / pairs < 2.5,
                    f"{made / max(pairs, 1):.2f} a pair: {pairs} pairs, {made} made, {plain} plain")

    def back(self):
        """To the game's own menu, where a player leaves the game."""
        self.sim("head rot 0 0 0", "btn menu press 1200")
        self.until("the game's menu", lambda: self.state() == "screen", 20)

    def end(self):
        text = self.said()
        self.expect("the log has no fault", not any(word in text for word in BAD) and "is running" in text,
                    [word for word in BAD if word in text])
        self.expect("VR never failed", "VR is failed" not in text)


def alone(record, child):
    """Marco's own game goes first, on Steam or as another DS2.exe."""
    app = machine.steam_app()
    if app not in (0, record["game"].get("steam_app")):
        raise machine.Failed(f"Steam is running another game (app {app})")
    if set(machine.pids(record["game"]["processes"])) - {child.pid if child else None}:
        raise machine.Failed("a game that is not ours is running")


def visit(seen, again, smoother=False):
    seen.start(again)
    if not again or smoother:
        seen.enter()
        seen.world()
        if smoother:
            seen.made()
        seen.back()
    seen.end()


def trim_caches(lab, run):
    """Discard only the two desktop shader caches of a clean, closed simulator visit. Keep reports and private fit."""
    try:
        if not re.fullmatch(r"[0-9]{8}-[0-9]{6}", run.name) or run.parent != lab / "evidence/game":
            return
        if not lab.is_absolute() or run.resolve(strict=True) != lab.resolve(strict=True) / "evidence/game" / run.name:
            return
        audit = json.loads((run / "audit.json").read_text(encoding="utf-8"))
        if any(audit.get(key) != "same" for key in ("installation", "saves", "graphics")):
            return
        for name in ("D3DSCache", "NVIDIA/DXCache"):
            cache = run / "profile/AppData/Local" / name
            if cache.is_dir() and not cache.is_junction() and not cache.is_symlink() and cache.resolve(strict=True) == cache:
                shutil.rmtree(cache)
    except (OSError, ValueError, AttributeError):
        return  # a late cache writer must not turn a good audit into a broken opening


def session(settings, again=None, play=visit, smoother=False, *, prepare=None, check=None):
    """Needs a window with Marco's words like every opening by hand, and uses it up."""
    lab = Path(settings["lab_dir"])
    with turn.take(lab, "players-dll", wait=60):
        return opened(settings, lab, again, play, smoother, prepare=prepare, check=check)


def opened(settings, lab, again, play, smoother, *, prepare=None, check=None):
    approval, record = runner.allowed(settings, interactive=True), machine.game_record()
    checking = None
    if check is not None:
        import player_checks
        if not again or not re.fullmatch(r"[0-9]{8}-[0-9]{6}", again) or smoother or prepare is not None:
            raise machine.Failed("player checks require --again RUN --check MODE")
        checking = player_checks.PlayerCheck(check)
        prior = lab / "evidence/game" / again
        before_home = player_checks.private_home(prior, prior / player_checks.HOME)
        if not player_checks.ordinary(before_home / "fit.json", 1 << 20):
            raise machine.Failed("the source copy has no ordinary fit file")
        play = checking.visit
    program, output = Path(settings["game_dir"]) / record["game"]["exe"], machine.build_dir(machine.ROOT, settings)
    active, stop, runtime = lab / "active.json", lab / "close", simulator.home(lab)
    built, judge = install.built_files(record, output, "player"), output / "dev/lab/judge/judge.exe"
    before = lab / "evidence/game" / again / "profile/AppData/Local/ds2vr/fit.json" if again else None
    if approval.get("headset") or active.exists() or not built or not simulator.is_ready(runtime) or simulator.is_ignored(runtime):
        raise machine.Failed("this needs a window without the headset, no open session, the players' DLL built and the simulator")
    if again and (not re.fullmatch(r"[\d-]+", again) or not before.is_file()):
        raise machine.Failed(f"run {again} left no settings")
    if newer := player_package.stale(next(iter(built.values())), machine.ROOT):
        raise machine.Failed(f"{newer} is newer than the players' DLL; python tools/vrdev.py package builds it")
    runner.offline(program)

    def guard():
        if stop.exists() or approval["end"] - time.time() <= runner.CLOSE_RESERVE:
            raise machine.Failed("close was requested, or the approved time is over")
        runner.allowed(settings, approval, interactive=True)

    (lab / "window.json").rename(active)  # the permission is used up, also by a failure
    seen = None
    try:
        guard()
        run = machine.new_run("game", source=again)
        with runner.prepared(settings, record, guard, run, approval if approval.get("open_only") else None, "player") as (profile, observe):
            env = {k: v for k, v in simulator.environment(runtime, run, profile).items() if not k.upper().startswith("DS2VR_")}
            log = Path(profile["LOCALAPPDATA"]) / "ds2vr/ds2vr.log"
            if prepare is not None:
                if again or smoother:
                    raise machine.Failed("new game needs an isolated first launch")
                count = prepare(run, profile, record)
                if not count:
                    raise machine.Failed("no archived slots in this copy")
                env["DS2VR_VERIFY_WALK"] = "1"
            if again:
                log.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(before, log.parent / "fit.json")
                if smoother:  # as the row of the panel leaves it
                    fit = json.loads(before.read_text(encoding="utf-8"))
                    saves.write_atomic(log.parent / "fit.json", json.dumps({**fit, "player_frames": 0}, indent=2))
            if checking:
                checking.prepare(run, log.parent, before_home, runner.private_saves(run, record))

            child, looked, started = None, 0.0, time.monotonic()

            def watch():
                nonlocal looked
                guard()
                observe()
                if (now := time.monotonic()) - started >= LIMIT:
                    raise machine.Failed(f"{LIMIT} s is the longest that this game stays open")
                if now - looked >= 1:
                    looked = now
                    alone(record, child)
                if checking and checking.measurement:
                    checking.pulse(now)

            runner.offline(program)
            watch()
            started = time.monotonic()
            child = subprocess.Popen([program, "-nolauncher"], cwd=program.parent, env=env)
            seen = Visit(child, run, log, watch, [judge] if judge.is_file() else None)
            seen.deadline = min(started + LIMIT, time.monotonic() + approval["end"] - time.time() - runner.CLOSE_RESERVE)
            closed = "not closed"
            try:
                runner.publish_child(active, approval, child, run, False, started)
                play(seen, bool(again), smoother)
            except Exception as why:  # a fault of this script too: the game is closed, the DLL goes and the audit is made
                seen.expect("the visit reached its end", False, f"{type(why).__name__}: {why}")
            finally:
                try:
                    runner.unpublish_child(active, approval, stop)
                finally:
                    closed = game_exit.close(child)
                    game_exit.report_exit(run / "exit.json", "player visit", closed, child)
                    runner.sweep(child.pid, record)
            seen.expect("the game closed by itself when asked", child.returncode == 0 and "terminated" not in closed, closed)
            if checking:
                try:
                    checking.finish(seen, closed)
                except Exception as problem:
                    seen.expect("the private check files are verifiable after exit", False, type(problem).__name__)
            if "steam_app" in record["game"]:
                runner.verify_steam(runner.private_log(profile, record))
        seen.expect("removed, and the game folder, the saves and the graphics options are as before", True)
        trim_caches(lab, run)
        return {"ok": all(row["ok"] for row in seen.checks), "run": run.name, "again": bool(again), "smoother": smoother, "checks": seen.checks,
                **({"check": check} if checking else {}),
                "dll_sha256": install.sha256(next(iter(built.values())))}
    finally:
        try:
            if seen is not None:
                saves.write_atomic(run / "player.json", json.dumps(seen.checks, indent=1))
                if checking:
                    checking.write_evidence(seen)
        finally:
            stop.unlink(missing_ok=True)
            active.unlink(missing_ok=True)
