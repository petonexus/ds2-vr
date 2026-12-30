import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1])]
import stage as stages
import trial
from fake_arms import SpreadPlayer


class Arms(unittest.TestCase):
    def test_it_passes_when_spread_arms_hold_both_straps_on_a_walk_or_off_balance(self):
        trial.load("openarms")(SpreadPlayer().stage)

    def test_it_fails_for_arms_that_hold_always_never_one_strap_for_good_or_by_moments(self):
        for fault, problem in (("always", "somebody who stands well"), ("reactive_only", "on a walk"),
                               ("never", "hold both straps"), ("one", "hold both straps"), ("keeps", "hands at rest hold no strap"),
                               ("drops", "while the arms are out")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, problem):
                player = SpreadPlayer()
                setattr(player, fault, True)
                trial.load("openarms")(player.stage)


if __name__ == "__main__":
    unittest.main()
