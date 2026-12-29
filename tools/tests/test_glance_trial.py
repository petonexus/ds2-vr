"""The trial of the look down past a low hand, against a trunk that stays under the head and ones that do not."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_glance import GlancePlayer
import stage as stages
import trial


class GlanceTrial(unittest.TestCase):
    def test_a_trunk_under_the_head_passes_and_says_where_it_was(self):
        player = GlancePlayer()
        trial.load("glancelow")(player.stage)
        rows = player.stage.note.call_args.kwargs["looks"]
        self.assertEqual([(row["look"], row["crouched"]) for row in rows[3:5]], [("right", True), ("ahead", False)])
        self.assertFalse(player.crouched)

    def test_a_trunk_that_stays_ahead_and_the_games_own_body_fail(self):
        for fault, why in ("falls", "left: the shoulders are where"), ("own", "draws the body in every look"):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("glancelow")(GlancePlayer(fault).stage)


if __name__ == "__main__":
    unittest.main()
