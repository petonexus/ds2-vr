"""The trial of what the ideas cost, against a game in which they cost nothing and against others."""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ideas_cost
import stage as stages
import trial
from fake_ideas import IdeasPlayer


class IdeasCost(unittest.TestCase):
    def run_with(self, **flaws):
        player = IdeasPlayer(**flaws)
        with player.patch:
            trial.load("ideascost")(player.stage)
        return player

    def test_it_reads_every_idea_from_the_table_of_the_mod(self):
        ideas = ideas_cost.rows_of_ideas()
        self.assertEqual(len(ideas), 27)
        self.assertEqual(ideas["idea.goal_pulse"], "0")
        self.assertLessEqual({"idea.map", "idea.boomerang"}, set(ideas))

    def test_ideas_that_cost_nothing_pass_and_start_again_as_their_rows_say(self):
        self.assertEqual(self.run_with().numbers, ideas_cost.rows_of_ideas())

    def test_what_they_cost_is_seen_on_the_card_and_on_the_processor(self):
        for flaws, says in (({"card": .8}, r"card: \+0\.[78]"), ({"processor": .8}, r"camera: \+0\.[78]")):
            with self.subTest(flaws), self.assertRaisesRegex(stages.Failed, says):
                self.run_with(**flaws)

    def test_a_build_without_them_is_measured_alike_and_nothing_is_set(self):
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_BASE": "1"}):
            player = self.run_with(lacks="idea.map")
        self.assertEqual(player.numbers, {})

    def test_what_cannot_be_judged_is_unknown(self):
        for flaws, says in (({"drifts": 2}, "differ among themselves"), ({"lacks": "idea.goal"}, "has no idea.goal"), ({"blind": True}, "was not read")):
            with self.subTest(flaws), self.assertRaisesRegex(stages.Unknown, says):
                self.run_with(**flaws)


if __name__ == "__main__":
    unittest.main()
