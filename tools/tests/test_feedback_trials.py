"""Negative controls for ear gestures, head-relative sound and controller feedback."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_player import Player
import stage as stages
import trial


class Dpad(unittest.TestCase):
    def failed(self, why, **how):
        player = Player()
        for name, value in how.items():
            setattr(player, name, value)
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("dpad")(player.stage)

    def test_every_way_of_going_wrong_is_the_mods_fault(self):
        self.failed("up at the left ear: the game reads .*'walks': False", left_pad=True)  # as on 2026-12-24: the walk stopped there
        self.failed("right at the right ear: the game reads .*'turns': True", leaks=True)
        self.failed("leaving the right ear with the stick still pushed: the game reads .*'turns': True", hasty=True)
        self.failed("up at the right ear: the game reads .*'dpad': 0", blind=True)
        self.failed("up at the right ear: the game reads .*'dpad': 0", left_only=True)

    def test_the_right_stick_at_the_right_ear_presses_the_dpad_and_does_not_turn(self):
        player = Player()
        player.place(right=(0.14, 1.66, 0.07, 0, 70, 0))
        player.stick(1, 0, "r")
        self.assertEqual((player.dpad, player.yaw), (8, 0))


class Listen(unittest.TestCase):
    def test_an_engine_that_listens_from_the_games_own_camera_is_the_mods_fault(self):
        player = Player()
        player.deaf = True
        with self.assertRaisesRegex(stages.Failed, "a head turned 60 around and 0 up turned the listener 0.0 around"):
            trial.load("listen")(player.stage)

    def test_a_listener_that_stays_turned_without_vr_is_the_mods_fault(self):
        player = Player()
        player.keeps_listener = True
        with self.assertRaisesRegex(stages.Failed, "with VR off the engine listens from the game's own camera"):
            trial.load("listen")(player.stage)


class Rumble(unittest.TestCase):
    def failed(self, why, **how):
        player = Player()
        for name, value in how.items():
            setattr(player, name, value)
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("rumble")(player.stage)

    def test_every_way_of_going_wrong_is_the_mods_fault(self):
        self.failed("the left hand got 0 pulses", silent=True)
        self.failed("the left hand got 9 pulses up to 0.500, for 0.060", strength=0.5)
        self.failed("a lost left hand gets 9 pulses", lost_shakes=True)
        self.failed("nothing goes on vibrating in the open menu", goes_on="screen")
        self.failed("nothing vibrates after VR", goes_on="off")

    def test_the_game_is_left_with_the_menu_closed_and_both_eyes_up(self):
        player = Player()
        trial.load("rumble")(player.stage)
        self.assertEqual((player.open, player.shown), (False, "eyes"))

    def test_a_simulator_that_says_nothing_of_vibration_breaks_the_trial(self):
        player = Player()
        player.stage.state.side_effect = lambda: {}
        with self.assertRaisesRegex(stages.Broken, "open the game again"):
            trial.load("rumble")(player.stage)


if __name__ == "__main__":
    unittest.main()
