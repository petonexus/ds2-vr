import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[i]) for i in (1, 0)]

from fake_truck import TruckPlayer
import stage
import trial


class TruckTrials(unittest.TestCase):
    def test_observed_cab_inputs_and_pose(self):
        for name in ("truckentry", "truckseat", "trucklever", "truckreverse", "truckaccel"):
            with self.subTest(name=name):
                player = TruckPlayer()
                trial.load(name)(player.stage)
                self.assertTrue(player.stage.look.called)
                self.assertFalse(player.pressed)

    def test_both_eyes_all_the_way_out_of_the_truck_and_in_again(self):
        player = TruckPlayer()
        trial.load("truckexit")(player.stage)
        self.assertFalse(player.pressed)
        for fault, said in (("flat_way_out", "way_out: both eyes all the way"), ("flat_way_in", "way_in: both eyes all the way"),
                            ("seat_camera_on_foot", "the truck is left or taken in both eyes"),
                            ("seat_on_the_games_camera", "he sits where he sat before"),
                            ("view_left_at_the_door", "he looks ahead in the truck again")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, said):
                trial.load("truckexit")(TruckPlayer(fault).stage)

    def test_both_eyes_all_the_way_through_a_jump_off_a_truck_under_way(self):
        player = TruckPlayer()
        trial.load("truckjump")(player.stage)
        self.assertFalse(player.pressed)
        for fault, how, said in (("flat_jump", stage.Failed, "both eyes all the way off the truck"),
                                 ("eyes_ride_on", stage.Failed, "the eyes stay with his own body"),
                                 ("slow_truck", stage.Unknown, "nobody jumps off one so slow")):
            with self.subTest(fault=fault), self.assertRaisesRegex(how, said):
                trial.load("truckjump")(TruckPlayer(fault).stage)

    def test_a_hand_that_closes_at_the_door_gets_in_like_the_button(self):
        player = TruckPlayer()
        trial.load("handentry")(player.stage)
        self.assertTrue(player.driving)
        for fault, said in (("flat_way_in", "way_in: both eyes all the way"), ("hand_uses_nothing", "the truck is left or taken in both eyes")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, said):
                trial.load("handentry")(TruckPlayer(fault).stage)

    def test_old_cab_camera_drift(self):
        with self.assertRaisesRegex(stage.Failed, "steering keeps the held head"):
            trial.load("truckseat")(TruckPlayer("recede").stage)

    def test_the_eyes_lean_with_the_cab_and_not_over_its_wheels(self):
        player = TruckPlayer("leaning_cab")
        trial.load("truckseat")(player.stage)
        with self.assertRaisesRegex(stage.Failed, "steering keeps the held head"):
            trial.load("truckseat")(TruckPlayer("eyes_over_the_wheels").stage)

    def test_recenter_has_to_apply_to_the_eye_not_only_the_label(self):
        player = TruckPlayer()
        trial.load("truckseat")(player.stage)
        self.assertEqual(player.recenter_hits, 2)
        self.assertEqual(player.panel.fit["truck_seat_cm"], 4)
        with self.assertRaisesRegex(stage.Failed, "recenter restores the cab eye"):
            trial.load("truckseat")(TruckPlayer("recenter_reports_only").stage)

    def test_real_pad_output_cannot_stand_in_for_native_pose(self):
        with self.assertRaisesRegex(stage.Failed, "native driver and the Stick"):
            trial.load("trucklever")(TruckPlayer("native_stuck").stage)
        with self.assertRaisesRegex(stage.Unknown, "no fresh native truck"):
            trial.load("trucklever")(TruckPlayer("stale_native").stage)

    def test_a_grip_closed_elsewhere_cannot_pick_up_the_lever(self):
        with self.assertRaisesRegex(stage.Failed, "closed_approach"):
            trial.load("trucklever")(TruckPlayer("catch_anywhere").stage)

    def test_the_way_his_hand_settles_and_follows_must_not_steer(self):
        for fault, at in (("settling_steers", "settled"), ("turn_steers", "follows_there")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, f"^{at}: expected XR"):
                trial.load("trucklever")(TruckPlayer(fault).stage)
        with self.assertRaisesRegex(stage.Unknown, "there and back"):
            trial.load("trucklever")(TruckPlayer("view_stays").stage)

    def test_reported_reverse_without_actual_movement_is_a_failure(self):
        with self.assertRaisesRegex(stage.Failed, "world movement"):
            trial.load("truckreverse")(TruckPlayer("no_reverse_travel").stage)

    def test_the_raw_native_reverse_value_is_not_a_speed_in_metres_per_second(self):
        trial.load("truckreverse")(TruckPlayer("native_per_step").stage)

    def test_a_lever_that_does_not_grab_while_the_truck_moves_is_a_failure(self):
        with self.assertRaisesRegex(stage.Failed, "moving_grab"):
            trial.load("truckaccel")(TruckPlayer("no_grab_moving").stage)

    def test_an_acceleration_trial_where_the_truck_never_moves_proves_nothing(self):
        with self.assertRaisesRegex(stage.Failed, "really drove"):
            trial.load("truckaccel")(TruckPlayer("no_reverse_travel").stage)

    def test_the_truck_hint_must_yield_to_a_visible_wrist_monitor(self):
        with self.assertRaisesRegex(stage.Failed, "fallback hint yields"):
            trial.load("truckentry")(TruckPlayer("hint_over_monitor").stage)

    def test_the_games_own_prompt_for_getting_in_is_a_way_to_read_it(self):
        player = TruckPlayer("own_prompt")
        trial.load("truckentry")(player.stage)
        self.assertTrue(player.driving)

    def test_a_text_that_is_not_the_way_in_does_not_count_and_leaves_a_picture(self):
        for fault in ("other_actions", "stray_text"):
            with self.subTest(fault=fault):
                player = TruckPlayer(fault)
                with self.assertRaisesRegex(stage.Failed, "the way into the truck"):
                    trial.load("truckentry")(player.stage)
                self.assertEqual([call.args for call in player.stage.look.call_args_list], [("truck_door",)])

    def test_the_wrist_cannot_drift_during_a_confirmed_hold(self):
        with self.assertRaisesRegex(stage.Failed, "wrist follows the native cap"):
            trial.load("trucklever")(TruckPlayer("loose_wrist").stage)

    def test_a_stable_wrist_does_not_prove_the_fingers_reach_the_lever(self):
        with self.assertRaisesRegex(stage.Failed, "finger reaches the shaft"):
            trial.load("trucklever")(TruckPlayer("floating_glove").stage)

    def test_a_hand_on_the_head_of_the_lever_is_too_high(self):
        with self.assertRaisesRegex(stage.Failed, "under the head of the lever"):
            trial.load("trucklever")(TruckPlayer("on_the_head").stage)

    def test_reverse_reaches_the_actual_cap_before_closing_the_hand(self):
        trial.load("truckreverse")(TruckPlayer("offset_grip").stage)
