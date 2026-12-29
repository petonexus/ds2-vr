"""The holster trial passes a game that keeps, puts away and draws the gun as the hand asks, and catches each that does not."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_holster import HolsterPlayer
import stage
import trial


class Holster(unittest.TestCase):
    def fails(self, fault, why):
        player = HolsterPlayer(fault)
        with self.assertRaisesRegex(stage.Failed, why):
            trial.load("p_holster")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_gun_that_goes_and_comes_at_the_hip_passes(self):
        player = HolsterPlayer()
        trial.load("p_holster")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_gun_that_a_lowered_arm_puts_away_is_caught(self):
        self.fails("lowered", "open arm lowered: the gun stays in the hand")

    def test_a_gun_that_stays_when_the_hand_opens_at_the_hip_is_caught(self):
        self.fails("deaf", "opens at the hip presses D-pad right")

    def test_a_gun_that_comes_out_again_only_after_a_while_is_caught(self):
        self.fails("slow", "at once: the pull out of the hip draws the gun")

    def test_a_gun_that_does_not_come_out_again_is_caught(self):
        self.fails("lost", "at once: the pull out of the hip draws the gun")

    def test_a_pull_that_the_bench_tore_proves_nothing(self):
        player = HolsterPlayer("lost")
        player.stage.pause.side_effect = lambda seconds: player.wait(max(seconds, .09))
        with self.assertRaisesRegex(stage.Unknown, "held the hand up"):
            trial.load("p_holster")(player.stage)


if __name__ == "__main__":
    unittest.main()
