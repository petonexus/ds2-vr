"""The owner of the game that serves the trials: python tools/vrdev.py game serve [--scene NAME].

On Marco's standing permission it prepares, installs and opens the game by itself, keeps it healthy and polite while it
runs, and closes it when nobody needs it or when it must stand aside. Other tools reach it through session.py.
"""
import contextlib
import ctypes
import json
import os
import re
import subprocess
import time
from pathlib import Path

import game
import install
import jobs
import machine
import ofxr
import runner
import saves
import simulator
from scenes import NoMap, steady

IDLE = 600  # seconds without session.used
LIMIT = 4 * 3600  # seconds from the start of the owner, whatever happens
HEALTHY = 600  # a game that ran this long before it failed starts the count of reopenings again
REOPENS = 3
TTL = 90  # seconds the screen lock stays ours without a renewal
LOOK = 1.0  # seconds between looks at Steam and the running programs
SCENE_TIME = 300  # seconds to reach free movement, and to switch scene
FREE_TIME = 60  # seconds to come back to free movement after a change of scene that failed
NUDGE_AFTER = 60  # seconds without use before the character is kept standing
NUDGE_EVERY = 45  # seconds between two pushes of the stick
GIVE_FOCUS_BACK = True  # False leaves the focus to the game; audit.json counts how often it was given back
HANDS = 2000  # ms: a mouse that moved this recently, with the game's window in front, means a person is using it
EXIT_UNKNOWN = "the game exited (cause unknown)"
WINDOW_TIMEOUT = "the game window disappeared and shutdown timed out"


def source_of(root):
    """The checkout and the commit this session's host and mod come from, so that a trial can report them."""
    def git(*args):
        return subprocess.run(["git", *args], cwd=root, capture_output=True, text=True, encoding="utf-8", timeout=20,
                              check=True).stdout.strip()
    try:
        dirty = git("status", "--porcelain", "--untracked-files=no")
        commit = git("rev-parse", "--short", "HEAD") + ("-dirty" if dirty else "")
    except (OSError, subprocess.SubprocessError):
        commit = "unknown"
    return {"commit": commit, "checkout": str(root)}


def trim(run):
    """After a close with nothing different, the private copy of the saves and the shader caches have done their work: a
    gigabyte for each opening. The mod's log and fault reports stay where they were."""
    kept = run / "profile/AppData/Local/ds2vr"
    for folder in (run / "profile", run / "profile/AppData", run / "profile/AppData/Local"):
        for path in folder.iterdir() if folder.is_dir() else ():
            if path != kept and path not in kept.parents:
                simulator.remove(path) if path.is_dir() else path.unlink(missing_ok=True)


def say(text):
    print(time.strftime("%H:%M:%S"), text, flush=True)


def write(path, text):
    """saves.write_atomic, again a few times when a reader happens to hold the file: the owner must not die of that."""
    for attempt in range(5):
        try:
            return saves.write_atomic(path, text)
        except PermissionError:
            if attempt == 4:
                raise
            time.sleep(0.05)


class Ended(runner.Closed):
    """End the session, or switch scenes. The hand flag keeps the cooldown for a possibly manual exit."""

    def __init__(self, why, scene=None, hand=False):
        super().__init__(why)
        self.scene, self.hand = scene, hand


class Screen:
    """The screen lock while the game is open. Marco's own hold is left alone, since his standing permission goes over it
    (the file is never touched then); the hold of anyone else ends the session."""

    def __init__(self, path):
        self.path, self.text = Path(path), None

    def tend(self):
        held = machine.lock_holder(self.path)
        if held and held[0] == "MARCO":
            return
        if held and held[0] != machine.OWNER:
            raise Ended(f"the screen was taken by {held[0]}")
        if held is None or held[1] - time.time() < TTL / 2:
            self.text = f"{machine.OWNER} {int(time.time()) + TTL}\n"
            write(self.path, self.text)

    def give(self):
        """Back to the others, unless somebody wrote there meanwhile."""
        try:
            if self.text and self.path.read_text(encoding="utf-8") == self.text:
                self.path.unlink()
        except OSError as problem:
            say(f"could not give the screen back: {problem}")


class Point(ctypes.Structure):
    _fields_ = [("x", ctypes.c_long), ("y", ctypes.c_long)]


class Box(ctypes.Structure):
    _fields_ = [(side, ctypes.c_long) for side in ("left", "top", "right", "bottom")]


class Windows:
    """The few window calls the focus needs, so that a test can stand in for them."""
    user = ctypes.windll.user32

    def __init__(self):
        self.mouse, self.moved = None, None

    def front(self):
        return self.user.GetForegroundWindow()

    def owner(self, hwnd):
        number = ctypes.c_ulong()
        self.user.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(number))
        return number.value

    def exists(self, hwnd):
        return bool(self.user.IsWindow(ctypes.c_void_p(hwnd)))

    def idle(self):
        """Milliseconds since the mouse was last seen to move, by whoever asks this all the time. Windows' own time of the
        last input says nothing here: with the game open it is always now, even when nobody is at the PC. Nor does a jump
        to the very middle of the window in front: the game puts the mouse there when it opens a menu. A hand goes on."""
        at, now = Point(), time.monotonic()
        if self.user.GetCursorPos(ctypes.byref(at)):
            if self.mouse not in (None, (at.x, at.y)) and not self.middle(at):
                self.moved = now
            self.mouse = (at.x, at.y)
        return 10**9 if self.moved is None else (now - self.moved) * 1000

    def middle(self, at):
        box = Box()
        if not self.user.GetWindowRect(ctypes.c_void_p(self.front()), ctypes.byref(box)):
            return False
        return abs(2 * at.x - box.left - box.right) <= 2 and abs(2 * at.y - box.top - box.bottom) <= 2

    def give(self, hwnd):
        # A process in the background may only take the focus while it shares the input of the window that has it.
        here = ctypes.windll.kernel32.GetCurrentThreadId()
        there = self.user.GetWindowThreadProcessId(ctypes.c_void_p(self.front()), None)
        self.user.AttachThreadInput(here, there, True)
        try:
            self.user.SetForegroundWindow(ctypes.c_void_p(hwnd))
        finally:
            self.user.AttachThreadInput(here, there, False)


class Focus:
    """The game opens without taking the focus. If it takes it anyway, the window that had it gets it back, once: after that
    the game is in front because the person put it there, and taking it away would be a fight."""

    def __init__(self, windows=None):
        self.windows, self.keep, self.given = windows or Windows(), 0, 0

    def note(self):
        self.keep = self.windows.front()

    def tend(self, pid):
        front = self.windows.front()
        if not front:
            return
        if self.windows.owner(front) != pid:
            self.keep = front  # wherever the person works now
        elif not self.given and self.keep and self.windows.exists(self.keep):
            say(f"the game took the focus; window {self.keep} gets it back")
            self.given += 1
            self.windows.give(self.keep)


class Adopted:
    """A game of ours that outlived its owner, known by number and creation time so a reused number is never touched."""

    def __init__(self, pid, created):
        self.pid, self.created = pid, created

    def poll(self):
        return None if machine.alive(self.pid, self.created) else 0

    def wait(self, timeout):
        end = time.monotonic() + timeout
        while self.poll() is None:
            if time.monotonic() >= end:
                raise subprocess.TimeoutExpired("the game", timeout)
            time.sleep(0.1)

    def terminate(self):
        machine.stop_process(self.pid, self.created)


class Watch:
    """Everything outside the game that can end the session. Called many times a second, so only the cheap looks run each
    time; Steam and the list of programs are read once a second."""

    def __init__(self, owner):
        self.owner, self.child, self.last = owner, None, 0.0

    def __call__(self):
        owner, lab = self.owner, self.owner.lab
        if (lab / "close").exists():
            raise Ended("close was requested")
        try:
            runner.allowed(owner.settings, owner.marker, serve=True)
        except machine.Failed as why:
            raise Ended(str(why)) from None
        owner.screen.tend()
        if time.monotonic() - owner.started >= LIMIT:
            raise Ended("four hours is the longest a session stays open")
        if time.time() - owner.last_use() >= IDLE:
            raise Ended(f"nobody used the session for {IDLE} seconds")
        if GIVE_FOCUS_BACK and self.child and not owner.ready:
            owner.focus.tend(self.child.pid)
        if time.monotonic() - self.last >= LOOK:
            self.last = time.monotonic()
            self.look()

    def look(self):
        """Marco may start a game of his own. Steam says which, and a DS2.exe that is not our child would be his."""
        game_record = self.owner.record["game"]
        mine = self.child.pid if self.child else None
        others = {pid for pid in machine.pids(game_record["processes"]) if pid != mine and not self.stand_in(pid)}
        if others and others.intersection(machine.pids(game_record["processes"])):  # one that is gone is not a game
            raise Ended("a DS2.exe that is not ours is running")
        app = machine.steam_app()
        # Our own app can still show for a few seconds after our own game closed: free() waits for that.
        if app not in (0, game_record["steam_app"]):
            raise Ended(f"Steam is running another game (app {app})")

    def stand_in(self, pid):
        """The loader's tests run a program with the game's name from a build folder in the lab. A file that Windows does
        not tell may be Marco's game."""
        path = machine.program(pid)
        return path is not None and path.resolve().is_relative_to(self.owner.lab.resolve())


class Owner:
    def __init__(self, settings, scene):
        self.settings, self.scene = settings, scene
        self.lab = Path(settings["lab_dir"])
        self.record = machine.game_record()
        self.program = Path(settings["game_dir"]) / self.record["game"]["exe"]
        self.started, self.began = time.monotonic(), time.time()
        self.screen, self.focus, self.guard = Screen(settings["screen_lock"]), Focus(), Watch(self)
        self.marker, self.run, self.ready, self.opened = None, None, 0.0, False
        self.nudged, self.source = 0.0, {}
        self.lost, self.again = False, False  # the last change of scene failed; the game opened again since one worked
        self.busy, self.hand = False, None

    # --- what the others can read ---------------------------------------------------------------------------------

    def write_marker(self):
        write(self.lab / "active.json", json.dumps(self.marker))

    def publish(self, state, why="", child=None, **more):
        write(self.lab / "session.json", json.dumps({
            "state": state, "pid": child["pid"] if child else 0, "created": child["created"] if child else 0,
            "run": str(self.run or ""), "scene": self.scene or "", "why": why, "owner": self.marker["owner"],
            **self.source, **more}))

    def request(self):
        """scene.json: {"scene", "asked"}, the scene somebody wants and the mark of that request. {} when there is none."""
        try:
            found = json.loads((self.lab / "scene.json").read_text(encoding="utf-8"))
            return found if isinstance(found, dict) else {}
        except (OSError, ValueError):
            return {}

    def requested(self):
        return self.request().get("scene")

    def last_use(self):
        try:
            return (self.lab / "session.used").stat().st_mtime
        except OSError:
            return self.began

    # --- one life ---------------------------------------------------------------------------------------------------

    def claim(self):
        """Mark this process as the owner. The marker of an owner that died is settled first; a living one wins."""
        approval = runner.allowed(self.settings, serve=True)
        self.source = source_of(machine.ROOT)
        pid = os.getpid()
        self.marker = {**approval, "owner": {"pid": pid, "created": machine.process_created(pid)}}
        active = self.lab / "active.json"
        for attempt in range(2):
            try:
                with active.open("x", encoding="utf-8") as out:
                    out.write(json.dumps(self.marker))
                break
            except FileExistsError:
                if attempt:
                    raise machine.Failed("a session is already marked active") from None
                recover(self.settings, self.record, active)
        for name in ("close", "scene.json"):  # asked of an owner that is gone
            (self.lab / name).unlink(missing_ok=True)
        (self.lab / "session.used").touch()  # opening counts as use

    def run_forever(self):
        self.claim()
        failure = closed = None
        try:
            answer = self.keep_open()
            closed = answer["closed"]
            if not self.opened:
                failure = closed  # nobody was waiting for a game that never got ready, so say why
            return answer
        except BaseException as error:
            failure = str(error) or type(error).__name__
            raise
        finally:
            self.finish(failure, closed)

    def finish(self, failure, closed):
        """Give everything back. A failure to open stays readable in session.json for whoever was waiting."""
        self.screen.give()
        for name in ("close", "scene.json", "session.json"):
            (self.lab / name).unlink(missing_ok=True)
        if failure or self.hand:
            self.publish("closing", failure or closed, hand=self.hand)
        (self.lab / "active.json").unlink(missing_ok=True)
        say("owner done" + (f": {failure}" if failure else ""))

    def keep_open(self):
        """Open, and open again after a crash or a stall, three times in a row at most."""
        failures = 0
        while True:
            try:
                end = self.opening()
            except (game.NoGame, jobs.Stalled) as error:
                if self.ready and time.monotonic() - self.ready >= HEALTHY:
                    failures = 0
                if failures >= REOPENS:
                    raise machine.Failed(f"the game failed again after {REOPENS} reopenings: {error}") from error
                failures += 1
                kept = self.run / "profile/AppData/Local/ds2vr" if self.run else "the run folder"
                say(f"reopening ({failures} of {REOPENS}) after: {error}; the fault reports stay in {kept}")
                continue
            say(f"closed: {end}")
            self.hand = time.time() if end.hand else None
            failures = 0  # an end returned by the owner is outside the failure/reopen path
            if end.scene:
                self.scene = end.scene
                continue
            return {"ok": True, "closed": str(end)}

    # --- one opening ----------------------------------------------------------------------------------------------

    def free(self):
        """Steam and the list of programs agree that no game runs. After our own game ends that takes a few seconds."""
        end = time.monotonic() + 30
        while True:
            self.guard()
            if not machine.steam_app() and not machine.pids(self.record["game"]["processes"]):
                return
            if time.monotonic() >= end:
                raise machine.Failed("Steam still says a game is running")
            time.sleep(0.5)

    def offline(self, env=None):
        """By default require the outbound block. A timed simulator grant can choose the game's own offline start."""
        if self.marker.get("game_offline") is not True:
            return runner.offline(self.program)
        if not self.scene or not self.marker.get("standing") or self.marker.get("until", 0) <= time.time():
            raise machine.Failed("the game's offline option requires a named scene and a timed simulator grant")
        if env is not None:
            home = self.run / "profile"
            if env.get("USERPROFILE") != str(home):
                raise machine.Failed("expected the private profile for offline play")
            runner.play_home.verify_offline(home / "Documents" / Path(self.record["game"]["save_dir"]).name)
            say("verified offline start in the private profile (AutoLogin off, no network isolation)")

    def opening(self):
        """Prepare, install, open, serve, close, take the mod out and compare. Returns why it ended."""
        self.guard.child, self.ready, self.focus.given, self.busy = None, 0.0, 0, False
        self.offline()
        self.free()
        self.run = machine.new_run("game")
        self.marker.update(run=self.run.name)
        self.marker.pop("child", None)
        self.write_marker()
        self.publish("opening")
        try:
            with runner.prepared(self.settings, self.record, self.guard, self.run, dict(self.marker)) as (profile, observe):
                end = self.play(profile, observe)
            with contextlib.suppress(OSError):  # only now: the comparison has passed
                trim(self.run)
            return end
        except Ended as end:
            return end
        finally:
            self.count_focus()

    def count_focus(self):
        """How often the focus was given back goes into the audit of this opening, which settle has already written."""
        try:
            audit = json.loads((self.run / "audit.json").read_text(encoding="utf-8"))
            audit["focus_given_back"] = self.focus.given if GIVE_FOCUS_BACK else "off"
            write(self.run / "audit.json", json.dumps(audit, indent=2, sort_keys=True))
        except (OSError, ValueError):
            pass

    def launch(self, env):
        # Shown, but never activated: the window the person works in keeps the focus.
        info = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=4)  # SW_SHOWNOACTIVATE
        self.focus.note()
        return subprocess.Popen([self.program, "-nolauncher"], cwd=self.program.parent, env=env, startupinfo=info)

    def play(self, profile, observe):
        settings, record = self.settings, self.record
        env = simulator.environment(simulator.home(self.lab), self.run, profile)
        env |= ofxr.bench_environment(self.run)
        env["DS2VR_MOD"] = str(machine.build_dir(machine.ROOT, settings) / "dev/mod/ds2vr_mod.dll")
        env[runner.QUIET] = "1"
        app_log = runner.private_log(profile, record) if "steam_app" in record["game"] else None

        def supervise():
            self.guard()
            observe()

        supervise()
        version = machine.identify_exe(self.program, record)
        if not version:
            raise machine.Failed("the executable changed after installation")
        runner.render_trial(env, record, version, True, native=True)  # the served game always has two views, at native size
        supervise()
        if "steam_app" in record["game"]:
            hint = self.program.parent / install.STEAM_HINT
            if install.digest_of(hint) != install.sha256(self.run / install.STEAM_HINT):
                raise machine.Failed("Steam development file changed before launch")
        self.free()
        supervise()
        self.offline(env)
        self.guard()  # The last save scan can outlast the permission checked before it.
        child, end = self.launch(env), None
        exit_path = "failure"
        self.guard.child = child
        try:
            info = self.publish_child(child)
            exit_path = runner.monitor(child, supervise, observe=lambda status: self.observe(child, info, status))
            end = Ended(WINDOW_TIMEOUT if exit_path == "window timeout" else EXIT_UNKNOWN, hand=True)
        except Ended as ended:
            end = ended
            exit_path = "controller stop"
        finally:
            try:
                self.publish("closing", str(end or "the game exited"))
            finally:
                base = {k: v for k, v in self.marker.items() if k != "child"}
                runner.finish_child(child, self.lab / "active.json", base, self.run / "stopping", True, app_log, None,
                                    exit_path=exit_path, exit_record=self.run / "exit.json")
                runner.sweep(child.pid, record)
        if app_log is not None:
            runner.verify_steam(app_log)
        return end

    def publish_child(self, child):
        """Bind the trial tools' evidence to this very process, not to a number that may be reused."""
        created = machine.process_created(child.pid)
        if created is None:
            raise machine.Failed("cannot identify the session process")
        until = self.started + LIMIT
        if "until" in self.marker:
            # The grant uses wall time. The child deadline is on the monotonic clock.
            until = min(until, time.monotonic() + (self.marker["until"] - time.time()))
        info = dict(pid=child.pid, created=created, first=False, run=self.run.name,
                    until=until - runner.CLOSE_RESERVE)
        self.marker["child"] = info
        self.write_marker()
        return info

    def asker(self, child, seconds=jobs.STALL):
        def ask(*words):
            return jobs.wait(lambda: game.ask(list(words), child.pid), self.guard, time.monotonic() + seconds, child)
        return ask

    def observe(self, child, info, status):
        """Sees every answer of the running game. True when it spent a long time on something of its own, which is no stall."""
        if not (status["running"] and status["frames"] > 0):
            return False
        ask, request, why = self.asker(child), self.request(), None
        wanted = request.get("scene")
        if not self.ready:  # the mod runs frames: the title screen is not ready, free movement in the scene is
            import scenes  # another piece of the bench
            scenes.enter(ask, say, time.monotonic() + SCENE_TIME)
            if self.scene:
                why = self.go(self.scene, ask)
        elif self.taken(child):  # the person's own play comes first: nothing is asked of the game meanwhile
            if not self.busy:
                self.busy = True
                say("someone is using the game's window")
                self.publish("busy", "someone is using the game's window", child=info)
            return False
        elif self.busy:
            self.busy = False
            self.publish("ready", child=info)
            return False
        elif wanted is not None and wanted != (self.scene or ""):  # "" is a trial saying the game is in no scene it knows
            self.scene = wanted or None
            if wanted:
                self.publish("opening", child=info)
                why = self.go(wanted, ask)
            else:
                self.lost = True  # the way back at the end of a trial failed
        else:
            return self.nudge(ask)
        self.ready, self.opened = time.monotonic(), True
        if why:
            refused, self.scene = {"scene": self.scene, "asked": request.get("asked")}, None
            if self.request() == request:  # answered. What somebody asked meanwhile stays asked
                write(self.lab / "scene.json", json.dumps({"scene": ""}))
            self.publish("ready", why, child=info, refused=refused)
        else:
            self.publish("ready", child=info)
        say(f"ready: process {child.pid}, scene {self.scene or 'none'}")
        return True

    def taken(self, child):
        """The game's own window is in front and a person is moving the mouse. Not asked while it opens: the
        window is in front at the start, and nobody has touched it."""
        windows = self.focus.windows
        front, quiet = windows.front(), windows.idle()  # asked every time, or a move would be noticed late
        return bool(front) and windows.owner(front) == child.pid and quiet < HANDS

    def go(self, name, ask):
        """Take the game to a scene. None, or why it is not there: a change that failed ends the wait of the one who asked and
        not the game, which stays open in no scene for the next in line. When the change before it failed as well, or the game
        does not come back to free movement, it opens again in that scene, once until a change works."""
        import scenes
        try:
            scenes.travel(scenes.load(self.lab, name), runner.private_saves(self.run, self.record), ask, say,
                          time.monotonic() + SCENE_TIME, starts=1 if self.lost else None)
        except machine.Failed as why:
            room = f"; the room says {self.room(ask)}" if name == "private-room" else ""
            if self.lost and not self.again or not self.freed(ask, why):
                if self.again:
                    raise
                self.lost, self.again = False, True
                raise Ended(f"the game could not switch to scene {name} ({why}{room}); it opens again", name) from None
            say(f"scene {name} was not reached ({why}{room}); the game stays open for the next in line")
            self.lost = True
            return f"{why}{room}"
        self.lost = self.again = False
        return None

    @staticmethod
    def room(ask):
        """What the mod reads of the player's room, for the reason of a failure."""
        try:
            return ask("vr", "status").get("room")
        except (machine.Failed, OSError, ValueError) as silent:
            return f"nothing ({silent})"

    def freed(self, ask, why):
        """Whether the game is in free movement again after a change of scene that failed."""
        import scenes
        try:
            for owns in ("vr", "viewpoint"):  # whoever left them on, they own the controller
                ask(owns, "off")
            scenes.leave(ask, say, time.monotonic() + FREE_TIME, system_only=isinstance(why, NoMap))
        except machine.Failed as stuck:
            say(f"the game did not come back to free movement: {stuck}")
            return False
        return True

    def nudge(self, ask):
        """A character left alone sits down to rest, and the next trial would find it sitting. While nobody uses the
        session, a small push of the stick keeps it up. Never a reason to fail the session."""
        now = time.monotonic()
        if time.time() - self.last_use() < NUDGE_AFTER or now - self.nudged < NUDGE_EVERY:
            return False
        self.nudged = now
        try:
            if ask("pad", "hold", "4000").get("ok"):
                connected = ask("pad", "status").get("connected")
                while not connected and time.monotonic() < now + 3:
                    time.sleep(0.2)
                    connected = ask("pad", "status").get("connected")
                if connected:
                    # The menu can change while the controller connects. An unreadable stack is not a free world.
                    view, menu = ask("viewpoint", "status"), ask("menu")
                    if view.get("ok") and view.get("menu_clear") is True and menu.get("ok") and steady(menu) == ():
                        ask("pad", "rx=12000", "120")
        except (game.NoGame, jobs.Stalled):
            pass
        return True


SETTLING = 60  # seconds that a new owner waits for one whose game is gone


def recover(settings, record, active):
    """An owner that died leaves its marker behind. Before anything else opens, close the game it left, take the mod out and
    compare, as a normal close does. Refuses when that fails."""
    try:
        stale = json.loads(active.read_text(encoding="utf-8"))
        pid, created = stale["owner"]["pid"], stale["owner"]["created"]
    except (OSError, ValueError, KeyError, TypeError):
        raise machine.Failed("a session is already marked active, and it is not the owner's") from None
    child, end = stale.get("child"), time.monotonic() + SETTLING
    over = isinstance(child, dict) and not machine.alive(child.get("pid"), child.get("created"))
    while over and machine.alive(pid, created) and time.monotonic() < end:  # its game is gone: it compares and keeps the shaders
        if not active.exists():
            return
        time.sleep(0.25)
    if machine.alive(pid, created) and active.exists():
        raise machine.Failed(f"the owner is already running (process {pid})")
    if not active.exists():
        return
    say(f"the owner (process {pid}) died; settling what it left")
    lab = Path(settings["lab_dir"])
    if isinstance(child, dict) and machine.alive(child.get("pid"), child.get("created")):
        runner.close(Adopted(child["pid"], child["created"]), runner.GRACE)
    if isinstance(child, dict):
        runner.sweep(child.get("pid"), record)
    run = lab / "evidence/game" / str(stale.get("run", ""))
    try:
        if not re.fullmatch(r"\d{8}-\d{6}", run.name):
            raise ValueError("no run")
        saved = json.loads((run / "before.json").read_text(encoding="utf-8"))
        before = (set(saved["dirs"]), saved["sha256"])
        backup = json.loads((run / "backup.json").read_text(encoding="utf-8"))["backup"]
        manifest = saves.load(lab / "saves", backup)
        graphics = json.loads((run / "graphics.json").read_text(encoding="utf-8"))
    except (OSError, ValueError, KeyError, TypeError, saves.Failed):
        before = None  # it died before the game was changed or the saves copied: nothing to compare with
    try:
        if before is None:
            if install.command("remove", machine):
                raise machine.Failed("removal failed, inspect install status")
        else:
            runner.settle(settings, record, run, backup, manifest, before, graphics)
    finally:
        active.unlink(missing_ok=True)


def serve(settings, scene=None):
    return Owner(settings, scene).run_forever()
