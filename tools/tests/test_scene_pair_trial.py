"""The trial of both eyes from the game's own camera: what passes, what each fault is called, and that the terminal is left."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import numpy
from PIL import Image

import scene_pair_trial
import stage as stages
import trial
from fake_scene_pair import BEHIND, SCREEN, ScenePlayer


class ScenePair(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = folder.name

    def run_with(self, flaw="", **kwargs):
        player = ScenePlayer(self.folder, flaw, **kwargs)
        try:
            trial.load("scenepair")(player.stage)
        finally:
            self.player = player
        return player

    def test_a_pair_with_depth_and_the_way_back_pass(self):
        for offer, ms in (("terminal_hold", 1650), ("terminal_tap", 140)):
            player = self.run_with(offer=offer)
            self.assertEqual(player.presses, [("x", ms), ("b", 180)])
            self.assertTrue(player.stage.context["restore_private_scene"])
            facts = player.noted()
            self.assertAlmostEqual(facts["pairs_per_second"], 27, delta=1)
            self.assertEqual(facts["relief_px"]["flat"][1], 0)
            self.assertEqual(facts["relief_px"]["deep"][1:], (14, SCREEN - BEHIND))
            self.assertEqual(facts["around_relief_px"][1], 14)
            self.assertEqual(facts["cut_frames"], 2)
            self.assertAlmostEqual(facts["terminal_camera"]["lens_degrees"][0], 43.6, 1)

    def test_the_edge_of_the_big_screen_is_no_depth(self):
        """A poster on a plain wall, both of them seen through the screen at one distance, whose edge lies nearer."""
        poster = numpy.random.default_rng(5).integers(0, 255, (96, 160), dtype=numpy.uint8)
        for eye, edge, seen in (("left", 200, 400), ("right", 200 - SCREEN, 400 - SCREEN + BEHIND)):
            picture = numpy.zeros((640, 960), dtype=numpy.uint8)
            picture[64:576, edge:edge + 560] = 118
            picture[256:352, seen:seen + 160] = poster
            Image.fromarray(picture).save(Path(self.folder) / f"{eye}.png")
        places, spread, middle = scene_pair_trial.relief(*(Path(self.folder) / f"{eye}.png" for eye in ("left", "right")), (1, 1, 1, 1))
        self.assertGreaterEqual(places, scene_pair_trial.ENOUGH)
        self.assertEqual((spread, middle), (0, SCREEN - BEHIND))

    def test_the_pace_of_play_is_told_apart_from_a_pair_that_works(self):
        for pace, played in ((27, False), (33, True)):
            self.assertIs(self.run_with(pace=pace).noted()["pace_of_play"], played)

    def test_a_build_without_the_command_still_tells_the_camera(self):
        with self.assertRaisesRegex(stages.Unknown, "no `scene` command"):
            self.run_with("old")
        self.assertIn("terminal_camera", self.player.noted())
        self.assertIsNone(self.player.noted()["cut_frames"])
        self.assertEqual(self.player.presses[-1], ("b", 180))

    def test_each_fault_has_its_name_and_the_terminal_is_left(self):
        for flaw, words in (("same", "behind the glass"), ("swapped", "behind the glass"), ("pushed", "depth that the flat screen lacks"),
                            ("never", "for each eye"), ("empty", "with something in it"), ("stuck", "gives the controls back"), ("slow", "pairs a second"), ("ends", "ended: a test"),
                            ("stays", "one view again"), ("world", "the big screen"), ("moves", "where it was"), ("faults", "did not fault")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, words):
                self.run_with(flaw)
            self.assertEqual(self.player.presses[-1], ("b", 180))
            self.assertIsNone(self.player.pair_at)

    def test_all_around_him_the_world_stands_and_his_head_turns(self):
        facts = self.run_with().noted()
        self.assertNotIn("shot_turned", facts)
        self.assertEqual(facts["stand"], {"at": [2, 0, 1.6], "faces": 90, "looks": 90})
        self.assertEqual(facts["stand_turned"], {"at": [2, 0, 1.6], "faces": 90, "looks": 120})
        self.assertEqual(facts["around_pairs"], facts["around_named"])
        self.assertEqual(facts["turn_aside_deg"], [0, 0])
        self.assertEqual(self.player.yaw, 200)

    def test_the_incoming_camera_and_the_eyes_come_from_the_same_accepted_pair(self):
        facts = self.run_with(shots=True).noted()
        self.assertEqual(facts["shot_window"]["run"], 1)
        self.assertEqual(facts["shot_around"]["run"], facts["shot_turned"]["run"])
        self.assertEqual(facts["shot_turned"]["run"], 2)
        self.assertLess(facts["shot_around"]["latest"]["tick_ms"], facts["shot_turned"]["latest"]["tick_ms"])
        self.assertEqual(facts["shot_turned"]["latest"]["camera"], facts["shot_turned"]["latest"]["eyes"])

    def test_each_fault_of_all_around_has_its_name_too(self):
        for flaw, words in (("refuses", "takes a pair for all around him: a test"), ("flat", "all around him in the headset"),
                            ("follows", "neither turns nor slides"), ("mirrored", "to the same side"), ("guessed", "which head"),
                            ("off", "where the game's camera is"), ("sways", "stands while his head turns")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, words):
                self.run_with(flaw)
            self.assertEqual(self.player.presses[-1], ("b", 180))
            self.assertIsNone(self.player.pair_at)
            self.assertEqual(self.player.yaw, 200)

    def test_a_turn_that_was_not_seen_says_nothing(self):
        for flaw, words in (("late", "missed it"), ("plain", "no pictures in between")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Unknown, words):
                self.run_with(flaw)
            self.assertEqual(self.player.presses[-1], ("b", 180))
            self.assertEqual(self.player.yaw, 200)

    def test_elsewhere_nothing_is_pressed(self):
        for change in ({"scene": "slope"}, {"scene_sha256": None}):
            player = ScenePlayer(self.folder)
            player.stage.context.update(change)
            with self.assertRaises(stages.Unknown):
                trial.load("scenepair")(player.stage)
            self.assertEqual(player.presses, [])
        with self.assertRaisesRegex(stages.Unknown, "not offered"):
            self.run_with(offer="none")
        self.assertEqual(self.player.presses, [])


if __name__ == "__main__":
    unittest.main()
