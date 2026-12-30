"""The VR settings that the launcher shows and keeps before an opening, held against the mod's own list of them."""
import json
import re
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parents[i]) for i in (1, 0)]
import test_launcher_page
from launcher import app, fit, web

SOURCE = Path(__file__).resolve().parents[2] / "src"
OWN_HINT = ("render_scale_percent", "own_render_scale_percent")  # the panel says that a change restarts the picture, which means nothing before an opening


def source(name):
    return (SOURCE / name).read_text(encoding="utf-8")


class TheModsOwnList(unittest.TestCase):
    def test_controller_layouts_survive_developer_adjustments(self):
        quest = [1, 0, 2, 4, 3, 5, 6, 7, 8, 9, 10, 11, 12]
        index = [13, 1, 2, 3, 4, 5, 6, 8, 7, 9, 10, 12, 11]
        for profile, active, other in [(0, quest, index), (1, index, quest)]:
            kept = dict(control_profile=profile, control_map=active, control_other=other, menu_button=1-profile,
                        vr_controller_compatibility=1, wheel_tutorial=2)
            saved = json.loads(fit.text(fit.values(kept), True, kept))
            self.assertEqual(kept, {k: saved[k] for k in kept})
        for invalid in (index, [True] + quest[1:], [1] * 13, [0, 1], [None] * 13, {}, None):
            kept = dict(control_profile=0, control_map=invalid)
            self.assertNotIn("control_map", json.loads(fit.text(fit.values(kept), False, kept)))

    def test_every_setting_has_the_range_the_words_and_the_place_of_the_mod(self):
        number = r"(-?[\d.]+)f?"
        rows = [row for row in re.findall(r'\{"(\w+)", "([^"]+)", "([^"]*)", "([^"]*)", ' + ", ".join([number] * 5) + r"\},", source("core/fit.cpp")) if row[0] != fit.OLD]
        ours = [(one["key"], one["label"], one["unit"], one["hint"], *(float(one[name]) for name in ("least", "most", "step", "standard", "decimals")))
                for one in fit.SETTINGS]
        theirs = [(key, label, unit, fit.BY_KEY[key]["hint"] if key in OWN_HINT else hint, *map(float, rest)) for key, label, unit, hint, *rest in rows]
        self.assertEqual(len(rows), 39)
        self.assertEqual((fit.BY_KEY["physical_reload"]["group"], fit.BY_KEY["physical_reload"]["standard"]), (fit.GEAR, 0))
        self.assertEqual((fit.BY_KEY["board_lean"]["group"], fit.BY_KEY["board_lean"]["standard"]), (fit.COMFORT, 0))
        self.assertEqual((fit.BY_KEY["aim_weight"]["group"], fit.BY_KEY["aim_weight"]["standard"]), (fit.GEAR, 0))
        ladder = fit.BY_KEY["ladder_placement"]
        self.assertEqual((ladder["standard"], ladder["words"]), (0, ["Immersive", "Stabilized", "Head aiming"]))
        self.assertEqual((fit.BY_KEY["fps_overlay"]["group"], fit.BY_KEY["fps_overlay"]["standard"]), (fit.PICTURE, 0))
        self.assertEqual((fit.BY_KEY["vehicle_visor"]["group"], fit.BY_KEY["vehicle_visor"]["standard"]), (fit.COMFORT, 1))
        self.assertEqual(ours, theirs)
        names = re.search(r"enum class FitKey : std::size_t \{(.*?), Count", source("core/fit.h"), re.S)[1].replace("\n", " ").split(",")
        keys = dict(zip((name.strip() for name in names if name.strip() != "Sharpness"), (one["key"] for one in fit.SETTINGS)))
        body = re.search(r"std::size_t GroupOf\(.*?\n\}", source("ds2/panel.cpp"), re.S)[0]
        place = {keys[name]: 3 if group == "kPictureGroup" else int(group)
                 for cases, group in re.findall(r"((?:case \w+: ?)+)return (\w+);", body) for name in re.findall(r"case (\w+):", cases)}
        self.assertEqual({one["key"]: one["group"] for one in fit.SETTINGS}, {key: place.get(key, 0) for key in fit.BY_KEY})
        self.assertEqual(int(re.search(r'\\"version\\": (\d+)', source("core/fit.cpp"))[1]), fit.VERSION)

        copy = json.loads(web.PORTUGUESE.read_text(encoding="utf-8"))
        for name, label, hint in re.findall(r'case (\w+): return \{"([^"]*)", "([^"]*)"\};', source("ds2/panel_copy.cpp")):
            one = fit.BY_KEY[keys[name]]
            with self.subTest(name):
                self.assertEqual(copy[one["label"]], label)
                if one["hint"] and one["key"] not in OWN_HINT:
                    self.assertEqual(copy[one["hint"]], hint)
        for text in ("Language", "VR interface and desktop launcher", fit.SCALE_HINT):
            self.assertTrue(copy.get(text), text)
        for key in ("own_render_scale_percent", "render_scale_percent"):
            hint = fit.BY_KEY[key]["hint"]
            for text, words in ((hint, ("100%", "saved", "restore")), (copy[hint], ("100%", "salva", "volte"))):
                for word in words:
                    self.assertIn(word, text.lower())

    def test_player_controller_and_wheel_settings_survive_a_development_edit(self):
        for toggle in (0, 1):
            for stage in range(4):
                kept = {"version": 4, "player_frames": 0, "vr_controller_compatibility": toggle, "wheel_tutorial": stage,
                        "arm_reach_cm": [60, 78], "aim_weight": 1, "board_lean": 1, "player_scale_min": 50, "render_scale_percent": 55}
                found = fit.values(kept)
                found["turn_degrees"] = 60
                updated = json.loads(fit.text(found, False, kept))
                self.assertLessEqual(kept.items(), updated.items())
                self.assertEqual(updated["turn_degrees"], 60)
        for bad in (-1, 4, True, 0.5, "1"):
            kept = {"vr_controller_compatibility": bad, "wheel_tutorial": bad}
            self.assertFalse(kept.keys() & json.loads(fit.text(fit.values(kept), False, kept)).keys())

    def test_menu_binding_in_a_player_copy_survives_a_development_edit(self):
        for value in (0, 1, 2, 3, -1, .5, True, "1", None):
            kept = {"version": 4, "menu_button": value, "vr_controller_compatibility": 0, "arm_reach_cm": [67, 63],
                    "wheel_tutorial": 2, "aim_weight": 1, "render_scale_percent": 55, "player_scale_min": 50, "player_frames": 0}
            found = fit.values(kept)
            found["turn_degrees"] = 60
            written = json.loads(fit.text(found, True, kept))
            if type(value) is not int or value not in (0, 1, 2):
                self.assertNotIn("menu_button", written)
                del kept["menu_button"]
            self.assertLessEqual(kept.items(), written.items())
            self.assertEqual(written["turn_degrees"], 60)

    def test_a_development_edit_preserves_both_controller_layouts(self):
        touch = [0, 1, 2, 4, 3, 5, 6, 7, 8, 9, 10, 12, 11]
        index = [13, 1, 2, 5, 4, 3, 6, 8, 7, 10, 9, 11, 12]
        for profile, active, other in ((0, touch, index), (1, index, touch)):
            kept = dict(version=4, menu_button=0, control_profile=profile, control_map=active, control_other=other,
                        arm_reach_cm=[62, 78], board_lean=1)
            for language in (False, True):
                result = json.loads(fit.text(fit.values(kept), language, kept))
                self.assertLessEqual(kept.items(), result.items())
        for invalid in (index, touch[:-1], [0] * 13, touch[:7] + [11, 8, 9, 10, 12, 7], [False] + touch[1:]):
            kept = dict(control_profile=0, control_map=invalid, control_other=index)
            self.assertFalse(set(kept) & json.loads(fit.text(fit.values(kept), False, kept)).keys())
        kept = dict(control_profile=1, control_map=index, control_other=index)
        result = json.loads(fit.text(fit.values(kept), False, kept))
        self.assertNotIn("control_other", result)
        self.assertEqual(result["control_map"], index)

    def test_extreme_numbers_in_an_imported_profile_do_not_break_the_panel(self):
        kept = {"version": 4, "arm_reach_cm": [10**399, 78], "board_lean": 10**399,
                "subtitle_distance_m": 1e308, "menu_button": 2}
        found = fit.values(kept)
        self.assertEqual((found["board_lean"], found["subtitle_distance_m"]), (0, 3))
        updated = json.loads(fit.text(found, False, kept))
        self.assertNotIn("arm_reach_cm", updated)
        self.assertEqual(updated["menu_button"], 2)

    def test_a_file_of_any_version_reads_as_the_mod_reads_it(self):
        """The cases of tests/unit/core/fit_tests.cpp."""
        for kept, expected in [
                ({"version": 4, "board_lean": 0.8}, {"board_lean": 0}),
                ({"version": 4, "board_lean": 2}, {"board_lean": 0}),
                ({"version": 4, "board_lean": True}, {"board_lean": 0}),
                ({"version": 4, "ladder_placement": 2}, {"ladder_placement": 2}),
                ({"version": 4, "ladder_placement": 7}, {"ladder_placement": 0}),
                (None, {"truck_seat_cm": -11, "wrist_always": 1, "subtitle_distance_m": 1.75}),
                ({"version": 4, "camera_height_cm": 5}, {"camera_height_cm": 5, "truck_seat_cm": -11, "motorcycle_seat_cm": -9}),
                ({"version": 2, "camera_height_cm": 8, "truck_seat_cm": -3, "board_height_cm": -5},
                 {"camera_height_cm": 8, "truck_seat_cm": -3, "board_height_cm": -5, "motorcycle_seat_cm": 8}),
                ({"version": 3, "camera_height_cm": 20, "gloves_only": 1}, {"camera_height_cm": 8, "gloves_only": 1}),
                ({"version": 3, "camera_height_cm": 0}, {"camera_height_cm": 0}),
                ({"version": 3, "camera_height_cm": -15}, {"camera_height_cm": -20}),
                ({"truck_seat_cm": 0}, {"truck_seat_cm": 0, "motorcycle_seat_cm": -9}),
                ({"version": 9, "turn_degrees": 90, "vibration_percent": 9999, "camera_height_cm": -50, "extra": 1},
                 {"turn_degrees": 90, "vibration_percent": 150, "camera_height_cm": -20}),
                ({"version": 4, "sharpness_percent": True, "turn_degrees": float("nan"), "crouch_depth_cm": "30"},
                 {"turn_degrees": 45, "crouch_depth_cm": 25}),
                ({"version": 4, "scene_way": 0}, {"scene_way": 1}),  # the flat screen, which left the choice
                ({"version": 4, "scene_way": 3}, {"scene_way": 1}),  # through the character's eyes, a try of R41
                ({"version": 4, "camera_height_cm": 0}, {"throw_strength_percent": 210, "immersive_climbing": 1, "own_render_scale_percent": 80}),
                ({"version": 4, "sharpness_percent": 65, "throw_strength_percent": 180, "immersive_climbing": 0, "own_render_scale_percent": 85},
                 {"throw_strength_percent": 180, "immersive_climbing": 0, "own_render_scale_percent": 85})]:
            with self.subTest(kept):
                found = fit.values(kept)
                self.assertEqual({key: found[key] for key in expected}, expected)
        self.assertEqual([fit.snap(fit.BY_KEY["subtitle_distance_m"], value) for value in (1.87, 1.88, 0, 9)], [1.75, 2.0, 1, 3])


class Kept(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="ds2vr-launcher-fit-")
        self.addCleanup(temp.cleanup)
        self.lab = Path(temp.name)
        self.server = web.make({"lab_dir": temp.name})
        self.addCleanup(self.server.server_close)
        self.launcher = self.server.launcher

    def shown(self):
        return {one["key"]: one["value"] for one in self.launcher.state()["fit"]["settings"]}

    def file(self):
        return json.loads((self.lab / "fit.json").read_text(encoding="utf-8"))

    def test_vehicle_visor_defaults_to_full_and_remembers_compact(self):
        self.assertEqual(self.shown()["vehicle_visor"], 1)
        self.assertTrue(self.launcher.set_fit("vehicle_visor", 0)["ok"])
        self.assertTrue(self.launcher.set_fit("truck_seat_cm", 3)["ok"])
        self.assertEqual(self.shown()["vehicle_visor"], 0)
        self.assertTrue(self.launcher.set_fit("vehicle_visor", 1)["ok"])
        self.assertNotIn("vehicle_visor", self.file())
        self.assertEqual(self.shown()["vehicle_visor"], 1)
        self.assertEqual(self.shown()["truck_seat_cm"], 3)

    def test_a_change_is_kept_for_the_next_opening_beside_everything_that_was_there(self):
        his = {"version": 4, "camera_height_cm": 8, "smooth_turn_dps": 60, "board_height_cm": 2, "ui_language": 1}
        (self.lab / "fit.json").write_text(json.dumps(his), encoding="utf-8")
        self.assertEqual(self.launcher.set_fit("vibration_percent", 63), {"ok": True})
        self.assertEqual(self.launcher.set_fit("gloves_only", 1), {"ok": True})
        self.assertLessEqual((his | {"vibration_percent": 60, "gloves_only": 1}).items(), self.file().items())
        self.assertNotIn("truck_seat_cm", self.file(), "one that was never touched follows the mod's standard")
        self.assertEqual(self.shown()["vibration_percent"], 60)
        self.launcher.set_fit("gloves_only", 0)
        self.launcher.set_fit("ui_language", 0)
        self.assertEqual({"gloves_only", "ui_language"} & self.file().keys(), set())
        self.assertEqual(self.launcher.language(), "en")

    def test_what_left_the_menus_is_not_shown_and_a_kept_sharpness_stays_as_it_was(self):
        (self.lab / "fit.json").write_text('{"version": 4, "sharpness_percent": 15, "world_scale_percent": 112}', encoding="utf-8")
        self.assertEqual({"sharpness_percent", "world_scale_percent"} & self.shown().keys(), set())
        self.assertEqual(self.launcher.set_fit("turn_degrees", 60), {"ok": True})
        self.assertEqual((self.file()["turn_degrees"], self.file()["sharpness_percent"]), (60, 15))
        self.assertNotIn("world_scale_percent", self.file())
        for key in ("sharpness_percent", "world_scale_percent"):
            self.assertFalse(self.launcher.set_fit(key, 100)["ok"])

    def test_the_old_breath_speed_is_kept_but_cannot_be_set(self):
        key = "breath_pace_percent"
        (self.lab / "fit.json").write_text(json.dumps({"version": 4, key: 40}), encoding="utf-8")
        self.assertNotIn(key, self.shown())
        self.assertFalse(self.launcher.set_fit(key, 0)["ok"])
        self.assertTrue(self.launcher.set_fit("turn_degrees", 60)["ok"])
        self.assertEqual(self.file()[key], 40)

    def test_the_tips_that_he_has_learned_are_kept_and_not_shown(self):
        learned = {"Gun RightGrip": [3, 20813]}
        (self.lab / "fit.json").write_text(json.dumps({"version": 4, "tips_seen": 5, "tips_learned": learned}), encoding="utf-8")
        self.assertFalse({"tips_seen", "tips_learned"} & self.shown().keys())
        self.assertEqual((self.shown()["tips_when"], self.shown()["tips"]), (1, 1))
        self.assertEqual(self.launcher.set_fit("tips_when", 2), {"ok": True})
        self.assertEqual((self.file()["tips_when"], self.file()["tips_learned"]), (2, learned))
        self.assertNotIn("tips_seen", self.file(), "the count of an older mod")

    def test_who_had_turned_the_tips_off_has_none(self):
        (self.lab / "fit.json").write_text('{"version": 4, "tips": 0}', encoding="utf-8")
        self.assertEqual((self.shown()["tips_when"], self.shown()["tips"]), (0, 1))
        self.assertEqual(self.launcher.set_fit("tips", 2), {"ok": True})
        self.assertEqual((self.file()["tips_when"], self.file()["tips"]), (0, 2))

    def test_invalid_ultra_graphics_cannot_become_an_active_preset_after_an_edit(self):
        path = self.lab / "fit.json"
        path.write_text('{"version":4,"ultra":1,"graphics":[3]}', encoding="utf-8")
        self.assertTrue(self.launcher.set_fit("turn_degrees", 60)["ok"])
        self.assertNotIn("graphics", self.file())
        self.assertFalse(self.file().get("ultra"))

    def test_development_edits_keep_manual_player_scales_and_legacy_defaults_separate(self):
        regular, own = "render_scale_percent", "own_render_scale_percent"
        path = self.lab / "fit.json"
        kept = {"version": 4, "player_frames": 0, "preferred_hz": 72, "triple_72": 1, "quad_80": 1, "ultra": 1,
                "graphics": [1, 0, 2, 1, 2, 1, 0, 2], regular: 65, own: 50, "player_scale_min": 50}
        path.write_text(json.dumps(kept), encoding="utf-8")
        self.assertTrue(self.launcher.set_fit("turn_degrees", 60)["ok"])
        self.assertEqual(kept, {key: self.file()[key] for key in kept})
        self.assertTrue(self.launcher.set_fit(own, 100)["ok"])
        self.assertEqual((self.file()[regular], self.file()["player_scale_min"]), (65, 50))
        self.assertTrue(self.launcher.set_fit(regular, 85)["ok"])
        self.assertNotIn("player_scale_min", self.file())
        self.assertTrue(self.launcher.set_fit(own, 75)["ok"])
        self.assertEqual((self.file()[own], self.file()["player_scale_min"]), (75, 50))
        del kept["player_scale_min"]
        path.write_text(json.dumps(kept), encoding="utf-8")
        self.assertEqual((self.shown()[regular], self.shown()[own]), (80, 80))
        self.assertTrue(self.launcher.set_fit("turn_degrees", 60)["ok"])
        self.assertNotIn("player_scale_min", self.file())
        self.assertNotIn("player_scale_min", json.loads(fit.text(fit.values({}), False, {})))

    def test_vr_arm_measurement_survives_desktop_edits_as_a_pair(self):
        for pair in ([60, 78], [40, 105], [0, 72], [60], [True, 70], [75.5, 75], [50, 106], "other"):
            with self.subTest(pair=pair):
                kept = {"version": 4, "arm_reach_cm": pair}
                (self.lab / "fit.json").write_text(json.dumps(kept), encoding="utf-8")
                self.assertTrue(self.launcher.set_fit("turn_degrees", 60)["ok"])
                self.assertEqual(self.file().get("arm_reach_cm"), pair if pair in ([60, 78], [40, 105]) else None)

    def test_each_kind_of_frames_keeps_a_render_scale_of_its_own(self):
        (self.lab / "fit.json").write_text('{"version": 4, "render_scale_percent": 60, "own_render_scale_percent": 75}', encoding="utf-8")
        self.assertEqual((self.shown()["render_scale_percent"], self.shown()["own_render_scale_percent"]), (60, 75))
        self.assertEqual(self.launcher.set_fit("render_scale_percent", 65), {"ok": True})
        self.assertEqual((self.file()["render_scale_percent"], self.file()["own_render_scale_percent"]), (65, 75))
        self.assertEqual(self.launcher.set_fit("own_render_scale_percent", 70), {"ok": True})
        self.assertEqual((self.file()["render_scale_percent"], self.file()["own_render_scale_percent"]), (65, 70))

    def test_a_mod_without_scenes_in_depth_has_no_row_for_them_and_his_choice_stays_in_the_file(self):
        self.assertEqual(re.search(r"kScenesInDepth = (\w+);", source("core/fit.h"))[1], str(fit.SCENES_IN_DEPTH).lower(), "the mod and the launcher say the same")
        for kept in ({"version": 4, "scene_way": 2}, {"version": 4, "scene_way": 1}, {"version": 4}):
            (self.lab / "fit.json").write_text(json.dumps(kept), encoding="utf-8")
            with self.subTest(kept), mock.patch.object(fit, "SCENES_IN_DEPTH", True):
                self.assertEqual(self.shown()["scene_way"], kept.get("scene_way", 1))
            with self.subTest(kept), mock.patch.object(fit, "SCENES_IN_DEPTH", False):
                self.assertNotIn("scene_way", self.shown())
                self.assertFalse(self.launcher.set_fit("scene_way", 0)["ok"])
                self.assertEqual(self.launcher.set_fit("turn_degrees", 60), {"ok": True})
                self.assertEqual(fit.values(self.file())["scene_way"], kept.get("scene_way", 1))

    def test_the_page_reaches_both_only_with_the_token_of_its_launch(self):
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.shutdown)

        def post(path, body, token=self.server.token):
            request = urllib.request.Request(f"http://{self.server.host}{path}", json.dumps(body).encode(), {"X-Launcher-Token": token})
            try:
                with urllib.request.urlopen(request, timeout=5) as answer:
                    return answer.status, json.loads(answer.read())["ok"]
            except urllib.error.HTTPError as problem:
                with problem:
                    return problem.code, json.loads(problem.read())["ok"]
        change = {"key": "turn_degrees", "value": 60}
        self.assertEqual(post("/api/fit", change, "another"), (403, False))
        self.assertFalse((self.lab / "fit.json").exists())
        self.assertEqual(post("/api/fit", change), (200, True))
        self.assertEqual(self.file()["turn_degrees"], 60)
        self.assertEqual(post("/api/development", {"on": True}), (200, True))
        self.assertEqual(post("/api/choice", {"mode": "none", "quality": "balanced"}, "another"), (403, False))
        self.assertEqual(post("/api/choice", {"mode": "none", "quality": "balanced"}), (200, True))
        self.assertIs(self.launcher.development(), True)
        with urllib.request.urlopen(f"http://{self.server.host}/", timeout=5) as page:
            self.assertIn("input[type=range]", page.read().decode())

    def test_nothing_else_can_be_written(self):
        for key, value in [("version", 1), ("extra", 1), (None, 1), (["turn_degrees"], 1), ("turn_degrees", "45"), ("turn_degrees", True),
                           ("turn_degrees", None), ("turn_degrees", float("inf"))]:
            with self.subTest(key=key, value=value):
                self.assertFalse(self.launcher.set_fit(key, value)["ok"])
        self.assertFalse((self.lab / "fit.json").exists())

    def test_during_a_headset_session_the_settings_are_those_of_the_game_and_stay_as_they_are(self):
        run = "20261222-140000"
        profile = self.lab / "evidence/game" / run / "profile/AppData/Local/ds2vr/fit.json"
        profile.parent.mkdir(parents=True)
        profile.write_text('{"version": 4, "turn_degrees": 90}', encoding="utf-8")
        self.assertEqual(self.launcher.fit(run)["turn_degrees"], 90)
        active = self.lab / "active.json"
        active.write_text(json.dumps({"child": {"pid": 1, "created": 1, "run": run}}), encoding="utf-8")
        with mock.patch.object(app.machine, "alive", return_value=True):
            self.assertFalse(self.launcher.set_fit("turn_degrees", 30)["ok"])
            active.write_text(json.dumps({"owner": {"pid": 1, "created": 1}}), encoding="utf-8")
            self.assertTrue(self.launcher.set_fit("turn_degrees", 30)["ok"], "a session of the bench keeps no settings of his")
        active.write_text(json.dumps({"child": {"pid": 1, "created": 1, "run": run}}), encoding="utf-8")
        with mock.patch.object(app.machine, "alive", return_value=False):
            self.assertTrue(self.launcher.set_fit("turn_degrees", 60)["ok"], "a game that is gone brings nothing back")

    def test_the_development_options_stay_away_until_asked_for_and_the_choice_outlives_the_launcher(self):
        self.assertIs(self.launcher.state()["development"], False)
        self.assertEqual(self.launcher.set_development(True), {"ok": True})
        with web.make({"lab_dir": str(self.lab)}) as later:
            self.assertIs(later.launcher.state()["development"], True)
        self.assertFalse(self.launcher.set_development("yes")["ok"])

    def test_legacy_external_choice_never_enables_native_generation_and_keeps_each_scale(self):
        page = self.lab / "launcher.json"
        page.write_text('{"mode":"ofxr", "quality":"light", "development":true}', encoding="utf-8")
        settings = {"version": 4, "player_frames": 3, "player_picture": 2, "player_quality": 1, "first_steps": 1,
                    "own_render_scale_percent": 95, "render_scale_percent": 85, "smooth_turn_dps": 45}
        (self.lab / "fit.json").write_text(json.dumps(settings), encoding="utf-8")
        self.assertEqual(self.launcher.choice(), {"mode": "none", "quality": "light", "picture": 0, "legacy_ofxr": True})
        self.assertEqual(self.file(), settings, "reading a page never rewrites a profile")
        self.assertEqual(self.launcher.set_choice("none", "light"), {"ok": True})
        self.assertNotIn("legacy_ofxr", self.launcher.choice())
        self.assertTrue(self.launcher.development())
        self.assertEqual(self.launcher.set_fit("smooth_turn_dps", 0), {"ok": True})
        self.assertLessEqual((settings | {"player_frames": 1, "smooth_turn_dps": 0}).items(), self.file().items())

    def test_every_native_picture_has_its_own_index_and_invalid_indices_are_refused(self):
        for index in (2, 0, 1):
            self.assertEqual(self.launcher.set_choice("mod", "detail", index), {"ok": True})
            self.assertEqual(self.launcher.set_choice("none", "light"), {"ok": True})
            self.assertEqual(self.launcher.choice(), {"mode": "none", "quality": "light", "picture": index})
        for value in (True, -1, 3, 0.5, "2", "whole", []):
            self.assertFalse(self.launcher.set_choice("mod", "detail", value)["ok"])
        self.assertEqual(self.launcher.choice(), {"mode": "none", "quality": "light", "picture": 1})

    def test_the_page_starts_with_the_mod_s_own_frames_until_he_picks_another_kind(self):
        def starts():
            with web.make({"lab_dir": str(self.lab)}) as later:
                return {key: later.launcher.state()["defaults"][key] for key in ("mode", "quality")}
        self.assertEqual(starts(), {"mode": "mod", "quality": None})
        self.launcher.set_development(True)
        self.assertFalse(self.launcher.set_choice("ofxr", "detail")["ok"])
        self.assertEqual(self.launcher.set_choice("none", "detail"), {"ok": True})
        self.assertEqual(self.launcher.set_choice(None, "light"), {"ok": True})
        self.assertEqual(starts(), {"mode": "none", "quality": "light"})
        self.assertIs(self.launcher.development(), True, "one choice takes nothing away from the others")
        for mode, quality in [("both", "detail"), ("mod", "huge"), ("mod", None), (["mod"], "detail"), (0, "detail"), ("", "detail"), ("mod", ["detail"])]:
            with self.subTest(mode=mode, quality=quality):
                self.assertFalse(self.launcher.set_choice(mode, quality)["ok"])
        self.assertEqual(starts(), {"mode": "none", "quality": "light"})
        (self.lab / "launcher.json").write_text('{"mode": 3, "quality": {}}', encoding="utf-8")
        self.assertEqual(starts(), {"mode": "mod", "quality": None})


@unittest.skipUnless(test_launcher_page.NODE, "the script of the page is run with node")
class Page(unittest.TestCase):
    run_page = test_launcher_page.Script.run_page

    def test_a_row_of_words_counts_from_its_least(self):
        settings = json.dumps(fit.listed({"version": 4, "scene_way": 2}))
        said = self.run_page("""
          const [row] = element('settings').children.filter(row => find(row, node => node.className === 'name')[0].textContent === 'Scenes');
          const [input] = find(row, node => node.tag === 'select');
          console.log(JSON.stringify([input.value, input.children.map(one => [one.value, one.textContent])]));""",
                             setup=f"state.fit = {{locked: false, settings: {settings}}};")
        self.assertEqual(said, ["2", [["1", "Window"], ["2", "Around you"]]])


if __name__ == "__main__":
    unittest.main()
