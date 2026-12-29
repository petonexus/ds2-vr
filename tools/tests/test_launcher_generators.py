"""Legacy generator routes remain available for controlled simulator runs. Players configure them outside the launcher."""
import configparser
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import machine
import ofxr
import test_launcher
import test_launcher_advice
import test_launcher_page
import test_ofxr
import trial
from fake_versus import VersusPlayer
from launcher import advice, web

ROUTE = ("motion_vectors", "frame_multiplier", "auto_multiplier", "auto_allow_1x", "auto_max_multiplier")


class Files(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.source = self.root / "lab/tools/ofxr-bridge/ofxr"
        self.source.mkdir(parents=True)
        (self.source / ofxr.BRIDGE).write_bytes(test_ofxr.layer_header())
        self.enterContext(mock.patch.object(machine, "lab_dir", return_value=self.root / "lab"))

    def opened(self, flow):
        with mock.patch.dict(os.environ, {ofxr.BENCH: flow}), mock.patch.object(ofxr.Tray, "layer_values", return_value=[]):
            env = ofxr.bench_environment(self.root / flow)
        profile = configparser.ConfigParser()
        profile.read(Path(env["OFXR_BRIDGE_PROFILE_DIR"]) / "Profiles/DS2.exe.ini")
        return Path(env["XR_API_LAYER_PATH"]), profile

    def test_automatic_hybrid_is_the_fixed_one_with_ofxr_choosing_2x_or_3x(self):
        _, fixed = self.opened("3+hybrid")
        _, auto = self.opened("auto+hybrid")
        for section in ("ofxr", "route.hybrid"):
            self.assertEqual({key: value for key, value in auto[section].items() if fixed[section][key] != value},
                             {"auto_multiplier": "1"})

    def test_dlss_g_asks_what_his_silent_hill_profile_asks_and_brings_nvidia_s_files(self):
        for name in ofxr.NVIDIA:
            (self.source / name).write_bytes(test_ofxr.layer_header())
        layer, profile = self.opened("auto+dlssg")
        self.assertEqual(profile["ofxr"]["frame_generation"], "2")
        for section in ("ofxr", "route.dlssg"):
            self.assertEqual([profile[section][key] for key in ROUTE], ["1", "2", "1", "0", "3"])
        self.assertEqual({path.name for path in layer.glob("*.dll")}, {ofxr.BRIDGE, *ofxr.NVIDIA})
        layer, _ = self.opened("auto+hybrid")
        self.assertEqual([path.name for path in layer.glob("*.dll")], [ofxr.BRIDGE], "the others need none of them")

    def test_dlss_g_without_its_files_stops_before_the_game(self):
        (self.source / ofxr.NVIDIA[0]).write_bytes(test_ofxr.layer_header())
        with self.assertRaisesRegex(machine.Failed, "DLSS-G"):
            self.opened("auto+dlssg")
        self.assertFalse((self.root / "auto+dlssg").exists())

    def test_only_the_listed_routes_are_read(self):
        for wrong in ("auto", "3+dlssg", "auto+hybrid+dlssg", "auto+fovea", "4+hybrid", "+hybrid"):
            with self.subTest(wrong), self.assertRaises(ValueError):
                ofxr.route_of(wrong)
        self.assertEqual(ofxr.route_of("auto+hybrid+fovea"), ("auto", "hybrid", True))


class Opening(test_launcher.Served):
    def test_no_installed_generator_can_be_activated_from_an_old_page(self):
        source = self.root / "tools/ofxr-bridge/ofxr"
        source.mkdir(parents=True)
        for name in (ofxr.BRIDGE, *ofxr.NVIDIA):
            (source / name).write_bytes(test_ofxr.layer_header())
        for route in ("auto+hybrid", "auto+dlssg", "3+hybrid", 2, 3, 0):
            self.assertFalse(self.open(ofxr=True, flow=route)["ok"])
        self.nothing_ran()


class Advice(unittest.TestCase):
    def test_a_loaded_layer_cannot_set_a_three_times_target_for_native_advice(self):
        external = test_launcher_advice.session("20261223-000004", own_frames=False, frame_generation=True)
        self.assertEqual(external[0]["mode"], "ofxr")  # the old analysis stays readable
        history = {"20261228-001100": external}
        prior = json.dumps(history)
        for unknown in ({"mode": "ofxr"}, {}):
            summary = advice.shown(history, {"growth": None, "target": 30, **unknown})
            self.assertIsNone(summary["seen"])
            self.assertIsNone(summary["checked"])
            self.assertIsNone(summary["use"])
            self.assertNotIn("ofxr", summary["held"])
            self.assertFalse(any(row for modes in summary["held"].values() for row in modes.values()))
        self.assertEqual(json.dumps(history), prior)
        native = {"20261223-000004": test_launcher_advice.session("20261223-000004")}
        verified = {"growth": None, "target": 30, "mode": "mod"}
        mixed = advice.shown({**native, **history}, verified)
        self.assertEqual(mixed, advice.shown(native, verified))
        self.assertEqual(mixed["seen"]["mode"], "mod")
        self.assertEqual(mixed["checked"], verified)

    def test_a_session_with_another_number_of_pictures_does_not_speak_for_hybrid_3x(self):
        with tempfile.TemporaryDirectory() as folder:
            lab = Path(folder)
            for run, factor, auto in (("20261224-200000", 3, 0), ("20261224-210000", 3, 1), ("20261224-220000", 2, 1)):
                profile = lab / "evidence/game" / run / "ofxr/Profiles/DS2.exe.ini"
                profile.parent.mkdir(parents=True)
                profile.write_text(f"[ofxr]\nframe_multiplier={factor}\nauto_multiplier={auto}\n", encoding="utf-8")
                (profile.parents[2] / "headset.jsonl").write_text("".join(test_launcher_advice.lines("20261223-000004")), encoding="utf-8")
            sessions = advice.Sessions(lab)
            sessions.look(playing=False)
            sessions.thread.join(20)
            self.assertEqual({run: bool(said) for run, said in sessions.look(playing=False).items()},
                             {"20261224-200000": True, "20261224-210000": False, "20261224-220000": False})


class Trial(unittest.TestCase):
    def test_it_counts_the_made_pictures_and_fails_where_none_are_made(self):
        good = VersusPlayer(layer=True)
        trial.load("generators")(good.stage)
        noted = {key: value for call in good.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual([noted["said"][name]["made_per_pair"] for name in ("still80", "turn80", "still60", "turn60")], [2, 2, 2, 2])
        self.assertEqual((noted["shots"]["turnfull"], noted["shots"]["turnfull-true0"]), (8, 1), "what was shown, and the real picture of that place")
        none = VersusPlayer(layer=True)
        none.SENT = none.PAIRS
        with self.assertRaisesRegex(Exception, "makes pictures"):
            trial.load("generators")(none.stage)


class Page(unittest.TestCase):
    @unittest.skipUnless(test_launcher_page.NODE, "the script of the page is run with node")
    def test_an_external_multiplier_and_the_eye_limit_have_different_evidence(self):
        out = test_launcher_page.Script.run_page(self, """
          const sample = async ofxr => {
            state.ofxr = ofxr;
            await refresh();
            element('begin').onclick();
            const data = ['frames','mostsize','ask'].map(id => element(id).textContent);
            element('cancel').onclick();
            return data;
          };
          const layer = {on:true, multiplier:3};
          const active = {...layer, loaded:true, generating:true, multiplier:2, game_fps:45};
          console.log(JSON.stringify([await sample(layer), await sample({...layer, loaded:true}),
            await sample({...active, paused:true}), await sample(active)]));""",
          defaults={"mode": "none", "quality": "standard"})
        self.assertEqual([s[0] for s in out], ["registered", "registered, loaded, no telemetry",
                         "registered, loaded, paused", "registered, loaded, generating, 2x, 45.0 input FPS"])
        self.assertEqual(out[0][1], "2048 × 2304")
        self.assertIn("1792 × 2016", out[0][2])
        for _, limit, text in out[1:]:
            self.assertEqual(limit, "1792 × 2016")
            self.assertIn(limit, text)

    def test_the_external_guide_in_both_languages_leaves_the_layer_to_the_user(self):
        copy = json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        page = web.PAGE.read_text(encoding="utf-8")
        for control in ('id="mode-ofxr"', 'id="flow"', 'id="tracking"', 'id="generator"', "3+hybrid", "auto+dlssg"):
            self.assertNotIn(control, page)
        self.assertIn("https://github.com/tig3rmast3r/OFXR-Bridge/releases", page)
        guide = page.split('id="bridgeguide"', 1)[1].split("</details>", 1)[0]
        for phrase in ("DS2.exe", "90 Hz", "120 Hz", "F6", "Native Framegen", "OFXR", "GeForce", "Radeon", "AMD FSR",
                       "OpticalFlow → FidelityFX", "SSW"):
            self.assertIn(phrase, guide)
            self.assertTrue(any(phrase in line and key in guide for key, line in copy.items()), phrase)
        self.assertTrue(any("Radeon" in key and "Native without Framegen" in key and key in guide
                            and "Radeon" in line and "Nativo sem Framegen" in line for key, line in copy.items()))


if __name__ == "__main__":
    unittest.main()
