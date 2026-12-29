"""The options confirmed in the launcher must still hold at the headset boundary. All processes are fakes."""
import contextlib
import json
import io
import os
import sys
import tempfile
import unittest
import winreg
from pathlib import Path
from types import SimpleNamespace
from unittest import mock
from unittest.mock import Mock, call, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import game
import machine
from commands import launcher as launcher_command
import ofxr
import runner
import test_launcher
import test_ofxr
from launcher import app, calls, web


class Choice(test_ofxr.Folder):
    def setUp(self):
        super().setUp()
        self.tray.profile.parent.mkdir(parents=True)
        self.saved = b"[ofxr]\nenabled=1\nframe_generation=3\nauto_multiplier=1\nauto_max_multiplier=4\n"
        self.tray.profile.write_bytes(self.saved)
        self.commands = calls.Calls()
        self.commands.env = {"LOCALAPPDATA": str(self.place.parent), "OFXR_BRIDGE_PROFILE_DIR": "inherited",
                             "DS2VR_OFXR_TRACKING": "1", "DS2VR_EYE_HEIGHT": "2016", "DS2VR_HALF_RATE": "1",
                             "DS2VR_ADVANCED_GRAPHICS": "1"}
        self.commands.run = test_launcher.FakeCalls(self.root, []).run
        screen = test_launcher.write(self.root / "screen", "MARCO 9999999999")
        self.launcher = app.Launcher(self.root, self.commands, Mock(ours=False), screen_lock=screen)
        self.launcher.watch_over = Mock()
        self.spawn = self.enterContext(patch.object(calls.subprocess, "Popen", return_value=Mock(pid=None)))
        self.layers = self.enterContext(patch.object(ofxr.Tray, "layer_values", return_value=[]))

    def confirm(self, **options):
        self.assertEqual(self.launcher.open(None, False, **options), {"ok": True})
        self.spawn.assert_called_once()
        env = self.spawn.call_args.kwargs["env"]
        self.enterContext(patch.object(os, "environ", env))
        self.assertEqual(self.tray.profile.read_bytes(), self.saved)
        return runner.wear(self.root, env | {"LOCALAPPDATA": str(self.root / "private")})

    def test_no_generator_keeps_the_external_profile_private_to_its_owner(self):
        self.commands.env.update(DS2VR_EXPLICIT_OFXR="1", DS2VR_EXPLICIT_FOVEA="1", XR_API_LAYER_PATH="old", DS2VR_OFXR_FLOW="3",
                                 DS2VR_OWN_FRAMES="1")
        env = self.confirm(quality="balanced", half_rate=True)
        for name in ("DS2VR_EXPLICIT_OFXR", "DS2VR_EXPLICIT_FOVEA", "XR_API_LAYER_PATH", "DS2VR_OFXR_FLOW"):
            self.assertNotIn(name, env)
        self.assertEqual((env["DS2VR_EYE_HEIGHT"], env["DS2VR_HALF_RATE"]), ("1728", "1"))
        self.assertNotIn("DS2VR_ADVANCED_GRAPHICS", env)
        self.assertNotIn("DS2VR_OWN_FRAMES", env)
        self.assertNotIn("DS2VR_OFXR_TRACKING", env)
        self.assertEqual(env["OFXR_BRIDGE_PROFILE_DIR"], str(self.place))
        self.assertEqual(self.tray.spawned, 0)

    def test_the_mod_s_own_frames_go_with_no_other_kind(self):
        for options in ({"own_frames": 1}, {"own_frames": True, "half_rate": True}):
            self.assertFalse(self.launcher.open(None, False, **options)["ok"])
        self.spawn.assert_not_called()

    def test_the_mod_s_own_frames_are_whole_in_the_game_when_chosen(self):
        self.commands.env.update(DS2VR_OWN_MIDDLE="0")  # left over from a trial without the sharper middle
        env = self.confirm(own_frames=True)
        self.assertEqual((env["DS2VR_OWN_FRAMES"], env["DS2VR_EYE_HEIGHT"]), ("1", "2016"), "no larger than Detail")
        self.assertNotIn("DS2VR_OWN_MIDDLE", env)
        self.assertEqual(env["DS2VR_PICTURE"], "0")
        self.assertNotIn("OFXR_BRIDGE_PROFILE_DIR", env)
        self.assertEqual(self.tray.spawned, 0)

    def test_a_kept_tick_for_one_eye_never_reaches_the_game(self):
        kept = test_launcher.write(self.launcher.lab / "launcher.json", '{"mode": "mod", "one_eye": true}')
        self.commands.env.update(DS2VR_ONE_EYE="1")  # left over from a trial
        self.assertNotIn("one_eye", self.launcher.choice())
        env = self.confirm(own_frames=True)
        self.assertEqual(env["DS2VR_OWN_FRAMES"], "1")
        self.assertNotIn("DS2VR_ONE_EYE", env)
        self.assertIn('"one_eye": true', kept.read_text(encoding="utf-8"), "his file is left as it was")

    def test_advanced_graphics_reaches_the_approved_headset_child(self):
        env = self.confirm(advanced_graphics=True)
        record = {"build": [{"version": "fixture", "sha256": "1" * 64}]}
        simulator = env.copy()
        runner.render_trial(env, record, "fixture", True, native=True, headset=True)
        runner.render_trial(simulator, record, "fixture", True, native=True)
        self.assertEqual(env.get("DS2VR_ADVANCED_GRAPHICS"), env["DS2VR_NATIVE_GRAPHICS"])
        self.assertNotIn("DS2VR_ADVANCED_GRAPHICS", simulator)

    def test_external_ofxr_can_run_only_without_native_framegen_and_never_uses_a_private_layer(self):
        self.layers.return_value = [(self.tray.layer, 0, winreg.REG_DWORD)]
        why = self.launcher.open(None, False, own_frames=True)["why"]
        self.assertIn("OFXR", why)
        self.assertIn("Disable", why)
        page = web.PAGE.read_text(encoding="utf-8")
        pt = json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        self.assertIn(why, page)
        self.assertIn("Disable", pt[why])
        self.assertIn("Disable", page.split('id="bridgeguide"', 1)[1].split("</details>", 1)[0])
        self.assertEqual(self.tray.profile.read_bytes(), self.saved)
        self.spawn.assert_not_called()
        env = self.confirm(quality="light")
        self.assertEqual(env["OFXR_BRIDGE_PROFILE_DIR"], str(self.place))
        self.assertEqual(env["DS2VR_EYE_HEIGHT"], "1440")
        self.assertNotIn("DS2VR_HALF_RATE", env)
        self.assertNotIn("DS2VR_OFXR_TRACKING", env)
        self.assertNotIn("DS2VR_EXPLICIT_OFXR", env)
        self.assertNotIn("DS2VR_OWN_FRAMES", env)
        self.assertNotIn("DS2VR_PICTURE", env)
        self.assertEqual(self.tray.spawned, 0)

    def test_a_layer_registered_after_process_start_blocks_only_the_vr_request(self):
        self.confirm(own_frames=True)
        self.layers.return_value = [(self.tray.layer, 0, winreg.REG_DWORD)]
        wearing = runner.Wearing(None, self.root, lambda: None, Mock(pid=19))
        wearing.there = True
        wearing.ask = Mock(return_value={"state": "off"})
        status = {"running": True, "frames": 1, "version": 1, "faults": 0}
        with patch.object(ofxr, "card", return_value=None), patch.object(ofxr, "rates", return_value=None), patch("builtins.print"):
            wearing.observe(status)
            self.assertEqual(wearing.ask.call_args_list, [call("vr", "status")])
            self.assertIn("OFXR", wearing.state[1])
            self.assertIn("Disable", wearing.state[1])
            self.layers.return_value = []
            wearing.looked = 0
            wearing.observe(status)
            self.assertEqual(wearing.ask.call_args_list[-1], call("vr", "on"))


class Request(test_launcher.Served):
    open_at = test_launcher.Opening.open_at

    def test_a_kept_tick_for_one_eye_and_a_page_that_still_sends_it_change_nothing(self):
        test_launcher.write(self.lab / "launcher.json", '{"quality": "light", "one_eye": true}')
        self.assertEqual(self.state()["defaults"]["quality"], "light")
        self.assertNotIn("one_eye", self.state()["defaults"])
        status, said, _ = self.call("POST", "/api/choice", {"quality": "detail", "one_eye": "yes"})
        self.assertEqual((status, said), (200, {"ok": True}))
        self.assertEqual(self.state()["defaults"]["quality"], "detail")
        self.assertEqual(self.open_at(own_frames=True, one_eye=True), {"ok": True})


class Status(test_launcher.Folder):
    def test_version_and_eye_size_belong_to_the_active_child_even_during_startup(self):
        def answer(*words):
            pid = int(words[-1]) if "--pid" in words else None
            try:
                chosen = game.choose(pid)
            except game.NoGame as error:
                return {"ok": False, "why": str(error)}
            if words[1] == "status":
                return {"ok": True, "running": True, "version": 1 if chosen == 19 else 99}
            return {"ok": True, "state": "eyes", "eye_width": 1536, "eye_height": 1728 if chosen == 19 else 2016}

        test_launcher.write(self.lab / "active.json", {"child": {"pid": 19, "created": 8}})
        commands = Mock()
        commands.run.side_effect = answer
        launch = app.Launcher(self.lab, commands, Mock(ours=False))
        with patch.object(app.machine, "alive", return_value=True), patch.object(app, "CACHE", 0), \
                patch.object(game, "running", return_value=[27]) as pipes:
            opening = launch.state()
            self.assertIsNone(opening["game"]["version"])
            self.assertIsNone(opening["vr"])
            pipes.return_value = [19, 27]
            ready = launch.state()
            self.assertEqual((ready["game"]["version"], ready["vr"]["eye_height"]), (1, 1728))


class Started(test_launcher.Folder):
    def test_it_makes_a_server_for_this_lab_that_listens_on_this_pc_with_its_own_token(self):
        first, second = (web.make({"lab_dir": str(self.lab), "obs_password": "x"}) for _ in range(2))
        for server in (first, second):
            self.addCleanup(server.server_close)
        self.assertEqual(first.server_address[0], "127.0.0.1")
        self.assertEqual(first.host, f"127.0.0.1:{first.server_port}")
        self.assertGreaterEqual(len(first.token), 16)
        self.assertNotEqual(first.token, second.token)

    def test_a_launcher_that_starts_looks_for_a_recording_an_earlier_one_left(self):
        with mock.patch.object(app.Launcher, "recover") as recover:
            server = web.make({"lab_dir": str(self.lab)})
        self.addCleanup(server.server_close)
        recover.assert_called_once_with()

    def test_it_reads_the_screen_hold_where_local_toml_says_it_is(self):
        server = web.make({"lab_dir": str(self.lab), "screen_lock": str(self.root / "screen.lock")})
        self.addCleanup(server.server_close)
        self.assertEqual(server.launcher.screen_lock, self.root / "screen.lock")
        other = web.make({"lab_dir": str(self.lab)})
        self.addCleanup(other.server_close)
        self.assertIsNone(other.launcher.screen_lock)

    def test_the_command_serves_opens_the_page_and_ends_with_ctrl_c(self):
        server = SimpleNamespace(host="127.0.0.1:5555", serve_forever=mock.Mock(side_effect=KeyboardInterrupt), server_close=mock.Mock())
        with mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(self.lab)}), \
                mock.patch.object(launcher_command.web, "make", return_value=server), \
                mock.patch.object(launcher_command, "show") as shown, contextlib.redirect_stdout(io.StringIO()) as said:
            self.assertEqual(launcher_command.run(), 0)
        shown.assert_called_once_with("http://127.0.0.1:5555/")
        server.server_close.assert_called_once()
        self.assertIn("http://127.0.0.1:5555/", said.getvalue())

    def test_the_command_needs_a_lab(self):
        with mock.patch.object(machine, "local_settings", return_value={}), self.assertRaisesRegex(machine.Failed, "lab_dir"):
            launcher_command.run()


class Window(unittest.TestCase):
    """The page opens as a window of its own in Edge, without the browser's bars, and in the default browser without Edge."""

    def test_edge_app_window(self):
        with tempfile.TemporaryDirectory() as folder:
            edge = Path(folder) / "msedge.exe"
            edge.write_bytes(b"")
            with mock.patch.object(launcher_command, "EDGES", (Path(folder) / "none.exe", edge)), \
                    mock.patch.object(launcher_command.subprocess, "Popen") as popen, \
                    mock.patch.object(launcher_command.webbrowser, "open") as browser:
                launcher_command.show("http://127.0.0.1:5000/")
        self.assertEqual(popen.call_args.args[0][:2], [str(edge), "--app=http://127.0.0.1:5000/"])
        browser.assert_not_called()

    def test_default_browser_without_edge(self):
        with mock.patch.object(launcher_command, "EDGES", (Path("Z:/none/msedge.exe"),)), \
                mock.patch.object(launcher_command.subprocess, "Popen") as popen, \
                mock.patch.object(launcher_command.webbrowser, "open") as browser:
            launcher_command.show("http://127.0.0.1:5000/")
        popen.assert_not_called()
        browser.assert_called_once_with("http://127.0.0.1:5000/")
