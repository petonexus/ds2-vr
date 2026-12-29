"""lab/trials/oneeyearms.py over a stand-in game: a walk with hanging arms counts as one eye, and hands that come up as both."""
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import one_eye_arms_trial
import stage as stages
from fake_one_eye import OneEyePlayer
from test_oneeye_trial import Meter


class Room(OneEyePlayer):
    """Knows how much the simulator takes in one burst, and in which order it was asked for things."""
    size, most, row, paces = (0, 0), 0, 0, []

    def simulator(self):
        return {**super().simulator(), "recommendedViews": [{"width": 2064, "height": 2208}] * 2}

    def simulate(self, *lines):
        for words in map(str.split, lines):
            if words[:2] == ["capture", "size"]: self.size = int(words[2]), int(words[3])
            if words[:2] == ["capture", "next"]:
                self.row = max(self.row, int(words[2]))
                self.most = max(self.most, 8 * self.size[0] * self.size[1] * (int(words[2]) + 1))
            if words[0] == "pace": self.paces = [*self.paces, words[1]]
        super().simulate(*lines)


class Arms(unittest.TestCase):
    def run_trial(self, game):
        with mock.patch.object(one_eye_arms_trial, "CardTime", Meter):
            one_eye_arms_trial.run(game.stage)
        return game.stage

    def test_it_measures_both_ways_and_follows_the_hands(self):
        stage = self.run_trial(OneEyePlayer())
        notes = {key: value for call in stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual(list(notes["rows"]), ["pair 0", "one 1", "one 2", "pair 3"])
        names = ("first", "later", "still", "narrow", "wide", "up", "up_near", "down")
        self.assertEqual([len(list(Path(stage.folder).glob(f"{name}_f*_left.png"))) for name in names], [8, 32, 32, 32, 32, 32, 8, 32])

    def test_every_burst_fits_into_the_simulator(self):
        game = Room()
        self.run_trial(game)
        self.assertGreater(game.most, 0)
        self.assertLessEqual(game.most, 384 << 20)
        self.assertLessEqual(game.row, 32)

    def test_the_headset_goes_on_after_it_stood_still(self):
        game = Room()
        self.run_trial(game)
        self.assertEqual(game.paces, ["step", "free"])

    def test_one_eye_with_the_hands_up_fails_it(self):
        game = OneEyePlayer()
        game.watches = False
        with self.assertRaisesRegex(stages.Failed, "both eyes are drawn"):
            self.run_trial(game)


if __name__ == "__main__":
    unittest.main()
