"""How `handreplay` tells a glove that goes where the hand did not go, in the arms and in the pictures."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]

import hand_replay
import picture_forms
import stage as stages
import trial
from fake_hand_stop import FIST_AT, StopPlayer, his


class HandReplays(unittest.TestCase):
    def replay(self, **aside):
        """What was noted of a hand that is played for two seconds and stands; the stand-in's glove goes aside .8 s after `began`."""
        player, self.said = StopPlayer(**aside), None
        with tempfile.TemporaryDirectory() as folder:
            with mock.patch.dict("os.environ", DS2VR_TRIAL_REPLAY=his(Path(folder)), DS2VR_TRIAL_AT=".7", DS2VR_TRIAL_STOPS="1"), \
                    mock.patch.object(StopPlayer, "aside", lambda self, what, at: self.off[what] if .8 <= (at - self.first()) < .88 else 0):
                try: trial.load("handreplay")(player.stage)
                except stages.Outcome as said: self.said = said
        self.assertEqual(player.form, int(picture_forms.FIRST))
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}["plays"]["play0"]

    def setUp(self):
        box = mock.patch.object(hand_replay, "GLOVE", FIST_AT)
        box.start(), self.addCleanup(box.stop)
        def first(player):
            """When the replay began: the first pose of the file."""
            return getattr(player, "poses", player.time)
        simulate = StopPlayer.simulate
        def told(player, *lines):
            if any(line.startswith("hand r grip pose 0.04") for line in lines) and not hasattr(player, "poses"): player.poses = player.time
            simulate(player, *lines)
        for name, does in (("first", first), ("simulate", told)):
            patch = mock.patch.object(StopPlayer, name, does, create=True)
            patch.start(), self.addCleanup(patch.stop)

    def test_a_glove_that_goes_with_the_hand_passes(self):
        row = self.replay()
        self.assertIsNone(self.said)
        self.assertEqual((row["solved"], row["written"], row["base"], row["0.7_left"]["at"]), ([], [], [], []))
        self.assertGreater(row["answers"], 60)

    def test_a_step_of_the_arms_or_of_the_pictures_fails(self):
        row = self.replay(arms=.02)
        self.assertIsInstance(self.said, stages.Failed)
        self.assertEqual([round(gone, 3) for _, gone in row["solved"]], [.02, .02], "aside and back")
        row = self.replay(base=.02)
        self.assertIsInstance(self.said, stages.Failed)
        self.assertEqual((row["solved"], row["written"], len(row["base"])), ([], [], 2), "the arms cannot tell")
        row = self.replay(pictures=12)
        self.assertIsInstance(self.said, stages.Failed)
        self.assertEqual((row["solved"], bool(row["0.7_left"]["at"])), ([], True))

    def test_a_glove_that_was_not_read_proves_nothing(self):
        row = self.replay(hidden=True)
        self.assertIsInstance(self.said, stages.Unknown)
        self.assertIsNone(row["0.7_left"])

    def test_the_way_to_the_first_pose_of_the_file_does_not_count(self):
        track = [(.02 + i / 30, (.7 if i < 2 else 0, 0, 0)) for i in range(30)]
        self.assertEqual(hand_replay.steps(track, []), [])

    def test_a_quick_hand_explains_its_own_steps(self):
        track = [(1 + i / 30, (0 if i < 5 else .02, 0, 0)) for i in range(10)]
        self.assertEqual(len(hand_replay.steps(track, [(1 + i / 30, .02) for i in range(10)])), 1)
        self.assertEqual(hand_replay.steps(track, [(1 + i / 30, .6) for i in range(10)]), [])

    def test_only_what_leaves_the_even_way_is_beside_it(self):
        way = [(1.8 * i + .004 * i * i, 0) for i in range(32)]
        self.assertEqual(hand_replay.beside(way)["at"], [])
        for i in range(12, 16): way[i] = way[i][0] - 9, 0
        self.assertEqual(hand_replay.beside(way)["at"], [12, 13, 14, 15])
        self.assertIsNone(hand_replay.beside(way[:8]))


if __name__ == "__main__":
    unittest.main()
