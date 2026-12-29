"""The trials that only ask a question: each answer is told apart from the others, and "not answered" from "no"."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_gates import GatePlayer


class GateTrial(unittest.TestCase):
    def runs(self, name, fault=None):
        player = GatePlayer(fault)
        with player.patch:
            trial.load(name)(player.stage)
        return player

    def untold(self, name, fault, words):
        with self.subTest(fault), self.assertRaisesRegex(stages.Unknown, words):
            self.runs(name, fault)

    def answers(self, fault=None):
        player = self.runs("viewpages", fault)
        self.assertEqual((player.shown, player.pages, player.photo_on), ("eyes", (), False), "the game is left in the free world, with VR on")
        self.assertTrue(player.stage.context["restore_private_scene"])
        return player.noted("view")

    def test_view_is_told_on_each_page(self):
        found = self.answers()
        self.assertEqual([found[page]["answer"] for page in ("map", "system", "cargo", "lb with menu")], ["changed"] * 3 + ["nothing"])
        self.assertEqual([found[page]["pages"] for page in ("map", "system", "cargo")], [(2, 16, 28), (2, 16, 28, 19), (2, 16, 28, 5)])
        self.assertTrue(all("600 ms" not in found[page] for page in ("map", "system", "cargo")), "no hold where the tap did something")

    def test_a_page_that_ignores_the_tap_gets_a_hold(self):
        self.assertTrue(all(self.answers("hold")[page]["600 ms"] > 0 for page in ("map", "system", "cargo")))
        self.assertEqual([self.answers("deaf")[page]["answer"] for page in ("map", "system", "cargo")], ["nothing"] * 3)

    def test_the_wheel_is_walked_to_system_from_wherever_it_stands(self):
        self.assertEqual(self.answers("elsewhere")["system"]["pages"], (2, 16, 28, 19))

    def test_the_photo_mode_is_seen_and_left(self):
        self.assertEqual(self.answers("photo")["lb with menu"]["answer"], "changed")

    def test_what_cannot_be_told_is_no_no(self):
        self.untold("viewpages", "restless", "no answer for map, system, cargo")
        self.untold("viewpages", "nowhere", "no answer for system")
        self.untold("viewpages", "alone", "without the map")
        self.untold("goalmarks", "idle", "no step in the menu")
        self.untold("farmark", "use", "would not mark here")
        self.untold("farmark", "near", "not pressed both ways")
        self.untold("cordguard", "slack", "did not pull the cord taut")
        self.untold("cordguard", "odd", "neither 0 nor 1")
        self.untold("cordguard", "cordless", "no cord")

    def test_the_marks_get_their_pixel(self):
        player = self.runs("goalmarks")
        goal = player.noted("goal")
        self.assertEqual((goal["answer"], goal["good"], goal["same"]), ("places", 10, 10))
        self.assertEqual([mark["pixel"] for mark in goal["marks"]], [[38, 32], None], "straight ahead of the left eye, and behind it")
        self.assertFalse(player.marked, "the marks are turned off again")
        self.assertEqual(self.runs("goalmarks", "anew").noted("goal")["good"], 5)
        self.assertEqual(self.runs("goalmarks", "bare").noted("goal")["answer"], "no place")

    def test_x_is_pressed_in_first_person_and_in_the_far_view(self):
        player = self.runs("farmark")
        self.assertEqual((player.x, player.x_far, player.far, player.marked), (-1, 1, False, False))
        self.assertTrue(player.stage.context["restore_private_scene"])
        with self.assertRaisesRegex(stages.Broken, "does not close"):
            self.runs("farmark", "stuck")

    def test_the_cord_is_found_and_put_away(self):
        player = self.runs("cordguard")
        self.assertEqual((player.noted("answer"), player.drawn, player.last), ("yes", False, 0))
        self.assertEqual(list(player.noted("guards")), ["rifle 12", "cord 123", "taut"])


if __name__ == "__main__":
    unittest.main()
