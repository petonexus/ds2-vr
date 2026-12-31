"""The running game as the owner sees it: ready only in free movement, scenes, the stick, the person at the window."""
import itertools
import json
import os
import sys
import threading
import time
import types
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import jobs
import machine
import owner
from owner_kit import Child, Fixture


real_source_of = owner.source_of


class Running(Fixture):
    """A game that runs, as the owner sees it, with a scenes module that records what it is asked."""

    real_source_of = staticmethod(real_source_of)

    def setUp(self):
        super().setUp()
        self.calls, self.asked, self.replies, self.copies = [], [], {}, []
        fake = types.ModuleType("scenes")
        fake.load = lambda lab, name: SimpleNamespace(name=name)
        fake.enter = lambda ask, say, deadline: self.calls.append(("enter", ask("status")["ok"], deadline > time.monotonic()))
        fake.travel, self.starts = self.switch, []
        fake.leave = lambda ask, say, deadline, *, system_only=False: self.calls.append(("leave", system_only))
        patcher = patch.dict(sys.modules, scenes=fake)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.failing = []
        self.owner, self.child, self.info = self.make(), Child(), {"pid": 42, "created": 7}
        self.owner.run = self.lab / "run"
        self.owner.marker["owner"] = {"pid": os.getpid(), "created": 1}
        self.running = {"running": True, "frames": 5}

        def ask(words, pid, patience=5):
            self.asked.append(" ".join(words))
            reply = self.replies.get(" ".join(words), {"ok": True})
            if isinstance(reply, Exception):
                raise reply
            return reply

        patcher = patch.object(owner.game, "ask", ask)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_offline_login_is_verified_on_the_child_copy_and_only_with_a_timed_grant(self):
        game = self.owner
        game.record = {"game": {"save_dir": "Example"}}
        game.scene = "hands"
        home = game.run / "profile"
        env = {"USERPROFILE": str(home)}
        with patch.object(owner.runner, "offline") as firewall:
            game.offline()
            game.offline(env)
            self.assertEqual(firewall.call_count, 2)
            game.marker.update(game_offline=True, standing=True, until=time.time() + 60)
            game.offline()
            with self.assertRaises(machine.Failed):
                game.offline(env)
            settings = home / "Documents/Example/1/game_settings.cfg"
            settings.parent.mkdir(parents=True)
            for data in (b'"AutoLogin" "1"', b'"NoAutoLogin" "0"', b'"AutoLogin" "0"\n"AutoLogin" "1"', b''):
                settings.write_bytes(data)
                with self.assertRaises(machine.Failed):
                    game.offline(env)
            settings.write_bytes(b'"AutoLogin" "0"\r\n')
            game.offline(env)
            with self.assertRaises(machine.Failed):
                game.offline({"USERPROFILE": str(self.lab)})
            other = home / "Documents/Example/2/game_settings.cfg"
            other.parent.mkdir()
            other.write_bytes(b'"AutoLogin" "1"')
            with self.assertRaises(machine.Failed):
                game.offline(env)
            self.assertEqual(firewall.call_count, 2)
            game.scene = None
            with self.assertRaises(machine.Failed):
                game.offline()
            game.scene = "hands"
            game.marker.pop("until")
            with self.assertRaises(machine.Failed):
                game.offline()

    def switch(self, scene, copy, ask, say, deadline, starts=None):
        self.calls.append(("switch", scene.name, deadline > time.monotonic()))
        self.copies.append(copy)
        self.starts.append(starts)
        if self.failing:
            raise self.failing.pop(0)

    def states(self):
        return json.loads((self.lab / "session.json").read_text())

    def observe(self, status=None):
        return self.owner.observe(self.child, self.info, status or self.running)

    def arrive(self):
        self.observe()
        self.asked.clear()


class Playing(Running):
    """Ready only in free movement, scenes switched in place, the character kept up."""

    def test_the_game_is_not_ready_at_the_title_screen_but_after_free_movement_in_the_scene(self):
        self.owner.scene = "interior"
        for status in ({"running": False, "frames": 5}, {"running": True, "frames": 0}):
            self.assertFalse(self.observe(status))
        self.assertEqual((self.calls, self.owner.ready), ([], 0.0))
        self.assertTrue(self.observe())  # a long job of its own: it is not a stall
        self.assertEqual(self.calls, [("enter", True, True), ("switch", "interior", True)])
        self.assertEqual((self.states()["state"], self.states()["scene"], self.states()["pid"]), ("ready", "interior", 42))
        self.assertTrue(self.owner.opened and self.owner.ready)

    def test_the_way_to_a_scene_is_counted_in_the_private_copy_of_the_saves_of_this_very_opening(self):
        self.owner.scene = "interior"
        self.assertTrue(self.observe())
        wanted = self.owner.run / "profile/Documents" / Path(self.owner.record["game"]["save_dir"]).name
        self.assertEqual(self.copies, [wanted])
        self.arrive()
        self.owner.run = self.lab / "second"  # the game that opened again has a copy of its own
        (self.lab / "scene.json").write_text(json.dumps({"scene": "hands"}))
        self.assertTrue(self.observe())
        self.assertEqual(self.copies[-1], self.lab / "second/profile/Documents" / wanted.name)

    def test_with_no_scene_asked_for_the_game_still_enters_free_movement(self):
        self.assertTrue(self.observe())
        self.assertEqual(self.calls, [("enter", True, True)])
        self.assertEqual((self.states()["state"], self.states()["scene"]), ("ready", ""))

    def test_a_scene_asked_for_while_open_is_switched_in_place_with_opening_between(self):
        self.arrive()
        published = []
        real = self.owner.publish
        self.owner.publish = lambda state, why="", child=None: (published.append((state, self.owner.scene)), real(state, why, child))
        (self.lab / "scene.json").write_text(json.dumps({"scene": "hands"}))
        self.assertTrue(self.observe())
        self.assertEqual(published, [("opening", "hands"), ("ready", "hands")])
        self.assertEqual(self.calls[-1], ("switch", "hands", True))
        self.assertEqual(self.states()["pid"], 42)  # the same game: nothing was closed
        self.assertFalse(self.observe())  # asked once, done once
        self.assertEqual([call[0] for call in self.calls], ["enter", "switch"])

    def test_a_scene_a_trial_lost_is_forgotten_and_taken_again_when_the_next_one_asks_for_it(self):
        self.arrive()
        (self.lab / "scene.json").write_text(json.dumps({"scene": "hands"}))
        self.observe()
        (self.lab / "scene.json").write_text(json.dumps({"scene": ""}))  # a trial moved the player and the way back failed
        self.assertTrue(self.observe())
        self.assertEqual((self.owner.scene, self.states()["scene"], self.states()["state"]), (None, "", "ready"))
        self.assertEqual([call[:2] for call in self.calls], [("enter", True), ("switch", "hands")], "nothing was switched to")
        self.assertFalse(self.observe())  # said once
        (self.lab / "scene.json").write_text(json.dumps({"scene": "hands"}))
        self.assertTrue(self.observe())  # the same scene as before: the game is taken there again
        self.assertEqual([call[:2] for call in self.calls[-2:]], [("switch", "hands")] * 2)
        self.assertEqual(self.states()["scene"], "hands")

    def want(self, scene, asked=None):
        (self.lab / "scene.json").write_text(json.dumps({"scene": scene, **({"asked": asked} if asked else {})}))

    def test_a_scene_that_was_not_reached_is_refused_to_the_one_who_asked_and_the_game_stays_for_the_next(self):
        self.arrive()
        self.failing = [machine.Failed("the wheel did not lead to System")]
        self.want("hands", "first")
        self.assertTrue(self.observe())
        left = self.states()
        self.assertEqual((left["state"], left["scene"], left["pid"], left["refused"]),
                         ("ready", "", 42, {"scene": "hands", "asked": "first"}))
        self.assertIn("the wheel did not lead to System", left["why"])
        self.assertEqual([call[0] for call in self.calls], ["enter", "switch", "leave"])  # back in the free world
        self.assertFalse(self.observe())  # answered: it does not try again by itself
        self.want("slope", "second")
        self.assertTrue(self.observe())
        left = self.states()
        self.assertEqual((left["scene"], left["why"], "refused" in left), ("slope", "", False))

    def test_two_scenes_in_a_row_that_were_not_reached_open_the_game_again_once(self):
        self.arrive()
        self.failing = [machine.Failed("no")] * 4
        self.want("a", "1")
        self.observe()
        self.want("b", "2")
        with self.assertRaisesRegex(owner.Ended, "could not switch to scene b .*it opens again") as ended:
            self.observe()
        self.assertEqual(ended.exception.scene, "b")
        self.owner.ready, self.owner.scene = 0.0, "b"  # as keep_open and opening leave them
        self.assertTrue(self.observe())  # in the new game: refused to the one who waited, with nothing closed
        self.assertEqual(self.states()["refused"], {"scene": "b", "asked": "2"})
        self.want("c", "3")
        self.assertTrue(self.observe())  # and no second opening before a change has worked
        self.assertEqual(self.states()["refused"], {"scene": "c", "asked": "3"})
        self.want("d", "4")
        self.observe()
        self.assertEqual((self.states()["scene"], self.owner.lost, self.owner.again), ("d", False, False))

    def test_after_a_trial_lost_its_scene_one_more_start_decides_whether_the_game_opens_again(self):
        self.arrive()
        self.want("")
        self.owner.scene = "hands"
        self.observe()  # the way back failed at the end of the trial
        self.failing = [owner.NoMap("System alone")]
        self.want("hands", "next")
        with self.assertRaisesRegex(owner.Ended, "System alone.*it opens again"):
            self.observe()
        self.assertEqual(self.starts, [1])

    def test_a_game_that_does_not_come_back_to_free_movement_opens_again(self):
        self.arrive()
        self.failing = [machine.Failed("no")] * 2
        sys.modules["scenes"].leave = lambda *a, **more: (_ for _ in ()).throw(machine.Failed("page 27 ignored 5 presses"))
        self.want("a")
        with self.assertRaises(owner.Ended):
            self.observe()
        self.owner.ready, self.owner.scene = 0.0, "a"
        with self.assertRaisesRegex(machine.Failed, "no"):  # and one that does it twice is given up
            self.observe()

    def test_what_is_asked_while_a_change_fails_is_not_lost(self):
        self.arrive()
        self.want("a", "1")
        travel = sys.modules["scenes"].travel

        def slow(*args, **more):
            self.want("b", "2")  # the one who asked for a gave up waiting, and the next asked
            travel(*args, **more)

        sys.modules["scenes"].travel, self.failing = slow, [machine.Failed("no")]
        self.observe()
        self.assertEqual(self.states()["refused"], {"scene": "a", "asked": "1"})
        sys.modules["scenes"].travel = travel
        self.observe()
        self.assertEqual(self.states()["scene"], "b")

    def test_a_game_that_cannot_reach_free_movement_is_reported_not_reopened(self):
        sys.modules["scenes"].enter = lambda ask, say, deadline: (_ for _ in ()).throw(machine.Failed("no menu"))
        with self.assertRaisesRegex(machine.Failed, "no menu"):
            self.observe()
        self.assertEqual(self.owner.ready, 0.0)

    def test_a_character_left_alone_is_pushed_every_forty_five_seconds_after_a_minute(self):
        self.arrive()
        self.replies["viewpoint status"] = {"ok": True, "menu_clear": True}
        self.replies["menu"] = {"ok": True, "known": True, "ready": True, "pages": []}
        self.replies["pad status"] = {"ok": True, "connected": True}
        self.assertFalse(self.observe())
        self.assertEqual(self.asked, [])
        self.ago("session.used", owner.NUDGE_AFTER + 1)
        self.assertTrue(self.observe())
        expected = ["pad hold 4000", "pad status", "viewpoint status", "menu", "pad rx=12000 120"]
        self.assertEqual(self.asked, expected)
        self.asked.clear()
        self.assertFalse(self.observe())  # too soon after the last push
        self.owner.nudged -= owner.NUDGE_EVERY
        self.assertTrue(self.observe())
        self.assertEqual(self.asked, expected)

    def test_idle_stick_requires_a_confirmed_free_world_after_connection(self):
        self.arrive()
        self.ago("session.used", owner.NUDGE_AFTER + 1)
        self.replies["pad status"] = {"ok": True, "connected": True}
        free = dict(ok=True, known=True, ready=True, pages=[])
        for clear, menu in ((True, dict(free, pages=[19])), (True, dict(free, ready=False)),
                            (True, dict(free, known=False)), (True, dict(free, ok=False)),
                            (False, free), (None, free)):
            with self.subTest(clear=clear, menu=menu):
                self.owner.nudged = -100
                self.asked.clear()
                self.replies["viewpoint status"] = {"ok": True, "menu_clear": clear}
                self.replies["menu"] = menu
                self.assertTrue(self.observe())
                self.assertIn("pad status", self.asked)
                self.assertNotIn("pad rx=12000 120", self.asked)

    def test_a_used_session_is_left_alone(self):
        self.arrive()
        self.ago("session.used", owner.NUDGE_AFTER - 5)
        self.assertFalse(self.observe())
        self.assertEqual(self.asked, [])

    def test_the_push_waits_for_the_pad_and_gives_up_without_failing_the_session(self):
        self.arrive()
        self.ago("session.used", owner.NUDGE_AFTER + 1)
        clock = itertools.count(1000, 0.5)  # a clock that runs fast, so that the wait for the pad is over at once
        with patch.object(owner.time, "sleep"), patch.object(owner.time, "monotonic", lambda: next(clock)):
            self.owner.nudged = -100
            self.replies["pad status"] = {"ok": True, "connected": False}
            self.assertTrue(self.observe())
        self.assertNotIn("pad rx=12000 120", self.asked)

    def test_a_pad_the_mod_refuses_or_a_game_that_does_not_answer_is_skipped_quietly(self):
        self.arrive()
        self.ago("session.used", owner.NUDGE_AFTER + 1)
        self.replies["pad hold 4000"] = {"ok": False, "why": "the XR session owns the pad"}
        self.assertTrue(self.observe())
        self.assertEqual(self.asked, ["pad hold 4000"])
        self.replies["pad hold 4000"] = owner.game.NoGame("no answer")
        self.owner.nudged = -100
        self.assertTrue(self.observe())
        self.replies["pad hold 4000"] = {"ok": True}
        self.replies["pad status"] = {"ok": True, "connected": True}
        self.replies["pad rx=12000 120"] = {"ok": False, "why": "the XR session owns the pad"}
        self.replies["viewpoint status"] = {"ok": True, "menu_clear": True}
        self.replies["menu"] = {"ok": True, "known": True, "ready": True, "pages": []}
        self.owner.nudged = -100
        self.assertTrue(self.observe())  # refused after the hold: still nothing to report

    def test_closing_still_wins_while_the_push_waits(self):
        self.arrive()
        self.ago("session.used", owner.NUDGE_AFTER + 1)
        self.replies["pad hold 4000"] = owner.Ended("close was requested")
        with self.assertRaises(owner.Ended):
            self.observe()

    def test_the_focus_given_back_is_counted_in_the_audit_of_the_opening(self):
        self.owner.run = self.lab / "run"
        self.owner.run.mkdir()
        (self.owner.run / "audit.json").write_text(json.dumps({"installation": "same"}))
        self.owner.focus.given = 3
        self.owner.count_focus()
        self.assertEqual(json.loads((self.owner.run / "audit.json").read_text()),
                         {"installation": "same", "focus_given_back": 3})
        with patch.object(owner, "GIVE_FOCUS_BACK", False):
            self.owner.count_focus()
        self.assertEqual(json.loads((self.owner.run / "audit.json").read_text())["focus_given_back"], "off")
        (self.owner.run / "audit.json").unlink()
        self.owner.count_focus()  # no audit, nothing to add, nothing raised

    def test_the_session_says_which_checkout_and_commit_its_host_came_from(self):
        self.owner.publish("ready", child=self.info)
        self.assertEqual({k: self.states()[k] for k in ("commit", "checkout")}, self.owner.source)
        self.assertEqual(self.owner.source["checkout"], str(machine.ROOT))
        answers = iter([("abc1234\n", " M tools/owner.py\n"), ("abc1234\n", ""), OSError("no git")])
        now = {}

        def git(args, **options):
            if not now:
                now["answer"] = next(answers)
                if isinstance(now["answer"], Exception):
                    raise now["answer"]
            rev, status = now["answer"]
            out = status if "status" in args else rev
            if "status" not in args:  # rev-parse is the second ask of a pair
                now.clear()
            return SimpleNamespace(stdout=out)

        with patch.object(owner.subprocess, "run", git), patch.object(owner, "source_of", self.real_source_of):
            self.assertEqual(owner.source_of(Path("x"))["commit"], "abc1234-dirty")
            self.assertEqual(owner.source_of(Path("x"))["commit"], "abc1234")
            self.assertEqual(owner.source_of(Path("x"))["commit"], "unknown")


class Hands(Running):
    """The person: closes the game from its own menu, or sits down at its window."""

    def test_a_game_that_exits_while_the_owner_asks_it_something_ends_the_wait_not_the_stall(self):
        never = threading.Event()
        self.addCleanup(never.set)
        sys.modules["scenes"].enter = lambda ask, say, deadline: ask("status")  # and the game never answers
        owner.game.ask = lambda words, pid, patience=5: never.wait(30)
        threading.Timer(0.3, lambda: setattr(self.child, "returncode", 0)).start()
        started = time.monotonic()
        with self.assertRaises(jobs.Exited):
            self.observe()
        self.assertLess(time.monotonic() - started, 1.5)

    def test_the_push_of_the_stick_and_a_scene_switch_end_as_soon_as_the_game_has_gone(self):
        self.arrive()
        never = threading.Event()
        self.addCleanup(never.set)
        owner.game.ask = lambda words, pid, patience=5: never.wait(30)
        self.ago("session.used", owner.NUDGE_AFTER + 1)
        threading.Timer(0.3, lambda: setattr(self.child, "returncode", 0)).start()
        with self.assertRaises(jobs.Exited):
            self.observe()
        self.child.returncode = None
        sys.modules["scenes"].travel = lambda scene, copy, ask, say, deadline, starts=None: ask("status")
        (self.lab / "scene.json").write_text(json.dumps({"scene": "hands"}))
        threading.Timer(0.3, lambda: setattr(self.child, "returncode", 0)).start()
        with self.assertRaises(jobs.Exited):
            self.observe()

    def test_an_unattributed_exit_ends_the_session_with_its_reason_and_cooldown_without_reopening(self):
        why = "the game exited (cause unknown)"
        answers = iter([owner.Ended(why, hand=True)])
        made = self.make()
        made.claim = lambda: None
        made.opened = True
        with patch.object(made, "opening", lambda: next(answers)), patch.object(owner.time, "time", return_value=1000.5):
            answer = made.run_forever()
        self.assertEqual(answer, {"ok": True, "closed": why})
        left = json.loads((self.lab / "session.json").read_text())
        self.assertEqual((left["state"], left["why"], left["hand"]), ("closing", why, 1000.5))
        self.assertFalse((self.lab / "active.json").exists())

    def test_a_clean_exit_has_unknown_cause_and_the_window_timeout_has_its_own_reason(self):
        made = self.make()
        made.run = self.lab / "run"
        made.run.mkdir()
        child = Child()
        made.marker["child"] = {}
        with (patch.object(owner.simulator, "environment", lambda *args: {}), patch.object(owner.simulator, "home"),
              patch.object(owner.runner, "offline"), patch.object(owner.machine, "identify_exe", return_value="1.0"),
              patch.object(owner.runner, "render_trial"), patch.object(made, "free"), patch.object(made, "guard", lambda: None),
              patch.object(made, "launch", lambda env: child), patch.object(made, "publish_child"), patch.object(made, "publish"),
              patch.object(owner.runner, "monitor", return_value="natural exit"), patch.object(owner.runner, "finish_child")):
            made.program, made.record = self.lab / "x.exe", {"game": {"exe": "x.exe", "processes": [], "save_dir": "x"}, "build": []}
            end = made.play({"USERPROFILE": "u", "LOCALAPPDATA": "l"}, lambda: None)
            self.assertEqual((str(end), end.hand), ("the game exited (cause unknown)", True))
            with patch.object(owner.runner, "monitor", return_value="window timeout"):
                end = made.play({"USERPROFILE": "u", "LOCALAPPDATA": "l"}, lambda: None)
            self.assertEqual((str(end), end.hand), ("the game window disappeared and shutdown timed out", True))
            with patch.object(owner.runner, "monitor", side_effect=owner.Ended("idle")):
                end = made.play({"USERPROFILE": "u", "LOCALAPPDATA": "l"}, lambda: None)
            self.assertFalse(end.hand)  # a close that we asked for is not the person's

    def test_the_person_at_the_games_window_makes_the_session_busy_until_the_hands_are_off(self):
        self.arrive()
        self.windows.owners = {7: 42}
        self.windows.front_now = 7
        self.windows.quiet_for = 500
        self.ago("session.used", owner.NUDGE_AFTER + 1)
        (self.lab / "scene.json").write_text(json.dumps({"scene": "hands"}))
        self.asked.clear()
        self.assertFalse(self.observe())
        left = self.states()
        self.assertEqual((left["state"], left["why"]), ("busy", "someone is using the game's window"))
        self.assertEqual((self.asked, [c for c in self.calls if c[0] == "switch"]), ([], []))  # nothing asked of the game
        self.assertFalse(self.observe())
        self.assertIsNone(self.owner.scene)
        self.windows.quiet_for = owner.HANDS + 1  # the hands are off, the window is still in front
        self.assertFalse(self.observe())
        self.assertEqual(self.states()["state"], "ready")
        self.assertTrue(self.observe())  # and what was asked meanwhile is done now: the scene
        self.assertEqual(self.states()["scene"], "hands")

    def test_a_window_in_front_alone_or_input_alone_is_nobody_using_the_game(self):
        self.arrive()
        self.windows.owners = {7: 42, 8: 99}
        for front, quiet in ((7, owner.HANDS + 1), (8, 100), (0, 100)):
            self.windows.front_now, self.windows.quiet_for = front, quiet
            self.observe()
            self.assertEqual(self.states()["state"], "ready", (front, quiet))

    def test_the_window_in_front_at_the_start_is_not_a_person_using_it(self):
        self.windows.owners = {7: 42}
        self.windows.front_now, self.windows.quiet_for = 7, 100
        self.assertTrue(self.observe())  # it becomes ready all the same
        self.assertEqual(self.states()["state"], "ready")
        self.assertFalse(self.owner.busy)


class Launching(Fixture):
    def setUp(self):
        super().setUp()
        self.owner = self.make()
        self.owner.run = self.lab / "run"
        self.owner.run.mkdir()

    def test_a_locked_closing_report_still_releases_the_child_under_the_same_owner(self):
        child = Child()
        self.owner.record = {"game": {"processes": []}}
        active = self.lab / "active.json"
        reservation = dict(self.owner.marker)
        self.owner.marker["child"] = {"pid": child.pid, "created": 17}
        active.write_text(json.dumps(self.owner.marker))
        write = owner.saves.write_atomic

        def locked(path, text):
            if path == self.lab / "session.json":
                self.assertEqual(json.loads(text)["state"], "closing")
                raise PermissionError("closing report held")
            write(path, text)

        with (patch.object(owner.simulator, "environment", return_value={}), patch.object(owner.simulator, "home"),
              patch.object(owner.runner, "offline"), patch.object(machine, "identify_exe", return_value="1.0"),
              patch.object(owner.runner, "render_trial"), patch.object(self.owner, "free"), patch.object(self.owner, "guard"),
              patch.object(self.owner, "launch", return_value=child), patch.object(self.owner, "publish_child"),
              patch.object(owner.runner, "monitor", side_effect=owner.Ended("done")),
              patch.object(owner.saves, "write_atomic", locked), patch.object(owner.time, "sleep"),
              patch.object(owner.runner, "rest") as rest, patch.object(owner.game, "ask", return_value={"ok": True}),
              patch.object(owner.runner, "close", return_value="exited after close request") as close, patch.object(owner.runner, "sweep") as sweep):
            with self.assertRaisesRegex(PermissionError, "closing report held"):
                self.owner.play({}, lambda: None)
        rest.assert_called_once_with(child)
        close.assert_called_once_with(child, owner.runner.GRACE)
        sweep.assert_called_once_with(child.pid, self.owner.record)
        self.assertTrue((self.owner.run / "stopping").exists())
        self.assertEqual(json.loads(active.read_text()), reservation)

    def test_permission_expiring_during_the_final_save_scan_stops_launch(self):
        made = self.owner
        made.record = {"game": {}}
        record = dict(temporary_words="one test", date="2026-12-19", until=100001)
        (self.lab / machine.STANDING).write_text(json.dumps(record))

        def scan(_):
            if scanned.call_count == 3:
                wall.return_value += 1.2
            return {}, set()

        with (patch.object(time, "time", return_value=100000) as wall,
              patch.object(owner.simulator, "environment", return_value={}), patch.object(owner.simulator, "home"),
              patch.object(owner.runner, "offline"), patch.object(machine, "identify_exe", return_value="1.0"),
              patch.object(owner.runner, "render_trial"), patch.object(made, "free"), patch.object(made.guard, "look"),
              patch.object(owner.runner.play_home.saves, "scan", side_effect=scan) as scanned,
              patch.object(made, "launch", side_effect=AssertionError("launch after expiry")) as launch):
            made.marker = owner.runner.allowed(self.settings, serve=True)
            observe = owner.runner.play_home.watch("fake", {"files": [], "dirs": []})
            with self.assertRaisesRegex(owner.Ended, "permission expired"):
                made.play({}, observe)
            launch.assert_not_called()

    def test_child_deadline_keeps_the_close_reserve_inside_both_limits(self):
        made = self.owner
        made.started = 100
        with (patch.object(time, "time", return_value=100000), patch.object(time, "monotonic", return_value=110),
              patch.object(machine, "process_created", return_value=7), patch.object(made, "write_marker")):
            for seconds, limit in ((None, 100 + owner.LIMIT), (2 * owner.LIMIT, 100 + owner.LIMIT), (60, 170), (1, 111)):
                with self.subTest(seconds=seconds):
                    if seconds is not None:
                        made.marker["until"] = 100000 + seconds
                    info = made.publish_child(Child())
                    self.assertEqual(info["until"], limit - owner.runner.CLOSE_RESERVE)

    def test_the_game_is_started_shown_but_never_activated(self):
        started = []
        self.windows.front_now = 7
        with patch.object(owner.subprocess, "Popen", lambda words, **options: started.append((words, options)) or "child"):
            self.assertEqual(self.owner.launch({"A": "1"}), "child")
        (words, options), = started
        self.assertEqual(words[1:], ["-nolauncher"])
        self.assertEqual(options["env"], {"A": "1"})
        info = options["startupinfo"]
        self.assertTrue(info.dwFlags & owner.subprocess.STARTF_USESHOWWINDOW)
        self.assertEqual(info.wShowWindow, 4)  # SW_SHOWNOACTIVATE
        self.assertEqual(self.owner.focus.keep, 7)  # the window to give the focus back to is noted before the game exists

    def test_the_served_game_is_always_two_views_at_native_size_and_quiet(self):
        seen = {}
        child = SimpleNamespace(pid=42, poll=lambda: None)
        self.owner.program = self.lab / "fake.exe"
        self.owner.record = {"game": {"exe": "fake.exe", "processes": [], "save_dir": "x"}, "build": []}
        self.owner.marker.update(run="20261217-100000")
        with (patch.object(owner.simulator, "environment", lambda *args: seen.setdefault("env", {})),
              patch.object(owner.simulator, "home"), patch.object(owner.runner, "offline"),
              patch.object(owner.machine, "identify_exe", return_value="1.0"),
              patch.object(owner.runner, "render_trial", lambda *args, **options: seen.update(trial=(args[3], options))),
              patch.object(self.owner, "free"), patch.object(self.owner, "guard", lambda: None),
              patch.object(self.owner, "launch", lambda env: child),
              patch.object(self.owner, "publish_child"), patch.object(self.owner, "publish"),
              patch.object(owner.runner, "monitor", side_effect=owner.Ended("done")),
              patch.object(owner.runner, "finish_child") as finish):
            end = self.owner.play({"USERPROFILE": "u", "LOCALAPPDATA": "l"}, lambda: None)
        self.assertEqual(str(end), "done")
        self.assertEqual(seen["env"][owner.runner.QUIET], "1")
        self.assertEqual(Path(seen["env"]["DS2VR_MOD"]).name, "ds2vr_mod.dll")
        self.assertEqual(seen["trial"], (True, {"native": True}))
        self.assertTrue(finish.call_args.args[4])  # closed as the owner: the mod rests first


if __name__ == "__main__":
    unittest.main()
