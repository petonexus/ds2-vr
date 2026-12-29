"""A player who only stands there, against the fake game."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_stand import StandPlayer
import stage as stages
import trial


class Stand(unittest.TestCase):
    def test_eyes_that_stay_and_a_rest_that_comes_back_with_vr_off_pass(self):
        player = StandPlayer()
        trial.load("stand")(player.stage)
        self.assertFalse(player.panel.open)

    def test_a_game_that_counts_the_still_seconds_in_vr_fails_and_the_rest_is_named(self):
        with self.assertRaisesRegex(stages.Failed, r"both eyes stay .*'screen', 8, 'the game owns the camera'"):
            trial.load("stand")(StandPlayer(counts=True).stage)

    def test_a_game_that_counts_them_behind_the_panel_fails_and_the_panel_is_closed(self):
        player = StandPlayer(counts_behind_panel=True)
        with self.assertRaisesRegex(stages.Failed, "with the panel open"):
            trial.load("stand")(player.stage)
        self.assertFalse(player.panel.open)

    def test_a_game_that_never_rests_again_after_vr_fails(self):
        with self.assertRaisesRegex(stages.Failed, "with VR off the figure rests"):
            trial.load("stand")(StandPlayer(never=True).stage)


if __name__ == "__main__":
    unittest.main()
