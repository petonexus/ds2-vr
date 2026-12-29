"""The trial of a blow with a crate catches one that is followed late or not at all, or that hits with nobody there."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_crate import CrateBlowPlayer


class CrateBlow(unittest.TestCase):
    def test_a_crate_in_the_air_is_followed_and_touches_nothing(self):
        player = CrateBlowPlayer()
        trial.load("cratehit")(player.stage)
        self.assertEqual(player.told, 3, "the mod was told of each swing")
        self.assertFalse(player.off, "and the switch is as before")

    def test_what_went_wrong(self):
        for fault, why in (("own", "touches nothing"), ("blind", "looks for somebody"), ("late", "on its way"), ("stuck", "left to the game"),
                           ("quiet", "one cargo melee request")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("cratehit")(CrateBlowPlayer(fault).stage)
