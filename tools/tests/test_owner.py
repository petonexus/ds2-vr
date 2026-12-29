"""The owner of the served game. Every file lives in a temporary lab; Steam, the process list and the windows are faked."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import game
import jobs
import machine
import owner
import runner
import saves
from owner_kit import APP, FakeWindows, Fixture


class Writing(unittest.TestCase):
    def test_a_reader_holding_the_file_for_a_moment_does_not_stop_the_owner(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(owner.time, "sleep"):
            target, answers = Path(folder) / "session.json", [PermissionError("held"), PermissionError("held"), None]

            def replace(path, text):
                found = answers.pop(0)
                if found:
                    raise found
                path.write_text(text)

            with patch.object(owner.saves, "write_atomic", replace):
                owner.write(target, "{}")
            self.assertEqual(target.read_text(), "{}")
            with patch.object(owner.saves, "write_atomic", side_effect=PermissionError("held")) as write:
                with self.assertRaises(PermissionError):
                    owner.write(target, "{}")
            self.assertEqual(write.call_count, 5)


class ScreenHolding(Fixture):
    def test_the_owner_holds_a_free_screen_in_the_lock_format_renews_it_and_gives_it_back(self):
        screen = owner.Screen(self.lock)
        screen.tend()
        name, end = self.lock.read_text(encoding="utf-8").split()
        self.assertEqual((name, machine.lock_holder(self.lock)[0]), ("DS2VR", "DS2VR"))
        self.assertTrue(time.time() < int(end) <= time.time() + owner.TTL)
        self.lock.write_text(f"DS2VR {int(time.time()) + 5}\n")  # about to run out
        screen.tend()
        self.assertGreater(int(self.lock.read_text(encoding="utf-8").split()[1]), time.time() + owner.TTL / 2)
        screen.give()
        self.assertFalse(self.lock.exists())

    def test_marco_s_reservation_is_overridden_without_touching_the_file(self):
        self.lock.write_text("MARCO 9999999999\r\n")
        before = (self.lock.read_bytes(), self.lock.stat().st_mtime_ns)
        screen = owner.Screen(self.lock)
        screen.tend()
        screen.give()
        self.assertEqual((self.lock.read_bytes(), self.lock.stat().st_mtime_ns), before)

    def test_anyone_else_taking_the_screen_ends_the_session_and_is_not_overwritten(self):
        screen = owner.Screen(self.lock)
        screen.tend()
        for content in ("SOMEONE 9999999999", "garbage"):
            self.lock.write_text(content)
            with self.assertRaisesRegex(owner.Ended, "taken by"):
                screen.tend()
            screen.give()
            self.assertEqual(self.lock.read_text(), content)

    def test_a_lock_that_ran_out_is_free(self):
        self.lock.write_text("SOMEONE 1")
        owner.Screen(self.lock).tend()
        self.assertEqual(machine.lock_holder(self.lock)[0], "DS2VR")


class Trimmed(Fixture):
    def test_a_clean_close_keeps_the_logs_and_the_pictures_and_not_the_private_copy_of_the_saves(self):
        run = self.lab / "run"
        for name in ("profile/Documents/Game/1234/one.dat", "profile/AppData/Roaming/x", "profile/AppData/Local/NVIDIA/DXCache/y",
                     "profile/AppData/Local/ds2vr/ds2vr.log", "profile/AppData/Local/ds2vr/faults/a.txt", "trials/001-smoke/result.json", "audit.json"):
            (run / name).parent.mkdir(parents=True, exist_ok=True)
            (run / name).write_text("x")
        owner.trim(run)
        left = sorted(path.relative_to(run).as_posix() for path in run.rglob("*") if path.is_file())
        self.assertEqual(left, ["audit.json", "profile/AppData/Local/ds2vr/ds2vr.log", "profile/AppData/Local/ds2vr/faults/a.txt",
                                "trials/001-smoke/result.json"])
        owner.trim(self.lab / "nothing")  # an opening that made no profile


class FocusKept(Fixture):
    def test_the_window_that_had_the_focus_gets_it_back_when_the_game_takes_it(self):
        windows = FakeWindows()
        windows.owners = {7: 100, 9: 555}  # 555 is the game
        focus = owner.Focus(windows)
        windows.front_now = 7
        focus.note()
        windows.front_now = 9
        focus.tend(555)
        self.assertEqual((windows.given, windows.front_now, focus.given), ([7], 7, 1))
        focus.tend(555)  # the person's window has it now
        self.assertEqual((windows.given, focus.given), ([7], 1))
        windows.front_now = 9
        focus.tend(555)  # the game is in front again: the person put it there
        self.assertEqual((windows.given, windows.front_now, focus.given), ([7], 9, 1))

    def test_only_a_mouse_that_moves_is_a_person(self):
        windows, at = owner.Windows(), [5, 5]

        def cursor(point):
            point._obj.x, point._obj.y = at
            return 1

        def rect(_, box):
            box._obj.left, box._obj.top, box._obj.right, box._obj.bottom = 0, 0, 3440, 1440
            return 1

        windows.user = SimpleNamespace(GetCursorPos=cursor, GetForegroundWindow=lambda: 7, GetWindowRect=rect)
        with patch.object(owner.time, "monotonic", side_effect=[10, 11, 12, 13.5]):
            self.assertGreater(windows.idle(), owner.HANDS)  # the first look has nothing to compare with
            self.assertGreater(windows.idle(), owner.HANDS)
            at[0] = 6
            self.assertEqual(windows.idle(), 0)
            self.assertEqual(windows.idle(), 1500)
        with patch.object(owner.time, "monotonic", side_effect=[20, 20.1, 20.2, 20.3]):
            at[:] = 1720, 720  # the game puts the mouse in the middle as it opens a menu
            self.assertGreater(windows.idle(), owner.HANDS)
            at[0] = 1725       # a hand goes on from there
            self.assertEqual(windows.idle(), 0)
            at[:] = 1720, 723
            self.assertEqual(windows.idle(), 0)
            windows.user.GetWindowRect = lambda *_: 0  # no window to ask: any move counts, as before
            at[:] = 1720, 720
            self.assertEqual(windows.idle(), 0)

    def test_the_window_the_person_moves_to_is_the_one_that_gets_it_back(self):
        windows = FakeWindows()
        windows.owners = {7: 100, 8: 101, 9: 555}
        focus = owner.Focus(windows)
        windows.front_now = 7
        focus.note()
        windows.front_now = 8
        focus.tend(555)
        windows.front_now = 9
        focus.tend(555)
        self.assertEqual(windows.given, [8])

    def test_a_window_that_is_gone_or_a_game_with_nothing_before_it_is_left_alone(self):
        windows = FakeWindows()
        windows.owners = {7: 100, 9: 555}
        focus = owner.Focus(windows)
        windows.front_now = 9
        focus.tend(555)  # nothing was noted
        windows.front_now = 7
        focus.tend(555)
        windows.gone.add(7)
        windows.front_now = 9
        focus.tend(555)
        windows.front_now = 0  # no window has the focus
        focus.tend(555)
        self.assertEqual(windows.given, [])


class Watching(Fixture):
    def setUp(self):
        super().setUp()
        self.owner = self.make()
        self.watch = self.owner.guard
        self.watch.child = SimpleNamespace(pid=42)

    def look(self):
        self.watch.last = 0.0  # a look is due
        self.watch()

    def test_nothing_to_end_a_session_that_is_used_and_alone(self):
        self.programs = [42]
        self.look()
        self.app = APP  # Steam knows our own game while our own child runs
        self.look()

    def test_a_game_marco_starts_on_steam_closes_the_session_and_says_which(self):
        self.programs = [42]
        for app in (1, 12345, APP + 1):
            self.app = app
            with self.assertRaisesRegex(owner.Ended, f"another game \\(app {app}\\)"):
                self.look()

    def test_a_ds2_that_is_not_our_child_closes_the_session(self):
        for programs in ([43], [42, 43], [43, 42]):
            self.programs = programs
            with self.assertRaisesRegex(owner.Ended, "not ours"):
                self.look()

    def test_the_stand_in_of_a_loader_test_leaves_the_session_alone_and_marco_s_game_beside_it_does_not(self):
        self.files[43] = self.lab / "build/r24-1234/dev/tests/loader/cases/known/DS2.exe"
        self.programs = [42, 43]
        self.look()
        self.watch.child, self.programs = None, [43]
        self.look()
        elsewhere = self.lab.parent
        for path in (elsewhere / "game/DS2.exe", elsewhere / "lab-of-his/DS2.exe", self.lab / "../game/DS2.exe", None):
            self.programs, self.files[44] = [43, 44], path
            with self.assertRaisesRegex(owner.Ended, "not ours"):
                self.look()

    def test_a_stand_in_that_ended_before_its_file_was_read_is_nobody_s_game(self):
        def gone(_):
            self.programs = [42]

        self.programs = [42, 43]
        with patch.object(machine, "program", gone):
            self.look()

    def test_before_the_child_exists_any_ds2_is_marco_s(self):
        self.watch.child = None
        self.programs = [43]
        with self.assertRaisesRegex(owner.Ended, "not ours"):
            self.look()
        self.programs, self.app = [], APP  # our own app lingering after our own game ended: free() waits for it
        self.look()

    def test_the_look_is_only_taken_once_a_second_but_the_close_budget_stays_inside_thirty(self):
        self.programs, self.app = [42], 99
        self.watch.last = time.monotonic()
        self.watch()  # too soon to look
        self.watch.last = time.monotonic() - owner.LOOK
        with self.assertRaises(owner.Ended):
            self.watch()
        self.assertLessEqual(owner.LOOK + runner.REST + 1 + 2 + runner.GRACE + 10, 30)  # look, rest, viewpoint, XR, window, end

    def test_close_standing_permission_and_a_changed_one_end_the_session(self):
        with self.subTest("close"):
            (self.lab / "close").touch()
            with self.assertRaisesRegex(owner.Ended, "close was requested"):
                self.watch()
            (self.lab / "close").unlink()
        with self.subTest("changed"):
            runner.standing(self.lab, "other words")
            with self.assertRaisesRegex(owner.Ended, "changed"):
                self.watch()
        with self.subTest("removed"):
            runner.standing(self.lab, "off")
            with self.assertRaisesRegex(owner.Ended, "no standing permission"):
                self.watch()

    def test_another_holder_of_the_screen_ends_the_session_but_marco_does_not(self):
        self.lock.write_text("MARCO 9999999999")
        self.watch()
        self.lock.write_text("SOMEONE 9999999999")
        with self.assertRaisesRegex(owner.Ended, "SOMEONE"):
            self.watch()

    def test_ten_minutes_without_use_and_four_hours_end_the_session(self):
        self.watch()
        self.ago("session.used", owner.IDLE - 5)
        self.watch()
        self.ago("session.used", owner.IDLE + 1)
        with self.assertRaisesRegex(owner.Ended, "600 seconds"):
            self.watch()
        self.ago("session.used", 0)
        self.owner.started -= owner.LIMIT
        with self.assertRaisesRegex(owner.Ended, "four hours"):
            self.watch()

    def test_the_focus_is_tended_only_while_the_game_is_opening(self):
        windows = self.windows
        windows.owners = {7: 1, 9: 42}
        windows.front_now = 7
        self.owner.focus.note()
        windows.front_now = 9
        self.watch()
        self.assertEqual(windows.given, [7])
        windows.front_now = 9
        self.owner.ready = time.monotonic()
        self.watch()
        self.assertEqual(windows.given, [7])

    def test_one_constant_leaves_the_focus_to_the_game(self):
        windows = self.windows
        windows.owners = {7: 1, 9: 42}
        windows.front_now = 7
        self.owner.focus.note()
        windows.front_now = 9
        with patch.object(owner, "GIVE_FOCUS_BACK", False):
            self.watch()
        self.assertEqual(windows.given, [])
        self.assertTrue(owner.GIVE_FOCUS_BACK)  # and it is on by default


class Reopening(Fixture):
    def keep(self, *steps, scene=None):
        """Each step is one opening: an exception to raise or an Ended to return, and for how long the game was ready."""
        made, results = self.make(scene), iter(steps)

        def opening():
            what, healthy = next(results)
            made.ready = time.monotonic() - healthy if healthy else 0.0
            if isinstance(what, owner.Ended):
                return what
            raise what

        with patch.object(made, "opening", opening):
            return made, made.keep_open()

    def test_a_crash_opens_again_three_times_in_a_row_and_then_gives_up(self):
        crash = (game.NoGame("the game closed the connection"), 0)
        with self.assertRaisesRegex(machine.Failed, "failed again after 3 reopenings"):
            self.keep(*[crash] * 4)
        _, answer = self.keep(crash, (jobs.Stalled("75 seconds without progress"), 0), crash, (owner.Ended("idle"), 5))
        self.assertEqual(answer, {"ok": True, "closed": "idle"})

    def test_ten_healthy_minutes_start_the_count_over(self):
        crash, after_a_long_run = (game.NoGame("gone"), 0), (game.NoGame("gone"), owner.HEALTHY + 1)
        _, answer = self.keep(crash, crash, after_a_long_run, crash, (owner.Ended("close was requested"), 5))
        self.assertEqual(answer["closed"], "close was requested")
        with self.assertRaisesRegex(machine.Failed, "failed again"):
            self.keep(crash, crash, (game.NoGame("gone"), owner.HEALTHY - 5), crash, (owner.Ended("x"), 0))

    def test_a_failure_that_is_not_a_crash_is_never_retried(self):
        with self.assertRaisesRegex(machine.Failed, "folders differ"):
            self.keep((machine.Failed("folders differ: saves changed"), 0), (owner.Ended("never reached"), 0))

    def test_a_scene_asked_for_reopens_with_it_and_is_not_counted_as_a_failure(self):
        crash = (game.NoGame("gone"), 0)
        made, answer = self.keep(crash, crash, (owner.Ended("scene a was asked for", "a"), 5), crash, crash,
                                 (owner.Ended("scene b was asked for", "b"), 5), (owner.Ended("idle"), 5))
        self.assertEqual((made.scene, answer["closed"]), ("b", "idle"))

    def test_a_game_that_never_got_ready_leaves_the_reason_for_whoever_waits(self):
        made = self.make()
        made.claim = lambda: None
        with patch.object(made, "keep_open", return_value={"ok": True, "closed": "Steam is running another game (app 5)"}):
            made.run_forever()
        tombstone = json.loads((self.lab / "session.json").read_text())
        self.assertEqual((tombstone["state"], tombstone["why"]), ("closing", "Steam is running another game (app 5)"))
        self.assertFalse((self.lab / "active.json").exists())
        made.opened = True
        with patch.object(made, "keep_open", return_value={"ok": True, "closed": "idle"}):
            made.run_forever()
        self.assertFalse((self.lab / "session.json").exists())


class Claiming(Fixture):
    def claim(self):
        made = owner.Owner(self.settings, None)
        made.claim()
        return made

    def test_the_marker_names_the_standing_permission_and_this_process_and_clears_old_requests(self):
        (self.lab / "close").touch()
        (self.lab / "scene.json").write_text("{}")
        made = self.claim()
        marker = json.loads((self.lab / "active.json").read_text())
        self.assertEqual(marker, {"words": "Marco's words", "date": machine.standing(self.lab)["date"],
                                  "standing": True, "owner": {"pid": os.getpid(), "created": machine.process_created(os.getpid())}})
        self.assertEqual(made.marker, marker)
        self.assertFalse((self.lab / "close").exists() or (self.lab / "scene.json").exists())

    def test_nothing_is_claimed_without_the_standing_permission_or_with_a_game_in_hand(self):
        runner.standing(self.lab, "off")
        with self.assertRaisesRegex(machine.Failed, "no standing permission"):
            self.claim()
        self.assertFalse((self.lab / "active.json").exists())
        runner.standing(self.lab, "again")
        self.lock.write_text("SOMEONE 9999999999")
        with self.assertRaisesRegex(machine.Failed, "SOMEONE"):
            self.claim()

    def test_a_living_owner_and_a_session_opened_by_hand_are_never_taken_over(self):
        alive = {"words": "w", "owner": {"pid": os.getpid(), "created": machine.process_created(os.getpid())}}
        for text in (json.dumps(alive), json.dumps({"words": "attended", "child": {"pid": 1}}), "{", "[]"):
            (self.lab / "active.json").write_text(text)
            with self.assertRaises(machine.Failed):
                self.claim()
            self.assertEqual((self.lab / "active.json").read_text(), text)

    def test_an_owner_whose_game_is_gone_is_waited_for_and_one_with_a_game_is_not(self):
        me = {"pid": os.getpid(), "created": machine.process_created(os.getpid())}
        active = self.lab / "active.json"
        active.write_text(json.dumps({"words": "w", "owner": me, "child": {"pid": 1, "created": 1}}))
        later = threading.Timer(0.6, active.unlink)
        later.start()
        self.addCleanup(later.join)
        began = time.monotonic()
        self.assertEqual(self.claim().marker["owner"]["pid"], os.getpid())
        self.assertGreater(time.monotonic() - began, 0.4)
        self.assertNotIn("child", json.loads(active.read_text()))
        for child, patience in ((me, 8), ({"pid": 1, "created": 1}, 0.3)):  # its game runs, or it never gets done
            active.write_text(json.dumps({"words": "w", "owner": me, "child": child}))
            began = time.monotonic()
            with patch.object(owner, "SETTLING", patience), self.assertRaisesRegex(machine.Failed, "already running"):
                self.claim()
            self.assertLess(time.monotonic() - began, 5)

    def test_the_marker_of_a_dead_owner_is_settled_before_the_new_owner_claims(self):
        dead = subprocess.Popen([sys.executable, "-c", "pass"])
        created = machine.process_created(dead.pid) or 1
        dead.wait()
        (self.lab / "active.json").write_text(json.dumps({"words": "w", "owner": {"pid": dead.pid, "created": created}}))
        with patch.object(owner.install, "command", return_value=0) as remove:
            made = self.claim()
        remove.assert_called_once_with("remove", machine)
        self.assertEqual(json.loads((self.lab / "active.json").read_text())["owner"]["pid"], os.getpid())
        self.assertEqual(made.marker["owner"]["pid"], os.getpid())


class Recovering(Fixture):
    """A dead owner left its marker, its run folder and perhaps its game."""

    def setUp(self):
        super().setUp()
        base = self.lab.parent
        self.game, self.saves = base / "game", base / "personal"
        self.game.mkdir()
        self.saves.mkdir()
        (self.game / "fake.exe").write_text("program")
        (self.saves / "slot").write_text("safe")
        self.record = {"game": {"exe": "fake.exe", "processes": ["fake.exe"], "save_dir": str(self.saves),
                                "install_folder": "personal"}, "mod": {"loader": "version.dll"}}
        self.run = self.lab / "evidence/game/20261217-100000"
        self.run.mkdir(parents=True)
        runner.inventory(self.game, self.run / "before.json", self.lab / "game-archives.json")
        self.backup, _, _, _ = saves.backup(self.saves, self.lab / "saves", lambda: [])
        (self.run / "backup.json").write_text(json.dumps({"backup": self.backup}))
        (self.run / "graphics.json").write_text(json.dumps({"Fullscreen": [4, 1]}))
        dead = subprocess.Popen([sys.executable, "-c", "pass"])
        created = machine.process_created(dead.pid) or 1
        dead.wait()
        self.active = self.lab / "active.json"
        self.stale = {"words": "w", "standing": True, "run": self.run.name, "owner": {"pid": dead.pid, "created": created}}
        self.active.write_text(json.dumps(self.stale))
        self.options = {"Fullscreen": [4, 1]}
        for target, name, value in ((machine, "graphics", lambda record: self.options),
                                    (runner, "steam_index", lambda save, record: 1)):
            patcher = patch.object(target, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        remove = patch.object(runner.install, "command", return_value=0)
        self.removed = remove.start()
        self.addCleanup(remove.stop)
        self.settings["game_dir"] = str(self.game)

    def recover(self):
        owner.recover(self.settings, self.record, self.active)

    def refused(self, *what):
        with self.assertRaisesRegex(machine.Failed, "differ"):
            self.recover()
        self.assertTrue(saves.flag(self.lab / "saves", self.backup).exists())
        self.assertFalse(self.active.exists())  # the mod is out; the refusal is the report
        return json.loads((self.run / "audit.json").read_text())

    def test_the_same_removal_and_comparisons_run_and_the_audit_says_what_was_compared(self):
        self.recover()
        self.removed.assert_called_once_with("remove", machine)
        audit = json.loads((self.run / "audit.json").read_text())
        self.assertEqual({k: audit[k] for k in ("installation", "saves", "graphics", "steam_index")},
                         {"installation": "same", "saves": "same", "graphics": "same", "steam_index": 1})
        self.assertFalse(self.active.exists())

    def test_a_changed_save_refuses_and_flags_the_backup(self):
        (self.saves / "slot").write_text("changed")
        self.assertEqual(self.refused()["saves"]["replace"], ["slot"])

    def test_a_game_folder_that_is_not_as_it_was_refuses(self):
        (self.game / "version.dll").write_text("left behind")
        self.assertEqual(self.refused()["installation"], "differs")

    def test_changed_graphics_options_are_reported_like_a_changed_save(self):
        self.options["Fullscreen"] = [4, 0]
        self.assertEqual(self.refused()["graphics"], {"Fullscreen": [[4, 1], [4, 0]]})

    def test_a_steam_index_that_no_longer_matches_is_reported_like_a_changed_save(self):
        with patch.object(runner, "steam_index", return_value="Steam cache differs from disk"):
            self.assertEqual(self.refused()["steam_index"], "Steam cache differs from disk")

    def test_a_failed_removal_refuses_and_still_looks_at_the_saves(self):
        self.removed.return_value = 1
        (self.saves / "slot").write_text("changed")
        with self.assertRaisesRegex(machine.Failed, "removal failed.*saves changed"):
            self.recover()
        self.assertTrue(json.loads((self.run / "audit.json").read_text())["installation"].startswith("not compared"))

    def test_an_owner_that_died_before_there_was_anything_to_compare_only_removes(self):
        for name in ("before.json", "backup.json"):
            (self.run / name).unlink()
        self.recover()
        self.removed.assert_called_once_with("remove", machine)
        self.assertFalse(self.active.exists() or (self.run / "audit.json").exists())

    def test_a_run_name_that_leads_elsewhere_is_not_followed_even_to_a_folder_that_looks_like_a_run(self):
        outside = self.lab / "outside"
        shutil.copytree(self.run, outside)
        self.active.write_text(json.dumps(dict(self.stale, run="../../outside")))
        self.recover()
        self.assertFalse((outside / "audit.json").exists())
        self.removed.assert_called_once_with("remove", machine)

    def test_the_game_the_dead_owner_left_is_closed_but_never_a_process_that_reused_its_number(self):
        child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
        self.addCleanup(child.kill)
        made = machine.process_created(child.pid)
        self.active.write_text(json.dumps(dict(self.stale, child={"pid": child.pid, "created": made + 1})))
        with patch.object(runner, "GRACE", 0.1):
            self.recover()
        self.assertIsNone(child.poll())  # the number lives, but it is not the process the owner started
        self.active.write_text(json.dumps(dict(self.stale, child={"pid": child.pid, "created": made})))
        with patch.object(runner, "GRACE", 0.1):
            self.recover()
        child.wait(5)
        self.assertEqual(child.returncode, 1)


class Adoption(unittest.TestCase):
    def test_an_adopted_game_is_waited_for_and_ended_by_number_and_creation_time(self):
        child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
        self.addCleanup(child.kill)
        adopted = owner.Adopted(child.pid, machine.process_created(child.pid))
        self.assertIsNone(adopted.poll())
        with self.assertRaises(subprocess.TimeoutExpired):
            adopted.wait(0.2)
        adopted.terminate()
        adopted.wait(5)
        self.assertEqual(adopted.poll(), 0)


if __name__ == "__main__":
    unittest.main()
