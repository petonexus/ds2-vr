"""The game's markings that the left hand at its ear shows while Grip is held, against the fake game."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_ear import EarPlayer
import stage as stages
import trial


class EarMarks(unittest.TestCase):
    def failed(self, why, **how):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("earmarks")(EarPlayer(**how).stage)

    def test_markings_that_stay_for_as_long_as_grip_is_held_at_the_ear_pass(self):
        player = EarPlayer()
        trial.load("earmarks")(player.stage)
        self.assertEqual([call.args for call in player.stage.look.call_args_list], [("rest",), ("marks",), ("aside",)])

    def test_markings_that_do_not_follow_the_hand_and_its_grip_are_the_mods_fault(self):
        self.failed("the markings to come: not after 3 s", marked=False)
        self.failed("stay while Grip is held", flickers=True)
        self.failed("no markings at the ear while Grip is open", open_hand=True)
        self.failed("to go when Grip opens: not after 2 s", stays="grip")
        self.failed("to go when the hand leaves: not after 2 s", stays="hand")

    def test_a_grip_at_the_ear_that_takes_anything_else_is_the_mods_fault(self):
        self.failed("goes on walking and presses no D-pad", stops=True)
        self.failed("does not reach the game", scans=True)


if __name__ == "__main__":
    unittest.main()
