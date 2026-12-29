"""The trial of the canteen, against a game that drinks as it should and ones that do not."""
import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_drink import DrinkPlayer
import stage as stages
import trial


class DrinkTrial(unittest.TestCase):
    def test_a_drink_passes(self):
        player = DrinkPlayer()
        trial.load("drink")(player.stage)
        self.assertEqual(player.asks, 1)
        json.dumps(player.stage.note.call_args.kwargs)  # result.json holds it: a Look in there lost the whole result (S134, 010)

    def test_a_mod_that_drinks_too_soon_or_not_at_all_fails(self):
        for fault, why in (("once", "there once asks for no drink"), ("open", "an open hand asks for no drink"),
                           ("breath", "closes at the mouth asks for no drink"), ("deaf", "drinks once"), ("dry", "the water goes down")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("drink")(DrinkPlayer(fault).stage)

    def test_a_player_without_one_says_nothing(self):
        with self.assertRaisesRegex(stages.Unknown, "no canteen"):
            trial.load("drink")(DrinkPlayer(carried=False).stage)


if __name__ == "__main__":
    unittest.main()
