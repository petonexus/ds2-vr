"""The trial of the ways to the game's menu: where the finger lies, and what counts as a menu that opens well."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import human_motion as human
import menu_trial
import stage as stages
import trial
from fake_menu import MenuPlayer
from fake_player import rotate, turned


class MenuTrial(unittest.TestCase):
    def test_the_finger_lies_on_the_back_of_the_wrist(self):
        left = human.watch(menu_trial.HAND)
        q = turned(*left[3:])
        panel = [p + .05 * b + .03 * y for p, b, y in zip(left, rotate(q, (-1, 0, 0)), rotate(q, (0, 1, 0)))]  # core::WristPanel
        for gap in (.02, .25):
            right = menu_trial.on_the_watch(left, gap)
            tip = [p + t for p, t in zip(right, rotate(turned(*right[3:]), (0, -.10, -.03)))]  # core::WristTouch
            self.assertAlmostEqual(math.dist(tip, panel), gap, 2)

    def test_a_menu_as_slow_as_his_passes(self):
        player = MenuPlayer()
        trial.load("menuopens")(player.stage)
        rows = player.stage.note.call_args.kwargs["openings"]
        self.assertEqual([row["way"] for row in rows], ["touched", "held"] * 2)
        self.assertTrue(all(row["menu"] - row.get("start", 0) > 1.2 for row in rows if row["way"] == "held"))

    def test_both_eyes_before_the_menu_fail(self):
        with self.assertRaisesRegex(stages.Failed, "stays flat"):
            trial.load("menuopens")(MenuPlayer(flash=True).stage)

    def test_a_press_that_opens_nothing_fails(self):
        with self.assertRaisesRegex(stages.Failed, "menu opens"):
            trial.load("menuopens")(MenuPlayer(press=False).stage)


if __name__ == "__main__":
    unittest.main()
