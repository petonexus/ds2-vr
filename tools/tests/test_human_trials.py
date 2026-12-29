"""The trials that move like a person pass a game that follows the player, and catch a simulated bug observed in a headset."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_bike import BikePlayer
from fake_human import (BreathPlayer, BreathWalkPlayer, CratePlayer, DriverPlayer, FlingPlayer, GlovePlayer, LowPlayer, PunchPlayer,
                        QuickPunchPlayer, RiderPlayer, RiflePlayer, RunnerPlayer, RunPunchPlayer, ShoulderPlayer, ThrowerPlayer, WatchPlayer)


class Punch(unittest.TestCase):
    def fails(self, fault, why):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("p_punch")(PunchPlayer(fault).stage)

    def test_every_punch_of_a_person_strikes_once(self):
        trial.load("p_punch")(PunchPlayer().stage)

    def test_a_game_that_wants_the_index_finger_open_is_caught(self):
        self.fails("finger", "standing punch 1: 1 strike.* chose 0")

    def test_a_game_that_wants_the_player_to_stand_is_caught(self):
        self.fails("still", "walking punch 1: 1 strike.* chose 0")

    def test_a_game_that_strikes_with_swinging_arms_is_caught(self):
        self.fails("eager", "fists walking: 0 strike")

    def test_one_punch_is_one_strike(self):
        self.fails("twice", "standing punch 1: 1 strike.* chose [23]")

    def test_a_punch_that_the_simulator_skipped_is_thrown_again(self):
        player = PunchPlayer("skips")
        trial.load("p_punch")(player.stage)
        self.assertEqual([row["what"] for row in player.stage.note.call_args.kwargs["melee"] if row.get("skipped")], ["standing punch 1"])

    def test_a_simulator_that_always_skips_proves_nothing(self):
        with self.assertRaisesRegex(stages.Unknown, "standing punch 1.* the simulator moved the hand"):
            trial.load("p_punch")(PunchPlayer("stalls").stage)


class QuickPunch(unittest.TestCase):
    def fails(self, fault, why, kind=stages.Failed):
        with self.assertRaisesRegex(kind, why):
            trial.load("quickpunch")(QuickPunchPlayer(fault).stage)

    def test_each_quick_fist_has_a_blow_of_its_own(self):
        player = QuickPunchPlayer()
        trial.load("quickpunch")(player.stage)
        rows = next(call.kwargs["quick"] for call in player.stage.note.call_args_list if "quick" in call.kwargs)
        self.assertEqual([row["what"] for row in rows], ["as before"] * 6 + ["two"] * 2 + ["three"] * 2 + ["his four"] * 2)
        self.assertTrue(all(row["thrown"] == row["blows"] for row in rows), rows)
        self.assertTrue(all(row["thrown"] == row["punches"] - (row["what"] == "as before") for row in rows), rows)  # nobody is near

    def test_a_quick_fist_without_a_blow_is_caught(self):
        self.fails("slow", "each fist that counts has a blow of its own")

    def test_a_blow_without_a_fist_is_caught(self):
        self.fails("extra", "no blow without a fist")

    def test_blows_that_only_wait_their_turn_are_caught(self):
        self.fails("anew", "has the blow that is on begin afresh")

    def test_a_row_that_does_not_end_is_caught(self):
        self.fails("endless", "the row of blows over by itself")

    def test_a_simulator_that_loses_punches_proves_nothing(self):
        self.fails("stalls", "did not give every punch of", stages.Unknown)


class RunPunch(unittest.TestCase):
    def fails(self, fault, why, kind=stages.Failed):
        with self.assertRaisesRegex(kind, why):
            trial.load("runpunch")(RunPunchPlayer(fault).stage)

    def test_a_punch_on_the_way_is_one_blow_and_the_stop_is_measured(self):
        player = RunPunchPlayer()
        trial.load("runpunch")(player.stage)
        stops = next(call.kwargs["stops"] for call in player.stage.note.call_args_list if "stops" in call.kwargs)
        self.assertEqual([row["what"] for row in stops], ["click", "arms", "walk"])
        for row in stops:
            self.assertTrue(row["button"] and row["action"] == 18 and len(row["lean"]) == 2, row)
            self.assertEqual(row["rise"], 0)
            self.assertGreater(row["mps"][0], 3)
            self.assertLess(row["mps"][-1], .5)
            self.assertGreaterEqual(len(row["mps"]), 7)
        self.assertLess(player.time, 60)

    def test_a_running_blow_is_caught(self):
        self.fails("lariat", "click: 1 strike.* chose 1 other")

    def test_a_button_with_the_stick_pushed_is_caught(self):
        self.fails("pushed", "let go before B")

    def test_a_button_that_never_goes_down_is_caught(self):
        self.fails("mute", "B goes down for the punch")

    def test_a_player_who_falls_proves_nothing(self):
        self.fails("falls", "lost the ground", stages.Unknown)

    def test_a_hand_that_the_simulator_holds_is_tried_again(self):
        player = RunPunchPlayer("skips")
        trial.load("runpunch")(player.stage)
        stops = next(call.kwargs["stops"] for call in player.stage.note.call_args_list if "stops" in call.kwargs)
        self.assertEqual([row["button"] for row in stops], [False, True, True, True])

    def test_a_player_who_does_not_run_proves_nothing(self):
        self.fails("lame", "did not go as he should", stages.Unknown)


class Cargo(unittest.TestCase):
    def fails(self, fault, why):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("p_cargo")(CratePlayer(fault).stage)

    def test_a_crate_that_hits_in_passing_and_drops_at_once_passes(self):
        trial.load("p_cargo")(CratePlayer().stage)

    def test_a_game_that_waits_for_the_hand_to_stop_is_caught(self):
        self.fails("stop", "swing 1: 1 strike.* chose 0")

    def test_a_crate_that_hits_on_a_walk_is_caught(self):
        self.fails("eager", "carried on a walk: 0 strike")

    def test_a_crate_that_leaves_on_a_walk_is_caught_there(self):
        self.fails("loses", "stays in the closed hand: swing 3, walking.*put_down")

    def test_with_nobody_in_reach_a_swing_keeps_its_throw(self):
        trial.load("p_cargo")(CratePlayer("nobody").stage)
        self.fails("wild", "swing 1: 0 strike.* chose 1")

    def test_a_crate_that_leaves_late_is_caught(self):
        self.fails("late", "leaves as the hand opens")


class Throw(unittest.TestCase):
    def fails(self, fault, why):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("p_throw")(FlingPlayer(fault).stage)

    def test_crates_that_leave_with_the_hand_and_its_speed_pass(self):
        trial.load("p_throw")(FlingPlayer().stage)

    def test_a_throw_that_the_simulator_skipped_is_thrown_again(self):
        player = FlingPlayer("skips")
        trial.load("p_throw")(player.stage)
        rows = player.stage.note.call_args_list[0].kwargs["throws"]
        self.assertEqual([bool(row.get("skipped")) for row in rows], [True, False, False, False])

    def test_a_simulator_that_skips_every_throw_proves_nothing(self):
        with self.assertRaisesRegex(stages.Unknown, "ahead.* the simulator moved the hand"):
            trial.load("p_throw")(FlingPlayer("stalls").stage)

    def test_a_crate_that_the_animation_keeps_is_caught(self):
        self.fails("late", "as the hand opens")

    def test_a_crate_slower_than_the_arm_is_caught(self):
        self.fails("slow", "with the arm's speed")

    def test_a_crate_put_down_by_a_throwing_arm_is_caught(self):
        self.fails("weak", "one piece, thrown and gone")


class Run(unittest.TestCase):
    def fails(self, fault, why):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("p_run")(RunnerPlayer(fault).stage)

    def test_arms_that_swing_run_and_a_click_does_too(self):
        trial.load("p_run")(RunnerPlayer().stage)

    def test_a_game_that_runs_by_the_click_alone_is_caught(self):
        self.fails("deaf", "arms that swing run.*'swing'")

    def test_a_run_that_falls_back_between_strokes_is_caught(self):
        self.fails("drops", "the run holds between the strokes")

    def test_a_run_that_goes_on_with_arms_at_rest_is_caught(self):
        self.fails("stays", "arms at rest walk again")

    def test_arms_that_press_for_a_standing_player_are_caught(self):
        self.fails("alone", "arms alone do nothing")

    def test_a_run_by_the_arms_at_the_games_own_speed_is_caught(self):
        self.fails("plain", "a fifth faster")

    def test_arms_that_go_up_and_lift_nobody_are_caught(self):
        self.fails("heavy", "thrown up in a run jump")

    def test_a_run_that_ends_before_its_jump_is_caught(self):
        self.fails("trips", "while the arms wind up")

    def test_arms_that_end_the_run_of_a_click_are_caught(self):
        self.fails("steals", "the run of a click is its own")

    def test_eyes_that_lean_low_stand_next_to_the_stance_of_the_game(self):
        player = RunnerPlayer("leans")
        trial.load("p_run")(player.stage)
        rows = {row["what"]: row for row in player.stage.note.call_args_list[0].kwargs["run"]}
        self.assertTrue(rows["light swing"]["low"] and not rows["light swing"]["crouched"] and not rows["walk"]["low"], rows["light swing"])


class Breath(unittest.TestCase):
    def fails(self, fault, why):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("p_breath")(BreathPlayer(fault).stage)

    def test_a_hand_closed_at_the_mouth_that_holds_the_breath_passes(self):
        trial.load("p_breath")(BreathPlayer().stage)

    def test_a_gesture_that_the_game_does_not_answer_is_caught(self):
        self.fails("deaf", "begins to hold the breath")

    def test_a_breath_that_the_stick_ends_is_caught(self):
        self.fails("stick", "goes on at a slow walk")

    def test_a_player_left_crouched_is_caught(self):
        self.fails("low", "stands as before")

    def test_the_breath_keeps_crouched_walking_speed(self):
        run = trial.load("breathwalk")
        run(BreathWalkPlayer().stage)
        for fault, why in (("cap", "within 5%"), ("jump", "no speed jump")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                run(BreathWalkPlayer(fault).stage)

    def test_a_view_that_stays_down_with_the_breath_held(self):
        player = LowPlayer()
        trial.load("breathlow")(player.stage)
        rows = player.stage.note.call_args_list[0].kwargs["heights"]
        self.assertEqual((rows["low 1"]["rose"], rows["low 0"]["rose"], player.low), (0, .52, True))
        for fault, why in (("up", "goes down by itself"), ("rises", "stays down"), ("kept", "without the rule"), ("deaf", "keep him crouched"),
                           ("low", "stands again")):
            with self.subTest(fault), self.assertRaisesRegex((stages.Failed, stages.Unknown), why):
                trial.load("breathlow")(LowPlayer(fault).stage)


class PoweredGlove(unittest.TestCase):
    def test_native_damage_placeholder_cannot_prove_or_disprove_equal_damage(self):
        player = GlovePlayer("native")
        with player.patch, self.assertRaisesRegex(stages.Unknown, "native move"):
            trial.load("glovepunch")(player.stage)


    def test_effect_joint_and_damage_for_both_hands(self):
        run = trial.load("glovepunch")
        player = GlovePlayer()
        with player.patch:
            run(player.stage)
        for fault, why in (("left", "its own joint"), ("damage", "equal damage")):
            with self.subTest(fault):
                player = GlovePlayer(fault)
                with player.patch, self.assertRaisesRegex(stages.Failed, why):
                    run(player.stage)


class Settings(unittest.TestCase):
    def test_the_run_of_the_arms_goes_by_the_menu(self):
        player = RunnerPlayer()
        trial.load("runpace")(player.stage)
        self.assertEqual(player.panel.fit["run_pace_percent"], 20, "and his choice is back")
        for fault, why in (("plain", "by what the menu says"), ("slack", "at least 40 % faster")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("runpace")(RunnerPlayer(fault).stage)

    def test_the_shoulders_go_by_the_menu_and_the_hands_do_not(self):
        player = ShoulderPlayer()
        player.panel.fit["shoulders_lower_cm"] = 3.
        trial.load("shoulderheight")(player.stage)
        self.assertEqual(player.panel.fit["shoulders_lower_cm"], 3, "and his choice is back")
        for fault, why in (("stiff", "on the body"), ("drags", "the hands stay")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("shoulderheight")(ShoulderPlayer(fault).stage)


class Watch(unittest.TestCase):
    def fails(self, fault, why):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("p_wrist")(WatchPlayer(fault).stage)

    def test_gauges_that_read_like_a_watch_pass(self):
        trial.load("p_wrist")(WatchPlayer().stage)

    def test_text_on_its_side_is_caught(self):
        self.fails("aside", "the text stands up")

    def test_text_upside_down_is_caught(self):
        self.fails("over", "the text stands up")

    def test_gauges_wider_than_a_hand_are_caught(self):
        self.fails("big", "no wider than a hand")

    def test_gauges_that_hide_from_a_natural_look_are_caught(self):
        self.fails("gone", "whenever it is read")

    def test_gauges_on_a_hand_whose_back_faces_aside_are_caught(self):
        self.fails("bold", "faces aside")

    def test_a_push_down_that_crouches_is_caught(self):
        self.fails("crouch", "does not crouch")

    def test_a_push_down_that_opens_the_weapons_is_caught(self):
        self.fails("one", "opens tools, not weapons")


class Board(unittest.TestCase):
    def fails(self, fault, why, kind=stages.Failed):
        with self.assertRaisesRegex(kind, why):
            trial.load("p_board")(RiderPlayer(fault).stage)

    def test_forward_goes_where_the_player_looks_after_a_turned_ride(self):
        trial.load("p_board")(RiderPlayer().stage)

    def test_a_walk_that_keeps_the_boards_direction_is_caught(self):
        self.fails("aside", "off the board: forward goes where the view looks, not (-|)90")

    def test_a_body_left_facing_the_boards_way_is_caught(self):
        self.fails("back", "off the board: the body faces that way")

    def test_a_player_that_does_not_move_proves_nothing(self):
        self.fails("stuck", "hardly moved", stages.Unknown)

    def test_repeating_the_same_heading_cannot_prove_a_turn_on_foot(self):
        self.fails("no-foot-turn", "confirmed turn on foot", stages.Unknown)


class Motorcycle(unittest.TestCase):
    def fails(self, fault, why, kind=stages.Failed):
        with self.assertRaisesRegex(kind, why):
            trial.load("p_moto")(BikePlayer(fault).stage)

    def test_hands_that_stay_on_the_bar_through_a_ride_pass(self):
        for scene in ("slope", "vehicle", "motorcycle"):
            with self.subTest(scene=scene):
                trial.load("p_moto")(BikePlayer(scene=scene).stage)

    def test_eyes_that_do_not_lean_with_the_seat_are_caught(self):
        self.fails("upright", "the eyes stay over the seat")

    def test_a_watch_that_opens_no_menu_on_the_ride_is_caught(self):
        self.fails("numb", "touched: the game's menu opens")

    def test_the_walk_goes_round_what_stands_in_the_way(self):
        player = BikePlayer("wall_between")
        trial.load("p_moto")(player.stage)

    def test_a_rider_with_the_board_on_his_back_lays_it_down_first(self):
        trial.load("p_moto")(BikePlayer("board_on", "motorcycle").stage)

    def test_the_games_own_scene_on_the_way_in_is_caught(self):
        self.fails("cut_in", "both eyes all the way onto the motorcycle, 144 flat pictures")

    def test_both_sticks_take_the_motorcycle_apart_and_open_no_menu(self):
        for fault in ("", "loaded"):  # one with cargo on it stays, and the game never gets the button
            trial.load("dismantle")(BikePlayer(fault).stage)
        for fault, why, kind in (("tap", "no menu opens", stages.Failed), ("kept", "the motorcycle is gone", stages.Failed),
                                 ("early", "on its flat page", stages.Failed),
                                 ("screen", "the picture stays in his eyes", stages.Failed),
                                 ("pushes", "no button that it would refuse", stages.Failed),
                                 ("unoffered", "never offered", stages.Unknown)):
            with self.subTest(fault=fault), self.assertRaisesRegex(kind, why):
                trial.load("dismantle")(BikePlayer(fault).stage)

    def test_a_bar_that_takes_no_hand_is_caught(self):
        self.fails("deaf", "both hands take the handlebar")

    def test_a_hand_that_falls_off_in_a_bend_is_caught(self):
        self.fails("loose", "both hands stay on the handlebar in every frame")

    def test_an_open_hand_that_stays_on_the_bar_is_caught(self):
        self.fails("glued", "open hands let go")

    def test_a_glove_drawn_a_frame_late_is_caught(self):
        self.fails("slow_glove", "the gloves are where the rider has them")

    def test_a_rider_whose_arms_do_not_go_with_the_bar_is_caught(self):
        self.fails("idle_arms", "the hands keep their place on the handles")

    def test_hands_that_do_not_steer_are_caught(self):
        self.fails("stiff", "the hands turn the bar both ways")

    def test_what_proves_nothing_is_no_verdict_on_the_mod(self):
        self.fails("none", "no motorcycle near enough", stages.Broken)
        self.fails("unoffered", "never offered", stages.Unknown)
        self.fails("refused", "refuses the motorcycle.*his load does not fit", stages.Unknown)
        self.fails("wall", "nothing is said of a ride", stages.Unknown)
        self.fails("gaps", "were not read", stages.Unknown)


class Truck(unittest.TestCase):
    def fails(self, fault, why, kind=stages.Failed):
        with self.assertRaisesRegex(kind, why):
            trial.load("p_truck")(DriverPlayer(fault).stage)

    def test_a_lever_that_always_takes_the_hand_and_a_steady_cab_pass(self):
        trial.load("p_truck")(DriverPlayer().stage)

    def test_a_lever_that_takes_the_hand_only_once_is_caught(self):
        self.fails("once", "grasp 2 of 3 takes the lever")

    def test_a_lever_refused_for_the_other_hand_is_caught(self):
        self.fails("lap", "grasp 2 of 3 takes the lever")

    def test_eyes_left_behind_by_the_gas_are_caught(self):
        self.fails("slide", "the lever stays before the eyes")

    def test_a_lever_that_swings_away_under_eyes_fixed_in_a_leaning_cab_is_caught(self):
        self.fails("pivot", "the lever stays before the eyes")

    def test_a_hand_that_goes_back_to_its_controller_under_way_is_caught(self):
        self.fails("drift", "the hand stays at the lever")

    def test_an_arm_that_falls_short_of_the_lever_is_caught(self):
        self.fails("short", "the arm reaches the lever")

    def test_a_hand_drawn_a_frame_ahead_and_behind_is_caught(self):
        self.fails("tremble", "without a jump")

    def test_a_truck_that_does_not_move_proves_nothing(self):
        self.fails("wall", "reached only", stages.Unknown)


class Gun(unittest.TestCase):
    def fails(self, fault, why):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("p_gun")(RiflePlayer(fault).stage)

    def test_a_rifle_that_two_hands_point_passes(self):
        trial.load("p_gun")(RiflePlayer().stage)

    def test_a_dot_that_follows_the_right_hand_alone_is_caught(self):
        self.fails("dot", "led aside: the dot stands where the bullet goes|two hands: the dot stands")

    def test_a_missing_dot_is_caught(self):
        self.fails("dark", "the dot is there")

    def test_a_left_hand_that_does_not_steer_is_caught(self):
        self.fails("stiff", "the barrel follows both hands")

    def test_a_hold_that_does_not_come_back_is_caught(self):
        self.fails("loose", "after the headset lost the hand for a moment: the left hand holds")

    def test_a_missing_one_hand_baseline_is_inconclusive(self):
        player = RiflePlayer()

        def answer(*words, **kwargs):
            if words == ("gun", "rays") and not player.fore_end:
                return {"ok": True, "records": []}
            return player.answer(*words, **kwargs)

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Unknown, "one-hand baseline"):
            trial.load("p_gun")(player.stage)

    def test_a_hold_check_does_not_prove_support_at_the_shot(self):
        player = RiflePlayer()

        def answer(*words, **kwargs):
            row = player.answer(*words, **kwargs)
            if words == ("gun", "rays"):
                return {**row, "records": [record | {"supported": False} for record in row["records"]]}
            return row

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Failed, "two hands: the shot records left-hand support"):
            trial.load("p_gun")(player.stage)

    def test_a_bullet_off_the_barrel_is_caught(self):
        player = RiflePlayer()
        player.stage.look.side_effect = lambda *_, **__: setattr(player, "flaw", "wide")
        with self.assertRaisesRegex(stages.Failed, "the bullet leaves along the barrel|the dot stands"):
            trial.load("p_gun")(player.stage)


class Grenade(unittest.TestCase):
    def fails(self, fault, why):
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("p_grenade")(ThrowerPlayer(fault).stage)

    def test_a_grenade_that_the_right_hand_readies_and_aims_passes(self):
        trial.load("p_grenade")(ThrowerPlayer().stage)

    def test_a_grenade_that_needs_the_left_trigger_is_caught(self):
        self.fails("left", "closing the right hand readies")

    def test_a_grenade_that_follows_the_camera_is_caught(self):
        self.fails("camera", "flies where the hand points")

    def test_a_grenade_that_leaves_an_opened_hand_is_caught(self):
        self.fails("drop", "opened again: 0 grenade leaves, not 1")


if __name__ == "__main__":
    unittest.main()
