"""OFXR's tray for the launcher: the profile it writes for the game, turning OFXR on before an opening and off after it, and
what the page is told. Windows is faked: nothing here starts a tray or reads the real registry."""
import configparser
import datetime as dt
import json
import os
import sys
import tempfile
import time
import unittest
import winreg
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
import ofxr
import runner
import test_launcher
from launcher import app

LAYER = r"C:\Users\p\AppData\Local\ofxr-bridge\RuntimeLayer\v1344\XR_APILAYER_OFXRBridge_manual-42-1.json"
TRAY = {"pid": 4242, "created": 99}


def layer_header(machine=0x8664):
    header = bytearray(0x100)
    header[:2] = b"MZ"
    header[60] = 128
    header[128:134] = b"PE\0\0" + machine.to_bytes(2, "little")
    header[150:152] = b"\x00\x20"  # DLL
    header[152:154] = b"\x0b\x02"
    return header


class FakeTray(ofxr.Tray):
    """A tray whose Windows is a few fields: `values` of the layer key, a `process` that runs or not, and what starting and
    closing it does to them."""

    def __init__(self, folder, place, **options):
        super().__init__(folder, "DS2.exe", place, start=0.3, leave=0.3, **options)
        self.values, self.process, self.spawned, self.asked, self.arms, self.exits = [], False, 0, [], True, True
        self.layer = str(self.folder / "XR_APILAYER_OFXRBridge_manual-4242-1.json")
        Path(self.layer).write_text(json.dumps({"api_layer": {"name": "XR_APILAYER_XRFrameBridge",
                                                            "library_path": "framebridge.dll"}}), encoding="utf-8")
        (self.folder / "framebridge.dll").write_bytes(layer_header())

    def layer_values(self):
        return list(self.values)

    def running(self):
        return self.process

    def spawn(self):
        self.spawned += 1
        self.process = True
        if self.arms:
            self.values = [(self.layer, 0, winreg.REG_DWORD)]
        return dict(TRAY)

    def ask_to_exit(self, pid):
        self.asked.append(pid)
        if self.exits:
            self.process, self.values = False, []
        return True


class Folder(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="ds2vr-ofxr-test-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()
        self.folder, self.place = self.root / "ofxr-bridge", self.root / "local" / "ofxr-bridge"
        self.folder.mkdir()
        (self.folder / ofxr.TRAY).write_bytes(b"")
        self.tray = FakeTray(self.folder, self.place)
        alive = mock.patch.object(machine, "alive", side_effect=lambda pid, created: self.tray.process and pid == TRAY["pid"])
        alive.start()
        self.addCleanup(alive.stop)


class Profile(Folder):
    def test_opting_in_without_a_profile_uses_hybrid_fixed_at_2x(self):
        self.assertTrue(self.tray.prepare())
        self.assertEqual(self.tray.profile, self.place / "Profiles" / "DS2.exe.ini")
        read = configparser.ConfigParser()
        read.read_string(self.tray.profile.read_text(encoding="utf-8"))
        for section in ("ofxr", "route.hybrid"):
            self.assertEqual((read[section]["motion_vectors"], read[section]["frame_multiplier"], read[section]["auto_multiplier"],
                              read[section]["auto_max_multiplier"], read[section]["auto_allow_1x"]), ("1", "2", "0", "2", "0"))
        self.assertEqual((read["ofxr"]["frame_generation"], read["ofxr"]["status_json"]), ("3", "1"))

    def test_preview_distinguishes_saved_multiplier_from_live_frame_generation(self):
        empty = self.tray.look()
        self.assertIn("fixed 2x", empty["profile_note"])
        self.assertIsNone(empty["multiplier"])
        self.assertFalse(self.tray.profile.exists())
        self.tray.prepare()
        self.assertIn("fixed 2x", self.tray.look()["profile_note"])
        for body, phrase in (
            ("[ofxr]\nframe_generation=3\nframe_multiplier=3\nauto_multiplier=1\nauto_max_multiplier=4\n",
             "Auto up to 4x"),
            ("[OFXR]\nframe_generation=3\nauto_multiplier=0\nframe_multiplier=2\n"
             "[ROUTE.HYBRID]\nframe_multiplier=3\nauto_multiplier=0\n", "requests 3x"),
            ("[ofxr]\nframe_generation=3\nenabled=0\n", "disabled"),
            ("[ofxr]\nframe_generation=3\nauto_multiplier=?\n", "Check"),
            ("[ofxr]\nframe_generation=3\nframe_multiplier=2\nauto_multiplier=0\n[route.hybrid]\n", "Check"),
            ("[ofxr]\nframe_generation=0\nframe_multiplier=4\n", "Check"),
            ("malformed", "Check"),
        ):
            with self.subTest(body=body):
                self.tray.profile.write_text(body, encoding="utf-8-sig")
                before = self.tray.profile.read_bytes()
                seen = self.tray.look()
                self.assertIn(phrase, seen["profile_note"])
                self.assertIsNone(seen["multiplier"])
                self.assertFalse(self.tray.prepare())
                self.assertEqual(self.tray.profile.read_bytes(), before)

    def test_a_profile_that_is_there_is_the_player_s_and_stays(self):
        self.tray.profile.parent.mkdir(parents=True)
        self.tray.profile.write_text("[ofxr]\nframe_multiplier=4\n", encoding="utf-8")
        self.assertFalse(self.tray.prepare())
        self.assertEqual(self.tray.profile.read_text(encoding="utf-8"), "[ofxr]\nframe_multiplier=4\n")

    def test_the_layer_is_on_only_for_an_ofxr_manifest_with_a_dword_of_0(self):
        self.assertFalse(ofxr.registered([(r"C:\ofxr-bridge\XR_APILAYER_OFXR_foveated.json", 0, winreg.REG_DWORD)]))
        cases = [([(LAYER, 0, winreg.REG_DWORD)], True), ([(LAYER, 1, winreg.REG_DWORD)], False),
                 ([(LAYER.upper(), 0, winreg.REG_DWORD)], True), ([(LAYER, "0", winreg.REG_SZ)], False),
                 ([(r"C:\XR\XR_APILAYER_XRFrameBridge.json", 0, winreg.REG_DWORD)], True),
                 ([(r"C:\Program Files\Other\layer.json", 0, winreg.REG_DWORD)], False), ([], False)]
        for values, expected in cases:
            with self.subTest(values):
                self.assertEqual(ofxr.registered(values), expected)

    def test_the_game_in_the_headset_reads_this_user_s_ofxr_folder_and_not_the_private_one(self):
        with mock.patch.object(os, "environ", {**os.environ, "LOCALAPPDATA": str(self.root / "local")}):
            env = runner.wear(self.root, {"PATH": "p", "LOCALAPPDATA": str(self.root / "private")})
        self.assertEqual(env["OFXR_BRIDGE_PROFILE_DIR"], str(self.place))
        self.assertEqual(env["LOCALAPPDATA"], str(self.root / "private"))


class Fovea(Folder):
    def setUp(self):
        super().setUp()
        self.source = self.folder / "ofxr"
        self.source.mkdir()
        (self.source / ofxr.BRIDGE).write_bytes(layer_header())

    def read(self, env):
        profile = configparser.ConfigParser()
        profile.read(Path(env["OFXR_BRIDGE_PROFILE_DIR"]) / "Profiles" / "DS2.exe.ini")
        return profile

    def test_foveation_brings_its_own_layer_and_the_defaults_leave_it_out(self):
        (self.source / ofxr.FOVEA).write_bytes(layer_header())
        plain = ofxr.direct_environment(self.root / "plain", self.folder, "DS2.exe", 3)
        self.assertNotIn("DS2VR_EXPLICIT_FOVEA", plain)
        self.assertEqual([p.name for p in Path(plain["XR_API_LAYER_PATH"]).glob("*fovea*")], [])
        self.assertNotIn("foveated_enabled", self.read(plain)["ofxr"])

        env = ofxr.direct_environment(self.root / "sharp", self.folder, "DS2.exe", 3, True)
        layer = Path(env["XR_API_LAYER_PATH"])
        self.assertEqual((env["DS2VR_EXPLICIT_OFXR"], env["DS2VR_EXPLICIT_FOVEA"]), ("1", "1"))
        for name in ("XR_APILAYER_OFXRBridge", "XR_APILAYER_OFXR_foveated"):
            manifest = json.loads((layer / f"{name}.json").read_text(encoding="utf-8"))["api_layer"]
            self.assertEqual((manifest["name"], Path(manifest["library_path"]).parent), (name, layer))
            self.assertTrue(ofxr.amd64_dll(Path(manifest["library_path"])))
        self.assertEqual(json.loads((layer / "XR_APILAYER_OFXR_foveated.json").read_text())["api_layer"]["library_path"],
                         str(layer / ofxr.FOVEA))
        profile = self.read(env)
        self.assertEqual((profile["ofxr"]["foveated_enabled"], profile["ofxr"]["foveated_debug_box"]), ("1", "0"))
        # The rest of the route is the one he approved.
        for key, value in self.read(plain)["ofxr"].items():
            self.assertEqual(profile["ofxr"][key], value)
        self.assertEqual(dict(profile["route.ofxr_fidelityfx"]), dict(self.read(plain)["route.ofxr_fidelityfx"]))

    def test_hybrid_differs_from_the_approved_route_only_in_the_game_s_vectors(self):
        flow = ofxr.direct_environment(self.root / "flow", self.folder, "DS2.exe", 3)
        hybrid = ofxr.direct_environment(self.root / "hybrid", self.folder, "DS2.exe", 3, by="hybrid", logs=True)
        self.assertEqual(set(flow), set(hybrid))
        a, b = self.read(flow), self.read(hybrid)
        self.assertEqual({key: value for key, value in b["ofxr"].items() if a["ofxr"].get(key) != value},
                         {"diagnostics": "1", "frame_generation": "3", "hybrid_backend": "0", "hybrid_depth_search": "1", "motion_vectors": "1"})
        self.assertEqual(set(a["ofxr"]) - set(b["ofxr"]), {"backend"})
        self.assertEqual(dict(b["route.hybrid"]), dict(a["route.ofxr_fidelityfx"]) | {"motion_vectors": "1"})
        # A trial reads the layer's log. The headset writes none, and no picture carries the mark that logging would paint.
        self.assertFalse((Path(flow["XR_API_LAYER_PATH"]) / "ofxr_bridge.ini").exists())
        log = configparser.ConfigParser()
        log.read(Path(hybrid["XR_API_LAYER_PATH"]) / "ofxr_bridge.ini")
        self.assertEqual((log["diagnostics"]["logging_enabled"], log["diagnostics"]["synthetic_marker_enabled"]), ("1", "0"))

    def test_the_headset_never_stages_or_selects_a_private_profile(self):
        lab = self.root / "lab"
        (lab / "tools").mkdir(parents=True)
        self.folder.rename(lab / "tools/ofxr-bridge")
        with mock.patch.object(machine, "lab_dir", return_value=lab), mock.patch.object(ofxr, "direct_environment") as stage:
            for choice in ("0", "1", None):
                with mock.patch.dict(os.environ, {"LOCALAPPDATA": str(self.root)}, clear=True):
                    if choice is not None:
                        os.environ.update({ofxr.LAUNCHER_CHOICE: choice, ofxr.FLOW: "2+hybrid"})
                    expected = {} if choice == "0" else {"OFXR_BRIDGE_PROFILE_DIR": str(self.root / "ofxr-bridge")}
                    self.assertEqual(ofxr.headset_profile(self.root / "session"), expected)
                    os.environ["DS2VR_OWN_FRAMES"] = "1"
                    self.assertEqual(ofxr.headset_profile(self.root / "session"), {})
            stage.assert_not_called()
        self.assertFalse((self.root / "session").exists())

    def test_foveation_without_its_64_bit_layer_stops_before_the_game(self):
        for data in (None, layer_header(0x14c)):
            if data:
                (self.source / ofxr.FOVEA).write_bytes(data)
            with self.assertRaisesRegex(machine.Failed, "companion"):
                ofxr.direct_environment(self.root / "none", self.folder, "DS2.exe", 3, True)
            self.assertFalse((self.root / "none").exists())

    def test_the_bench_gets_layers_only_when_asked_and_never_beside_the_tray(self):
        (self.source / ofxr.FOVEA).write_bytes(layer_header())
        lab = self.root / "lab"
        (lab / "tools").mkdir(parents=True)
        self.folder.rename(lab / "tools/ofxr-bridge")
        with mock.patch.object(machine, "lab_dir", return_value=lab), \
                mock.patch.object(ofxr.Tray, "layer_values", return_value=[]) as layers:
            for choice, flags in ((None, None), ("", None), ("3", ("1", None)), ("2+fovea", ("1", "1")),
                                  ("3+hybrid", ("1", None)), ("3+hybrid+fovea", ("1", "1"))):
                with self.subTest(choice), mock.patch.dict(os.environ, {} if choice is None else {ofxr.BENCH: choice}):
                    if choice is None:
                        os.environ.pop(ofxr.BENCH, None)
                    env = ofxr.bench_environment(self.root / f"run-{choice}")
                    self.assertEqual((env.get("DS2VR_EXPLICIT_OFXR"), env.get("DS2VR_EXPLICIT_FOVEA")) if env else None, flags)
                    if env:
                        self.assertEqual(self.read(env)["ofxr"]["frame_multiplier"], choice[0])
                        self.assertEqual(self.read(env)["ofxr"]["motion_vectors"], str(int("hybrid" in choice)))
            for choice, foveated in (("2+log", None), ("3+fovea+log", "1"), ("3+hybrid+log", None)):
                with self.subTest(choice), mock.patch.dict(os.environ, {ofxr.BENCH: choice}):
                    env = ofxr.bench_environment(self.root / f"run-{choice}")
                    self.assertEqual(env.get("DS2VR_EXPLICIT_FOVEA"), foveated)
                    self.assertIn("logging_enabled=1", (Path(env["XR_API_LAYER_PATH"]) / "ofxr_bridge.ini").read_text())
                    self.assertEqual(self.read(env)["ofxr"]["diagnostics"], "1")  # else OFXR puts logging_enabled back to 0
            with mock.patch.dict(os.environ, {ofxr.BENCH: "3+fovea"}):
                quiet = ofxr.bench_environment(self.root / "quiet")
                self.assertFalse((Path(quiet["XR_API_LAYER_PATH"]) / "ofxr_bridge.ini").exists())
                self.assertNotIn("diagnostics", self.read(quiet)["ofxr"])
            for wrong in ("4", "3+fov", "+fovea", "yes", "3+fovea+hybrid", "3+", "3+log+log", "+log", "3+log+hybrid"):
                with self.subTest(wrong), mock.patch.dict(os.environ, {ofxr.BENCH: wrong}), self.assertRaises(machine.Failed):
                    ofxr.bench_environment(self.root / "wrong")
            layers.return_value = [(LAYER, 0, winreg.REG_DWORD)]
            with mock.patch.dict(os.environ, {ofxr.BENCH: "3"}), self.assertRaisesRegex(machine.Failed, "tray"):
                ofxr.bench_environment(self.root / "both")


class Turning(Folder):
    def test_identical_names_in_both_architecture_directories_and_truncated_files(self):
        for data in (layer_header(0x14c), layer_header(0xaa64), layer_header()[:140], b""):
            (self.folder / "framebridge.dll").write_bytes(data)
            self.assertFalse(ofxr.usable(Path(self.tray.layer)))

    def test_a_foveation_manifest_is_not_a_frame_generator(self):
        Path(self.tray.layer).write_text(json.dumps({"api_layer": {"name": "XR_APILAYER_OFXR_foveated",
                                                                   "library_path": "framebridge.dll"}}))
        self.assertFalse(ofxr.usable(Path(self.tray.layer)))

    def test_a_leftover_registration_is_not_a_running_tray(self):
        self.tray.values = [(LAYER, 0, winreg.REG_DWORD)]
        self.tray.turn_on()
        self.assertEqual(self.tray.spawned, 1)

    def test_no_tray_program_does_not_make_a_leftover_registration_safe(self):
        self.tray.values = [(LAYER, 0, winreg.REG_DWORD)]
        self.tray.program.unlink()
        with mock.patch.object(ofxr.Tray, "layer_values", self.tray.layer_values):
            self.assertTrue(app.external_ofxr())

    def test_a_missing_layer_binary_is_not_an_activation(self):
        (self.folder / "framebridge.dll").unlink()
        with self.assertRaises(ofxr.Problem):
            self.tray.turn_on()

    def test_an_x86_library_is_not_a_layer_for_this_game(self):
        wrong = "XR_APILAYER_XRFrameBridge_x86.dll"
        (self.folder / wrong).write_bytes(b"fixture")
        Path(self.tray.layer).write_text(json.dumps({"api_layer": {"library_path": wrong}}))
        with self.assertRaises(ofxr.Problem):
            self.tray.turn_on()

    def test_startup_does_not_accept_another_trays_stale_manifest(self):
        self.tray.arms = False
        old = self.tray.layer.replace("manual-4242", "manual-9999")
        Path(old).write_bytes(Path(self.tray.layer).read_bytes())
        self.tray.values = [(old, 0, winreg.REG_DWORD)]
        with self.assertRaises(ofxr.Problem):
            self.tray.turn_on()

    def test_a_disabled_profile_is_left_unchanged_and_cannot_claim_success(self):
        self.tray.prepare()
        self.tray.profile.write_text("[ofxr]\nenabled=0\n", encoding="utf-8")
        with self.assertRaises(ofxr.Problem):
            self.tray.turn_on()
        self.assertEqual(self.tray.profile.read_text(), "[ofxr]\nenabled=0\n")
        self.assertEqual(self.tray.spawned, 0)

    def test_with_no_tray_running_it_starts_one_writes_the_profile_and_waits_for_the_layer(self):
        self.tray.turn_on()
        self.assertEqual((self.tray.spawned, self.tray.started, self.tray.on()), (1, TRAY, True))
        self.assertTrue(self.tray.profile.exists())

    def test_a_tray_that_runs_already_is_used_and_never_ended(self):
        self.tray.process, self.tray.values = True, [(self.tray.layer, 0, winreg.REG_DWORD)]
        self.tray.turn_on()
        self.assertEqual((self.tray.spawned, self.tray.started), (0, None))
        self.assertEqual(self.tray.release(), "")
        self.assertEqual(self.tray.asked, [])

    def test_a_tray_that_does_not_turn_on_in_time_says_where_to_look(self):
        self.tray.arms = False
        with self.assertRaisesRegex(ofxr.Problem, "icon near the clock"):
            self.tray.turn_on()
        self.assertEqual(self.tray.started, TRAY)  # still its own to end

    def test_without_the_release_in_the_lab_nothing_starts(self):
        (self.folder / ofxr.TRAY).unlink()
        with self.assertRaisesRegex(ofxr.Problem, "not in"):
            self.tray.turn_on()
        self.assertEqual(self.tray.spawned, 0)

    def test_the_tray_it_started_is_asked_to_exit_and_one_that_stays_is_told(self):
        self.tray.turn_on()
        self.assertEqual((self.tray.release(), self.tray.asked, self.tray.started), ("", [TRAY["pid"]], None))
        self.tray.turn_on()
        self.tray.exits = False
        self.assertIn("still on", self.tray.release())
        self.assertEqual(self.tray.started, TRAY)

    def test_the_page_is_told_the_multiplier_and_rates_only_while_the_tray_s_file_is_fresh(self):
        self.tray.turn_on()
        status = {"armed": True, "multiplier": 3, "generating": True, "app_fps": 31.2, "output_fps": 89.6, "display_hz": 90.0}
        status["session"] = {"pid": 7, "process": "DS2.exe"}
        for age, multiplier in ((1, 3), (ofxr.FRESH + 5, None)):
            with self.subTest(age=age):
                updated = dt.datetime.fromtimestamp(time.time() - age, dt.timezone.utc).isoformat().replace("+00:00", "Z")
                (self.place / "status.json").write_text(json.dumps(status | {"updated": updated}), encoding="utf-8")
                seen = self.tray.look(pid=7)
                self.assertEqual((seen["available"], seen["on"], seen["multiplier"]), (True, True, multiplier))
        with mock.patch.object(ofxr.Tray, "layer_values", return_value=[]):
            self.assertEqual(ofxr.Tray(self.root / "nowhere", "DS2.exe", self.place).look()["available"], False)


class Measured(Folder):
    def test_the_launcher_does_not_report_the_previous_childs_loaded_layer(self):
        calls = mock.Mock()
        calls.run.side_effect = [{"ok": True}, {"state": "eyes", "frame_generation": True},
                                 {"ok": True}, {"state": "eyes", "frame_generation": False}]
        launch = app.Launcher(self.root, calls, None)
        with mock.patch.object(app, "leftover", return_value=""):
            first = launch.look({"child": {"pid": 7, "created": 1}}, None)
            second = launch.look({"child": {"pid": 8, "created": 2}}, None)
        self.assertTrue(first[1]["frame_generation"])
        self.assertFalse(second[1]["frame_generation"])

    def test_a_matching_pid_cannot_supply_a_report_from_before_the_game_started(self):
        self.place.mkdir(parents=True)
        earlier = dt.datetime.now(dt.timezone.utc) - dt.timedelta(seconds=4)
        data = {"session": {"pid": 7, "process": "DS2.exe"}, "updated": earlier.isoformat(), "generating": True}
        (self.place / "status.json").write_text(json.dumps(data))
        self.assertIsNone(ofxr.rates(self.place, pid=7, since=time.time() - 1))

    def test_status_must_match_the_game_process_and_its_clock(self):
        self.place.mkdir(parents=True)
        now = dt.datetime.now(dt.timezone.utc)
        sample = {"armed": True, "updated": now.isoformat(), "session": {"process": "ds2.EXE", "pid": 7},
                  "paused": True, "generating": False, "multiplier": 4}
        for change in ({"session": None}, {"session": {"process": "DS2.exe", "pid": 8}},
                       {"session": {"process": "other.exe", "pid": 7}}, {"session": True},
                       {"updated": (now + dt.timedelta(hours=1)).isoformat()}):
            with self.subTest(change=change):
                (self.place / "status.json").write_text(json.dumps(sample | change))
                self.assertIsNone(ofxr.rates(self.place, pid=7))
        (self.place / "status.json").write_text(json.dumps(sample))
        self.assertTrue(ofxr.rates(self.place, pid=7)["paused"])
        self.assertIsNone(self.tray.look()["multiplier"])
        self.assertIsNone(self.tray.look(pid=8)["multiplier"])
        self.assertIsNone(self.tray.look(pid=7)["headset_fps"])

    def test_the_card_s_memory_and_work_come_from_nvidia_s_tool_or_not_at_all(self):
        said = lambda text: lambda *words, **options: mock.Mock(stdout=text)
        self.assertEqual(ofxr.card(said("15012, 16376, 97\n")), {"used_mb": 15012, "total_mb": 16376, "busy_percent": 97})
        for text in ("", "[N/A], 16376, 3\n", "no devices were found\n"):
            with self.subTest(text):
                self.assertIsNone(ofxr.card(said(text)))
        self.assertIsNone(ofxr.card(mock.Mock(side_effect=FileNotFoundError())))

    def test_the_rates_are_those_of_a_game_that_runs_now(self):
        self.place.mkdir(parents=True)
        now = lambda age: dt.datetime.fromtimestamp(time.time() - age, dt.timezone.utc).isoformat().replace("+00:00", "Z")
        status = {"session": {"process": "DS2.exe", "pid": 7}, "paused": False, "multiplier": 3, "generating": True, "app_fps": 31.2, "output_fps": 89.6,
                  "display_hz": 90.0, "latency_ms": 41.3, "updated": now(1)}
        rates = {key: value for key, value in status.items() if key not in ("session", "updated")}
        for change, expected in (({}, rates), ({"updated": now(ofxr.FRESH + 5)}, None), ({"session": None}, None)):
            with self.subTest(change):
                (self.place / "status.json").write_text(json.dumps(status | change), encoding="utf-8")
                self.assertEqual(ofxr.rates(self.place), expected)
        self.assertIsNone(ofxr.rates(self.root / "nowhere"))


class Opening(test_launcher.Served):
    """Bridge settings and running programs are now managed by the user, even for old requests."""

    def setUp(self):
        super().setUp()
        self.layers = self.enterContext(mock.patch.object(ofxr.Tray, "layer_values", return_value=[]))

    def test_the_launcher_refuses_old_activation_requests_before_asking_for_a_window(self):
        for body in ({"flow": 2}, {"ofxr": True, "flow": True}, {"ofxr": True, "flow": 4},
                     {"ofxr": True, "flow": "3"}, {"ofxr": True, "flow": 2}, {"ofxr": 1}, {"ofxr": "yes"},
                     {"ofxr": True}, {"ofxr": True, "tracking": True}):
            with self.subTest(body):
                self.assertFalse(self.open(**body)["ok"])
        self.nothing_ran()

    def test_registration_stops_native_generation_only_and_is_no_proof_of_generation(self):
        self.layers.return_value = [(LAYER, 0, winreg.REG_DWORD)]
        seen = self.state()["ofxr"]
        self.assertTrue(seen["on"])
        self.assertIsNone(seen.get("generating"))
        answer = self.open(own_frames=True)
        self.assertFalse(answer["ok"])
        self.assertIn("OFXR", answer["why"])
        self.nothing_ran()
        with mock.patch.object(ofxr.Tray, "turn_on") as start, mock.patch.object(ofxr.Tray, "release") as stop:
            self.assertTrue(self.open()["ok"])
            self.calls.process.end()
            self.launcher.watcher.join(5)
            start.assert_not_called()
            stop.assert_not_called()

    def test_an_old_tray_marker_never_authorizes_a_launcher_to_close_a_program(self):
        marker = test_launcher.write(self.lab / "launcher-ofxr.json", {"pid": 1, "created": 1, "tray": TRAY})
        before = marker.read_bytes()
        with mock.patch.object(ofxr.Tray, "release") as stop:
            self.launcher.recover()
            stop.assert_not_called()
        self.assertEqual(marker.read_bytes(), before)


if __name__ == "__main__":
    unittest.main()
