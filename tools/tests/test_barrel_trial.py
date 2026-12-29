"""The barrel trial tells a gun that jumps, and a hand in the air that holds one, from the real thing."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_ammo import BarrelPlayer
import stage
import trial


class Barrel(unittest.TestCase):
    def fails(self, player, why):
        with self.assertRaisesRegex(stage.Failed, why):
            trial.load("barrelhold")(player.stage)
        self.assertEqual(player.slot, 4)
        self.assertFalse(player.drawn)

    def test_the_gun_must_not_turn_as_the_hand_closes(self):
        player = BarrelPlayer()
        player.jumps = True
        self.fails(player, "above: the gun does not turn when the hand closes")

    def test_a_hand_in_the_air_must_hold_nothing(self):
        player = BarrelPlayer()
        player.takes_all = True
        self.fails(player, "far: the hand holds the gun, and nothing in the air")


if __name__ == "__main__":
    unittest.main()
