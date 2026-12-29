"""Controls for releasing cargo at rest, using synthetic native observations."""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from cargo_flight import phase_evidence, release
from fake_cargo_flight import CargoFlightPlayer
import stage as stages
import trial


class StationaryCargoPlayer(CargoFlightPlayer):
    def answer(self, *words, patience=20):
        report = super().answer(*words, patience=patience)
        if words[:3] != ("arms", "cargo", "trace") or "samples" not in report or "velocity" in report:
            return report
        # A tall drop stays vertical until contact, then the tilted case tumbles away.
        height = self.hands[1][1]
        tall = height > .35
        for row in report["samples"]:
            t = max(0., (row["tick"] - 101) / 1000)
            drift = min(.27 if tall else .04, max(0., t - (.375 if tall else .12)))
            row["position"] = [0, drift, max(0., height - 5 * t * t)]
        zero = {"linear": [0, 0, 0], "gate": 0, "body": True, "body_rejects_velocity": False}
        report["native_physics"] = {"installed": True, "samples": [
            {"tick": tick, "before": zero.copy(), "after": zero.copy()} for tick in (94, 125, 156, 188)]}
        return report


class StationaryCargo(unittest.TestCase):
    def test_wrist_comparison_does_not_need_a_box_from_a_previous_drop(self):
        p = CargoFlightPlayer()
        p.back = 3
        trial.load("heave_turn")(p.stage)
        self.assertEqual((p.back, p.did["right"]["thrown"]), (0, 3))
        self.assertIsNone(p.piece_trace)
        evidence = {k: v for c in p.stage.note.call_args_list for k, v in c.kwargs.items()}
        self.assertLess(evidence["left"]["wrist_spin"][2] * evidence["right"]["wrist_spin"][2], 0)

    def test_matched_throws_keep_their_cadence_when_one_simulator_reply_is_late(self):
        player = CargoFlightPlayer()
        player.back = 3
        simulate = player.stage.sim.side_effect
        player.stage.clock = lambda: player.time  # only explicit delays advance this controlled clock
        ticks = []

        def timed(*lines):
            if lines[0].startswith("hand r grip pose 0.27 ") and len(lines) == 2:
                ticks.append(player.time)
                player.wait(.035 if len(ticks) == 2 else .020)
            return simulate(*lines)

        player.stage.sim.side_effect = timed
        trial.load("heave_turn")(player.stage)
        self.assertEqual(len(ticks), 18)
        for index in (0, 6, 12):
            self.assertAlmostEqual(ticks[index+5] - ticks[index], .1375, places=5)

    def test_stationary_control_lowers_and_waits_before_opening(self):
        player = StationaryCargoPlayer()
        result = release(player.stage, throwing=False)
        self.assertEqual(player.put_down, 1)
        self.assertEqual(player.did["right"]["thrown"], 0)
        self.assertAlmostEqual(result["settled_at"][1], .04)
        notes = [call.kwargs for call in player.stage.note.call_args_list]
        preparation = next(note["still_preparation"] for note in notes if "still_preparation" in note)
        self.assertEqual(preparation[-1]["hand_y"], preparation[-2]["hand_y"])
        self.assertLessEqual(preparation[-1]["position"][2], .30)

    def test_limited_standing_reach_uses_a_bend_and_returns_to_standing(self):
        player = StationaryCargoPlayer()
        bent = False

        def follow_pose(*args, **kwargs):
            nonlocal bent
            bent = kwargs.get("y", 1.7) <= 1.05

        def reach(*words):
            data = player.answer(*words)
            if words == ("arms",):
                hand = data["cargo"]["right"]
                if hand.get("held_id") and not bent:
                    hand["held_at"]["z"] = max(.36, hand["held_at"]["z"])
            return data

        player.stage.head.side_effect = follow_pose
        player.stage.ask.side_effect = reach
        release(player.stage, throwing=False)
        self.assertTrue(player.stage.head.called)
        self.assertFalse(bent)
        self.assertEqual(player.put_down, 1)

    def test_even_a_low_release_with_excess_drift_stops_before_the_next_piece(self):
        player = StationaryCargoPlayer()
        player.back = 4

        def sliding(*words):
            report = player.answer(*words)
            if words[:3] == ("arms", "cargo", "trace") and "samples" in report:
                for row in report["samples"]:
                    row["position"][1] *= 7
            return report

        player.stage.ask.side_effect = sliding
        with self.assertRaisesRegex(stages.Failed, "stationary release"):
            trial.load("heave_spin")(player.stage)
        self.assertEqual(player.put_down, 1)
        self.assertEqual(player.back, 3)
        self.assertEqual(player.did["right"]["thrown"], 0)

    def test_stale_held_position_stops_the_comparison_before_tracking_or_throwing(self):
        player = StationaryCargoPlayer()
        player.back = 4

        def stale(*words):
            report = player.answer(*words)
            if words == ("arms",) and report["cargo"]["right"]["held_id"]:
                report["cargo"]["right"]["held_tick"] = 123
            return report

        player.stage.ask.side_effect = stale
        with self.assertRaisesRegex(stages.Unknown, "fresh position"):
            trial.load("heave_spin")(player.stage)
        self.assertEqual(player.did["right"]["thrown"], 0)
        self.assertEqual(player.back, 3)
        self.assertFalse(any(call.args[:3] == ("arms", "cargo", "track")
                             for call in player.stage.ask.call_args_list))
        self.assertNotIn(mock.call("grip r 0"), player.stage.sim.call_args_list)

    def test_stationary_replay_preserves_drift_after_initial_vertical_drop(self):
        player = StationaryCargoPlayer()
        player.piece_trace = "42", 0
        trace = player.answer("arms", "cargo", "trace", "42", "0")
        proof = phase_evidence(trace)
        self.assertEqual(proof["physics"]["status"], "stationary_linear_queue_zero")
        self.assertEqual(proof["rest"]["status"], "observed")
        self.assertAlmostEqual(proof["stationary"]["max_horizontal"], .27)
        self.assertGreater(proof["stationary"]["first_horizontal_ms"], 375)
        self.assertGreater(proof["stationary"]["drop_before_horizontal"], .7)
        self.assertEqual(proof["flight"]["status"], "unknown")

    def test_missing_or_nonzero_native_vector_cannot_prove_zero_queue(self):
        player = StationaryCargoPlayer()
        player.piece_trace = "42", 0
        for bad in (None, [.1, 0, 0]):
            with self.subTest(bad=bad):
                trace = player.answer("arms", "cargo", "trace", "42", "0")
                trace["native_physics"]["samples"][1]["before"]["linear"] = bad
                self.assertEqual(phase_evidence(trace)["physics"]["status"], "unknown")


if __name__ == "__main__":
    unittest.main()
