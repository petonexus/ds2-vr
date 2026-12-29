"""The way to the served game. The owner is faked by a thread that writes session.json, in a temporary lab."""
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import types
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import runner
import session


class Sessions(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.lab = Path(temp.name).resolve() / "lab"
        self.lab.mkdir()
        self.settings = {"lab_dir": str(self.lab), "screen_lock": str(self.lab / "screen")}
        runner.standing(self.lab, "Marco's words")
        self.me = {"pid": os.getpid(), "created": machine.process_created(os.getpid())}
        self.started = []
        scenes = types.ModuleType("scenes")  # another piece of the bench: it knows the names

        def load(where, name):
            if name == "nope":
                raise machine.Failed("there is no scene nope")
            return SimpleNamespace(name=name)

        scenes.load = load
        patcher = patch.dict(sys.modules, scenes=scenes)
        patcher.start()
        self.addCleanup(patcher.stop)

    def write(self, state="ready", scene="", owner=None, **more):
        text = {"state": state, "pid": self.me["pid"], "created": self.me["created"], "run": "somewhere", "scene": scene,
                "why": "", "owner": self.me if owner is None else owner, **more}
        (self.lab / "session.json").write_text(json.dumps(text))

    def dead(self):
        child = subprocess.Popen([sys.executable, "-c", "pass"])
        created = machine.process_created(child.pid) or 1
        child.wait()
        return {"pid": child.pid, "created": created}

    def fake_start(self, after=0.3, scene="", **more):
        """An owner that takes `after` seconds to get ready."""
        def start(settings, wanted):
            self.started.append(wanted)
            threading.Timer(after, lambda: self.write(scene=wanted or scene, **more)).start()
            return SimpleNamespace(poll=lambda: None)
        return patch.object(session, "start", start)

    def test_nothing_opens_without_the_standing_permission_or_over_a_game_opened_by_hand(self):
        with patch.object(session, "start") as start:
            (self.lab / "active.json").write_text(json.dumps({"words": "by hand", "child": {"pid": 1}}))
            with self.assertRaisesRegex(machine.Failed, "opened by hand"):
                session.ensure(self.settings, wait=1)
            (self.lab / "active.json").write_text("{")
            with self.assertRaisesRegex(machine.Failed, "opened by hand"):
                session.ensure(self.settings, wait=1)
            (self.lab / "active.json").unlink()
            runner.standing(self.lab, "off")
            with self.assertRaisesRegex(machine.Failed, "no standing permission"):
                session.ensure(self.settings, wait=1)
            runner.standing(self.lab, "back")
            (self.lab / "screen").write_text("SOMEONE 9999999999")
            with self.assertRaisesRegex(machine.Failed, "SOMEONE"):
                session.ensure(self.settings, wait=1)
        start.assert_not_called()

    def test_an_open_session_is_returned_as_it_is_and_counts_as_used(self):
        self.write(scene="interior")
        (self.lab / "session.used").touch()
        old = time.time() - 500
        os.utime(self.lab / "session.used", (old, old))
        with patch.object(session, "start") as start:
            found = session.ensure(self.settings)
            self.assertEqual(session.ensure(self.settings, "interior"), found)
        self.assertEqual((found.pid, found.created, found.run, found.scene),
                         (self.me["pid"], self.me["created"], Path("somewhere"), "interior"))
        self.assertGreater((self.lab / "session.used").stat().st_mtime, old + 400)
        start.assert_not_called()
        self.assertFalse((self.lab / "scene.json").exists())

    def test_current_is_only_a_game_that_is_ready_with_a_living_owner_and_a_living_process(self):
        self.assertIsNone(session.current(self.settings))
        self.write(state="opening")
        self.assertIsNone(session.current(self.settings))
        self.write(owner=self.dead())
        self.assertIsNone(session.current(self.settings))
        self.write(pid=self.dead()["pid"])  # the game ended, the owner has not noticed yet
        self.assertIsNone(session.current(self.settings))
        (self.lab / "session.json").write_text("{")
        self.assertIsNone(session.current(self.settings))
        self.write()
        self.assertEqual(session.current(self.settings).pid, os.getpid())

    def test_a_scene_failure_cannot_reopen_the_game_in_the_same_request(self):
        self.write(scene="interior")
        gone = self.dead()

        def refused(_):
            self.assertTrue((self.lab / "scene.json").exists())
            self.write(state="closed", owner=gone, why="System without the map")

        with (patch.object(session.time, "sleep", side_effect=refused),
              patch.object(session, "start", side_effect=AssertionError("reopened an interrupted scene request")) as start):
            with self.assertRaisesRegex(machine.Failed, "System without the map"):
                session.ensure(self.settings, "hands", wait=2)
            start.assert_not_called()
            self.assertEqual(session.read(self.settings)["why"], "System without the map")

    def test_a_dead_owner_is_replaced_and_what_it_left_is_not_believed(self):
        self.write(owner=self.dead(), why="an old failure")
        with self.fake_start():
            found = session.ensure(self.settings, wait=10)
        self.assertEqual(self.started, [None])
        self.assertEqual(found.pid, os.getpid())

    def test_two_callers_at_the_same_moment_start_one_owner(self):
        answers, problems = [], []

        def call():
            try:
                answers.append(session.ensure(self.settings, wait=20))
            except machine.Failed as problem:
                problems.append(problem)

        with self.fake_start(after=1.0):
            callers = [threading.Thread(target=call) for _ in range(2)]
            for caller in callers:
                caller.start()
            for caller in callers:
                caller.join(30)
        self.assertEqual((problems, self.started), ([], [None]))
        self.assertEqual(len(answers), 2)
        self.assertEqual(answers[0], answers[1])

    def test_the_owner_is_asked_to_change_the_scene_and_the_caller_waits_for_it(self):
        self.write(scene="interior")

        def owner_changes():
            deadline = time.monotonic() + 10
            while not (self.lab / "scene.json").exists() and time.monotonic() < deadline:
                time.sleep(0.05)
            self.write(state="opening", scene="hands")
            time.sleep(0.4)
            self.write(scene=json.loads((self.lab / "scene.json").read_text())["scene"])

        changer = threading.Thread(target=owner_changes)
        changer.start()
        with patch.object(session, "start") as start:
            found = session.ensure(self.settings, "hands", wait=20)
        changer.join(10)
        self.assertEqual(found.scene, "hands")
        start.assert_not_called()

    def answer(self, *states):
        """An owner that answers the next request with these states of session.json, one after the other."""
        def answers():
            deadline = time.monotonic() + 10
            while not (self.lab / "scene.json").exists() and time.monotonic() < deadline:
                time.sleep(0.05)
            asked = json.loads((self.lab / "scene.json").read_text())
            for state in states:
                more = dict(state)
                if "refused" in more:
                    more["refused"] = {"scene": asked["scene"], "asked": more["refused"] or asked.get("asked")}
                self.write(**more)
                time.sleep(0.5)

        thread = threading.Thread(target=answers)
        thread.start()
        self.addCleanup(thread.join, 10)

    def test_a_refused_scene_ends_the_wait_of_the_one_who_asked_and_leaves_the_game_open(self):
        old = {"scene": "hands", "asked": "someone before"}
        self.write(refused=old, why="an old refusal")
        self.answer({"state": "opening", "scene": "hands"}, {"why": "the wheel did not lead to System", "refused": None})
        began = time.monotonic()
        with patch.object(session, "start") as start, self.assertRaisesRegex(machine.Failed, "the wheel did not lead"):
            session.ensure(self.settings, "hands", wait=20)
        self.assertLess(time.monotonic() - began, 5)
        start.assert_not_called()
        self.assertIsNotNone(session.current(self.settings))

    def test_a_scene_refused_by_the_owner_this_call_started_is_said_at_once(self):
        def start(settings, wanted):
            self.write(why="not reached", refused={"scene": wanted, "asked": None})
            return SimpleNamespace(poll=lambda: None)

        with patch.object(session, "start", start), \
                patch.object(session.saves, "write_atomic") as asked, self.assertRaisesRegex(machine.Failed, "not reached"):
            session.ensure(self.settings, "hands", wait=10)
        asked.assert_not_called()

    def test_a_game_opened_again_for_the_request_has_the_whole_wait_again(self):
        self.write(scene="interior")
        self.answer({"state": "closing"}, {"state": "opening", "run": "second"}, {"state": "opening", "run": "second"},
                    {"scene": "hands", "run": "second"})
        self.assertEqual(session.ensure(self.settings, "hands", wait=1.2).run, Path("second"))

    def test_a_scene_that_was_lost_is_forgotten_by_the_owner_before_anyone_asks_again(self):
        self.write(scene="interior")
        seen = []

        def owner_forgets():
            deadline = time.monotonic() + 10
            while not (self.lab / "scene.json").exists() and time.monotonic() < deadline:
                time.sleep(0.05)
            seen.append(json.loads((self.lab / "scene.json").read_text())["scene"])
            time.sleep(0.3)
            self.write(scene="")

        forgetter = threading.Thread(target=owner_forgets)
        forgetter.start()
        with patch.object(session, "start") as start:
            session.forget_scene(self.settings)
            self.assertEqual((seen, session.current(self.settings).scene), ([""], ""))  # it had said so before this returned
            self.assertEqual(session.ensure(self.settings, wait=1).scene, "")  # a trial with no scene runs wherever it is
            self.assertEqual(json.loads((self.lab / "scene.json").read_text()), {"scene": ""})
        forgetter.join(10)
        start.assert_not_called()

    def test_an_owner_that_does_not_answer_is_not_waited_for_long_and_the_failure_stays_the_callers(self):
        self.write(scene="interior")
        started = time.monotonic()
        with patch.object(session, "FORGET_WAIT", 0.5):
            session.forget_scene(self.settings)
        self.assertLess(time.monotonic() - started, 3)
        self.assertEqual(json.loads((self.lab / "scene.json").read_text()), {"scene": ""})

    def test_a_new_owner_is_told_the_scene_on_its_command_line(self):
        with self.fake_start(scene="x"):
            self.assertEqual(session.ensure(self.settings, "hands", wait=10).scene, "hands")
        self.assertEqual(self.started, ["hands"])

    def test_an_unknown_scene_is_refused_before_anything_is_asked_of_the_game(self):
        self.write(scene="interior")
        with patch.object(session, "start") as start:
            with self.assertRaisesRegex(machine.Failed, "no scene nope"):
                session.ensure(self.settings, "nope", wait=1)
        start.assert_not_called()
        self.assertFalse((self.lab / "scene.json").exists())

    def test_the_session_tells_which_checkout_and_commit_its_host_came_from(self):
        self.write(commit="abc1234-dirty", checkout=r"D:\sample-workspace\wt\owner")
        found = session.current(self.settings)
        self.assertEqual((found.commit, found.checkout), ("abc1234-dirty", r"D:\sample-workspace\wt\owner"))
        self.write()
        self.assertEqual(session.current(self.settings).commit, "")

    def test_a_fresh_session_closes_the_open_one_and_opens_one_of_this_checkout(self):
        self.write(commit="old")

        def owner_closes():
            deadline = time.monotonic() + 10
            while not (self.lab / "close").exists() and time.monotonic() < deadline:
                time.sleep(0.05)
            (self.lab / "close").unlink()
            (self.lab / "session.json").unlink()  # the owner is done and gone

        closer = threading.Thread(target=owner_closes)
        closer.start()
        with self.fake_start(commit="new"):
            found = session.ensure(self.settings, fresh=True, wait=20)
        closer.join(10)
        self.assertEqual((found.commit, self.started), ("new", [None]))

    def test_without_fresh_the_open_session_stays_and_with_nothing_open_fresh_just_opens(self):
        self.write(commit="old")
        with patch.object(session, "start") as start:
            self.assertEqual(session.ensure(self.settings, wait=5).commit, "old")
        start.assert_not_called()
        self.assertFalse((self.lab / "close").exists())
        (self.lab / "session.json").unlink()
        with self.fake_start(commit="new"):
            self.assertEqual(session.ensure(self.settings, fresh=True, wait=10).commit, "new")
        self.assertFalse((self.lab / "close").exists())

    def test_a_session_that_does_not_close_for_a_fresh_one_is_reported(self):
        self.write()
        with patch.object(session, "start") as start:
            with self.assertRaisesRegex(machine.Failed, "did not close"):
                session.ensure(self.settings, fresh=True, wait=1)
        start.assert_not_called()

    def test_the_host_and_the_mod_are_built_before_the_owner_starts_and_the_build_is_not_part_of_the_wait(self):
        order = []
        with patch.object(session, "build", lambda settings: order.append("build")), \
                patch.object(session.subprocess, "Popen", lambda words, **options: order.append("start") or "process"):
            session.start(self.settings, None)
        self.assertEqual(order, ["build", "start"])
        steps = []

        class Build:
            def __init__(self, preset, settings, tools, env):
                steps.append(("build for", preset))

            def lock(self):
                return __import__("contextlib").nullcontext()

            def configure(self):
                steps.append("configure")

            def build(self, targets):
                steps.append(("targets", list(targets)))

        with patch.object(machine, "toolchain", return_value=({}, {})), patch.object(session.native, "Build", Build):
            session.build(self.settings)
        self.assertEqual(steps, [("build for", "dev"), "configure", ("targets", ["loader_dll", "mod_dll"])])

        def slow_start(settings, scene):
            time.sleep(1.3)  # longer than the whole wait: the build
            threading.Timer(0.3, self.write).start()
            return SimpleNamespace(poll=lambda: None)

        with patch.object(session, "start", slow_start):
            self.assertEqual(session.ensure(self.settings, wait=1).pid, os.getpid())

    def test_a_build_that_fails_starts_nothing(self):
        with patch.object(session, "build", side_effect=machine.Failed("build failed")), \
                patch.object(session.subprocess, "Popen") as popen:
            with self.assertRaisesRegex(machine.Failed, "build failed"):
                session.start(self.settings, None)
        popen.assert_not_called()

    def test_the_reason_is_reported_when_the_owner_stops_before_the_game_is_ready(self):
        def stopped(code):
            return patch.object(session, "start", lambda settings, scene: SimpleNamespace(poll=lambda: code))

        with stopped(1):
            (self.lab / "owner.log").write_text("12:00:00 reopening\n[FAIL] the screen is held by SOMEONE\n\n")
            with self.assertRaisesRegex(machine.Failed, r"owner stopped: \[FAIL\] the screen is held by SOMEONE"):
                session.ensure(self.settings, wait=5)

        def tombstone(settings, scene):
            self.write(state="closing", owner=self.dead(), why="Steam is running another game (app 5)")
            return SimpleNamespace(poll=lambda: 0)

        with patch.object(session, "start", tombstone):
            with self.assertRaisesRegex(machine.Failed, "another game"):
                session.ensure(self.settings, wait=5)

    def test_someone_using_the_games_window_is_said_at_once_and_is_not_waited_for(self):
        self.write(state="busy", why="someone is using the game's window")
        with patch.object(session, "start") as start:
            started = time.monotonic()
            with self.assertRaisesRegex(machine.Failed, "someone is using the game's window"):
                session.ensure(self.settings, wait=30)
            self.assertLess(time.monotonic() - started, 2)
        start.assert_not_called()
        self.assertIsNone(session.current(self.settings))
        self.write()  # the hands are off
        self.assertEqual(session.ensure(self.settings, wait=5).pid, os.getpid())

    def test_a_game_the_person_closed_is_not_opened_again_for_five_minutes_and_ensure_says_so(self):
        closed = time.time() - 60
        self.write(state="closing", owner=self.dead(), why="the game was closed by hand", hand=closed)
        with patch.object(session, "start") as start:
            with self.assertRaisesRegex(machine.Failed, r"closed by hand at \d\d:\d\d; it is not opened again before \d\d:\d\d"):
                session.ensure(self.settings, wait=5)
            with self.assertRaisesRegex(machine.Failed, "closed by hand"):
                session.ensure(self.settings, wait=5, fresh=True)
        start.assert_not_called()
        self.assertTrue((self.lab / "session.json").exists())  # what is said stays until the time is over
        self.assertEqual(session.HAND_WAIT, 300)

    def test_after_five_minutes_a_new_trial_opens_it_again(self):
        self.write(state="closing", owner=self.dead(), why="the game was closed by hand", hand=time.time() - 301)
        with self.fake_start():
            self.assertEqual(session.ensure(self.settings, wait=10).pid, os.getpid())
        self.assertEqual(self.started, [None])
        self.write(state="closing", owner=self.dead(), why="a failure", hand=None)
        with self.fake_start():  # a failed opening says its reason, but has no waiting time
            session.ensure(self.settings, wait=10)

    def test_an_unattributed_exit_keeps_the_five_minute_hold_without_claiming_human_input(self):
        with patch.object(session, "start") as start, patch.object(session.time, "time", return_value=1000):
            self.write(state="closing", owner=self.dead(), why="the game exited (cause unknown)", hand=701)
            for fresh in (False, True):
                with self.assertRaisesRegex(machine.Failed, r"exited \(cause unknown\).*not opened again"):
                    session.ensure(self.settings, wait=5, fresh=fresh)
            start.assert_not_called()
            self.write(state="closing", owner=self.dead(), why="the game exited (cause unknown)", hand=700)
            self.assertIsNone(session.hand_closed(session.read(self.settings)))

    def test_what_a_dead_owner_said_before_is_not_taken_for_the_word_of_the_new_one(self):
        self.write(state="closing", owner=self.dead(), why="an old failure")
        (self.lab / "owner.log").write_text("[FAIL] the screen is held by SOMEONE\n")
        with patch.object(session, "start", lambda settings, scene: SimpleNamespace(poll=lambda: 1)):
            with self.assertRaisesRegex(machine.Failed, "SOMEONE") as raised:
                session.ensure(self.settings, wait=5)
        self.assertNotIn("old failure", str(raised.exception))

    def test_a_game_that_is_not_ready_in_time_says_where_it_was(self):
        self.write(state="opening")
        with patch.object(session, "start"):
            with self.assertRaisesRegex(machine.Failed, r"not ready after 1 s \(opening\)"):
                session.ensure(self.settings, wait=1)

    def test_the_owner_is_started_alone_with_a_log_of_its_own_and_out_of_the_callers_job(self):
        calls = []

        def popen(words, **options):
            calls.append((words, options))
            if options["creationflags"] & subprocess.CREATE_BREAKAWAY_FROM_JOB:
                raise PermissionError("the job does not allow it")
            return "process"

        with patch.object(session.subprocess, "Popen", popen), patch.object(session, "build"):
            self.assertEqual(session.start(self.settings, "hands"), "process")
        (words, first), (_, second) = calls
        self.assertEqual(words[1:], [str(machine.ROOT / "tools/vrdev.py"), "game", "serve", "--scene", "hands"])
        for options in (first, second):
            self.assertTrue(options["creationflags"] & subprocess.DETACHED_PROCESS)
            self.assertEqual(options["stdin"], subprocess.DEVNULL)
        self.assertTrue(first["creationflags"] & subprocess.CREATE_BREAKAWAY_FROM_JOB)
        self.assertTrue((self.lab / "owner.log").is_file())
        with patch.object(session.subprocess, "Popen", lambda words, **options: words), patch.object(session, "build"):
            self.assertEqual(session.start(self.settings, None)[2:], ["game", "serve"])

    def test_used_creates_and_renews_the_mark_the_owner_reads(self):
        session.used(self.settings)
        self.assertTrue((self.lab / "session.used").is_file())
        old = time.time() - 300
        os.utime(self.lab / "session.used", (old, old))
        session.used(self.settings)
        self.assertGreater((self.lab / "session.used").stat().st_mtime, old + 200)


if __name__ == "__main__":
    unittest.main()
