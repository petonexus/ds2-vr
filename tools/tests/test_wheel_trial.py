"""The trial of the hand that points at the wheel: the item under the ray is the one it takes."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
import wheel_trial
from fake_wheel import LadderFromWheel, WheelPlayer


class WheelTrial(unittest.TestCase):
    def test_the_wheel_stands_an_arm_and_a_half_ahead_and_faces_the_eyes(self):
        centre, top, right = (wheel_trial.on_wheel(*spot) for spot in ((0, 1, 0), (0, 4, 1), (1, 4, 1)))
        self.assertAlmostEqual(math.dist(centre, wheel_trial.EYES), 1.2)
        for rim in top, right:
            self.assertAlmostEqual(math.dist(rim, centre), .252)
            away = [a - b for a, b in zip(rim, centre)], [a - b for a, b in zip(wheel_trial.EYES, centre)]
            self.assertAlmostEqual(sum(a * b for a, b in zip(*away)), 0)
        self.assertGreater(top[1], centre[1])
        self.assertAlmostEqual(right[1], centre[1])
        self.assertGreater(right[0], centre[0])

    def test_items_that_are_pointed_at_come_into_the_hand(self):
        player = WheelPlayer()
        trial.load("pointwheel")(player.stage)
        rows = player.stage.note.call_args_list[0].kwargs["points"]
        self.assertEqual([(row["item"], row["held"]) for row in rows], [(0, 11), (1, 12), (4, 15)])

    def test_a_wrist_that_is_not_read_while_the_gun_goes_away_gets_another_push(self):
        player = WheelPlayer(busy=2)
        trial.load("pointwheel")(player.stage)
        self.assertEqual(player.stage.note.call_args_list[0].kwargs["pushes"], [1, 1, 2, 2, 2, 1])

    def test_a_choice_that_was_lost_is_made_once_more_and_counted(self):
        player = WheelPlayer(lost=1)
        trial.load("pointwheel")(player.stage)
        self.assertEqual([row["tries"] for row in player.stage.note.call_args_list[0].kwargs["points"]], [2, 1, 1])
        with self.assertRaisesRegex(stages.Failed, "the hand pointed at"):
            trial.load("pointwheel")(WheelPlayer(lost=2).stage)

    def test_a_wheel_that_never_opens_again_fails(self):
        with self.assertRaisesRegex(stages.Failed, "within four pushes"):
            trial.load("pointwheel")(WheelPlayer(busy=60).stage)

    def test_a_wheel_that_holds_his_feet_fails(self):
        with self.assertRaisesRegex(stages.Failed, "walks on"):
            trial.load("pointwheel")(WheelPlayer(stands=True).stage)

    def test_a_stumble_that_shuts_the_wheel_fails_and_the_row_names_it(self):
        player = WheelPlayer(slips="shuts")
        with self.assertRaisesRegex(stages.Failed, r"walks on.*\[12, False\]"):
            trial.load("pointwheel")(player.stage)
        player = WheelPlayer(slips="keeps")
        trial.load("pointwheel")(player.stage)
        row = next(call.kwargs["walks"] for call in player.stage.note.call_args_list if "walks" in call.kwargs)
        self.assertEqual((row["seen"][0], row["seen"][-1], [12, True] in row["seen"], list(row["blocked"])), ([1, True], [1, True], True, ["equipment"]))

    def test_the_grip_takes_what_the_stick_lit(self):
        player = WheelPlayer()
        trial.load("wheelgrip")(player.stage)
        self.assertEqual([(row["item"], row["held"]) for row in player.stage.note.call_args_list[0].kwargs["points"]], [(4, 15)])
        for fault in (dict(deaf=True), dict(takes=lambda index, count: 0)):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, "that the stick lit"):
                trial.load("wheelgrip")(WheelPlayer(**fault).stage)

    def test_a_hand_that_holds_on_since_the_wheel_leaves_the_other_one_free(self):
        player = LadderFromWheel()
        trial.load("wheelladder")(player.stage)
        self.assertEqual((player.shown, player.held), (2, None))
        for fault, why in (("mute", "for the first time"), ("once", "for the second time"), ("lays", "for the second time")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("wheelladder")(LadderFromWheel(fault).stage)
        with self.assertRaisesRegex(stages.Failed, "no ladder among the tools"):
            trial.load("wheelladder")(LadderFromWheel(models=(103, 110)).stage)

    def test_the_item_beside_it_fails(self):
        with self.assertRaisesRegex(stages.Failed, "the hand pointed at"):
            trial.load("pointwheel")(WheelPlayer(takes=lambda index, count: (index + 1) % count).stage)

    def test_a_wheel_that_stays_open_fails(self):
        with self.assertRaisesRegex(stages.Failed, "shuts"):
            trial.load("pointwheel")(WheelPlayer(stays=True).stage)

    def test_items_that_look_alike_say_nothing(self):
        with self.assertRaisesRegex(stages.Failed, "told from the others"):
            trial.load("pointwheel")(WheelPlayer(models=(7, 7)).stage)


if __name__ == "__main__":
    unittest.main()
