"""The trials of the board's jump by knees and arms and of its turbo by a crouch, against a board that has each fault."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_board_jump import BoardJumpPlayer


class BoardJumpTrial(unittest.TestCase):
    def test_knees_and_arms_are_one_jump(self):
        player = BoardJumpPlayer()
        trial.load("boardjump")(player.stage)
        self.assertEqual((len(player.presses), player.driving), (1, True))

    def test_each_fault_is_told_apart(self):
        for flaw, says in (("deaf", "knees and arms are one press"), ("arms", "arms alone press nothing"),
                           ("twice", "knees and arms are one press"), ("heavy", "the board jumps")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                trial.load("boardjump")(BoardJumpPlayer(flaw).stage)

    def test_a_crouch_is_the_turbo_and_standing_up_ends_it(self):
        player = BoardJumpPlayer()
        trial.load("boardturbo")(player.stage)
        self.assertEqual((player.turbos, player.turbo), (1, False))
        self.assertAlmostEqual(player.yaw - player.ahead, -20, delta=3)  # by the tree

    def test_each_fault_of_the_turbo_is_told_apart(self):
        for flaw, says in (("slack", "a crouch is the turbo"), ("sticks", "standing up ends it"), ("parked", "without the trigger"),
                           ("eager", "nor does he who stands"), ("mute", "does not say anything"), ("stiff", "something stands in his way")):
            with self.subTest(flaw), self.assertRaisesRegex((stages.Failed, stages.Unknown), says):
                trial.load("boardturbo")(BoardJumpPlayer(flaw).stage)

    def test_they_begin_on_the_board(self):
        for name in ("boardjump", "boardturbo"):
            player = BoardJumpPlayer()
            player.driving = False
            with self.subTest(name), self.assertRaisesRegex(stages.Broken, "start in first person on the local board"):
                trial.load(name)(player.stage)


if __name__ == "__main__":
    unittest.main()
