"""The trials of a ladder in both hands: the poses they send, what they ask of the preview, and what they call a fault."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from both_hands_trial import HAND, both_hands, one_hand, turned
from fake_both_hands import BothHandsPlayer
from fake_player import Player


def aim(pose):
    """Where the simulator's aim of that right grip points, and its right side (quat_from_ypr: about +Y, then +X, then -Z)."""
    yaw, pitch, roll = map(math.radians, pose[3:])

    def turn(v):
        x, y, z = v
        x, y = x * math.cos(roll) + y * math.sin(roll), y * math.cos(roll) - x * math.sin(roll)
        y, z = y * math.cos(pitch) - z * math.sin(pitch), y * math.sin(pitch) + z * math.cos(pitch)
        return x * math.cos(yaw) + z * math.sin(yaw), y, z * math.cos(yaw) - x * math.sin(yaw)
    down = math.radians(stages.AIM_PITCH)
    return turn((0, math.sin(down), -math.cos(down))), turn((1, 0, 0))


class Poses(unittest.TestCase):
    AT = (.85, .1, -2.4)

    def test_a_level_hand_is_the_one_that_the_stage_points_with(self):
        player = Player()
        player.stage.point(self.AT)
        for mine, theirs in zip(one_hand(self.AT), player.hands[1]):
            self.assertAlmostEqual(mine, theirs, 3)

    def test_rolling_keeps_the_aim_and_tipping_raises_it(self):
        way, right = aim(one_hand(self.AT))
        wanted = [a - h for a, h in zip(self.AT, HAND)]
        self.assertAlmostEqual(math.dist(way, [c / math.hypot(*wanted) for c in wanted]), 0, 6)
        for roll in (45, 90):
            rolled, side = aim(one_hand(self.AT, roll))
            self.assertAlmostEqual(math.dist(way, rolled), 0, 6)
            self.assertAlmostEqual(math.degrees(math.acos(sum(a * b for a, b in zip(right, side)))), roll, 3)
        self.assertAlmostEqual(math.degrees(math.asin(aim(one_hand(self.AT, 0, 12))[0][1]) - math.asin(way[1])), 12, 3)

    def test_both_hands_are_on_one_line_to_the_spot(self):
        hands = both_hands(self.AT)
        near, far = hands["left"][:3], hands["right"][:3]
        self.assertAlmostEqual(math.dist(near, far), .4, 3)
        line = [(f - n) / .4 for n, f in zip(near, far)]
        rest = [a - f for a, f in zip(self.AT, far)]
        self.assertAlmostEqual(math.dist(line, [c / math.hypot(*rest) for c in rest]), 0, 2)

    def test_the_turn_of_a_preview_is_told_for_each_axis(self):
        level = {"preview_position": [0, 0, 0], "preview_axes": BothHandsPlayer.LEVEL}
        quarter = {"preview_position": [3, 4, 0], "preview_axes": [[0, 1, 0], [-1, 0, 0], [0, 0, 1]]}
        self.assertEqual(turned(level, quarter), {"metres": 5, "degrees": [90, 90, 0]})


class BothHands(unittest.TestCase):
    def run_trial(self, name, fault=""):
        player = BothHandsPlayer(fault)
        try:
            trial.load(name)(player.stage)
        finally:
            self.assertEqual(player.both, fault != "off", "the switch is as the mod starts it, for the trial after this one")
            self.said = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        return player

    def test_the_survey_tells_what_each_pose_does_and_lays_nothing(self):
        player = self.run_trial("toolsroll")
        self.assertEqual(list(self.said["against_level"])[-2:], ["both", "both-left"])
        self.assertEqual(self.said["against_level"]["level-again"], {"metres": 0, "degrees": [0, 0, 0]})
        self.assertEqual((player.commit_count, player.tool), (0, None), "nothing is laid, and the hands are empty again")

    def test_a_second_hand_that_does_nothing_fails_and_a_restless_spot_is_no_answer(self):
        with self.assertRaisesRegex(stages.Failed, "both hands turn"):
            self.run_trial("toolsroll", "off")
        with self.assertRaisesRegex(stages.Unknown, "did not stand still"):
            self.run_trial("toolsroll", "restless")

    def test_opening_both_lays_one_ladder(self):
        player = self.run_trial("toolsboth")
        self.assertEqual((player.commit_count, self.said["both_hands_error_m"]), (1, 0))
        self.assertTrue(player.stage.context["restore_private_scene"], "in a copy of the save")

    def test_the_grips_alone_show_it_choose_its_length_and_lay_it(self):
        player = self.run_trial("laddergrips")
        self.assertEqual((player.commit_count, self.said["both_hands_error_m"], self.said["lengths"]), (1, 0, [0, 1]))
        for fault, problem in (("needs", "between two closed hands, with no trigger"), ("off", "between two closed hands"), ("lost", "one hand open"),
                               ("hasty", "one hand open|nothing is laid"), ("finger", "never pulled"), ("short", "the other length by their way")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, problem):
                self.run_trial("laddergrips", fault)

    def test_a_long_ladder_looks_for_room(self):
        player = self.run_trial("laddergrips", "tight")
        self.assertEqual((player.commit_count, self.said["spots_tried"], self.said["lengths"]), (1, 3, [0, 1]))
        with self.assertRaisesRegex(stages.Unknown, "does not accept the spot"):
            self.run_trial("laddergrips", "wall")

    def test_the_left_hand_alone_shows_it_and_lays_it(self):
        def run(fault=""):
            player = BothHandsPlayer(fault)
            trial.load("ladderleft")(player.stage)
            return player
        self.assertEqual(run().commit_count, 1)
        for fault, problem in (("alone", "as the left hand closes on the ladder"), ("needs", "as the left hand closes on the ladder"),
                               ("finger", "never pulled"), ("keeps", "to materialize|without a spend")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, problem):
                run(fault)

    def test_each_fault_is_told_apart(self):
        for fault, problem in (("lost", "one hand open"), ("drags", "one hand open"), ("hasty", "one hand open|nothing is laid"), ("finger", "never pulled")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, problem):
                self.run_trial("toolsboth", fault)

    def test_only_in_a_save_copy(self):
        player = BothHandsPlayer()
        player.stage.context.clear()
        with self.assertRaises(stages.Unknown):
            trial.load("toolsboth")(player.stage)
        self.assertFalse(player.commit_count)


if __name__ == "__main__":
    unittest.main()
