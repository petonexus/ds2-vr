"""The tool and the trial that compare the plants of the two eyes, on meadows made here."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import leaf_pair
import stage
import trial
from fake_leaves import AWAY, SIDE, LeafPlayer, meadow

out, inn = (math.tan(math.radians(angle)) for angle in SIDE)


def measure(*how, **more):
    return leaf_pair.measure(*meadow(*how, **more), [[out, inn], [inn, out]], .063)


class Pair(unittest.TestCase):
    def test_equal_plants_are_even_at_every_distance(self):
        rows = measure()
        self.assertEqual(list(rows), ["1.5-3", "3-7", "7-14", "14-40"], f"each strip in its own band, {AWAY} m")
        for band, row in rows.items():
            self.assertLess(abs(row["detail"]), .06, band)
            self.assertLess(row["rise"], .1, band)
        self.assertLess(leaf_pair.uneven(rows), .2)

    def test_a_smeared_right_eye_is_told_with_its_distance(self):
        rows = measure(4)
        for band in ("1.5-3", "3-7", "7-14"):
            self.assertGreater(rows[band]["detail"], .3, band)
        self.assertLess(abs(rows["14-40"]["detail"]), .06)
        self.assertGreater(leaf_pair.uneven(rows), leaf_pair.UNEVEN)

    def test_stone_is_not_grass(self):
        rows = measure(green=False)
        self.assertEqual(rows, {})
        self.assertIsNone(leaf_pair.uneven(rows))


class Trial(unittest.TestCase):
    def test_even_plants_pass_and_the_switch_is_left_on(self):
        player = LeafPlayer()
        trial.load("leaves")(player.stage)
        self.assertEqual(player.own, "1")

    def test_a_smeared_eye_fails(self):
        with self.assertRaisesRegex(stage.Failed, "as sharp in the right eye"):
            trial.load("leaves")(LeafPlayer(shared=True).stage)

    def test_a_place_without_plants_proves_nothing(self):
        with self.assertRaises(stage.Unknown):
            trial.load("leaves")(LeafPlayer(green=False).stage)


if __name__ == "__main__":
    unittest.main()
