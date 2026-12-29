"""Counter gates for a minute of 45 real stereo pairs per second on a 90 Hz simulator."""
import json
import math
import sys
import unittest
import hashlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from pair_rate import assess
from fake_player import HalfRatePlayer
import stage as stages
import trial


class PairRate(unittest.TestCase):
    def setUp(self):
        self.times = list(range(61))
        self.frames = [[i + 1, 1000 * i / 45] for i in range(2700)]
        self.states = [dict(pairs=45*i, frames=90*i, frames_repeated=45*i, heads_named=45*i,
                            heads_guessed=0, skipped=0, gpu_retries=0, pair_limit_hz=45, state="eyes",
                            frame_generation=False, ofxr_clock=False, first_person=True, panel=False,
                            eye_width=1536, eye_height=1728, sim_yaw=(60*i+180) % 360 - 180) for i in self.times]

    def result(self):
        return assess(self.times, self.states, self.frames)

    def complete(self):
        for i, state in enumerate(self.states):
            state.update(separation_mm=63, display_period_ns=11111111, render_scale_percent=60, sharpness_percent=65,
                         stereo_unique=i*45, stereo_reused=i*45, invalid_projection=0, flat_or_fading=0,
                         xr_empty=0, xr_failures=0, pair_intervals=i*45, interval_errors=0, present_gaps=0,
                         projection_gaps=0, simulator=dict(waitFrames=90*i+1, beginFrames=90*i, endFrames=90*i,
                                                         framesDiscarded=0, layeredFrames=90*i))
        return self.states

    def delivery(self):
        from pair_rate import delivery
        row, issues = self.result()
        return delivery(self.times, self.states, dict(row, issues=issues))

    def test_project_and_no_reuse_verdicts_are_distinct(self):
        self.complete()
        self.assertEqual(self.result()[1], [])
        self.assertEqual(self.delivery()["issues"], ["repeated"])
        self.assertEqual(self.delivery()["stereo_unique"], 2700)
        for i, state in enumerate(self.states):
            state.update(frames=45*i, frames_repeated=0, stereo_reused=0)
            state["simulator"].update(waitFrames=45*i+1, beginFrames=45*i, endFrames=45*i, layeredFrames=45*i)
        self.assertEqual(self.delivery()["issues"], [])
        self.states[-1]["stereo_reused"] = 1
        self.assertIn("repeated", self.delivery()["issues"])

    def test_id_shortfall_and_missing_telemetry_are_not_clean(self):
        self.assertIn("missing IDs", self.delivery()["issues"])
        self.complete()
        self.states[20]["stereo_unique"] -= 2
        self.assertEqual(self.delivery()["short_id_windows"], 1)
        self.assertIn("ID window", self.delivery()["issues"])
        self.states[20].pop("present_gaps")
        self.assertIn("missing intervals", self.delivery()["issues"])
        self.states[20]["simulator"].pop("beginFrames")
        self.assertIn("missing runtime", self.delivery()["issues"])

    def test_short_transitions_and_runtime_resets(self):
        for key in ("invalid_projection", "flat_or_fading", "xr_empty", "xr_failures", "present_gaps",
                    "projection_gaps", "interval_errors"):
            with self.subTest(key=key):
                self.complete()[-1][key] += 1
                self.assertIn(key, self.delivery()["issues"])
        self.complete()[20]["simulator"]["endFrames"] = 0
        self.assertIn("runtime reset", self.delivery()["issues"])
        self.complete()[-1]["simulator"]["framesDiscarded"] = 1
        self.assertIn("runtime", self.delivery()["issues"])
        self.complete()[32]["separation_mm"] = 0
        self.assertIn("profile", self.delivery()["issues"])
        self.complete()[33]["sharpness_percent"] = 60
        self.assertIn("profile", self.delivery()["issues"])
        self.complete()[-1]["pair_intervals"] -= 4
        self.assertIn("interval count", self.delivery()["issues"])

    @staticmethod
    def live_settings():
        viewport = [0, 0, 1840, 1040]
        return dict(dlss=True, output=dict(count=2, requested=.598090291, sizes=[3072, 1728, 3072, 1728],
                                           first=viewport, second=[0, 0, 920, 1040]), viewport=viewport,
                    renderer=dict(aa=8, dynamic=False, scale=.598090291))

    def test_strict_run_checks_the_actual_renderer_at_both_ends(self):
        from pair_rate import integrity
        self.complete()
        row, issues = self.result()
        row.update(issues=issues)
        good = self.live_settings()

        def verdict(a, b):
            return integrity(self.times, self.states, [row], [], [], a, b)["issues"]

        self.assertEqual(verdict(good, good), ["duration"])
        self.assertNotIn("duration", integrity(self.times, self.states, [row], [], [], good, good,
                                                 expected_minutes=1)["issues"])
        for bad in (dict(good, viewport=[0, 0, 1984, 1120]),
                    dict(good, output=dict(good["output"], sizes=[3200, 1800]*2)),
                    dict(good, output=dict(good["output"], count=1)),
                    dict(good, output=dict(good["output"], second=[0, 0, 992, 1120])),
                    dict(good, renderer=dict(good["renderer"], scale=.65)),
                    dict(good, renderer=dict(good["renderer"], scale=math.nan)),
                    dict(good, renderer=dict(good["renderer"], dynamic=True)),
                    dict(good, renderer=dict(good["renderer"], aa=0)),
                    dict(dlss=True), True):
            with self.subTest(endpoint=bad):
                self.assertIn("renderer", verdict(good, bad))
                self.assertIn("renderer", verdict(bad, good))

    def test_no_stereo_rate_on_a_flash_between_status_reads(self):
        self.complete()[28]["flat_or_fading"] += 1
        for sample in self.states[29:]:
            sample["flat_or_fading"] += 1
        row, issues = self.result()
        self.assertIn("mode", issues)
        self.assertIsNone(row["fresh_hz"])
        self.assertIsNone(row["fresh"])
        self.assertIn("flat_or_fading", self.delivery()["issues"])

    def test_two_pairs_are_the_whole_run_allowance(self):
        from pair_rate import integrity, assess_minutes
        self.complete()
        times = list(range(181))
        states = []
        for i in times:
            n = 45*i
            states.append(dict(self.states[i % 60], pairs=n, heads_named=n, frames=n, frames_repeated=0,
                               stereo_unique=n, stereo_reused=0, pair_intervals=n,
                               simulator=dict(waitFrames=n+1, beginFrames=n, endFrames=n,
                                              layeredFrames=n, framesDiscarded=0)))
        frames = [[i+1, 1000*i/45] for i in range(8100)]
        rows, bounds = assess_minutes(times, states, frames, [0, 2700, 5400, 8100])

        def checked(end=self.live_settings()):
            return integrity(times, states, rows, bounds, [], self.live_settings(), end)

        self.assertTrue(checked()["accepted"])
        self.assertIn("DLSS unavailable", checked(None)["issues"])
        bounds[1]["gap_ms"] = 33.331
        self.assertIn("boundary", checked()["issues"])
        bounds[1]["gap_ms"] = 22.22
        for i, s in enumerate(states):
            s["stereo_unique"] -= i // 60
        result = checked()
        self.assertIn("ID count", result["issues"])
        self.assertTrue(all(not m["issues"] for m in result["minutes"]))

    def test_exact_camera_limit_and_strict_three_minute_total(self):
        from pair_rate import integrity
        self.complete()
        row, issues = self.result()
        row.update(issues=issues, max_gap_ms=33.331)
        verdict = integrity(self.times, self.states, [row], [], [], self.live_settings(), self.live_settings())
        self.assertIn("camera gap", verdict["minutes"][0]["issues"])
        self.assertIn("duration", verdict["issues"])
        self.assertFalse(verdict["accepted"])
        self.assertIn("DLSS", integrity(self.times, self.states, [row], [], [], self.live_settings(), dict(dlss=False))["issues"])

    def test_boundary_and_repeat_accounting(self):
        self.states[-1]["pairs"] += 1
        row, errors = self.result()
        self.assertEqual(errors, [])
        self.assertEqual(row["fresh_hz"], 45)
        self.assertEqual(row["repeated"], 2700)
        self.assertGreater(row["pairs_per_second"], row["fresh_hz"])

    def test_90_submissions_do_not_mask_missing_pairs(self):
        for i, r in enumerate(self.states):
            r["frames_repeated"] += i
        self.assertIn("fresh", self.result()[1])

    def test_a_slow_second_cannot_be_averaged_out(self):
        self.states[30]["frames_repeated"] += 5
        self.assertIn("window", self.result()[1])

    def test_counter_only_idle_view_cannot_pass_for_turning(self):
        self.assertAlmostEqual(self.result()[0]["sim_turns"], 10)
        for r in self.states:
            r["sim_yaw"] = 0
        self.assertIn("orbit", self.result()[1])

    def test_long_frame_and_missing_pose(self):
        self.frames[100][1] += 15
        self.assertIn("gap", self.result()[1])
        self.frames.pop(20)
        self.assertIn("path", self.result()[1])

    def test_wrong_mode_retry_and_reset(self):
        for key, value in (("frame_generation", True), ("ofxr_clock", True), ("pair_limit_hz", 0),
                           ("eye_height", 1440), ("panel", True), ("first_person", False)):
            with self.subTest(key=key):
                old = self.states[20][key]
                self.states[20][key] = value
                self.assertIn("mode", self.result()[1])
                self.states[20][key] = old
        self.states[-1]["gpu_retries"] = 1
        self.assertIn("tracking", self.result()[1])
        self.states[32]["frames_repeated"] = 0
        self.assertIn("counters", self.result()[1])

    def test_incomplete_measurement_is_inconclusive(self):
        for times, states in ((self.times[:-1], self.states), ([0] * 61, self.states)):
            with self.assertRaises(ValueError):
                assess(times, states, self.frames)
        self.frames = self.frames[:2]
        self.assertIn("path", self.result()[1])

    def test_mixed_display_mode_does_not_report_stereo_rate(self):
        self.states[20].update(state="screen", first_person=False)
        row, issues = self.result()
        self.assertIn("mode", issues)
        for key in ("pairs_per_second", "fresh_hz", "min_hz", "fresh"):
            self.assertIsNone(row[key], key)
        self.assertEqual(row["pairs"], 2700)

    def test_a_repeated_screen_between_two_polls_invalidates_the_minute(self):
        for i, sample in enumerate(self.states):
            sample["screens_reused"] = 2 + int(i >= 12)
        row, issues = self.result()
        self.assertIn("mode", issues)
        self.assertIsNone(row["fresh_hz"])
        for sample in self.states:
            sample["screens_reused"] = 3
        self.assertEqual(self.result()[1], [])

    def test_continuous_run_cannot_spend_the_same_boundary_allowance_three_times(self):
        from pair_rate import summary

        rows = [dict(pairs=2699, fresh=2699) for _ in range(3)]
        total = summary(rows, 180)
        self.assertEqual(total["issues"], ["fresh"])
        rows[1].update(pairs=2700, fresh=2700)
        self.assertEqual(summary(rows, 180)["issues"], [])
        rows[2]["fresh"] = None
        self.assertIsNone(summary(rows, 180)["fresh_hz"])

    def test_a_gap_at_the_minute_boundary_cannot_hide_between_valid_minutes(self):
        from pair_rate import assess_minutes

        times = list(range(121))
        states = [dict(self.states[i % 60], pairs=45*i, frames=90*i, frames_repeated=45*i,
                       heads_named=45*i) for i in times]
        frames = self.frames + [[i + 2701, 1000 * i / 45 + 60016] for i in range(2700)]
        minutes, boundaries = assess_minutes(times, states, frames, [0, 2700, 5400])
        self.assertEqual([row["issues"] for row in minutes], [[], []])
        self.assertEqual([row["issues"] for row in boundaries], [["gap"]])
        frames[2700:] = [[i + 2701, 1000 * (i + 2700) / 45] for i in range(2700)]
        self.assertEqual(assess_minutes(times, states, frames, [0, 2700, 5400])[1][0]["issues"], [])

class Sustained(unittest.TestCase):
    def test_only_the_exit_collects_details_and_later_minutes_are_still_measured(self):
        player = HalfRatePlayer()
        vr_reads = 0

        def answer(*words, **options):
            nonlocal vr_reads
            if words == ("view", "build"):
                return {"last": {"input": {"position": [1, 2, 3]}}}
            reply = player.answer(*words, **options)
            if words == ("vr", "status"):
                vr_reads += 1
                if vr_reads in (82, 83):
                    reply.update(state="screen", first_person=False)
            return reply

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Failed, "minute 2: mode"):
            trial.load("sustained")(player.stage)
        evidence = json.loads((player.stage.folder / "continuous.json").read_text(encoding="utf-8"))
        tools = Path(__file__).resolve().parents[1]
        self.assertEqual(evidence["measurement_sources"],
                         {name: hashlib.sha256((tools / name).read_bytes()).hexdigest()
                          for name in ("pair_measure.py", "pair_rate.py")})
        self.assertEqual(vr_reads, 181)
        self.assertEqual(len(evidence["interruptions"]), 1)
        interruption = evidence["interruptions"][0]
        self.assertEqual(interruption["sample"], 81)
        self.assertEqual(interruption["camera"]["last"]["input"]["position"], [1, 2, 3])
        self.assertFalse(player.stage.note.call_args.kwargs["delivery"]["accepted"])
        rows = player.stage.note.call_args.kwargs["continuous_minutes"]
        self.assertEqual([row["fresh_hz"] for row in rows], [45, None, 45])
