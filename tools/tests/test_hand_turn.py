"""How `handturn` counts the dots of a hand that turns, and when it says that there are fewer: against a stand-in whose pictures have a known number."""
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]

import hand_turn
import stage as stages
import trial
import versus
from fake_hand_turn import TurningHand, scene


class HandTurns(unittest.TestCase):
    def test_only_what_stands_alone_is_a_dot(self):
        self.assertEqual([hand_turn.dots(scene(count).astype(np.float32)) for count in (0, 1, 9)], [0, 1, 9])

    def turns(self, **others):
        player = TurningHand()
        vars(player).update(others)
        with mock.patch.object(versus.machine, "pids", lambda names: []):
            try:
                trial.load("handturn")(player.stage)
            finally:
                self.assertFalse(player.on, "the setting is left off, as every opening starts")
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_fewer_dots_are_found(self):
        self.assertEqual(self.turns()["mean"], {"without": 24, "with": 4})

    def test_as_many_dots_do_not_pass(self):
        with self.assertRaisesRegex(stages.Failed, "third fewer"):
            self.turns(with_=20)

    def test_what_he_did_is_sent_when_it_is_due_each_hand_once(self):
        pose = hand_turn.due([(0, ["hand r grip pose 1", "btn a up"]), (.1, ["hand r grip pose 2", "hand l grip pose 5"]), (.2, ["hand r grip pose 3"]), (.9, ["btn a down"])])
        self.assertEqual([pose(t) for t in (0, .05, .3, 1)], [("hand r grip pose 1", "btn a up"), (), ("hand r grip pose 3", "hand l grip pose 5"), ("btn a down",)])

    def test_his_own_turn_is_kept_without_and_with(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "his.jsonl"
            path.write_text(json.dumps({"t": 0, "lines": ["hand r grip pose 0 1 0 0 0 0"]}) + "\n", encoding="utf-8")
            with mock.patch.dict("os.environ", DS2VR_TRIAL_REPLAY=str(path), DS2VR_TRIAL_AT=".1"):
                rows = self.turns()["rows"]
        self.assertEqual([len(rows[name]) for name in ("without", "with")], [4, 4])
        self.assertNotIn("mean", rows)

    def test_a_hand_without_dots_says_nothing(self):
        with self.assertRaises(stages.Unknown):
            self.turns(without=0, with_=0)


if __name__ == "__main__":
    unittest.main()
