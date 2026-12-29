"""Serve the stand-in end to end, as the owner does for the trial tools: a synthetic game folder and synthetic saves, Marco's
standing permission, the real owner and session code, the real host and mod in a hidden stand-in process. Only Steam and the
firewall, the scenes and the person's desktop are faked. It opens, becomes ready, is used, is killed and opens again, closes
when idle, steps back while a person uses the game's window, ends within seconds when the person closes the game while a
status request hangs and then stays closed, closes when another Steam game appears, enters a scene and changes it, and every
time leaves the game folder and the saves exactly as they were."""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import threading
import time
import types
from contextlib import ExitStack
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import camera_evidence
import game
import machine
import owner
import runner
import session


def until(condition, seconds, why):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        found = condition()
        if found:
            return found
        time.sleep(0.1)
    raise AssertionError(f"not within {seconds} s: {why}")


class Owner(threading.Thread):
    """The detached owner of a real session, run in this process so that the stand-ins can be faked around it."""

    def __init__(self, settings, scene):
        super().__init__(daemon=True)
        self.settings, self.scene, self.answer, self.problem = settings, scene, None, None

    def run(self):
        try:
            self.answer = owner.serve(self.settings, self.scene)
        except BaseException as problem:  # the test reads it
            self.problem = problem

    def poll(self):
        return None if self.is_alive() else (1 if self.problem else 0)


def run():
    if not __debug__:
        raise RuntimeError("the owner test requires Python assertions")
    source, dll = map(Path, sys.argv[1:])
    root = Path(os.environ["XRSIM_DIR"])
    folder, lab, saves, lock = root / "program", root / "lab", root / "personal", root / "screen"
    settings = {"lab_dir": str(lab), "game_dir": str(folder), "screen_lock": str(lock)}
    for path in (folder, lab, saves):
        path.mkdir(parents=True)
    exe = folder / "fake_game.exe"
    shutil.copyfile(source, exe)
    shutil.copyfile(source.parent / "steam_api64.dll", folder / "steam_api64.dll")
    base = machine.build_dir(machine.ROOT, settings) / "dev"
    for dest, origin in (("loader/version.dll", source.parent / "version.dll"), ("mod/ds2vr_mod.dll", dll)):
        (base / dest).parent.mkdir(parents=True)
        shutil.copyfile(origin, base / dest)
    # Other tests run stand-ins with this name at the same time, so none is looked for by name here: machine.pids is faked.
    record = {"game": {"exe": exe.name, "processes": [], "save_dir": str(saves), "steam_app": 321,
                       "install_folder": "synthetic-owner-test"}, "mod": {"loader": "version.dll"},
              "build": [{"size": exe.stat().st_size, "version": "0.0.0-test",
                         "sha256": hashlib.sha256(exe.read_bytes()).hexdigest()}]}
    (saves / "sample").write_text("before")
    (saves / "personal.log").write_text("[Steam] Restarting.")
    expected = runner.snapshot(folder), runner.snapshot(saves)
    runtime = Path(os.environ["XR_RUNTIME_JSON"]).parent
    world = types.SimpleNamespace(app=0, strangers=[])  # what Steam says is running, and other DS2.exe processes
    owners, calls = [], []

    def newest():
        return max(lab.glob("evidence/game/*"), key=lambda path: path.name)

    def check(program):  # the firewall block is verified; the private launcher log stands in for Steam's startup
        assert program == exe
        if (lab / "install.json").exists():
            assert (folder / "steam_appid.txt").read_bytes() == b"321"
            log = newest() / "profile/Documents/personal/personal.log"
            assert not log.exists()
            log.write_text("[Steam] Successfully initialized.")

    def ours():
        try:
            return [json.loads((lab / "active.json").read_text(encoding="utf-8"))["child"]["pid"]]
        except (OSError, ValueError, KeyError):
            return []

    def start(_settings, scene):  # the real session code starts "a detached process": here, a thread
        owners.append(Owner(settings, scene))
        owners[-1].start()
        return owners[-1]

    scenes, stuck, asked = types.ModuleType("scenes"), ["stuck", "stuck"], []
    person, hang, release = types.SimpleNamespace(front=0, owners={}, quiet=10**6), threading.Event(), threading.Event()
    release_hung = release.set

    class Desktop:  # what the owner can see of the person: which window is in front, whose, and when they last typed
        def front(self):
            return person.front

        def owner(self, hwnd):
            return person.owners.get(hwnd, 0)

        def exists(self, hwnd):
            return True

        def give(self, hwnd):
            pass

        def idle(self):
            return person.quiet

    def switch(scene, copy, ask, say, deadline, starts=None):  # the scene named "stuck" cannot be switched to the first two times
        calls.append(("switch", scene.name))
        if scene.name in stuck:
            stuck.remove(scene.name)
            raise machine.Failed("first person is on")

    scenes.load = lambda where, name: types.SimpleNamespace(name=name)
    scenes.enter = lambda ask, say, deadline: calls.append(("enter", ask("status")["running"]))
    scenes.travel = switch
    scenes.leave = lambda ask, say, deadline, *, system_only=False: calls.append(("leave", ask("status")["running"]))
    talk = game.ask

    def spy(words, *rest, **options):  # what the owner says to the game; a status request can be made to hang
        asked.append(list(words))
        if hang.is_set() and list(words) == ["status"]:
            release.wait(60)
        return talk(words, *rest, **options)

    def nothing_left(opened, said=False):  # `said`: the owner left what it says about why it ended
        for name in ("active.json", "close", "scene.json", "install.json") + (() if said else ("session.json",)):
            assert not (lab / name).exists(), name
        assert not (folder / "version.dll").exists() and not (folder / "steam_appid.txt").exists()
        assert (runner.snapshot(folder), runner.snapshot(saves)) == expected
        assert session.current(settings) is None and not set(opened) & set(game.running()), "a game is still open"

    with ExitStack() as stack:
        for target, name, value in ((machine, "local_settings", lambda *_: settings), (machine, "game_record", lambda *_: record),
                                    (runner.simulator, "home", lambda *_: runtime), (runner, "offline", check),
                                    (runner.play_home, "steam", lambda *_: 1), (machine, "steam_app", lambda: world.app),
                                    (machine, "pids", lambda names: ours() + world.strangers), (session, "start", start),
                                    (game, "ask", spy), (owner, "Windows", Desktop)):
            stack.enter_context(patch.object(target, name, value))
        stack.enter_context(patch.dict(sys.modules, scenes=scenes))
        runner.command("standing", "Marco: any time, offline, on copies, while I am not playing on Steam")

        # 1. Open on a free screen: the owner holds it as DS2VR while the game is open. Ready, evidence-ready and quiet.
        first = session.ensure(settings, wait=100)
        assert first.pid in game.running() and session.current(settings) == first and first.scene == ""
        assert machine.lock_holder(lock)[0] == "DS2VR" and (lab / "install.json").exists()
        active = json.loads((lab / "active.json").read_text(encoding="utf-8"))
        assert active["standing"] is True and active["child"]["pid"] == first.pid and active["child"]["first"] is False
        assert active["child"]["created"] == first.created and active["owner"]["pid"] == os.getpid(), active
        run_folder, child = camera_evidence.owner(settings, first.pid)  # what the trial tools ask
        assert run_folder == first.run and child["pid"] == first.pid
        log = (first.run / "profile/AppData/Local/ds2vr/ds2vr.log").read_text(encoding="utf-8")
        assert "quiet:" in log, log
        status = game.ask(["status"], first.pid)
        assert status["running"] and status["frames"] > 0, status
        assert session.ensure(settings, wait=5) == first  # asking again opens nothing new
        assert len(owners) == 1
        assert calls == [("enter", True)], calls  # ready means free movement, scene or no scene
        assert (first.commit, first.checkout) == (owner.source_of(machine.ROOT)["commit"], str(machine.ROOT)) and first.commit

        # 2. The game is killed: the owner keeps the run, cleans up, compares, and opens it again.
        subprocess.run(["taskkill", "/F", "/PID", str(first.pid)], check=True, capture_output=True)
        second = until(lambda: (now := session.current(settings)) and now.pid != first.pid and now, 100, "no reopening")
        audit = json.loads((first.run / "audit.json").read_text(encoding="utf-8"))
        assert audit["installation"] == "same" and audit["saves"] == "same" and audit["graphics"] == "same", audit
        assert audit["focus_given_back"] == 0, audit  # the hidden stand-in never takes the focus
        assert (first.run / "profile").is_dir() and second.run != first.run and owners[0].is_alive()

        # 3. Left alone, the character is pushed to keep it standing; use keeps the session open; with no use it closes.
        owner.NUDGE_AFTER, owner.NUDGE_EVERY = 1, 2
        asked.clear()
        until(lambda: ["pad", "hold", "4000"] in asked, 15, "no push of the stick")
        owner.NUDGE_AFTER, owner.NUDGE_EVERY = 60, 45
        owner.IDLE = 4
        for _ in range(6):
            session.used(settings)
            time.sleep(1)
        assert session.current(settings) == second and owners[0].is_alive()
        owners[0].join(60)
        assert owners[0].answer and "nobody used the session" in owners[0].answer["closed"], (owners[0].answer, owners[0].problem)
        owner.IDLE = 600
        assert not lock.exists() and (second.run / "audit.json").is_file()
        nothing_left([first.pid, second.pid])

        # 4. Marco's reservation stands, and so does the file. A person at the game's window: the trials step back. The
        # person closes the game while a status request hangs: the owner is done within seconds, the mod is out, and nobody
        # opens it again for five minutes.
        lock.write_text("MARCO 9999999999\r\n")
        reservation = (lock.read_bytes(), lock.stat().st_mtime_ns)
        third = session.ensure(settings, wait=100)
        person.front, person.owners, person.quiet = 77, {77: third.pid}, 300
        until(lambda: (session.read(settings) or {}).get("state") == "busy", 10, "the owner did not step back")
        try:
            session.ensure(settings, wait=5)
            raise AssertionError("ensure went on while a person used the game's window")
        except machine.Failed as problem:
            assert "someone is using the game's window" in str(problem), problem
        assert session.current(settings) is None
        person.quiet = 10**6  # the hands are off, though the window is still in front
        until(lambda: session.current(settings) == third, 10, "the owner did not come back")
        person.front = 0
        hang.set()
        time.sleep(1.2)  # the next status request is the one that hangs
        closed = time.monotonic()
        runner.close(owner.Adopted(third.pid, third.created), 10)  # a close from the game's own menu: WM_CLOSE, exit code 0
        owners[1].join(20)
        release_hung()
        hang.clear()
        assert not owners[1].is_alive() and time.monotonic() - closed < 10, "waited for the stall"
        assert owners[1].answer == {"ok": True, "closed": owner.EXIT_UNKNOWN}, (owners[1].answer, owners[1].problem)
        said = json.loads((lab / "session.json").read_text(encoding="utf-8"))
        assert (said["state"], said["why"]) == ("closing", owner.EXIT_UNKNOWN) and 0 <= time.time() - said["hand"] < 30, said
        assert (lock.read_bytes(), lock.stat().st_mtime_ns) == reservation
        nothing_left([third.pid], said=True)
        gone = subprocess.Popen([sys.executable, "-c", "pass"])  # an owner thread shares this process; a real owner is one
        gone_created = machine.process_created(gone.pid)
        gone.wait()
        (lab / "session.json").write_text(json.dumps(dict(said, owner={"pid": gone.pid, "created": gone_created})))
        assert len(owners) == 2 and not session.current(settings)
        try:
            session.ensure(settings, wait=5)
            raise AssertionError("the game was opened again at once")
        except machine.Failed as problem:
            assert owner.EXIT_UNKNOWN in str(problem) and "closed by hand" not in str(problem), problem
        assert len(owners) == 2
        session.HAND_WAIT = 0  # five minutes later
        # Steam knows our own game, which is fine; another game is not.
        release.clear()
        fourth = session.ensure(settings, wait=100)
        session.HAND_WAIT = 300
        world.app = 321
        time.sleep(3)
        assert session.current(settings) == fourth
        world.app = 777
        started = time.monotonic()
        owners[2].join(35)
        assert not owners[2].is_alive() and time.monotonic() - started < 30
        assert "another game (app 777)" in owners[2].answer["closed"], (owners[2].answer, owners[2].problem)
        assert (lock.read_bytes(), lock.stat().st_mtime_ns) == reservation
        world.app = 0
        lock.unlink()
        nothing_left([fourth.pid])

        # 5. A scene, then another, in the same game; and one that is not reached: whoever asked is told so, and the game
        # stays open. When the next change fails too, the game closes and opens again once with it.
        calls.clear()
        scene_a = session.ensure(settings, "interior", wait=100)
        assert scene_a.scene == "interior" and calls == [("enter", True), ("switch", "interior")], calls
        scene_b = session.ensure(settings, "hands", wait=60)
        assert (scene_b.scene, scene_b.pid) == ("hands", scene_a.pid) and calls[2:] == [("switch", "hands")], calls
        try:
            session.ensure(settings, "stuck", wait=60)
            raise AssertionError("ensure went on without its scene")
        except machine.Failed as problem:
            assert "stuck was not reached: first person is on" in str(problem), problem
        assert (session.current(settings).pid, session.current(settings).scene) == (scene_b.pid, "")
        scene_c = session.ensure(settings, "stuck", wait=120)
        assert scene_c.scene == "stuck" and scene_c.pid != scene_b.pid, scene_c
        assert calls[3:] == [("switch", "stuck"), ("leave", True), ("switch", "stuck"), ("enter", True),
                             ("switch", "stuck")], calls
        assert len(owners) == 4
        # 6. A DS2.exe that is not ours is Marco's own game: the session ends, and says so.
        world.strangers = [os.getpid()]
        owners[3].join(35)
        assert "not ours" in owners[3].answer["closed"], (owners[3].answer, owners[3].problem)
        world.strangers = []
        nothing_left([scene_a.pid, scene_c.pid])
        assert len(list((lab / "evidence/game").iterdir())) == 6  # two, one, one and two openings
        print("served the stand-in:", [o.answer["closed"] for o in owners])
    release_hung()


if __name__ == "__main__":
    run()
