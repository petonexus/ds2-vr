"""Fresh-pair evidence and comparisons are read from finished files."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import vrdev


RUN = "20260101-000001"
PULSE = dict(dlss=True, renderer=dict(aa=8, dynamic=False, scale=.6), viewport=[0, 0, 1840, 1040],
             output=dict(requested=.6, count=2, sizes=[3072, 1728, 3072, 1728],
                         second=[0, 0, 920, 1040], first=[0, 0, 1840, 1040]))


class PairBench(unittest.TestCase):
    def setUp(self):
        self.lab = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.root = self.lab / "evidence/game" / RUN
        self.root.mkdir(parents=True)
        self.enterContext(mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(self.lab)}))

    def call(self, *words, status=0):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            actual = vrdev.main(["bench", *words])
        self.assertEqual(actual or 0, status, err.getvalue() or out.getvalue())
        return json.loads(out.getvalue())

    def test_headset_counts_new_pairs_without_bridging_a_transition_or_a_reload(self):
        def row(at, unique, repeats, **overrides):
            return dict(at=at, ok=True, version=1, state="eyes", first_person=True, panel=False,
                        frame_generation=False, ofxr_clock=False, eye_width=1536, eye_height=1728,
                        render_scale_percent=60, sharpness_percent=65, separation_mm=58.57,
                        pair_limit_hz=45, display_period_ns=11111111, checkout="repo",
                        requested_dll_sha256="a"*64, pairs=unique+9, stereo_unique=unique,
                        stereo_reused=repeats, flat_or_fading=0, present_gaps=1, projection_gaps=3) | overrides

        rows = [row(10, 100, 120), row(12, 175, 225, present_gaps=2, projection_gaps=6,
                                      card={"used_mb": 11700, "busy_percent": 94}),
                row(14, 200, 230, flat_or_fading=1), row(16, 271, 338, flat_or_fading=1),
                row(17, 1, 0, version=2), row(19, 88, 90, version=2),
                row(20, 100, 100, version=2, panel=True), row(22, 178, 190, version=2),
                row(27, 410, 431, version=2)]
        (self.root / "headset.jsonl").write_text("\n".join(json.dumps(r) for r in rows), encoding="utf8")
        report = self.call("headset-pairs", RUN, "--samples")
        a, b = report["groups"]
        self.assertEqual((a["windows"], a["seconds"], a["new"], a["reused"]), (2, 4, 146, 213))
        self.assertEqual((a["fresh_hz"], b["fresh_hz"]), (36.5, 43.5))
        self.assertEqual((a["gpu_median_percent"], a["vram_peak_mb"], a["vram_samples"]), (94, 11700, 1))
        self.assertIsNone(b["vram_peak_mb"])
        self.assertEqual([w["start_s"] for w in a["samples"]], [0, 4])
        self.assertEqual(report["excluded"]["transition"], 2)
        self.assertEqual(report["excluded"]["profile"], 1)
        self.assertEqual(report["excluded"]["gap"], 1)
        # Boundary records outside the requested window cannot contribute a partial interval.
        piece = self.call("headset-pairs", RUN, "--start", "3", "--end", "6")["groups"][0]
        self.assertEqual((piece["windows"], piece["new"], piece["fresh_hz"]), (1, 71, 35.5))

    def diagnostic(self, run, n, version, costs, **context):
        name = f"{n:03d}-gpucost"
        folder = self.lab / "evidence/game" / run / "trials" / name
        folder.mkdir(parents=True)
        record = dict(trial="gpucost", outcome="passed", cleanup=[], looks={}, expectations=[{"ok": True}],
                      context=dict(scene="slope-2", scene_sha256="a"*64, trial_sha256="b"*64,
                                   graphics_sha256="c"*64, dll_sha256=version*64, host_commit="abcde01",
                                   commit="abcde01", full=False, ready="eyes", profile="built-in",
                                   views=[{"width": 2064, "height": 2208}]*2) | context)
        profile = dict(ok=True, state="eyes", first_person=True, panel=False, eye_width=1536, eye_height=1728, pairs=100,
                       render_scale_percent=60, sharpness_percent=65, pair_limit_hz=45, separation_mm=63,
                       display_period_ns=11111111, frame_generation=False, ofxr_clock=False,
                       stereo_unique=100, stereo_reused=100, flat_or_fading=0, invalid_projection=0,
                       present_gaps=0, projection_gaps=0, interval_errors=0, xr_empty=0, xr_failures=0,
                       heads_guessed=0, gpu_retries=0, skipped=0)
        start = profile | dict(qpc_marker_ms=10)
        end = profile | dict(qpc_marker_ms=1010, pairs=145, stereo_unique=145, stereo_reused=145)
        measure = dict(sections=[{"name": "turn", "start": 0, "end": 1}], states=[start, end], pulse=PULSE, exit_pulse=PULSE)
        (folder / "result.json").write_text(json.dumps(record), encoding="utf8")
        (folder / "measure.json").write_text(json.dumps(measure), encoding="utf8")
        (folder / "passes.csv").write_text("pass,record_start_ms,gpu_us,batch_ms,submit_to_pass_us\n" +
                                         "".join(f"light,{time},{cost},{time},0\n" for time, cost in costs), encoding="utf8")
        return f"{run}/{name}"

    def test_one_order_recovers_a_median_but_cannot_claim_replication(self):
        series = [self.diagnostic(RUN, n, v, [(0, 9000), (10, t - 1), (100, t + 1), (1010, 9000)])
                  for n, (v, t) in enumerate([("d", 2000), ("e", 1500), ("d", 2100)], 1)]
        r = self.call("compare-series", "--aba", *series, "--section", "turn", "--metric", "gpu:light",
                      "--resolution", "0.001")
        self.assertEqual(r["status"], "diagnostic")
        self.assertAlmostEqual(r["orders"]["aba"]["gain"], 0.55)
        self.assertEqual(r["attempts"][1]["samples"], 2)
        self.assertEqual(r["attempts"][1]["fresh"], 45)
        timed = self.call("compare-series", "--aba", *series, "--section", "turn", "--metric", "fresh_hz",
                          "--resolution", "0.001")
        self.assertEqual([row["value"] for row in timed["attempts"]], [45, 45, 45])
        self.assertEqual(timed["noise_floor"], 1.0)

    def test_gpu_commands_executed_outside_the_section_cannot_improve_its_cost(self):
        series = [self.diagnostic(RUN, n, v, [(15, 1200)])
                  for n, v in enumerate(("d", "e", "d"), 1)]
        path = self.root / "trials/002-gpucost/passes.csv"
        with path.open("a", encoding="utf8") as f:
            f.write("light,900,50,901,200000\nlight,901,50,902,200000\n")
        result = self.call("compare-series", "--aba", *series, "--section", "turn", "--metric", "gpu:light",
                           "--resolution", "0.001")
        self.assertEqual(result["attempts"][1]["value"], 1.2)
        self.assertEqual(result["attempts"][1]["outside_gpu_window"], 2)
        self.assertEqual(result["orders"]["aba"]["gain"], 0)

    def test_trace_counts_observed_publications_and_not_numeric_id_holes(self):
        key = self.diagnostic(RUN, 1, "d", [])
        folder = self.root / "trials/001-gpucost"
        events = [("ring", 5, 1), ("blit", 5, 12), ("ring", 10, 20), ("blit", 10, 30),
                  ("blit", 10, 40), ("ring", 13, 45), ("screen", 15, 50), ("ring", 17, 55),
                  ("dlss-left", 0, 56), ("blit", 17, 70), ("ring", 20, 80),
                  ("flat-blit", 15, 81), ("blit", 99, 90)]
        (folder / "passes.csv").write_text("pass,token,record_start_ms,gpu_us,batch_ms,submit_to_pass_us\n" +
                                         "".join(f"{name},{token},{time},1000,{time},100\n"
                                                 for name, token, time in events), encoding="utf8")
        result = self.call("trace-pairs", key, "--section", "turn")
        self.assertEqual(result["counts"], dict(stereo_ring=4, stereo_blit=5, matched=2, duplicate_blits=1,
                                                 earlier=1, not_recorded=1, between_unblitted=1, tail_unblitted=1,
                                                 screen_ring=1, screen_blit=1))
        self.assertEqual([x["id"] for x in result["matches"]], [10, 17])
        self.assertEqual(result["between_unblitted"], [13])
        self.assertEqual(result["tail_unblitted"], [20])
        self.assertEqual(result["unassigned_pass_samples"]["dlss-left"], 1)
        self.assertAlmostEqual(result["matches"][0]["record_to_record_ms"], 10)

    def test_reference_profile_checks_effective_submission_clock_and_eye_atlas(self):
        series = [self.diagnostic(RUN, n, v, [(15, 1200)])
                  for n, v in enumerate(("d", "e", "d"), 1)]
        path = self.root / "trials/002-gpucost/measure.json"
        before = path.read_text()
        for bad in ("clock", "viewport"):
            with self.subTest(bad=bad):
                raw = json.loads(before)
                if bad == "clock":
                    for row in raw["states"]:
                        row["display_period_ns"] = 13888889
                else:
                    raw["pulse"]["output"]["second"] = [0, 0, 912, 1040]
                path.write_text(json.dumps(raw))
                r = self.call("compare-series", "--aba", *series, "--section", "turn", "--metric", "fresh_hz",
                              "--resolution", "0.001", status=2)
                self.assertIn("reference", " ".join(r["issues"]))

    def test_both_orders_and_fresh_confirmation_must_clear_control_variation(self):
        later = "20260101-000006"
        for noisy in (False, True):
            r0 = RUN if not noisy else "20260101-000002"
            r1 = later if not noisy else "20260101-000007"
            seq = [("d", 2000), ("d", 2850 if noisy else 2060),
                   ("d", 2000), ("e", 1500), ("d", 2040), ("e", 1450), ("d", 2010), ("e", 1550)]
            values = [self.diagnostic(r0, n, v, [(10, t), (11, t)])
                      for n, (v, t) in enumerate(seq, 1)]
            confirm = [self.diagnostic(r1, n, v, [(10, t), (11, t)])
                       for n, (v, t) in enumerate([("d", 1990), ("e", 1680)], 1)]
            r = self.call("compare-series", "--metric", "gpu:light", "--section", "turn", "--resolution", "0.001",
                          "--controls", *values[:2], "--aba", *values[2:5], "--bab", *values[5:], "--confirm", *confirm)
            self.assertEqual(r["status"], "inconclusive" if noisy else "replicated_signal")
            self.assertAlmostEqual(r["noise_floor"], 0.85 if noisy else 0.10)
            if not noisy:
                path = self.lab / "evidence/game" / r1 / "trials/002-gpucost" / "measure.json"
                raw = json.loads(path.read_text())
                del raw["exit_pulse"]
                path.write_text(json.dumps(raw))
                without_end = self.call("compare-series", "--metric", "gpu:light", "--section", "turn",
                                        "--resolution", "0.001", "--controls", *values[:2], "--aba", *values[2:5],
                                        "--bab", *values[5:], "--confirm", *confirm)
                self.assertEqual(without_end["status"], "diagnostic")

    def test_lower_gpu_cost_with_pair_loss_or_a_memory_regression_is_not_a_clean_signal(self):
        for case, start in enumerate(("projection_gaps", "vram", "deferred_work"), 1):
            first = f"20261220-13373{case}"
            second = f"20261220-16223{case}"
            seq = [("d", 2000), ("d", 2000), ("d", 2000), ("e", 1100), ("d", 2000),
                   ("e", 1100), ("d", 2000), ("e", 1100)]
            runs = [(first, n, v, t) for n, (v, t) in enumerate(seq, 1)] + [
                (second, 1, "d", 2000), (second, 2, "e", 1100)]
            ids = []
            for run, n, v, t in runs:
                ids.append(self.diagnostic(run, n, v, [(15, t)]))
                path = self.lab / "evidence/game" / run / "trials" / f"{n:03d}-gpucost" / "measure.json"
                raw = json.loads(path.read_text())
                for row in raw["states"]:
                    row["card"] = {"used_mb": 16000 if start == "vram" and v == "e" else 12800}
                if start == "projection_gaps" and v == "e":
                    raw["states"][-1]["stereo_unique"] -= 6
                    raw["states"][-1]["projection_gaps"] += 8
                if start == "deferred_work" and v == "e":
                    with path.with_name("passes.csv").open("a", encoding="utf8") as f:
                        f.write("light,900,5019,901,200000\nlight,902,5050,903,200000\n")
                path.write_text(json.dumps(raw))
            result = self.call("compare-series", "--metric", "gpu:light", "--section", "turn", "--resolution", ".001",
                               "--controls", *ids[:2], "--aba", *ids[2:5], "--bab", *ids[5:8], "--confirm", *ids[8:])
            self.assertEqual(result["status"], "regression")
            names = {r["metric"] for r in result["regressions"]}
            self.assertIn({"projection_gaps": "projection_gaps_per_minute", "vram": "vram_peak_mb",
                           "deferred_work": "recorded_pass_ms_per_fresh"}[start], names)

    def test_series_rejects_reuse_incompatible_identity_and_missing_pass_data(self):
        a = self.diagnostic(RUN, 1, "d", [(15, 1000)])
        wrong = self.diagnostic(RUN, 2, "e", [(15, 500)], scene="interior")
        same = self.diagnostic(RUN, 3, "f", [(15, 500)])
        end = self.diagnostic(RUN, 4, "d", [(15, 1000)])
        for middle, last, tag in ((wrong, end, "light"), (same, a, "light"), (same, end, "missing")):
            with self.subTest(middle=middle, last=last, tag=tag):
                r = self.call("compare-series", "--aba", a, middle, last, "--section", "turn",
                              "--metric", f"gpu:{tag}", "--resolution", "0.001", status=2)
                self.assertEqual(r["status"], "invalid")
                self.assertTrue(r["issues"])

    def test_gpu_section_does_not_accept_a_hidden_screen_transition_with_clean_endpoints(self):
        first, middle, last = [self.diagnostic(RUN, n, v, [(15, 500), (16, 500)])
                               for n, v in enumerate(("d", "e", "d"), 1)]
        path = self.root / "trials/002-gpucost/measure.json"
        measure = json.loads(path.read_text())
        a, b = measure["states"]
        measure["sections"][0]["end"] = 2
        measure["states"] = [a, a | {"qpc_marker_ms": 200, "state": "screen", "flat_or_fading": 1}, b]
        path.write_text(json.dumps(measure))
        result = self.call("compare-series", "--aba", first, middle, last, "--section", "turn",
                           "--metric", "gpu:light", "--resolution", "0.001", status=2)
        self.assertIn("transition", " ".join(result["issues"]))

    def test_rejects_interleaved_orders_and_requires_explicit_reopen_policy(self):
        rows = [self.diagnostic(RUN, n, v, [(15, 900 if v == "d" else 600)])
                for n, v in enumerate(("d", "d", "e", "d", "e", "d", "d", "e"), 1)]
        result = self.call("compare-series", "--aba", rows[1], rows[2], rows[6],
                           "--controls", rows[0], rows[5], "--bab", rows[4], rows[3], rows[7],
                           "--section", "turn", "--metric", "gpu:light", "--resolution", "0.001", status=2)
        self.assertIn("interleave", " ".join(result["issues"]))

        # Both blocks are internally ordered and the versions match, but the ABA closes after BAB starts.
        result = self.call("compare-series", "--aba", rows[1], rows[2], rows[6],
                           "--bab", rows[4], rows[5], rows[7],
                           "--section", "turn", "--metric", "gpu:light", "--resolution", "0.001", status=2)
        self.assertIn("interleave", " ".join(result["issues"]))

        runs = ["20260101-000003", "20260101-000004", "20260101-000005"]
        reopened = [self.diagnostic(run, 1, v, [(15, 500)]) for run, v in zip(runs, ("d", "e", "d"))]
        args = ["compare-series", "--aba", *reopened, "--metric", "gpu:light", "--section", "turn",
                "--resolution", "0.001"]
        self.assertEqual(self.call(*args, status=2)["status"], "invalid")
        self.assertEqual(self.call(*args, "--reopen-each")["status"], "diagnostic")
        confirming = [self.diagnostic(RUN, n, v, [(15, 500)]) for n, v in ((9, "d"), (10, "e"))]
        result = self.call("compare-series", "--aba", rows[1], rows[2], rows[3], "--confirm", *confirming,
                           "--section", "turn", "--metric", "gpu:light", "--resolution", "0.001", status=2)
        self.assertIn("new game session", " ".join(result["issues"]))
        result = self.call("compare-series", "--aba", rows[1], rows[2], rows[3], "--reopen-each",
                           "--section", "turn", "--metric", "gpu:light", "--resolution", "0.001", status=2)
        self.assertIn("every trial", " ".join(result["issues"]))

    def test_failed_functional_expectation_and_mid_section_reload_cannot_supply_a_gain(self):
        first, middle, last = [self.diagnostic(RUN, n, v, [(15, cost)])
                               for n, (v, cost) in enumerate([("d", 1000), ("e", 200), ("d", 1000)], 1)]
        args = ["compare-series", "--aba", first, middle, last, "--section", "turn",
                "--metric", "gpu:light", "--resolution", "0.001"]
        folder = self.root / "trials/002-gpucost"
        path = folder / "result.json"
        valid = path.read_text()
        failed = json.loads(valid) | dict(outcome="failed", expectations=[dict(ok=False, text="draw after switching")])
        path.write_text(json.dumps(failed))
        result = self.call(*args, status=2)
        self.assertIn("functional", " ".join(result["issues"]))
        path.write_text(valid)

        path = folder / "measure.json"
        artifact = json.loads(path.read_text())
        a, b = artifact["states"]
        artifact["sections"][0]["end"] = 2
        artifact["states"] = [a | dict(version=1), a | dict(version=2, qpc_marker_ms=300), b | dict(version=1)]
        path.write_text(json.dumps(artifact))
        result = self.call(*args, status=2)
        self.assertIn("version", " ".join(result["issues"]))
        artifact["states"] = [a | dict(sample_tick_ms=200), a | dict(sample_tick_ms=100, qpc_marker_ms=300),
                              b | dict(sample_tick_ms=1000)]
        path.write_text(json.dumps(artifact))
        result = self.call(*args, status=2)
        self.assertIn("clock reset", " ".join(result["issues"]))

    def test_half_rate_replay_keeps_source_and_strict_delivery_separate(self):
        folder = self.root / "trials/001-sustained"
        folder.mkdir(parents=True)
        key = f"{RUN}/001-sustained"
        (folder / "result.json").write_text(json.dumps(dict(trial="sustained", outcome="passed")), encoding="utf8")
        states = [dict(ok=True, state="eyes", first_person=True, panel=False, eye_width=1536, eye_height=1728,
                       render_scale_percent=60, sharpness_percent=65, pair_limit_hz=45, separation_mm=63,
                       display_period_ns=11111111, frame_generation=False, ofxr_clock=False,
                       pairs=45*i, stereo_unique=45*i, stereo_reused=45*i, flat_or_fading=0,
                       invalid_projection=0, present_gaps=0, projection_gaps=i//10, interval_errors=0,
                       xr_empty=0, xr_failures=0, heads_guessed=0, gpu_retries=0, skipped=0, screens_reused=0,
                       frames=90*i, frames_repeated=45*i, heads_named=45*i, sim_yaw=(60*i)%360,
                       pair_intervals=45*i, simulator=dict(waitFrames=90*i, beginFrames=90*i, endFrames=90*i,
                                                          layeredFrames=90*i, framesDiscarded=0)) for i in range(181)]
        raw = dict(times=list(range(181)), states=states, frames=[[i, 1000*i/45] for i in range(8100)],
                   offsets=[0, 2700, 5400, 8100], pulse=PULSE, exit_pulse=PULSE)
        measure = folder / "continuous.json"

        def replay():
            measure.write_text(json.dumps(raw), encoding="utf8")
            return self.call("cadence", key)

        baseline = replay()
        self.assertTrue(baseline["source"]["accepted"])
        self.assertEqual(baseline["counts"]["stereo_unique"], 8100)
        self.assertEqual(baseline["counts"]["projection_gaps"], 18)
        self.assertFalse(baseline["delivery"]["accepted"])
        self.assertIn("repeated", baseline["delivery"]["minutes"][0]["issues"])
        windows = self.call("cadence", key, "--windows")["windows"]
        self.assertEqual(len(windows), 180)
        self.assertEqual((windows[9]["start_s"], windows[9]["new"], windows[9]["reused"],
                          windows[9]["projection_gaps"], windows[9]["present_gaps"]), (9, 45, 45, 1, 0))

        self.assertIsNone(baseline.get("pair_path"))
        for i, state in enumerate(states):
            state["pair_path"] = dict(
                xr_session_generation=1, fresh=45*i, reused=45*i, failed=0, empty=0, incompatible=0,
                ring_publications_not_taken=0, takes_without_stereo_submission_before_replacement=0,
                fresh_with_two_eye_calls=44*i, fresh_with_same_epoch_pose=42*i, fresh_with_two_eye_calls_and_pose=41*i)
        self.assertEqual(replay()["pair_path"]["counts"]["fresh_with_two_eye_calls_and_pose"], 7380)
        states[2]["pair_path"]["xr_session_generation"] = 2
        self.assertIn("generation", replay()["pair_path"]["issue"])
        states[2]["pair_path"]["xr_session_generation"] = 1
        states[5]["pair_path"]["fresh_with_two_eye_calls_and_pose"] += 4
        self.assertIn("inconsistent", replay()["pair_path"]["issue"])
        states[5]["pair_path"]["fresh_with_two_eye_calls_and_pose"] -= 4
        states[5]["pair_path"]["reused"] = 0
        self.assertIn("reset", replay()["pair_path"]["issue"])
        del states[5]["pair_path"]
        self.assertIn("missing", replay()["pair_path"]["issue"])

        # A one-sample counter discontinuity can hide between the endpoints.
        states[1]["stereo_unique"] = 0
        states[2]["stereo_unique"] = 0
        self.assertFalse(replay()["source"]["accepted"])
        states[1]["stereo_unique"], states[2]["stereo_unique"] = 45, 90
        states[2]["flat_or_fading"] = False
        self.assertFalse(replay()["source"]["accepted"])
        states[2]["flat_or_fading"] = 0
        for i, state in enumerate(states):
            state["stereo_reused"] = 2*i
        invalid = replay()
        self.assertFalse(invalid["source"]["accepted"])
        self.assertIn("submission accounting", invalid["source"]["issues"])

        for i, state in enumerate(states):
            state["stereo_reused"] = 45*i
        ids = []
        hashes = {"pair_rate.py": "a"*64, "pair_measure.py": "b"*64}
        for index, version, scorer in ((2, "d", "a"), (3, "e", "c"), (4, "d", "a")):
            diag = self.diagnostic(RUN, index, version, [])
            diagnostic = self.root / "trials" / diag.split("/")[1] / "result.json"
            metadata = json.loads(diagnostic.read_text())
            metadata["trial"] = "sustained"
            target = self.root / "trials" / f"{index:03d}-sustained"
            target.mkdir()
            (target / "result.json").write_text(json.dumps(metadata))
            (target / "continuous.json").write_text(json.dumps(
                raw | dict(measurement_sources=hashes | {"pair_rate.py": scorer*64})))
            ids.append(f"{RUN}/{target.name}")
        result = self.call("compare-series", "--aba", *ids, "--metric", "fresh_hz", "--resolution", ".001", status=2)
        self.assertIn("measurement source hashes", " ".join(result["issues"]))
