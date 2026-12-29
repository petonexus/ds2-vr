"""lab/trials/boxstrike.py over a stand-in: it finds somebody, throws at him, and says no more than it saw."""
import math
import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import foe_way
import stage as stages
import trial
from fake_foe import FoePlayer


class Foe(unittest.TestCase):
    def run_with(self, *fault, **told):
        player = FoePlayer(*fault, **told)
        trial.load("boxstrike")(player.stage)
        return player

    def ends(self, kind, why, *fault, **told):
        with self.assertRaisesRegex(kind, why):
            self.run_with(*fault, **told)

    def test_it_walks_there_and_the_first_crate_strikes(self):
        for wall in (0, 90):
            with self.subTest(wall=wall):
                player = self.run_with(wall=wall)
                self.assertEqual((player.told, player.rides), (1, False))
                self.assertLess(math.dist(player.at, player.foe), foe_way.THROWS_AT + 1)

    def test_somebody_beside_the_place_is_found_too(self):
        self.assertEqual(self.run_with(foe=(-2800.0, -1310.0)).told, 1)

    def test_another_scene_has_him_where_it_begins(self):
        self.assertEqual(self.run_with(scene="beside", at=(10.0, 10.0), foe=(16.0, 18.0)).told, 1)

    def test_a_crate_that_goes_through_him_fails(self):
        self.ends(stages.Failed, "goes through him", "through")

    def test_what_was_not_seen_is_unknown(self):
        self.ends(stages.Unknown, "nobody there", foe=None)
        self.ends(stages.Unknown, "went past him", "wide")
        self.ends(stages.Unknown, "no crate was thrown", "kept")
        self.ends(stages.Broken, "a crate on the back", crates=0)


if __name__ == "__main__":
    unittest.main()
