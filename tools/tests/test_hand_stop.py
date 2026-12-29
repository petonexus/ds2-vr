"""How `handstop` tells who moves a glove that should stand: against a stand-in in which the arms, the drawn eye or only the pictures do."""
import json
import sys
import unittest
from pathlib import Path
from unittest import mock

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]

import hand_stop
import picture_forms
import stage as stages
import trial
from fake_hand_stop import StopPlayer


class HandStops(unittest.TestCase):
    def stops(self, ways="single=1;single=0,past_late=0", **aside):
        """What was noted, whether the trial passed or not."""
        player, self.said = StopPlayer(**aside), None
        with mock.patch.dict("os.environ", DS2VR_TRIAL_WAYS=ways, DS2VR_TRIAL_STOPS="2"):
            try: trial.load("handstop")(player.stage)
            except stages.Outcome as said: self.said = said
        self.assertEqual((player.form, player.told["own.single"], player.told["own.past_late"]), (int(picture_forms.FIRST), 1, 1), "all is as it began")
        self.folder = player.stage.folder
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_a_glove_that_stands_passes(self):
        notes = self.stops()
        self.assertIsNone(self.said)
        self.assertEqual((notes["whose"], notes["torn"]), ({"single1": {"nobody": 4}, "single0-past_late0": {"nobody": 4}}, {"single1": 0, "single0-past_late0": 0}))
        self.assertTrue(json.loads((self.folder / "single1_100.json").read_text(encoding="utf-8"))["solved"])

    def test_the_first_that_moves_is_named(self):
        for aside, whose in ((dict(arms=.02), {"arms": 4}), (dict(eyes=.02), {"eyes": 4}), (dict(pictures=12), {"pictures": 2, "nobody": 2}), (dict(pictures=12, arms=.02), {"arms": 4})):
            with self.subTest(aside):
                notes = self.stops(**aside)
                self.assertIsInstance(self.said, stages.Failed)
                self.assertEqual(notes["whose"]["single1"], whose)
                if "pictures" in aside:  # every other stop asks for its pictures later
                    self.assertAlmostEqual(notes["stops"]["single1_100"]["left"]["most"], 12, delta=1)
                    self.assertGreater(len(list(self.folder.glob("single1_100_f*_left.png"))), 7, "those around it stay")

    def test_a_glove_out_of_the_picture_says_nothing(self):
        self.stops(hidden=True)
        self.assertIsInstance(self.said, stages.Unknown)

    def test_what_passes_its_place_before_it_rests_is_not_aside(self):
        way = [(i, (x, 0)) for i, x in enumerate((40, 20, 8, 1, 0, 0, 0, 0, 0, 0, 0, 0))]
        self.assertEqual(hand_stop.aside(way, 3)["readings"], 0)
        way[6] = 6, (9, 0)
        self.assertEqual((hand_stop.aside(way, 3)["most"], hand_stop.aside(way, 3)["at"]), (9, [6]))
        self.assertIsNone(hand_stop.aside(way[:5], 3))

    def test_a_doubled_glove_is_torn_and_not_aside(self):
        bare = np.full((240, 224), 190, np.float32)
        still = bare.copy()
        still[120:176, 90:140] = StopPlayer.FIST
        doubled = still.copy()
        doubled[120:176, 98:148] = (doubled[120:176, 98:148] + StopPlayer.FIST) / 2
        row = hand_stop.shown([still] * 12 + [doubled] * 3 + [still] * 12, bare)
        self.assertEqual((row["readings"], row["torn"]), (0, 3))


if __name__ == "__main__":
    unittest.main()
