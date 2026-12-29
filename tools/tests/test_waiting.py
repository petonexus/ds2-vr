"""Closing the game and waiting for it: the mod rests first, and a game that goes is noticed at once."""
import inspect
import json
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import game
import jobs
import machine
import runner


class Closing(unittest.TestCase):
    def test_failure_after_close_keeps_the_exit_code_with_the_run(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            child = SimpleNamespace(pid=42, returncode=0xC0000409, poll=lambda: 0xC0000409)
            result = root / "exit.json"
            with patch("builtins.print"):
                runner.finish_child(child, root / "active.json", {}, root / "stopping", False, None, None,
                                    exit_path="failure", exit_record=result)
            self.assertEqual(json.loads(result.read_text()), {
                "pid": 42, "origin": "failure", "close": "already exited", "code": 3221226505, "hex": "0xC0000409"
            })

    def test_exit_record_error_does_not_skip_steam_verification(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            child = SimpleNamespace(pid=42, returncode=0, poll=lambda: 0)
            with patch("builtins.print"), patch.object(runner, "steam_restart", return_value=True) as restart:
                with self.assertRaisesRegex(machine.Failed, "Steam took over"):
                    runner.finish_child(child, root / "active.json", {}, root / "stopping", True, root / "steam", None,
                                        exit_path="controller stop", exit_record=root)
                restart.assert_called_once_with(root / "steam")

    def test_the_owner_lets_the_mod_rest_first_and_revokes_what_it_published(self):
        with tempfile.TemporaryDirectory() as folder:
            active, stop = Path(folder) / "active.json", Path(folder) / "stopping"
            approval, child, actions = {"words": "w", "standing": True}, SimpleNamespace(pid=42, returncode=0, poll=lambda: None), []
            active.write_text(json.dumps(dict(approval, child={"pid": 42})))

            def ask(words, pid, patience=5):
                self.assertIn("child", json.loads(active.read_text()))
                actions.append(" ".join(words[:2]))
                return {"ok": True}

            def close(process, grace):
                self.assertNotIn("child", json.loads(active.read_text()))
                actions.append(f"close {grace}")

            with patch.object(runner.game, "ask", ask), patch.object(runner, "close", close), patch("builtins.print"):
                runner.finish_child(child, active, approval, stop, True, None, None)
            self.assertEqual(actions, ["vr rest", "viewpoint end", f"close {runner.GRACE}"])
            self.assertTrue(stop.exists())

    def test_a_mod_that_does_not_rest_cannot_hold_the_close_back(self):
        with tempfile.TemporaryDirectory() as folder:
            active = Path(folder) / "active.json"
            child, closed = SimpleNamespace(pid=42, returncode=0, poll=lambda: None), []
            for reply in ({"ok": False, "why": "the session is still letting go of the game"}, game.NoGame("gone"), "hang"):
                def ask(words, pid, patience=5):
                    if words[0] == "vr":
                        if reply == "hang":
                            time.sleep(30)
                        if isinstance(reply, Exception):
                            raise reply
                        return reply
                    return {"ok": True}

                with self.subTest(reply=reply), patch.object(runner.game, "ask", ask), patch.object(runner, "REST", 0.3), \
                        patch.object(runner, "close", lambda process, grace: closed.append(grace)), patch("builtins.print"):
                    runner.finish_child(child, active, {}, Path(folder) / "stopping", True, None, None)
                self.assertEqual(closed[-1], runner.GRACE)

    def test_a_game_that_goes_while_the_mod_rests_is_not_waited_for(self):
        with tempfile.TemporaryDirectory() as folder:
            child, never = Child(), threading.Event()
            self.addCleanup(never.set)

            def ask(words, pid, patience=5):
                if words[0] == "vr":
                    never.wait(30)
                return {"ok": True}

            threading.Timer(0.3, lambda: setattr(child, "returncode", 0)).start()
            started = time.monotonic()
            with patch.object(runner.game, "ask", ask), patch.object(runner, "REST", 5), patch.object(runner, "close"), \
                    patch("builtins.print"):
                runner.finish_child(child, Path(folder) / "active.json", {}, Path(folder) / "stopping", True, None, None)
            self.assertLess(time.monotonic() - started, 2)

    def test_launcher_closing_live_headset_returns_xr_before_the_view_and_window(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            child = SimpleNamespace(pid=42, returncode=0, poll=lambda: None)
            calls = []

            def ask(words, pid, patience=5):
                self.assertEqual(pid, child.pid)
                self.assertFalse((root / "stop").exists())
                calls.append(" ".join(words))
                return {"ok": True}

            with patch.object(runner.game, "ask", ask), patch.object(runner, "close") as close, patch("builtins.print"):
                runner.finish_child(child, root / "active.json", {"headset": True}, root / "stop", False, None, None,
                                    exit_path="controller stop")
            self.assertEqual(calls, ["vr rest", "viewpoint end"])
            self.assertTrue((root / "stop").exists())
            close.assert_called_once_with(child, runner.GRACE)

    def test_an_attended_game_is_closed_as_before_with_no_rest(self):
        with tempfile.TemporaryDirectory() as folder:
            asked, child = [], SimpleNamespace(pid=42, returncode=0, poll=lambda: None)

            def ask(words, pid, patience=5):
                asked.append(words[0])
                return {"ok": True}

            with patch.object(runner.game, "ask", ask), patch.object(runner, "close") as close, patch("builtins.print"):
                runner.finish_child(child, Path(folder) / "active.json", {}, Path(folder) / "stop", False, None, None)
            self.assertEqual(asked, ["viewpoint"])
            close.assert_called_once_with(child)

    def test_what_a_crash_leaves_behind_is_gone_before_the_mod_is_taken_out(self):
        record = {"game": {"processes": ["game.exe"], "helpers": ["reporter.exe", "video.exe"]}}
        games, helpers = [8], {7: 42, 6: 7, 5: 900, 71: 70, 61: 71}  # 42 was our game; 900 is gone; 70 is somebody's game
        running = {7, 6, 5, 70, 71, 61}

        def stop(pid, created):
            self.assertEqual(created, pid + 100)
            running.discard(pid)
            helpers.pop(pid)
            threading.Timer(0.3, games.clear).start()  # the copy that Windows keeps goes by itself, later

        with patch.object(machine, "pids", lambda names: list(games)), patch.object(machine, "parents", lambda names: dict(helpers)), \
                patch.object(machine, "process_created", lambda pid: pid + 100 if pid in running else None), \
                patch.object(machine, "stop_process", side_effect=stop) as ended:
            runner.sweep(42, record, patience=5, polite=0)
            self.assertEqual({call.args[0] for call in ended.call_args_list}, {7, 6, 5})
            self.assertEqual((games, helpers), ([], {71: 70, 61: 71}))  # those of the other game are left alone
            games.append(9)  # somebody else's game is not waited for without end
            started = time.monotonic()
            runner.sweep(42, record, patience=0.5)
            self.assertLess(time.monotonic() - started, 2)
            self.assertEqual(ended.call_count, 3)

    def test_the_whole_close_fits_in_the_thirty_seconds_marco_was_promised(self):
        self.assertLessEqual(runner.REST + 1 + runner.GRACE + 10, 29)  # rest, viewpoint, the window, the end
        self.assertGreaterEqual(runner.CLOSE_RESERVE, 29)


class Child:
    """The game's process: running until it is given an exit code."""

    def __init__(self, code=None):
        self.pid, self.returncode, self.ended = 42, code, False

    def poll(self):
        return self.returncode

    def terminate(self):
        self.ended, self.returncode = True, 1

    def wait(self, timeout=None):
        return self.returncode


class Watching(unittest.TestCase):
    def leaves_after(self, child, rounds):
        """A sleep that lets the game leave, with exit code 0, after this many rounds of the monitor (a tenth of a second
        each, so that a wait for a window to go away has time to count)."""
        left, wait = [rounds], time.sleep

        def sleep(_):
            wait(0.1)
            left[0] -= 1
            if not left[0]:
                child.returncode = 0
        return sleep

    def test_reply_pipe_closes_just_before_the_process(self):
        from contextlib import nullcontext
        from ctypes import WinError
        from unittest.mock import Mock

        for code, winerror in ((0, 109), (0, None), (3, 109), (None, 109), (0, 5)):
            with self.subTest(code=code, winerror=winerror):
                child, pipe = Child(), Mock()
                pipe.write.side_effect = len
                seen = []
                clock = [100.0]

                def read(count):
                    seen.append(count)
                    if winerror:
                        raise WinError(winerror)
                    return b""

                def step(delay):
                    clock[0] += delay
                    child.returncode = code

                pipe.read.side_effect = read
                with (patch.object(runner, "has_window", return_value=True), patch.object(game, "running", return_value=[42]),
                      patch.object(game, "_connect", return_value=nullcontext(pipe)), patch.object(game, "_server_pid", return_value=42),
                      patch.object(game, "_read_size", return_value=16), patch.object(time, "sleep", step),
                      patch.object(time, "monotonic", side_effect=lambda: clock[0])):
                    if code is None or winerror == 5:
                        with self.assertRaises(game.NoGame):
                            runner.monitor(child, lambda: None)
                    elif code:
                        with self.assertRaisesRegex(jobs.Stalled, "game exited with 3"):
                            runner.monitor(child, lambda: None)
                    else:
                        runner.monitor(child, lambda: None)
                self.assertEqual(seen, [16])
                self.assertFalse(child.ended)

    def test_the_monitor_sees_every_answer_and_a_long_job_of_the_observer_is_not_a_stall(self):
        child, slow, seen = Child(), time.sleep, []

        def observe(status):
            seen.append(status["frames"])
            if len(seen) == 1:
                slow(0.6)  # longer than the budget below
                return True
            return False

        with (patch.object(jobs, "STALL", 0.5), patch.object(runner.game, "running", return_value=[42]),
              patch.object(runner.game, "ask", return_value=dict(frames=1, running=True)),
              patch.object(time, "sleep", self.leaves_after(child, 3))):
            runner.monitor(child, lambda: None, observe=observe)
        self.assertEqual(seen, [1, 1, 1])

    def test_without_that_word_the_same_wait_is_a_stall(self):
        child, slow = Child(), time.sleep

        def observe(status):
            slow(0.6)

        with (patch.object(jobs, "STALL", 0.5), patch.object(runner.game, "running", return_value=[42]),
              patch.object(runner.game, "ask", return_value=dict(frames=1, running=True)),
              patch.object(time, "sleep", self.leaves_after(child, 3)),
              self.assertRaisesRegex(machine.Failed, "without progress")):
            runner.monitor(child, lambda: None, observe=observe)

    def test_a_game_that_exits_while_its_status_is_asked_is_noticed_at_once_not_after_the_stall(self):
        for code, outcome in ((0, None), (3, "game exited with 3")):
            child, never = Child(), threading.Event()
            self.addCleanup(never.set)

            def hang(words, pid, patience=5):
                threading.Timer(0.3, lambda: setattr(child, "returncode", code)).start()  # the person closes the game
                never.wait(30)  # and nobody answers
                return {}

            started = time.monotonic()
            with patch.object(jobs, "STALL", 20), patch.object(runner.game, "running", return_value=[42]), \
                    patch.object(runner.game, "ask", hang):
                if outcome:
                    with self.assertRaisesRegex(machine.Failed, outcome):
                        runner.monitor(child, lambda: None)
                else:
                    runner.monitor(child, lambda: None)
            self.assertLess(time.monotonic() - started, 2, code)

    def test_a_wait_that_is_overtaken_by_the_exit_of_the_game_ends_within_a_quarter_of_a_second(self):
        child, never = Child(), threading.Event()
        self.addCleanup(never.set)
        exited_at = None

        def leave():
            nonlocal exited_at
            exited_at = time.monotonic()
            child.returncode = 0

        def blocked():
            threading.Timer(0.3, leave).start()
            never.wait(30)

        with self.assertRaises(jobs.Exited):
            jobs.wait(blocked, lambda: None, time.monotonic() + 20, child)
        # Timer delivery itself can run late under load. The response budget starts at the actual exit.
        self.assertLess(time.monotonic() - exited_at, 0.35)
        asked = []
        with self.assertRaises(jobs.Exited):  # already gone: the question is not even asked
            jobs.wait(lambda: asked.append(1), lambda: None, time.monotonic() + 20, child)
        time.sleep(0.2)
        self.assertEqual(asked, [])
        child.returncode = None
        self.assertEqual(jobs.wait(lambda: "answer", lambda: None, time.monotonic() + 5, child), "answer")

    def test_a_game_that_closed_its_window_and_does_not_leave_is_ended_after_ten_seconds(self):
        child, windows = Child(), iter([True, True])  # a window, and then none
        started = time.monotonic()
        with patch.object(runner, "EXIT_WAIT", 0.6), patch.object(runner, "has_window", lambda pid: next(windows, False)), \
                patch.object(runner.game, "running", return_value=[]):
            runner.monitor(child, lambda: None)  # returns as if the game had left by itself
        self.assertTrue(child.ended)
        self.assertLess(time.monotonic() - started, 3)
        self.assertEqual(runner.EXIT_WAIT, 10)

    def test_a_game_that_never_showed_a_window_is_not_ended_for_having_none(self):
        child = Child()
        with patch.object(runner, "EXIT_WAIT", 0.2), patch.object(runner, "has_window", lambda pid: False), \
                patch.object(runner.game, "running", return_value=[]), \
                patch.object(time, "sleep", self.leaves_after(child, 8)):
            runner.monitor(child, lambda: None)
        self.assertFalse(child.ended)

    def test_the_queue_is_gone_and_its_stall_budget_is_not(self):
        for name in ("process", "validate", "folders", "COMMANDS"):
            self.assertFalse(hasattr(jobs, name), name)
        self.assertEqual((jobs.STALL, jobs.Stalled.__mro__[1]), (75, machine.Failed))
        self.assertTrue(callable(jobs.wait))
        self.assertEqual(list(inspect.signature(runner.monitor).parameters), ["child", "guard", "stats", "observe"])
