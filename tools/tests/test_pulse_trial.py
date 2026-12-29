"""The trials of a blow on the guard and of the watch that calls, against a game that brings both and against faulty mods."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_pulses import BlowPlayer, NoticePlayer


class PulseTrial(unittest.TestCase):
    def run_blow(self, *how):
        player = BlowPlayer(*how)
        try:
            trial.load("guardblow")(player.stage)
        finally:
            self.assertFalse(player.pressed, "the guard is down whatever happened")
        return player

    def run_watch(self, *how, **named):
        player = NoticePlayer(*how, **named)
        trial.load("watchbuzz")(player.stage)
        return player

    def test_a_blow_from_either_side_is_felt_more_there(self):
        for push in ((-2, 0, 0), (2, .3, 0), (-.8, .2, .4)):
            with self.subTest(push):
                self.assertEqual(self.run_blow("", push).felt, 1)

    def test_hands_that_feel_a_blow_wrong_fail(self):
        for flaw, says in (("mute", "kind 475 on the guard reaches"), ("swapped", "hand feels the blow"), ("even", "feels more"), ("unready", "reads the blows")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_blow(flaw)

    def test_a_scene_without_a_blow_that_can_be_judged_is_unknown(self):
        for flaw, push, says in (("calm", (-2, 0, 0), "nobody struck him"), ("far", (-2, 0, 0), r"none alone, close .*\[5\]"), ("twice", (-2, 0, 0), "none alone"),
                                 ("shaken", (-2, 0, 0), "the game shook the hands"), ("", (0, -2, 0), "from the front")):
            with self.subTest(flaw or "front"), self.assertRaisesRegex(stages.Unknown, says):
                self.run_blow(flaw, push)

    def test_a_message_and_a_danger_are_felt_in_the_left_hand_alone(self):
        for comes, on in ((1, 1), (2, 1), (1, 0)):
            with self.subTest(comes=comes, on=on):
                self.assertEqual(self.run_watch(comes=comes, on=on).back, 1, "no piece is moved for it")
        for flaw, comes, says in (("blind", 0, "ten times a second"), ("unsure", 0, "that it can trust"), ("dumb", 1, "1 messages and 0 dangers"),
                                  ("both", 1, "the right hand feels nothing"), ("loud", 1, "1 messages and 0 dangers"), ("nervous", 0, "0 messages and 0 dangers")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_watch(flaw, comes)

    def test_a_quiet_game_is_unknown_and_says_what_was_read(self):
        for flaw, says in (("", r"none was a message, a call or a danger: .*'icon': 7"), ("silent", "wrote no notice here, also none")):
            with self.subTest(flaw or "a line"), self.assertRaisesRegex(stages.Unknown, says):
                self.run_watch(flaw)


if __name__ == "__main__":
    unittest.main()
