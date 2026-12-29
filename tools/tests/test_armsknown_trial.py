"""lab/trials/armsknown.py over a stand-in game: it passes only where the pose is known and its moves are the game's own."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import stage as stages
import trial
from fake_one_eye import OneEyePlayer


class ArmsKnown(unittest.TestCase):
    def rows(self, **said):
        game = OneEyePlayer()
        game.limbs = {**game.limbs, **said} if said.get("arms", 0) is not None else None
        try: trial.load("armsknown")(game.stage)
        finally: self.assertEqual(game.single, 1, "it leaves the eyes as it found them")
        return game.stage.note.call_args.kwargs["rows"]

    def test_it_keeps_a_row_for_each_way_of_moving(self):
        rows = self.rows()
        self.assertEqual(list(rows), ["walk", "0.8", "1.2", "1.8", "punch"])
        self.assertGreater(rows["1.2"]["points"], 50)

    def test_it_restores_the_new_one_eye_setting_too(self):
        game = OneEyePlayer()
        game.STARTS = dict(game.STARTS, **{"own.single": 2})
        trial.load("armsknown")(game.stage)
        picks = [call.args[2] for call in game.stage.ask.call_args_list if call.args[:2] == ("set", "own.single")]
        self.assertEqual(picks, ["0", "2"])

    def test_a_pose_that_nobody_knows_a_move_that_is_off_and_too_few_points_fail(self):
        for said, problem in ((dict(arms=-1), "is known"), (dict(p95_px=6.), "game's own"), (dict(p95_px=-1.), "game's own"), (dict(points=20), "game's own")):
            with self.subTest(said), self.assertRaisesRegex(stages.Failed, problem): self.rows(**said)

    def test_a_build_that_does_not_look_for_the_pose_proves_nothing(self):
        with self.assertRaises(stages.Unknown): self.rows(arms=None)


if __name__ == "__main__":
    unittest.main()
