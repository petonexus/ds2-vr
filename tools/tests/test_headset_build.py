"""A confirmed headset opening must use this checkout's current pair of development DLLs."""
import json
import sys
import tempfile
import time
import unittest
import winreg
from pathlib import Path
from unittest.mock import ANY, Mock, call, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import runner
import session
import turn
from launcher import app


class Prepared(Exception):
    """Stop at the boundary before the backup and installation."""


class HeadsetBuild(unittest.TestCase):
    def setUp(self):
        root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.lab = root / "lab"
        self.lab.mkdir()
        self.screen = self.lab / "screen"
        self.screen.write_text("MARCO 9999999999")
        self.settings = dict(lab_dir=str(self.lab), game_dir=str(root / "fixture"), screen_lock=str(self.screen))
        self.window, self.active = self.lab / "window.json", self.lab / "active.json"
        self.approval = dict(words="fixture", end=time.time() + 300, headset=True, open_only=True,
                             reservation=machine.reservation_id(self.screen))
        self.window.write_text(json.dumps(self.approval))
        checkout = root / "checkout"
        checkout.mkdir()
        self.enterContext(patch.object(machine, "ROOT", checkout))
        record = dict(game=dict(exe="fixture.exe"), mod=dict(loader="version.dll"))
        self.enterContext(patch.object(machine, "game_record", return_value=record))
        base = machine.build_dir(checkout, self.settings) / "dev"
        self.files = [base / "loader/version.dll", base / "mod/ds2vr_mod.dll"]
        for path in self.files:
            path.parent.mkdir(parents=True)
            path.write_text("old")
        self.take = self.enterContext(patch.object(turn, "take"))
        self.output = self.enterContext(patch("builtins.print"))
        self.enterContext(patch.object(runner, "offline"))
        self.tools = self.enterContext(patch.object(machine, "toolchain", return_value=({}, {})))
        self.build = self.enterContext(patch.object(session.native, "Build"))
        self.new_run = self.enterContext(patch.object(machine, "new_run"))
        self.prepare = self.enterContext(patch.object(runner, "prepared", side_effect=Prepared))
        self.launch = self.enterContext(patch.object(runner.subprocess, "Popen", side_effect=AssertionError("launch")))

    def open(self, sources=True):
        if sources:
            (machine.ROOT / "src/loader").mkdir(parents=True, exist_ok=True)
            (machine.ROOT / "src/loader/CMakeLists.txt").touch()
            (machine.ROOT / "CMakeLists.txt").touch()
        return runner.session(self.settings, headset=True)

    def test_the_waiting_bench_is_closed_before_building_both_dlls_for_this_turn(self):
        def build(targets):
            self.assertFalse(self.window.exists())
            self.assertEqual(json.loads(self.active.read_text()), self.approval)
            self.prepare.assert_not_called()
            closed.assert_called_once()
            self.take.return_value.__exit__.assert_not_called()

        self.build.return_value.build.side_effect = build
        with patch.object(session, "served", return_value=True), patch.object(session, "close_open") as closed:
            with self.assertRaises(Prepared):
                self.open()
        self.take.assert_called_once_with(self.lab, "marco:headset", first=True, wait=ANY)
        self.build.assert_called_once_with("dev", self.settings, {}, {})
        self.assertEqual(self.build.return_value.mock_calls, [
            call.lock(), call.lock().__enter__(), call.configure(), call.build(["loader_dll", "mod_dll"]),
            call.lock().__exit__(None, None, None)])
        self.take.return_value.__exit__.assert_called_once()

    def test_his_click_waits_for_a_bench_that_still_keeps_its_shaders(self):
        with patch.object(session, "served", return_value=True), patch.object(session, "close_open") as closed:
            with self.assertRaises(Prepared):
                self.open()
        self.assertGreater(closed.call_args.args[1] - time.monotonic(), 75)

    def test_a_clean_checkout_can_build_and_must_have_both_outputs(self):
        self.files[1].unlink()
        with self.assertRaisesRegex(machine.Failed, "both DLLs"):
            self.open()
        self.build.return_value.build.assert_called_once()
        self.prepare.assert_not_called()
        self.assertFalse(self.window.exists() or self.active.exists())

    def test_a_package_without_sources_still_uses_its_prebuilt_files(self):
        with self.assertRaises(Prepared):
            self.open(sources=False)
        self.tools.assert_not_called()
        self.build.assert_not_called()

    def test_a_changed_screen_hold_while_waiting_for_the_build_lock_stops_the_build(self):
        lock = self.build.return_value.lock.return_value
        lock.__enter__.side_effect = lambda: self.screen.write_text("MARCO 9999999998")
        with self.assertRaisesRegex(machine.Failed, "original screen reservation"):
            self.open()
        self.build.return_value.configure.assert_not_called()
        self.build.return_value.build.assert_not_called()
        self.new_run.assert_not_called()
        self.assertFalse(self.window.exists() or self.active.exists())

    def test_a_failed_build_consumes_the_click_without_falling_back_to_old_files(self):
        self.build.return_value.build.side_effect = machine.Failed("link failed")
        with self.assertRaisesRegex(machine.Failed, "link failed"):
            self.open()
        self.new_run.assert_not_called()
        self.prepare.assert_not_called()
        self.launch.assert_not_called()
        self.assertFalse(self.window.exists() or self.active.exists())
        self.assertEqual(machine.reservation_id(self.screen), self.approval["reservation"])
        with self.assertRaisesRegex(machine.Failed, "no window"):
            self.open()
        self.build.assert_called_once()

    def test_an_unchecked_layer_enabled_during_build_stops_before_install(self):
        layers = []
        self.build.return_value.build.side_effect = lambda _: layers.append(
            ("XR_APILAYER_XRFrameBridge.json", 0, winreg.REG_DWORD))
        self.prepare.side_effect = AssertionError("reached installation preparation after OFXR was enabled")
        with patch.object(runner.os, "environ", {"DS2VR_LAUNCHER_OFXR": "0"}), \
                patch.object(runner.ofxr.Tray, "layer_values", return_value=layers):
            with self.assertRaisesRegex(machine.Failed, "OFXR"):
                self.open()
        self.new_run.assert_not_called()
        self.prepare.assert_not_called()
        self.launch.assert_not_called()
        self.assertFalse(self.window.exists() or self.active.exists())

    def test_the_log_names_the_dlls_before_a_slow_build_starts(self):
        self.tools.side_effect = machine.Failed("no compiler")
        with self.assertRaisesRegex(machine.Failed, "no compiler"):
            self.open()
        self.assertIn(call("Checking the loader and mod for this opening...", flush=True), self.output.call_args_list)
        self.new_run.assert_not_called()

    def test_a_long_build_cannot_outlive_the_click(self):
        with patch.object(time, "time", return_value=self.approval["end"] - 60) as clock:
            self.build.return_value.build.side_effect = lambda _: setattr(clock, "return_value", self.approval["end"])
            with self.assertRaisesRegex(machine.Failed, "time to close"):
                self.open()
        self.new_run.assert_not_called()
        self.prepare.assert_not_called()

    def test_a_close_requested_during_the_build_is_observed_before_the_backup(self):
        stop = self.lab / "close"
        self.build.return_value.build.side_effect = lambda _: stop.touch()
        self.assertEqual(self.open(), {"ok": True})
        self.new_run.assert_not_called()
        self.prepare.assert_not_called()
        self.assertFalse(stop.exists() or self.active.exists() or self.window.exists())

    def test_an_unapproved_headset_request_neither_stops_the_bench_nor_builds(self):
        self.window.unlink()
        with patch.object(session, "served", return_value=True), patch.object(session, "close_open") as closed:
            with self.assertRaisesRegex(machine.Failed, "no window"):
                self.open()
        self.take.assert_not_called()
        closed.assert_not_called()
        self.tools.assert_not_called()
        self.prepare.assert_not_called()

    def test_a_window_that_runs_down_in_the_queue_cannot_displace_the_bench(self):
        with patch.object(time, "time", return_value=self.approval["end"] - 100) as clock, \
                patch.object(session, "served", return_value=True), patch.object(session, "close_open") as closed:
            self.take.return_value.__enter__.side_effect = lambda: setattr(clock, "return_value", self.approval["end"] - 15)
            with self.assertRaisesRegex(machine.Failed, "time to close"):
                self.open()
        closed.assert_not_called()
        self.tools.assert_not_called()
        self.take.return_value.__exit__.assert_called_once()

    def test_the_turn_wait_ends_in_time_for_shutdown_and_a_timeout_leaves_the_bench_alone(self):
        self.take.return_value.__enter__.side_effect = machine.Failed("no turn")
        with patch.object(time, "time", return_value=self.approval["end"] - 90), \
                patch.object(session, "served", return_value=True), patch.object(session, "close_open") as closed:
            with self.assertRaisesRegex(machine.Failed, "no turn"):
                self.open()
        self.assertEqual(self.take.call_args.kwargs.get("wait"), 90 - runner.CLOSE_RESERVE)
        closed.assert_not_called()
        self.tools.assert_not_called()
        self.assertFalse(self.active.exists())

    def test_another_click_during_the_wait_does_not_let_this_request_close_the_bench(self):
        other = dict(self.approval, end=self.approval["end"] + 60)
        self.take.return_value.__enter__.side_effect = lambda: self.window.write_text(json.dumps(other))
        with patch.object(session, "served", return_value=True), patch.object(session, "close_open") as closed:
            with self.assertRaisesRegex(machine.Failed, "window changed"):
                self.open()
        closed.assert_not_called()
        self.tools.assert_not_called()
        self.assertEqual(json.loads(self.window.read_text()), other)

    def test_another_click_during_bench_shutdown_is_not_consumed_by_the_first_request(self):
        other = dict(self.approval, end=self.approval["end"] + 60)
        with patch.object(session, "served", return_value=True), patch.object(session, "close_open") as closed:
            closed.side_effect = lambda *_: self.window.write_text(json.dumps(other))
            with self.assertRaisesRegex(machine.Failed, "window changed"):
                self.open()
        self.tools.assert_not_called()
        self.assertEqual(json.loads(self.window.read_text()), other)

    def test_a_checkout_missing_its_sources_cannot_pass_as_a_package(self):
        (machine.ROOT / ".git").touch()
        with self.assertRaisesRegex(machine.Failed, "src"):
            self.open(sources=False)
        self.tools.assert_not_called()
        self.prepare.assert_not_called()

    def test_a_window_changed_during_the_firewall_check_is_left_for_its_own_request(self):
        other = dict(self.approval, end=self.approval["end"] + 60)
        with patch.object(runner, "offline", side_effect=lambda _: self.window.write_text(json.dumps(other))):
            with self.assertRaisesRegex(machine.Failed, "window changed"):
                self.open()
        self.tools.assert_not_called()
        self.assertTrue(self.window.exists())
        self.assertEqual(json.loads(self.window.read_text()), other)

    def test_a_headset_window_requires_the_explicit_release_even_if_the_screen_is_free(self):
        self.screen.unlink()
        self.window.write_text(json.dumps(dict(words="fixture", end=self.approval["end"], headset=True)))
        with patch.object(session, "served", return_value=True), patch.object(session, "close_open") as closed:
            with self.assertRaisesRegex(machine.Failed, "window for the headset"):
                self.open()
        closed.assert_not_called()
        self.tools.assert_not_called()

    def test_the_bench_can_drop_session_before_releasing_active(self):
        marker = {"owner": {"pid": 1, "created": 2}}
        status = self.lab / "session.json"
        status.write_text(json.dumps(marker))
        self.active.write_text(json.dumps(marker))

        def closing(_):
            self.tools.assert_not_called()
            if status.exists():
                (self.lab / "close").unlink()
                status.unlink()
            else:
                self.active.unlink()

        with patch.object(machine, "alive", return_value=True), patch.object(time, "sleep", closing):
            with self.assertRaises(Prepared):
                self.open()
        self.build.return_value.build.assert_called_once()
        self.assertFalse((self.lab / "close").exists())

    def test_a_live_bench_with_only_an_active_marker_can_yield_its_turn(self):
        self.active.write_text(json.dumps({"owner": {"pid": 1, "created": 2}}))

        def closing(_):
            self.assertTrue((self.lab / "close").exists())
            self.tools.assert_not_called()
            self.active.unlink()

        with patch.object(machine, "alive", return_value=True), patch.object(time, "sleep", closing):
            with self.assertRaises(Prepared):
                self.open()
        self.assertFalse((self.lab / "close").exists())

    def test_a_session_file_cannot_make_an_attended_game_look_like_the_bench(self):
        (self.lab / "session.json").write_text(json.dumps({"owner": {"pid": 1, "created": 2}}))
        self.active.write_text(json.dumps({"words": "another attended opening"}))
        with patch.object(machine, "alive", return_value=True), patch.object(session, "close_open") as closed:
            with self.assertRaisesRegex(machine.Failed, "active"):
                self.open()
        closed.assert_not_called()
        self.tools.assert_not_called()
        self.assertTrue(self.active.exists())

    def test_lost_ownership_during_build_neither_starts_a_run_nor_erases_the_other_marker(self):
        other = dict(words="another session")
        self.build.return_value.build.side_effect = lambda _: self.active.write_text(json.dumps(other))
        with self.assertRaisesRegex(machine.Failed, "window changed"):
            self.open()
        self.new_run.assert_not_called()
        self.prepare.assert_not_called()
        self.assertEqual(json.loads(self.active.read_text()), other)


class OpenFailure(unittest.TestCase):
    def setUp(self):
        self.lab = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.calls = Mock()
        self.recorder = Mock(ours=False)
        self.screen = self.lab / "screen"
        self.screen.write_text("MARCO 9999999999")
        self.launcher = app.Launcher(self.lab, self.calls, self.recorder, screen_lock=self.screen)

    def test_a_long_failed_build_keeps_the_first_compiler_error_in_the_notice(self):
        diagnostic = "fixture.cpp(7): fatal error C1083: Cannot open include file 'missing.h'"
        lines = ["[  ok] dev: refresh", "[FAIL] dev: build failed:", "FAILED: error.cpp.obj", "cl.exe " + "x" * 500,
                 diagnostic, *["build detail " + "x" * 600] * 40, "ninja: build stopped"]
        (self.lab / app.LOG).write_text("\n".join(lines), encoding="utf-8")
        self.launcher.watch(Mock(returncode=1))
        state = self.launcher.state()
        self.assertEqual(state["output"], lines[-app.TAIL:])
        self.assertIn("dev: build failed", state["notice"])
        self.assertIn(diagnostic, state["notice"])
        self.assertIn(app.LOG, state["notice"])
        self.assertNotIn("cl.exe", state["notice"])
        self.assertLess(len(state["notice"]), 500)

    def test_a_configure_failure_shows_the_cmake_reason_and_keeps_the_cleanup_warning(self):
        (self.lab / app.LOG).write_text("[FAIL] dev: configure failed:\nCMake Error at CMakeLists.txt:14 (message):\n"
                                         "  Cannot find a compiler\n\n-- Configuring incomplete\n", encoding="utf-8")
        self.recorder.ours = True
        self.recorder.stop.side_effect = app.obs.Problem("stop OBS manually")
        self.launcher.watch(Mock(returncode=1))
        notice = self.launcher.notice
        self.assertIn("dev: configure failed", notice)
        self.assertIn("Cannot find a compiler", notice)
        self.assertIn("stop OBS manually", notice)

    def wait_for_bench(self):
        window = self.lab / "window.json"

        def grant(*words):
            window.write_text(json.dumps(dict(words=words[3], end=time.time() + 300)))
            return {"ok": True}

        self.calls.run.side_effect = grant
        process = self.calls.start.return_value
        process.pid, process.poll.return_value = None, None
        with patch.object(self.launcher, "watch_over"):
            self.assertTrue(self.launcher.open(None, False)["ok"])
        return window, process

    def test_failed_wait_does_not_revoke_a_different_window_with_the_same_words(self):
        window, process = self.wait_for_bench()
        other = dict(json.loads(window.read_text()), end=time.time() + 60)
        window.write_text(json.dumps(other))
        process.returncode = 1
        self.launcher.watch(process)
        self.assertTrue(window.exists())
        self.assertEqual(json.loads(window.read_text()), other)

    def test_close_during_a_wait_cancels_the_pending_open_even_when_the_bench_accepts_close(self):
        window, process = self.wait_for_bench()
        self.calls.run.side_effect = None
        self.calls.run.return_value = {"ok": True}
        self.launcher.end()
        self.assertFalse(window.exists())
        self.assertIsNone(process.poll())

    def test_a_second_open_waits_until_the_watcher_has_read_the_failure_and_cleaned_up(self):
        window, process = self.wait_for_bench()
        window.unlink()
        process.poll.return_value = 1
        self.launcher.watcher = Mock()
        self.launcher.watcher.is_alive.return_value = True
        self.assertFalse(self.launcher.open(None, False)["ok"])
        self.calls.start.assert_called_once()
