import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1])]
import stage as stages
import trial
from fake_lean import LeanPlayer


class Lean(unittest.TestCase):
    def test_it_passes_when_the_side_that_pulls_shakes_and_nothing_else(self):
        player = LeanPlayer()
        trial.load("leanpull")(player.stage)
        self.assertEqual(player.told, 0)

    def test_it_fails_for_the_wrong_hand_both_hands_one_strength_and_one_that_goes_on(self):
        for fault, problem in (("other", "right hand shakes"), ("both", "other hand still"), ("even", "more near the fall"), ("stays", "stands well")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, problem):
                player = LeanPlayer()
                setattr(player, fault, True)
                trial.load("leanpull")(player.stage)


if __name__ == "__main__":
    unittest.main()
