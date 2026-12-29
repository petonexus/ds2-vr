"""lab/trials/cardcheck.py and cardnone.py over a stand-in game: what goes right, and each fault that has to fail them."""
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import card_check_trial
import stage as stages
from fake_card import CardPlayer


class Meter:
    def read(self):
        return {}, 0, 0


@mock.patch.object(card_check_trial.gpu_meter, "meter", mock.Mock(read=lambda: {"busy_percent": 72, "mhz": 2790}))
@mock.patch.object(card_check_trial, "CardTime", Meter)
class Trial(unittest.TestCase):
    def notes(self, game):
        return {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_the_whole_check_and_both_cut_ones_leave_the_scale_as_it_was(self):
        game = CardPlayer()
        card_check_trial.run(game.stage)
        said = self.notes(game)
        self.assertEqual([row["scale"] for row in said["rows"]], [80, 100, 100, 80])
        for row in said["rows"]:
            self.assertAlmostEqual(row["per_s"], 30, delta=.2)
        self.assertEqual([row["drawn"] for row in said["rows"]], [[2864, 1616], [3584, 2016], [3584, 2016], [2864, 1616]])
        self.assertEqual(said["rows"][0]["mhz"], 2790)
        self.assertLess(said["seconds"], 180)
        self.assertEqual(game.panel.fit["render_scale_percent"], 80)
        self.assertFalse(game.panel.open)
        self.assertLess(game.time, 330)  # a trial is cut at six minutes
        self.assertEqual(card_check_trial.check.CALM, 30)

    def test_outcomes_survive_new_launcher_wording(self):
        go = card_check_trial.check.Check.go

        def different_words(measurement):
            go(measurement)
            return "See measurement details."

        game = CardPlayer()
        with mock.patch.object(card_check_trial.check.Check, "go", different_words):
            card_check_trial.run(game.stage)
        self.assertEqual([row["scale"] for row in self.notes(game)["rows"]], [80, 100, 100, 80])
        self.assertEqual(game.panel.fit["render_scale_percent"], 80)
        self.assertFalse(game.panel.open)

    def test_each_fault_fails_it(self):
        for fault, problem in (({"grows": 900}, "memory grew"), ({"stays": True}, "the scale goes|as it was|to its end"), ({"saves": False}, "fit.json"), ({"draws": False}, "draws the size")):
            with self.subTest(problem), self.assertRaisesRegex((stages.Failed, OSError), problem):
                card_check_trial.run(CardPlayer(**fault).stage)
        with self.assertRaisesRegex(stages.Failed, "puts 80 back"), mock.patch.object(card_check_trial.check, "put_back"):
            card_check_trial.run(CardPlayer().stage)
        with self.assertRaises(stages.Unknown):
            card_check_trial.run(CardPlayer(own=False).stage)

    def test_without_made_pictures_both_scales_are_measured_there_and_back(self):
        for size, least in ((2304, 70), (2016, 80)):
            game = CardPlayer(own=False, size=size)
            card_check_trial.none(game.stage)
            self.assertEqual([row["scale"] for row in self.notes(game)["rows"]], [least, 100, 100, least])
            self.assertEqual(game.panel.fit["render_scale_percent"], 80)
            self.assertLess(game.time, 70)
        with self.assertRaises(stages.Unknown):
            card_check_trial.none(CardPlayer().stage)


if __name__ == "__main__":
    unittest.main()
