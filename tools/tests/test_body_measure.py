"""Adversarial checks on the physical pickup and model readback trials."""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import body_measure
import trial
from fake_player import Player


class Floor(unittest.TestCase):
    def test_take_waits_for_the_native_holding_update_but_never_ignores_a_different_item(self):
        for early_id in (None, "3319"):
            with self.subTest(early_id=early_id):
                p = Player()
                ask = p.answer
                delayed = set()

                def published(*words, **kwargs):
                    reply = ask(*words, **kwargs)
                    if words == ("arms",) and p.in_hand and p.taken and p.taken not in delayed:
                        hand = reply["cargo"]["right"]
                        if hand["taken"] and reply["held"]["cargo_right"]:
                            delayed.add(p.taken)
                            hand["held_id"] = early_id
                    return reply

                p.stage.ask.side_effect = published
                if early_id:
                    with self.assertRaisesRegex(stages.Failed, "same piece"):
                        trial.load("floorpick")(p.stage)
                else:
                    trial.load("floorpick")(p.stage)
                    self.assertEqual(len(delayed), 3)

    def test_no_native_empty_sentinel_or_reformatted_id_can_prove_ownership(self):
        self.assertTrue(body_measure.identity("9007199254740993"))
        for invalid in ("18446744073709551615", "18446744073709551616", "0002", "", "❶", None):
            with self.subTest(identity=invalid):
                self.assertFalse(body_measure.identity(invalid))

    def test_the_second_pickup_really_begins_on_the_floor(self):
        p = Player()
        trial.load("floorpick")(p.stage)
        rows = next(c.kwargs["lift"] for c in p.stage.note.call_args_list if "lift" in c.kwargs)
        for pace in ("slow", "fast"):
            lift = [r for r in rows if r["pace"] == pace]
            with self.subTest(pace=pace):
                self.assertLess(lift[0]["origin"][2], .75)
                self.assertGreater(lift[-1]["origin"][2] - lift[0]["origin"][2], .4)
                self.assertLess(max(abs(a["wrist"][2] - b["wrist"][2]) for a,b in zip(lift,lift[1:])), .35)
        self.assertNotIn(mock.call("path"), p.stage.ask.call_args_list)

    def test_wrist_and_box_jumping_together_or_a_replayed_head_do_not_pass(self):
        for fault, verdict, why in [("jump", stages.Failed, "commanded"), ("repeat", stages.Unknown, "camera")]:
            with self.subTest(fault=fault):
                p = Player()
                ask = p.answer

                def tamper(*words, **kwargs):
                    result = ask(*words, **kwargs)
                    if p.in_hand and p.taken >= 2:
                        if words[:2] == ("path", "marks") and fault == "repeat":
                            result["marks"][0][1] = 42
                        if words == ("arms",) and fault == "jump" and .85 < p.head_y < 1.45:
                            h = result["cargo"]["right"]
                            for key in ("held_at", "palm"):
                                h[key]["z"] += .5
                            pos = result["written"]["joints"]["right_wrist"]["model"]
                            pos[2] += .5
                            result["retarget"]["current"]["right"]["wrist"] = pos
                    return result

                p.stage.ask.side_effect = tamper
                with self.assertRaisesRegex(verdict, why):
                    trial.load("floorpick")(p.stage)

    def test_pauses_and_repeats_the_same_physical_lift_at_two_speeds(self):
        player = Player()
        trial.load("floorpick")(player.stage)
        rows = next(c.kwargs["lift"] for c in player.stage.note.call_args_list if "lift" in c.kwargs)
        self.assertEqual({r["pace"] for r in rows}, {"slow", "fast"})
        for pace in ("slow", "fast"):
            lift = [r for r in rows if r["pace"] == pace]
            self.assertGreaterEqual(lift[1]["tick"] - lift[0]["tick"], 300)
            self.assertEqual(lift[0]["step"], lift[1]["step"])
            self.assertTrue(all(r["readback"] and r["piece_gap"] <= .15 for r in lift))
        self.assertEqual(player.taken, 3)
        self.assertFalse(player.in_hand)

    def test_a_plausible_identity_does_not_prove_continuity(self):
        for fault, verdict, reason in [
            ("stalled", stages.Failed, "piece follows"), ("instant", stages.Failed, "exactly one"),
            ("changed_owner", stages.Failed, "on foot"), ("write", stages.Failed, "written wrist"),
            ("lost_write", stages.Unknown, "readback"), ("lost_id", stages.Unknown, "identity"),
            ("malformed", stages.Unknown, "identity"), ("no_place", stages.Unknown, "held position"),
        ]:
            with self.subTest(fault=fault):
                player = Player()
                original = player.arms

                def tamper():
                    a = original()
                    if player.taken >= 2 and player.in_hand and .7 < player.head_y < 1.6:
                        h = a["cargo"]["right"]
                        if fault == "stalled":
                            h["held_at"]["x"] += .5
                        if fault == "instant":
                            h["taken"] += 1
                        if fault == "changed_owner":
                            a["held"]["action"] = 14
                        if fault == "write":
                            a["written"]["joints"]["right_wrist"]["model"] = [.9, .9, 1.9]
                        if fault == "lost_write":
                            a["readback_current"] = False
                        if fault == "lost_id":
                            h["held_id"] = None
                        if fault == "malformed":
                            h["held_id"] = int(h["held_id"])
                        if fault == "no_place":
                            h["held_at"] = None
                    return a

                player.arms = tamper
                with self.assertRaisesRegex(verdict, reason):
                    trial.load("floorpick")(player.stage)
                self.assertIn(mock.call("path", "stop"), player.stage.ask.call_args_list)
                self.assertEqual(player.stage.sim.call_args_list[-1], mock.call("input clear"))

    def test_only_a_fresh_eye_at_the_recorded_root_can_measure_the_lift(self):
        for fault, verdict, reason in [
            ("missing", stages.Unknown, "camera"), ("skew", stages.Unknown, "camera"),
            ("jump", stages.Failed, "height"), ("residual", stages.Failed, "standing"),
            ("recede", stages.Failed, "recede"), ("empty", stages.Unknown, "camera"),
        ]:
            with self.subTest(fault=fault):
                player = Player()
                ask = player.answer

                def tamper(*words, **kwargs):
                    result = ask(*words, **kwargs)
                    if words[:2] == ("path", "marks") and player.taken >= 2 and player.in_hand:
                        for mark in result["marks"]:
                            if fault == "missing":
                                mark[1:] = [0]
                            if fault == "skew":
                                mark[0] -= 500
                            if fault == "jump" and .8 < player.head_y < 1.5:
                                mark[4] += .42
                            if player.head_y > 1.65:
                                if fault == "residual":
                                    mark[4] -= .04
                                if fault == "recede":
                                    mark[3] -= .05
                        if fault == "empty":
                            result["frames"] = []
                    return result

                player.stage.ask.side_effect = tamper
                with self.assertRaisesRegex(verdict, reason):
                    trial.load("floorpick")(player.stage)


class Riding(unittest.TestCase):
    def measure(self, views=False, gpu=False):
        player, calls = Player(), []
        player.driving = player.riding_board = True
        player.stage.context["scene"] = "open-ground"

        def record(*words):
            if words[:2] == ("time", "card"):
                self.assertFalse(player.pressed.get(("trigger", "r")))
                data = dict(run=17, issued=2, valid=2, pending=0, invalid=0, missed=0,
                            slowest=[dict(draw_qpc=8050), dict(draw_qpc=18000)])
                return dict(ok=True, run=17, capturing=words[-1] == "start", game=data, eyes=data.copy())
            reply = player.answer(*words)
            if words == ("vr", "status"):
                calls.append(words)
                n = len(calls)
                rows = [[33333, 19000, 22000, 66000] for _ in range(min(8, n))]
                if n == 50:
                    rows[-1][0] = 176000
                if 50 < n < 58:
                    rows[49 - n][0] = 176000
                reply.update(pairs=n, frames=3 * n, one_eye_single=n, frames_repeated=n, pair_limit_hz=30,
                             display_period_ns=11111111, picture_form="balanced", eye_percent=80,
                             pair_load=dict(pairs=n, last_pair=n, last_pairs=rows, draw_qpc=list(range(8001 + n - len(rows), 8001 + n))),
                             game_memory=dict(used_mb=11500, budget_mb=12000, demoted_mb=78 if n == 50 else 0))
            return reply

        player.stage.ask.side_effect = record
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_BOARD_VIEWS": "1" if views else "0", "DS2VR_TRIAL_CARD": "1" if gpu else "0"}):
            trial.load("boardrun")(player.stage)
        notes = {key: v for call in player.stage.note.call_args_list for key, v in call.kwargs.items()}
        return player, notes, len(calls)

    def test_speed_and_pair_times_at_each_throttle_share_the_existing_camera_polls(self):
        p, notes, calls = self.measure()
        self.assertEqual(calls, 122)
        sections = notes["board_sections"]
        self.assertEqual([s["pressure"] for s in sections], [.52, 1, .75, 0])
        self.assertEqual([s["arrivals"]["first_shown_ms"]["max"] for s in sections], [33.3, 176, 33.3, 33.3])
        self.assertEqual(sections[1]["counts"]["pairs"], 30)
        self.assertGreater(sections[1]["speed_m_s"], sections[0]["speed_m_s"])
        self.assertEqual(sections[3]["speed_m_s"], 0)
        self.assertEqual(notes["board_run"][49]["demoted_mb"], 78)
        self.assertFalse(p.pressed.get(("trigger", "r")))
        self.assertNotIn("board_gpu", notes)

    def test_card_window_labels_only_the_section_that_includes_the_original_camera(self):
        player, notes, calls = self.measure(gpu=True)
        self.assertEqual(calls, 123)
        self.assertFalse(player.pressed.get(("trigger", "r")))
        self.assertEqual(notes["board_gpu"]["interruptions"], [])
        for group in ("game", "eyes"):
            linked, unknown = notes["board_gpu"]["gpu"][group]["slowest"]
            self.assertEqual([linked["source_pair"], linked["pressure"]], [50, 1.0])
            self.assertEqual(linked["source_spacing_us"], 176000)
            self.assertIsNone(unknown["pressure"])

    def test_the_optional_road_and_ground_comparisons_happen_parked_at_both_ends(self):
        player, notes, _ = self.measure(views=True)
        self.assertEqual([c.kwargs.get("pitch", 0) for c in player.stage.head.call_args_list], [0, -25, 0] * 2)
        self.assertEqual([v["part"] for v in notes["board_views"]], ["start-level", "start-down", "start-back",
                                                                   "end-level", "end-down", "end-back"])
        self.assertTrue(all(v["drift_m"] == 0 for v in notes["board_views"]))
        self.assertEqual(len(notes["board_sections"]), 4)
        self.assertTrue(player.driving)
        self.assertFalse(player.pressed.get(("trigger", "r")))

    def test_a_late_single_flat_frame_during_a_longer_ride_counts(self):
        p = Player()
        p.driving = p.riding_board = True
        p.stage.context["scene"] = "open-ground"
        ask = p.answer
        samples = 0

        def late_frame(*words):
            nonlocal samples
            data = ask(*words)
            if words == ("vr", "status") and p.pressed.get(("trigger", "r")):
                samples += 1
                if samples >= 63:
                    data["flat_or_fading"] += 1
            return data

        p.stage.ask.side_effect = late_frame
        with self.assertRaisesRegex(stages.Failed, "flat or fading"):
            trial.load("boardrun")(p.stage)
        self.assertFalse(p.pressed.get(("trigger", "r")))
        self.assertEqual(samples, 63)

    def test_moving_on_the_board_is_measured_independently_of_exiting(self):
        for fault, verdict in (("ok", None), ("blink", stages.Failed), ("guess", stages.Failed),
                               ("menu", stages.Failed), ("reset", stages.Unknown), ("stalled", stages.Unknown),
                               ("other_ride", stages.Failed), ("projection_error", stages.Failed)):
            with self.subTest(fault=fault):
                player = Player()
                player.driving = player.riding_board = True
                player.stage.context["scene"] = "open-ground"
                ask = player.answer
                player.stuck = fault == "stalled"

                def tamper(*words):
                    result = ask(*words)
                    if player.pressed.get(("trigger", "r")):
                        if words == ("menu",) and fault == "menu":
                            result["pages"] = [5]
                        if words == ("vr", "status"):
                            field = {"blink": "flat_or_fading", "guess": "heads_guessed",
                                     "other_ride": "board_visit", "projection_error": "invalid_projection"}
                            if fault in field:
                                result[field[fault]] += 1
                            if fault == "reset":
                                result["stereo_unique"] = 0
                    return result

                player.stage.ask.side_effect = tamper
                if verdict:
                    with self.assertRaises(verdict):
                        trial.load("boardrun")(player.stage)
                else:
                    trial.load("boardrun")(player.stage)
                    self.assertTrue(player.driving)
                    self.assertGreater(player.where[1], .25)
                self.assertFalse(player.pressed.get(("trigger", "r")))
                self.assertIn(mock.call("path", "stop"), player.stage.ask.call_args_list)


class Marks(unittest.TestCase):
    def test_only_synchronous_skeletons_are_compared_on_foot_and_on_the_board(self):
        for board in (False, True):
            p = Player()
            p.driving = p.riding_board = board
            trial.load("bodymarks")(p.stage)
            marks = next(c.kwargs["body_trace"] for c in p.stage.note.call_args_list if "body_trace" in c.kwargs)
            self.assertLessEqual({"front", "down_15", "parked_55", "parked_72", "bend", "raised", "return"}, set(marks))
            for row in marks.values():
                self.assertLessEqual(abs(row["path_delta_ms"]), 50)
                self.assertEqual(row["held"]["board"], board)
                self.assertGreater(row["distances"]["right"]["upper"], 0)

    def test_a_stale_write_or_deformed_limb_cannot_pass_as_the_solved_pose(self):
        for error, verdict in (("write", stages.Unknown), ("elbow", stages.Failed), ("mode", stages.Failed),
                               ("tracking", stages.Unknown), ("flat", stages.Failed)):
            with self.subTest(fault=error):
                p = Player()
                ask = p.answer

                def tamper(*words):
                    result = ask(*words)
                    if words == ("arms",) and p.turned[1] < -50:
                        if error == "write":
                            result["written"]["tick"] -= 2
                        if error == "elbow":
                            result["written"]["joints"]["left_elbow"]["model"] = [1, 2, 3]
                        if error == "mode":
                            result["held"]["action"] = 14
                        if error == "tracking":
                            result["retarget"]["current"]["input_tick"] -= 500
                    if words == ("vr", "status") and error == "flat":
                        result.update(state="screen", first_person=False)
                    return result

                p.stage.ask.side_effect = tamper
                with self.assertRaises(verdict):
                    trial.load("bodymarks")(p.stage)
                self.assertIn(mock.call("path", "stop"), p.stage.ask.call_args_list)

    def test_reference_height_cannot_be_taken_from_a_different_camera_frame(self):
        p = Player()
        p.neutral = 1.6
        ask = p.answer

        def late_view(*words):
            result = ask(*words)
            if words == ("view",):
                result["last"]["record"]["position"][2] += .4
            return result

        p.stage.ask.side_effect = late_view
        self.assertAlmostEqual(p.stage.neutral_height(), 1.6)
