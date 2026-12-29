"""The trial of a ladder planted by a stroke of the hand, against a game that plants it and against faulty ones."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_placement import PlacementPlayer
import stage as stages
import trial


class ToolsStrike(unittest.TestCase):
    def test_a_stroke_plants_the_ladder_where_the_hand_pointed_before_it_and_no_trigger_is_pulled(self):
        player = PlacementPlayer.for_trial("toolsstrike")
        trial.load("toolsstrike")(player.stage)
        self.assertEqual((player.commit_count, player.tool_stock[107]), (1, 1))
        self.assertFalse(any(event[1] & 2 for event in player.controls))
        self.assertEqual(len(player.forwarded), 1)

    def test_a_stroke_that_plants_early_elsewhere_or_not_at_all_fails(self):
        for fault, says in (("slow", "slow way down"), ("drags", "within 8 cm|within 35 cm"), ("deaf", "materialize|native ladder")):
            player = PlacementPlayer.for_trial("toolsstrike")
            player.fault = fault
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, says):
                trial.load("toolsstrike")(player.stage)


if __name__ == "__main__":
    unittest.main()
