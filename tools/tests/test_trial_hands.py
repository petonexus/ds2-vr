"""The trials of the hands and the gun, against the fake game: each passes on a game that behaves and fails on one that does not."""
import math
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cargo_flight import collect, measure, prepare_stationary_release
from cargo_lane import level_corridor
from fake_cargo_flight import CargoFlightPlayer, trajectory
from fake_player import Player
import stage as stages
import trial


class Roll(unittest.TestCase):
    def test_roll_uses_the_same_height_as_reach(self):
        player = Player()
        player.neutral = 1.6
        trial.load("roll")(player.stage)
        self.assertAlmostEqual(player.stage.hands.call_args_list[0].kwargs["right"][1], 1.6 - 0.45)

    def test_the_neutral_camera_settles_before_the_first_of_the_13_angles(self):
        player = Player()
        trial.load("roll")(player.stage)
        sample = next(call.kwargs["roll_samples"] for call in player.stage.note.call_args_list if "roll_samples" in call.kwargs)
        self.assertEqual(len(sample), 13)
        self.assertGreaterEqual(sample[0]["solved"]["tick"], 950)

    def test_the_observed_camera_travel_cannot_count_as_pure_roll(self):
        player = Player()
        answer = player.stage.ask.side_effect
        initial_yaw = trial.load("roll").__globals__["grip"](-90)[0]

        def view(*words, **kwargs):
            result = answer(*words, **kwargs)
            if words == ("arms",) and player.hands[1][3] != initial_yaw:
                result["retarget"]["current"]["anchor"]["eyes"][2] += .06424
            return result

        player.stage.ask.side_effect = view
        with self.assertRaisesRegex(stages.Failed, "keep the neutral eye anchor fixed"):
            trial.load("roll")(player.stage)

    def test_an_elbow_that_ignores_how_the_controller_is_rolled_is_the_mods_fault(self):
        player = Player()
        player.stiff = True
        with self.assertRaisesRegex(stages.Failed, "palm-down is 0 cm out and 0 cm up from thumbs-up"):
            trial.load("roll")(player.stage)

    def test_an_elbow_that_jumps_to_the_end_of_the_roll_is_the_mods_fault(self):
        player = Player()
        player.snaps = True
        with self.assertRaisesRegex(stages.Failed, "the elbow moves 7 cm for 15 degrees of roll"):
            trial.load("roll")(player.stage)

    def test_the_grip_that_rolls_about_the_forearm_keeps_its_fingers_forward_and_turns_its_thumb(self):
        roll = trial.load("roll").__globals__["grip"]
        self.assertEqual([round(angle) for angle in roll(0)], [0, 70, 0])
        self.assertEqual([round(angle) for angle in roll(90)], [70, 0, -90])
        self.assertEqual([round(angle) for angle in roll(-90)], [-70, 0, 90])


class Shoulder(unittest.TestCase):
    def test_a_wrist_separated_from_its_local_pose_fails_even_when_the_shoulders_are_in_place(self):
        player = Player()
        player.wrist_error = 0.036
        with self.assertRaisesRegex(stages.Failed, "right wrist.*36 mm"):
            trial.load("shoulder")(player.stage)

    def test_reach_measures_the_neutral_height_for_both_head_and_grips(self):
        player = Player()
        player.neutral = 1.6
        trial.load("reach")(player.stage)
        self.assertAlmostEqual(player.stage.hands.call_args_list[0].kwargs["right"][1], 1.6 - 0.45)
        self.assertAlmostEqual(player.stage.hands.call_args_list[3].kwargs["left"][1], 1.6 - 0.35)
        self.assertAlmostEqual(player.stage.head.call_args_list[-1].kwargs["y"], 1.6)

    def test_a_chest_that_follows_the_head_from_45_degrees_leaves_the_near_shoulder_out_of_the_lens(self):
        player = Player()
        player.hides = True
        with self.assertRaisesRegex(stages.Failed, r"looking left and down, the left shoulder is \[-17, -24, 5\] cm"):
            trial.load("shoulder")(player.stage)

    def test_a_near_shoulder_too_far_out_to_the_side_is_outside_the_lens_even_when_it_is_not_too_low(self):
        player = Player()
        player.wide = 0.2
        with self.assertRaisesRegex(stages.Failed, r"looking left and down, the left shoulder is \[-32, -24, 21\] cm"):
            trial.load("shoulder")(player.stage)

    def test_a_trunk_that_stands_too_far_forward_puts_a_shoulder_in_front_of_the_eyes_when_looking_ahead(self):
        player = Player()
        player.far = 0.2
        with self.assertRaisesRegex(stages.Failed, "looking ahead, both shoulders are at the sides of the eyes"):
            trial.load("shoulder")(player.stage)


class Pickup(unittest.TestCase):
    def test_a_scene_without_a_free_piece_near_or_on_the_back_proves_nothing(self):
        player = Player()
        player.piece, player.back = [4, 5, 0.4], 0
        with self.assertRaisesRegex(stages.Broken, "no free piece"):
            trial.load("pickup")(player.stage)

    def test_without_a_free_piece_near_the_back_gives_one_and_the_hand_puts_it_down_first(self):
        player = Player()
        player.piece = [4, 5, 0.4]
        trial.load("pickup")(player.stage)
        self.assertEqual((player.back, player.taken, player.put_down), (0, 1, 2))

    def test_a_hand_closed_at_the_piece_that_does_not_take_it_is_the_mods_fault(self):
        player = Player()
        player.grabs = False
        with self.assertRaisesRegex(stages.Failed, "a closed hand takes it"):
            trial.load("pickup")(player.stage)

    def test_the_hand_finds_the_piece_on_the_ground_crouching_and_stands_up_again(self):
        player = Player()
        trial.load("pickup")(player.stage)
        self.assertEqual((player.taken, player.put_down, player.crouched), (1, 1, False))


class FloorPickup(unittest.TestCase):
    def test_lift_measures_the_same_piece_and_the_camera_before_releasing(self):
        player = Player()
        player.neutral = 1.6
        trial.load("floorpick")(player.stage)
        self.assertFalse(player.in_hand or player.crouched)
        readings = [c.kwargs["lift"] for c in player.stage.note.call_args_list if "lift" in c.kwargs]
        self.assertEqual(len(readings), 1)
        self.assertGreaterEqual(len(readings[0]), 3)
        self.assertEqual({r["piece"] for r in readings[0]}, {"9007199254740993"})
        self.assertAlmostEqual(readings[0][-1]["height"], 1.72, places=2)

    def test_a_second_crouch_or_throw_during_a_still_release_fails(self):
        for fault, reason in (("doubles", "only once"), ("fling_on_open", "without throwing")):
            with self.subTest(fault=fault):
                player = Player()
                setattr(player, fault, True)
                with self.assertRaisesRegex(stages.Failed, reason):
                    trial.load("floorpick")(player.stage)
                self.assertIn(mock.call("input clear"), player.stage.sim.call_args_list)
                self.assertIn(mock.call("path", "stop"), player.stage.ask.call_args_list)

    def test_continuity_is_checked_during_the_rise_not_just_on_pickup(self):
        for fault, verdict, reason in (("changed", stages.Failed, "same piece"),
                                       ("missing", stages.Unknown, "identity"),
                                       ("drift", stages.Failed, "wrist")):
            with self.subTest(fault=fault):
                player = Player()
                arms = player.arms

                def during_lift():
                    report = arms()
                    if player.taken == 2 and player.in_hand and .7 < player.head_y < 1.6:
                        if fault == "drift":
                            report["retarget"]["current"]["right"]["wrist"][0] += .3
                        else:
                            report["cargo"]["right"]["held_id"] = None if fault == "missing" else "9007199254740992"
                    return report

                player.arms = during_lift
                with self.assertRaisesRegex(verdict, reason):
                    trial.load("floorpick")(player.stage)
                self.assertIn(mock.call("path", "stop"), player.stage.ask.call_args_list)
                self.assertEqual(player.stage.sim.call_args_list[-1], mock.call("input clear"))


class Heave(unittest.TestCase):
    def test_flight_uses_the_observation_clock_without_mixing_in_quantized_release_ticks(self):
        p = CargoFlightPlayer()
        trace = trajectory("321")
        for i, row in enumerate(trace["samples"]):
            row["time_us"] = 6_000_000 + 25_000 * i
            row["tick"] = round(row["tick"] / 15.625) * 15.625
            row["tick"] = round(row["tick"])
        trace["release_tick"] = 91
        result = measure(p.stage, trace, "321", True)
        self.assertAlmostEqual(result["observed_speed"], 3)
        self.assertAlmostEqual(result["travel"], .45)
        for bad in (None, trace["samples"][5]["time_us"]):
            trace["samples"][6]["time_us"] = bad
            with self.assertRaises(stages.Unknown):
                measure(p.stage, trace, "321", True)

    def test_release_counter_without_a_trajectory_is_inconclusive(self):
        player = Player()

        def answer(*words):
            result = player.answer(*words)
            if words == ("arms",):
                result["cargo"]["right"]["nearest_id"] = "321"
            if words[:3] in (("arms", "cargo", "track"), ("arms", "cargo", "trace")):
                return {"ok": True, "samples": []}
            return result

        player.stage.ask.side_effect = answer
        with self.assertRaises(stages.Unknown):
            trial.load("heave")(player.stage)

    def test_late_rest_keeps_the_early_flight_on_the_same_piece(self):
        player = CargoFlightPlayer()
        trace_reads = []

        def answer(*words):
            if words[:3] != ("arms", "cargo", "trace") or len(words) == 6:
                return player.answer(*words)
            trace = trajectory(words[3])
            samples = trace["samples"]
            for ms in range(samples[-1]["tick"] + 25, 4500, 25):
                samples.append({**samples[-1], "tick": ms})
            for row in samples[30:]:
                row["position"] = [0, min(3.4, 1.2 + .001 * (row["tick"] - 751)), 0]
            offset = int(words[4]) if len(words) > 4 else 0
            end = 100 if not trace_reads else len(samples)
            trace_reads.append(offset)
            return {**trace, "offset": offset, "total": end, "capture": 1, "read_at": samples[end - 1]["tick"],
                    "samples": samples[offset:end]}

        player.stage.ask.side_effect = answer
        trial.load("heave")(player.stage)
        self.assertEqual(trace_reads, [0, 100])
        result = player.stage.note.call_args.kwargs["heave"]
        self.assertAlmostEqual(result["settled_at"][1], 3.4)

    def test_pages_with_a_stale_tail_replacement_or_overlap_cannot_prove_rest(self):
        for fault in ("stale", "replacement", "overlap"):
            with self.subTest(fault=fault):
                player = CargoFlightPlayer()
                source = trajectory("42")
                rows = source["samples"]
                page_a = {**source, "samples": rows[:40]}
                page_b = {**source, "offset": 40, "samples": rows[40:]}
                if fault == "stale":
                    page_b["read_at"] += 100
                elif fault == "replacement":
                    page_b["capture"] += 1
                else:
                    page_b["samples"][0]["tick"] = rows[39]["tick"]
                player.stage.ask.side_effect = [page_a, page_b, {"ok": True}]
                with self.assertRaises(stages.Unknown):
                    collect(player.stage, "42", 1, "straight")

    def test_open_ground_uses_the_parked_board_exit_before_attempting_cargo(self):
        player = CargoFlightPlayer()
        player.driving = player.riding_board = True
        player.stage.context["scene"] = "open-ground"
        trial.load("heave")(player.stage)
        player.stage.press.assert_called_once_with("x", 180)
        self.assertFalse(player.driving)
        self.assertGreaterEqual(math.hypot(*player.where), 1.5)
        self.assertEqual(player.did["right"]["thrown"], 1)

    def test_the_open_ground_setup_needs_a_walk_clear_of_the_board(self):
        player = CargoFlightPlayer()
        player.driving = player.riding_board = player.stuck = True
        player.stage.context["scene"] = "open-ground"
        with self.assertRaisesRegex(stages.Broken, "did not clear the parked board"):
            trial.load("heave")(player.stage)
        self.assertEqual(player.did["right"]["thrown"], 0)

    def test_the_cargo_lane_rejects_a_local_bump_and_a_vehicle_between_samples(self):
        flat = [[i * .6, 0, 5] for i in range(8)]
        self.assertIsNotNone(level_corridor(flat, [0, 2, 5]))
        self.assertIsNone(level_corridor(flat, [1.7, .9, 5]))
        bumped = [point[:] for point in flat]
        bumped[3][2] += .2
        self.assertIsNone(level_corridor(bumped))

    def test_the_vehicle_cargo_trial_stops_before_taking_a_piece_when_no_lane_is_level(self):
        player = CargoFlightPlayer()
        player.driving = True
        player.stage.context["scene"] = "vehicle"
        original = player.answer

        def sloped(*words):
            result = original(*words)
            if words[:2] == ("path", "marks"):
                for row in result["frames"]:
                    row[22] += row[21] * .5
            return result

        player.stage.ask.side_effect = sloped
        with self.assertRaisesRegex(stages.Unknown, "no measured level cargo lane"):
            trial.load("heave")(player.stage)
        player.stage.press.assert_called_once_with("x", 180)
        self.assertNotIn(mock.call("arms", "drop"), player.stage.ask.call_args_list)
        self.assertIn(mock.call(0, 0), player.stage.stick.call_args_list)

    def test_a_forward_swing_releases_and_tracks_the_item_even_with_a_nearer_neighbor(self):
        player = CargoFlightPlayer()
        trial.load("heave")(player.stage)
        self.assertFalse(player.in_hand)
        self.assertEqual((player.put_down, player.did["right"]["thrown"]), (1, 1))
        result = player.stage.note.call_args.kwargs["heave"]
        self.assertEqual(result["piece_id"], str(2**57))
        self.assertEqual(result["nearest_after_release"], "321")

    def test_motion_from_a_neighbor_or_an_incomplete_transform_is_inconclusive(self):
        for key, value in (("piece_id", "321"), ("axes", []), ("tick", 1), ("phase", "held")):
            with self.subTest(key=key):
                player = CargoFlightPlayer()

                def answer(*words):
                    report = player.answer(*words)
                    if words[:3] == ("arms", "cargo", "trace") and "samples" in report:
                        report["samples"][6][key] = value
                    return report

                player.stage.ask.side_effect = answer
                with self.assertRaises(stages.Unknown):
                    trial.load("heave")(player.stage)

    def test_a_regular_throw_counter_cannot_prove_flight_or_settling(self):
        for missing in ("movement", "settling"):
            with self.subTest(missing=missing):
                player = CargoFlightPlayer()

                def answer(*words):
                    report = player.answer(*words)
                    if words[:3] == ("arms", "cargo", "trace") and "samples" in report:
                        if missing == "movement":
                            for row in report["samples"]:
                                row["position"] = [0, 0, 0]
                        else:
                            for i, row in enumerate(report["samples"][-16:]):
                                row["position"][1] += .05 * i
                    return report

                player.stage.ask.side_effect = answer
                result = stages.Failed if missing == "movement" else stages.Unknown
                with self.assertRaises(result):
                    trial.load("heave")(player.stage)

    def test_vertical_drop_retains_the_native_physics_and_measured_horizontal_failure(self):
        player = CargoFlightPlayer()

        def answer(*words):
            report = player.answer(*words)
            if words[:3] == ("arms", "cargo", "trace") and "samples" in report:
                for row in report["samples"]:
                    row["position"][1] = 0
                report["native_physics"] = {"installed": True, "ticks": 2, "samples": [
                    {"tick": 101, "before": {"linear": [0, 3, 1]}, "after": {"linear": [0, 0, 0]}}]}
            return report

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Failed, "advances along the launch"):
            trial.load("heave")(player.stage)
        notes = [call.kwargs for call in player.stage.note.call_args_list]
        trace = next(note["straight_cargo_trace"] for note in notes if "straight_cargo_trace" in note)
        self.assertEqual(trace["native_physics"]["ticks"], 2)
        flight = next(note["early_flight"] for note in notes if "early_flight" in note)
        self.assertTrue(all(sample["forward"] == 0 for sample in flight))

    def test_early_flight_is_saved_when_the_same_piece_loses_tracking_later(self):
        player = CargoFlightPlayer()

        def answer(*words):
            report = player.answer(*words)
            if words[:3] == ("arms", "cargo", "trace") and "samples" in report:
                report["samples"][20]["phase"] = None
            return report

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Unknown, "lost its native"):
            trial.load("heave")(player.stage)
        note = next(call.kwargs["straight_cargo_trace"] for call in player.stage.note.call_args_list
                    if "straight_cargo_trace" in call.kwargs)
        self.assertEqual(note["proof"]["flight"]["status"], "observed")
        self.assertEqual(note["proof"]["rest"]["status"], "unknown")
        self.assertTrue(note["proof"]["interrupted"])

    def test_stationary_control_keeps_lowering_a_piece_that_can_still_drop_a_quarter_metre(self):
        player = CargoFlightPlayer()
        def observed(stage):
            return dict(held_id="1", held_tick=int(player.time * 1000),
                        held_at=dict(x=0, y=0, z=player.hands[1][1] - .075)), True

        high = dict(held_id="1", held_tick=1, held_at=dict(x=0, y=0, z=1.1))
        with mock.patch("cargo_flight.right", observed):
            prepare_stationary_release(player.stage, "1", high)
        samples = next(c.kwargs["still_preparation"] for c in player.stage.note.call_args_list if "still_preparation" in c.kwargs)
        self.assertLessEqual(samples[-1]["position"][2], .22)
        self.assertEqual(samples[-1]["position"], samples[-2]["position"])

    def test_stationary_and_matched_mirrored_releases_each_observe_their_own_piece(self):
        player = CargoFlightPlayer()
        player.back = 4
        trial.load("heave_spin")(player.stage)
        keys = {"stationary", "straight", "left", "right"}
        summary = {k: v for c in player.stage.note.call_args_list for k, v in c.kwargs.items() if k in keys}
        self.assertEqual(set(summary), keys)
        self.assertEqual({value["piece_id"] for value in summary.values()}, {str(2**57 + n) for n in range(4)})
        self.assertAlmostEqual(summary["left"]["flight_yaw"], -summary["right"]["flight_yaw"])
        self.assertEqual((player.put_down, player.did["right"]["thrown"]), (4, 3))

    def test_a_neighbour_while_still_held_cannot_count_as_a_free_competitor(self):
        for late in (False, True):
            p = CargoFlightPlayer()
            p.back = 4
            candidates = []

            def observations(*words):
                r = p.answer(*words)
                if words == ("arms",) and p.did["right"]["thrown"]:
                    hand = r["cargo"]["right"]
                    if not candidates:
                        r["held"]["cargo_right"] = True
                    elif not late:
                        hand["nearest_id"] = hand["thrown_id"]
                    candidates.append(hand["nearest_id"])
                return r

            p.stage.ask.side_effect = observations
            if not late:
                with self.assertRaisesRegex(stages.Unknown, "different loose piece"):
                    trial.load("heave_spin")(p.stage)
                self.assertEqual(p.did["right"]["thrown"], 1)
            else:
                trial.load("heave_spin")(p.stage)
                self.assertEqual(p.did["right"]["thrown"], 3)

    def test_wrist_rotation_by_itself_does_not_prove_the_box_turns(self):
        player = CargoFlightPlayer()
        player.back = 4

        def answer(*words):
            report = player.answer(*words)
            if words[:3] == ("arms", "cargo", "trace") and "wrist_spin" in report:
                receipt = report["wrist_spin"]
                report = trajectory(words[3])
                report["wrist_spin"] = receipt
            return report

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Failed, "turn in the respective wrist directions"):
            trial.load("heave_spin")(player.stage)
        self.assertEqual(player.put_down, 3, "a failed left turn does not release the right-hand comparison piece")

    def test_mirrored_rotation_with_a_faster_throw_does_not_prove_the_comparison(self):
        player = CargoFlightPlayer()
        player.back = 4

        def answer(*words):
            if words[:3] == ("arms", "cargo", "trace") and len(words) == 5 and player.hands[1][3] > 0:
                return trajectory(words[3], spin=4, speed=5)
            return player.answer(*words)

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Failed, "comparable commanded and measured linear speeds"):
            trial.load("heave_spin")(player.stage)

    def test_a_throw_counter_for_another_piece_does_not_prove_the_launch(self):
        player = CargoFlightPlayer()

        def answer(*words):
            result = player.answer(*words)
            if words == ("arms",) and result["cargo"]["right"]["thrown"]:
                result["cargo"]["right"]["thrown_id"] = "321"
            return result

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Failed, "same piece"):
            trial.load("heave")(player.stage)

    def test_a_passive_drop_is_not_a_throw(self):
        player = CargoFlightPlayer()
        player.throws = False
        with self.assertRaisesRegex(stages.Failed, "one swing"):
            trial.load("heave")(player.stage)
        self.assertFalse(player.in_hand)
        self.assertEqual(player.put_down, 1)

    def test_no_item_on_the_back_cannot_prove_a_throw(self):
        player = Player()
        player.back = 0
        with self.assertRaisesRegex(stages.Broken, "on the back"):
            trial.load("heave")(player.stage)

    def test_a_still_hand_must_release_without_a_throw(self):
        player = Player()
        player.fling_on_open = True
        with self.assertRaisesRegex(stages.Failed, "stays a put-down"):
            trial.load("pickup")(player.stage)


class Stow(unittest.TestCase):
    def test_the_left_hand_takes_the_piece_the_right_one_put_down_and_stows_it_from_behind_its_shoulder(self):
        player = Player()
        trial.load("stow")(player.stage)
        self.assertEqual({side: dict(did) for side, did in player.did.items()},
                         {"left": {"taken": 1, "stowed": 1}, "right": {"put_down": 1}})
        self.assertEqual((player.back, player.piece, player.in_hand), (1, None, False))

    def test_a_scene_without_a_free_piece_near_or_on_the_back_proves_nothing(self):
        player = Player()
        player.piece, player.back = [4, 5, 0.4], 0
        with self.assertRaisesRegex(stages.Broken, "no free piece"):
            trial.load("stow")(player.stage)

    def test_a_left_hand_closed_at_the_piece_that_does_not_take_it_is_the_mods_fault(self):
        player = Player()
        player.left_grabs = False
        with self.assertRaisesRegex(stages.Failed, "a closed left hand takes it"):
            trial.load("stow")(player.stage)

    def test_a_hand_opened_behind_its_shoulder_that_puts_the_piece_down_is_the_mods_fault(self):
        player = Player()
        player.opens = "puts down"
        with self.assertRaisesRegex(stages.Failed, "a hand opened behind its shoulder stows the piece"):
            trial.load("stow")(player.stage)

    def test_a_stow_that_leaves_the_piece_lying_near_or_in_the_hand_is_the_mods_fault(self):
        for way in ("strays", "clings"):
            with self.subTest(way):
                player = Player()
                player.opens = way
                with self.assertRaisesRegex(stages.Failed, "neither in the hand nor lying near it"):
                    trial.load("stow")(player.stage)


class Aim(unittest.TestCase):
    def test_bullets_that_follow_the_hand_where_it_points_pass_and_the_gun_goes_away_again(self):
        player = Player()
        trial.load("aim")(player.stage)
        self.assertEqual((player.shots, player.drawn), (3, False))

    def test_a_bullet_that_goes_where_the_camera_points_is_the_mods_fault_and_the_gun_still_goes_away(self):
        player = Player()
        player.follows = False
        with self.assertRaisesRegex(stages.Failed, "the hand turned 30 degrees left"):
            trial.load("aim")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_bullet_that_leaves_backwards_is_the_mods_fault_though_it_turns_with_the_hand(self):
        player = Player()
        player.backwards = True
        with self.assertRaisesRegex(stages.Failed, "a hand ahead fires ahead"):
            trial.load("aim")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_gun_that_sends_no_bullet_proves_nothing_and_goes_away(self):
        player = Player()
        player.jammed = True
        with self.assertRaisesRegex(stages.Unknown, "sent no bullet"):
            trial.load("aim")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_gun_that_cannot_be_put_away_breaks_the_trial_for_the_bench_to_know(self):
        player = Player()
        player.holsters = False
        with self.assertRaisesRegex(stages.Broken, "stayed out"):
            trial.load("aim")(player.stage)

    def test_a_game_that_draws_no_gun_proves_nothing(self):
        player = Player()
        player.draws = False
        with self.assertRaisesRegex(stages.Unknown, "drew no weapon"):
            trial.load("aim")(player.stage)


class Recoil(unittest.TestCase):
    def fails(self, text, kind=stages.Failed, percent=100, **knobs):
        player = Player()
        player.panel.fit["vibration_percent"] = percent
        for knob, value in knobs.items():
            setattr(player, knob, value)
        with self.assertRaisesRegex(kind, text):
            trial.load("recoil")(player.stage)
        self.assertFalse(player.drawn)

    def test_each_shot_kicks_the_right_hand_and_no_other_and_the_gun_goes_away_again(self):
        player = Player()
        trial.load("recoil")(player.stage)
        self.assertEqual((player.shots, player.drawn, player.peaks, player.applied), (3, False, [0.0, 0.9], [0, 3]))

    def test_a_kick_felt_through_the_vibration_fit_is_still_a_kick(self):
        for percent, felt in ((80, 0.72), (150, 1)):
            with self.subTest(percent):
                player = Player()
                player.panel.fit["vibration_percent"] = percent
                trial.load("recoil")(player.stage)
                self.assertAlmostEqual(player.peaks[1], felt)

    def test_a_right_hand_that_feels_no_kick_or_a_weak_one_or_only_the_first_is_the_mods_fault(self):
        for knobs in ({"kick": [0.0, 0.0]}, {"kick": [0.0, 0.5]}, {"kicking": 1}):
            with self.subTest(**knobs):
                self.fails("each shot kicks the right hand at 0.90 or more", **knobs)

    def test_a_left_hand_kicked_as_hard_is_the_mods_fault(self):
        self.fails("and never the left one as hard", kick=[0.9, 0.9])

    def test_a_game_that_shakes_its_gamepad_as_hard_as_the_kick_proves_nothing(self):
        for felt, percent in (([0.95, 0.06], 100), ([0.06, 0.95], 100), ([0.06, 0.7], 150)):
            with self.subTest(felt=felt, percent=percent):
                self.fails("the game's own vibration is as strong as the kick", stages.Unknown, percent, game_felt=felt)

    def test_a_shot_counted_while_only_aiming_is_the_mods_fault(self):
        self.fails("aiming for 3 s without a pull counts no shot", aim_fires=True)
class Stoop(unittest.TestCase):
    def test_a_tap_of_a_beside_a_free_piece_bends_the_body_while_the_view_and_the_right_hand_stay(self):
        player = Player()
        trial.load("stoop")(player.stage)
        self.assertEqual((player.back, player.piece), (2, None))
        self.assertEqual(player.stage.note.call_args.kwargs["bend"], 0.4)
        self.assertEqual(player.stage.note.call_args.kwargs["drop"], 0.0)
        self.assertIn(mock.call("path", "stop"), player.stage.ask.call_args_list)

    def test_a_view_that_sinks_with_the_bending_body_is_the_mods_fault(self):
        player = Player()
        player.sinks = True
        with self.assertRaisesRegex(stages.Failed, r"the view stays within 3 cm while the body bends 0\.40 m"):
            trial.load("stoop")(player.stage)

    def test_a_right_hand_drawn_off_its_controller_during_the_bend_is_the_mods_fault(self):
        player = Player()
        player.yanks = True
        with self.assertRaisesRegex(stages.Failed, "the right hand stays on its controller"):
            trial.load("stoop")(player.stage)

    def test_a_body_that_does_not_bend_proves_nothing(self):
        player = Player()
        player.stands = True
        with self.assertRaisesRegex(stages.Unknown, "the game's body did not bend"):
            trial.load("stoop")(player.stage)


class TwoHand(unittest.TestCase):
    def test_the_drawn_gun_needs_no_cargo_palm_to_prove_support_and_release(self):
        player = Player()
        answer = player.answer

        def no_cargo_palm(*words, **options):
            result = answer(*words, **options)
            if words == ("arms",):
                result["cargo"]["left"]["palm"] = None
            return result

        player.stage.ask.side_effect = no_cargo_palm
        trial.load("twohand")(player.stage)
        self.assertEqual(player.shots, 1)
        self.assertFalse(player.drawn)

    def test_twohand_requires_a_paired_grip_and_current_native_write(self):
        for missing in ("grip", "write"):
            with self.subTest(missing=missing):
                player = Player()
                answer = player.answer

                def unavailable(*words, **options):
                    result = answer(*words, **options)
                    if words == ("arms",):
                        if missing == "grip":
                            result["retarget"]["current"]["left_grip"] = None
                        else:
                            result["written"]["tick"] -= 200
                    return result

                player.stage.ask.side_effect = unavailable
                reason = "tracked left grip" if missing == "grip" else "fresh native readback"
                with self.assertRaisesRegex(stages.Unknown, reason):
                    trial.load("twohand")(player.stage)
                self.assertFalse(player.drawn)

    def test_release_must_return_the_written_wrist_to_its_tracked_grip(self):
        player = Player()
        answer = player.answer

        def wrist_away(*words, **options):
            result = answer(*words, **options)
            if words == ("arms",) and player.shots:
                result["retarget"]["current"]["left_grip"][0] += .5
            return result

        player.stage.ask.side_effect = wrist_away
        with self.assertRaisesRegex(stages.Failed, "opening the grip lets the gun go"):
            trial.load("twohand")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_left_grip_closed_beside_the_gun_takes_it_and_aims_and_the_right_trigger_fires(self):
        player = Player()
        trial.load("twohand")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_left_grip_that_takes_the_gun_from_anywhere_is_the_mods_fault(self):
        player = Player()
        player.grabby = True
        with self.assertRaisesRegex(stages.Failed, "a left grip closed away from the gun does nothing"):
            trial.load("twohand")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_left_hand_that_stays_apart_from_the_gun_is_the_mods_fault(self):
        player = Player()
        player.off_gun = True
        with self.assertRaisesRegex(stages.Failed, "a left grip closed beside the gun aims it"):
            trial.load("twohand")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_left_hand_on_the_gun_that_does_not_aim_is_the_mods_fault(self):
        player = Player()
        player.unaimed = True
        with self.assertRaisesRegex(stages.Failed, r"aims it \(apart, state, lt\): \(0\.05, 2"):
            trial.load("twohand")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_game_that_draws_no_gun_proves_nothing(self):
        player = Player()
        player.draws = False
        with self.assertRaisesRegex(stages.Unknown, "drew no weapon"):
            trial.load("twohand")(player.stage)


if __name__ == "__main__":
    unittest.main()
