"""What the trial of the Odradek at the shoulder takes for a fault, and what for a scene that proves nothing."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_sensor import SensorPlayer
import stage as stages
import trial


class Sensor(unittest.TestCase):
    def run_with(self, board=False, **how):
        player = SensorPlayer(board)
        for name, value in how.items():
            setattr(player, name, value)
        trial.load("sensor")(player.stage)
        return player.stage.note.call_args.kwargs["sensor"]

    def test_the_sensor_at_the_shoulder_passes_on_foot_and_on_the_board(self):
        self.assertEqual(["standing", "left", "crouched", "crouched-left", "running", "turning"], list(self.run_with()))
        self.assertEqual(["parked", "parked-left", "riding", "riding-turning"], list(self.run_with(board=True)))

    def test_an_arm_that_hangs_from_the_camera_is_the_mods_fault(self):
        with self.assertRaisesRegex(stages.Failed, "standing: the arm does not hang from the camera"):
            self.run_with(hangs=True)
        with self.assertRaisesRegex(stages.Failed, "parked: the arm does not hang from the camera"):
            self.run_with(board=True, hangs=True)

    def test_an_arm_that_a_turn_of_the_head_swings_is_the_mods_fault(self):
        # The new body lets a sound arm move by 0.29 m, so this one is caught by the look to the left, which finds it no nearer.
        with self.assertRaisesRegex(stages.Failed, "crouched-left: the look to the left brings the sensor from 116 to 116 degrees off"):
            self.run_with(swings=True)

    def test_an_arm_that_reaches_into_the_view_ahead_is_the_mods_fault(self):
        with self.assertRaisesRegex(stages.Failed, "standing: the sensor is 34 to 34 degrees off the middle of the view"):
            self.run_with(reach=0.6)

    def test_a_sensor_that_a_look_to_the_left_does_not_find_is_the_mods_fault(self):
        with self.assertRaisesRegex(stages.Failed, "left: the leaves of the sensor begin 5. degrees off the middle of the view"):
            self.run_with(reach=-0.5)

    def test_a_scene_that_shows_nothing_proves_nothing(self):
        for board in (False, True):
            with self.assertRaisesRegex(stages.Unknown, "no scan starts in this scene"):
                self.run_with(board=board, scanning=False)
        with self.assertRaisesRegex(stages.Unknown, "left: the mod draws no trunk to measure from"):
            self.run_with(trunk=False)


if __name__ == "__main__":
    unittest.main()
