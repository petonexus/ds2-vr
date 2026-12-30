"""Review the last submitted cargo readings. All input here is synthetic."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import vrdev


def sample(tick, kg, state, low=80, high=100, lag=25):
    return dict(wrist_monitor=dict(last_details=dict(
        submitted_tick_ms=tick+lag, cargo_read_tick_ms=tick, weight_kg=kg, warning_at_kg=low,
        capacity_kg=high, weight_state=state, goal="private description")))


class WristReview(unittest.TestCase):
    run_id = "20261218-100100"

    def setUp(self):
        self.lab = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.folder = self.lab / "evidence/game" / self.run_id
        self.folder.mkdir(parents=True)
        self.enterContext(patch.object(machine, "local_settings", return_value={"lab_dir": str(self.lab)}))

    def report(self, rows, samples=False):
        path = self.folder / "headset.jsonl"
        with path.open("w", encoding="utf-8") as stream:
            for index, row in enumerate(rows):
                stream.write((row if isinstance(row, str) else json.dumps(dict(at=55+index, **row)))+"\n")
        before = path.read_bytes()
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = vrdev.main(["bench", "wrist", self.run_id] + (["--samples"] if samples else []))
        self.assertEqual(code, 0, err.getvalue())
        self.assertEqual(before, path.read_bytes())
        self.assertNotIn("private description", out.getvalue())
        return json.loads(out.getvalue())

    def test_crossings_follow_the_submitted_limits_before_display_rounding(self):
        rows = [sample(100, 79.9999, 0), sample(200, 80, 1), sample(300, 100, 2),
                sample(400, 85, 1), sample(500, 70, 0)]
        result = self.report(rows, samples=True)
        self.assertEqual(result["states"], dict(normal=2, warning=2, over=1))
        self.assertEqual(result["lighter_returns"], 1)
        self.assertEqual([(s["before"], s["after"]) for s in result["changes"]],
                         [("normal", "warning"), ("warning", "over"), ("over", "warning"), ("warning", "normal")])
        self.assertEqual([s["t"] for s in result["samples"]], [0, 1, 2, 3, 4])
        self.assertEqual(result["samples"][0]["weight_kg"], 79.9999)
        self.assertEqual(result["changes"][-1]["weight_delta_kg"], -15)

    def test_threshold_change_alone_does_not_count_as_a_lighter_load(self):
        result = self.report([sample(100, 90, 1), sample(200, 90, 0, low=95)])
        self.assertEqual(result["lighter_returns"], 0)
        self.assertEqual(result["changes"][0]["after"], "normal")
        self.assertNotIn("samples", result)

    def test_sentinel_and_capacity_take_precedence(self):
        result = self.report([sample(100, 99.9, 0, low=-1), sample(200, 100, 2, low=-1),
                              sample(300, 91, 0, low=105), sample(400, 100, 2, low=100)])
        self.assertEqual(result["states"], dict(normal=2, warning=0, over=2))
        self.assertFalse(result["mismatches"])

    def test_a_cached_entry_and_another_submission_of_it_are_one_reading(self):
        seen = sample(100, 81, 1)
        result = self.report([{}, seen, seen, sample(100, 81, 1, lag=52), sample(200, 70, 0)])
        self.assertEqual(result["repeated"], 2)
        self.assertEqual(result["states"]["warning"], 1)
        self.assertEqual(result["lighter_returns"], 1)
        self.assertEqual(result["changes"][0]["t"], 4)

    def test_missing_threshold_is_not_an_estimated_state(self):
        old = sample(100, 110, 2)
        d = old["wrist_monitor"]["last_details"]
        del d["warning_at_kg"], d["weight_state"]
        result = self.report([old, sample(200, 72, None, low=None)], samples=True)
        self.assertEqual(result["unclassified"], 2)
        self.assertEqual(result["samples"][0]["weight_kg"], 110)
        self.assertFalse(result["available"])
        self.assertFalse(result["mismatches"])
        self.assertEqual(sum(result["states"].values()), 0)

    def test_disagreement_is_visible_and_breaks_the_comparison(self):
        result = self.report([sample(100, 110, 2), sample(200, 80, 0), sample(300, 60, 0)])
        self.assertEqual(len(result["mismatches"]), 1)
        issue = result["mismatches"][0]
        self.assertEqual((issue["t"], issue["expected"], issue["reported"]), (1, "warning", "normal"))
        self.assertFalse(result["changes"])
        self.assertEqual(result["lighter_returns"], 0)

    def test_bad_input_does_not_bridge_a_gap(self):
        for middle in ("{", {}, dict(wrist_monitor=None), dict(wrist_monitor=dict(last_details=None)),
                       sample(200, 80, 1, lag=-1), sample(200, 80, 1, lag=1001),
                       sample(10, 80, 1), sample(200, 80, None, low=None), sample(200, 81, True),
                       sample(200, -1, 0), sample(200, 30, 0, high=0), sample(200, True, 0),
                       sample(200, float("nan"), 0), sample(200, 80, 5)):
            with self.subTest(middle=middle):
                result = self.report([sample(100, 85, 1), middle, sample(300, 50, 0)])
                self.assertFalse(result["changes"])
                self.assertEqual(result["lighter_returns"], 0)

    def test_different_values_for_the_same_cargo_read_do_not_create_a_recovery(self):
        result = self.report([sample(100, 81, 1), sample(100, 60, 0, lag=26), sample(200, 60, 0)])
        self.assertEqual(result["invalid"], 1)
        self.assertFalse(result["changes"])

    def test_unrepresentable_telemetry_time_breaks_the_comparison(self):
        huge = json.dumps(dict(at=10**399, **sample(200, 60, 0)))
        result = self.report([sample(100, 90, 1), huge, sample(300, 60, 0)])
        self.assertEqual(result["invalid"], 1)
        self.assertFalse(result["changes"])
        overflow = [json.dumps(dict(at=t, **sample(100 * i, 60, 0))) for i, t in enumerate((-1e308, 1e308), 1)]
        result = self.report(overflow, samples=True)
        self.assertEqual(result["invalid"], 1)
        self.assertEqual(len(result["samples"]), 1)

    def test_empty_run(self):
        result = self.report([])
        self.assertFalse(result["available"])
        self.assertEqual(result["changes"], [])

    def test_freshness_checks_the_read_and_submission_clocks(self):
        result = self.report([sample(10, 90, 1, lag=1000), sample(110, 70, 0, lag=0),
                              sample(1100, 70, 0, lag=1001), sample(2200, 60, 0, lag=0)])
        self.assertEqual(result["invalid"], 2)
        self.assertEqual(result["states"], dict(normal=1, warning=1, over=0))
        self.assertEqual(result["lighter_returns"], 0)

    def test_repeated_read_after_a_gap_cannot_reconnect_old_and_new_states(self):
        before = sample(100, 80, 1)
        result = self.report([before, {}, before, sample(200, 0, 0)])
        self.assertEqual(result["repeated"], 1)
        self.assertEqual(result["states"]["normal"], 1)
        self.assertFalse(result["changes"])

    def test_invalid_ticks_and_unrecognized_objects_stay_out_of_samples(self):
        result = self.report([sample(0, 10, 0), sample(True, 10, 0), sample(1.2, 10, 0),
                              dict(wrist_monitor=dict(last_details=[42])), sample(200, 10, 0, low="disabled"),
                              sample(200, 10**399, 2), sample(2**64, 80, 1)], samples=True)
        self.assertEqual(result["invalid"], 7)
        self.assertFalse(result["samples"])
        self.assertFalse(result["available"])

    def test_the_game_can_confirm_weight_without_the_profile_allowance(self):
        rows = [sample(100, 90, 1), sample(200, 72, None, low=None, high=None),
                sample(300, None, None), sample(400, 60, 0)]
        result = self.report(rows, samples=True)
        self.assertEqual(result["invalid"], 0)
        self.assertEqual(result["unclassified"], 2)
        self.assertEqual(result["samples"][1]["weight_kg"], 72)
        self.assertIsNone(result["samples"][1]["capacity_kg"])
        self.assertIsNone(result["samples"][2]["weight_kg"])
        self.assertFalse(result["changes"])

    def test_the_next_cargo_read_cannot_predate_the_previous_submission(self):
        before = sample(100, 90, 1, lag=500)
        conflict = self.report([before, sample(400, 60, 0, lag=250)])
        self.assertEqual(conflict["invalid"], 1)
        self.assertEqual(conflict["lighter_returns"], 0)
        self.assertEqual(self.report([before, sample(600, 60, 0)])["lighter_returns"], 1)

    def test_a_restarted_trace_cannot_clear_the_previous_warning(self):
        for old, new, field in [(8000, 7000, "clock"), (3, 1, "count")]:
            first, second = sample(100, 90, 1), sample(200, 60, 0)
            if field == "clock":
                first["sample_tick_ms"], second["sample_tick_ms"] = old, new
            else:
                first["wrist_monitor"]["submitted"] = old
                second["wrist_monitor"]["submitted"] = new
            result = self.report([first, second])
            self.assertFalse(result["changes"])
            self.assertEqual(result["states"], dict(normal=1, warning=1, over=0))
            self.assertEqual(result["resets"], 1)

    def test_requires_a_run_id(self):
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(vrdev.main(["bench", "wrist", "../elsewhere"]), 1)
