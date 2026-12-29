"""The trial of the way over the top of a ladder catches the one where the stick did nothing."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_placement import PlacementPlayer


class LadderTop(unittest.TestCase):
    def test_the_way_over_the_top_of_a_ladder(self):
        player = PlacementPlayer.for_trial("laddertop")
        player.fits["immersive_climbing"] = 0
        trial.load("laddertop")(player.stage)
        self.assertEqual(player.fits["immersive_climbing"], 0, "his own choice is back")
        for fault, why in (("stuck", "takes him over the top: 3.1 m are left"), ("loose", "farther down only the hands climb"),
                           ("turns", "the view goes over the top as it was"), ("flat", "both eyes stay on the way over the top")):
            player = PlacementPlayer.for_trial("laddertop")
            player.fault = fault
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("laddertop")(player.stage)

    def test_both_hands_pulled_down_at_the_last_bar_jump(self):
        player = PlacementPlayer.for_trial("ladderpull")
        trial.load("ladderpull")(player.stage)
        self.assertEqual((player.over, player.refuses), (True, "1"), "and the switch is back")
        for fault, why in (("helpless", "jump off the last bar"), ("falls", "he does not come down"), ("flat", "both eyes stay in the jump")):
            player = PlacementPlayer.for_trial("ladderpull")
            player.fault = fault
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("ladderpull")(player.stage)
