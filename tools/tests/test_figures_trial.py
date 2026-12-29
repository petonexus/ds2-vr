"""tools/figures_trial.py over a stand-in: it goes to the figures and looks at them from one place."""
import math
import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]
import figures_trial
import figures_way
import stage as stages
from fake_figures import FiguresPlayer


class Figures(unittest.TestCase):
    def run_with(self, **told):
        player = FiguresPlayer(**told)
        figures_trial.run(player.stage)
        return player

    def test_it_goes_there_and_turns_the_head_about_them(self):
        for wall in (0, 40):
            with self.subTest(wall=wall):
                player = self.run_with(wall=wall)
                self.assertLess(math.dist(player.at, figures_way.THERE), figures_way.NEAR + 1.5)
                names, yaws, nods = zip(*player.pictures)
                self.assertEqual(names, ("ahead", "left", "right", "up", "down", "last"))
                self.assertEqual([yaw - yaws[0] for yaw in yaws], [0, 25, -25, 0, 0, 0])
                self.assertEqual(nods, (0, 0, 0, 15, -15, 0))

    def test_a_way_that_does_not_end_there_says_nothing(self):
        with self.assertRaisesRegex(stages.Unknown, "other bank"): self.run_with(sinks=True)

    def test_a_picture_on_the_flat_screen_fails(self):
        with self.assertRaisesRegex(stages.Failed, "in every picture"): self.run_with(away=("right",))


if __name__ == "__main__":
    unittest.main()
