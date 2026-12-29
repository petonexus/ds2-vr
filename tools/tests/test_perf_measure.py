import sys
import unittest
import copy
import json
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import bench_data
import bench_pairs
import bench_perf_window
import perf_measure
from fake_perf import PerfPlayer
import trial


class Performance(unittest.TestCase):
    def test_timing_and_weapon_load_have_separate_entry_points(self):
        self.assertTrue(callable(trial.load("perfscale")))
        self.assertTrue(callable(trial.load("perffire")))

    def capture(self, name):
        player = PerfPlayer()
        fit = player.panel.fit
        fit.update(render_scale_percent=75, sharpness_percent=80)
        original = dict(fit)
        player.run_trial(trial.load(name))
        self.assertFalse(player.stage.look.called or player.stage.picture.called)
        self.assertEqual(fit, original)
        self.assertFalse(player.drawn)
        return json.loads((player.stage.folder / "performance.json").read_text())

    def test_independent_workloads_and_cost(self):
        report = self.capture("perfscale")
        self.assertEqual([(p["scale"], p["phase"]) for p in report["sections"]],
                         [(s, p) for s in perf_measure.SCALE_ORDER for p in ("still", "turn")])
        for p in report["sections"]:
            self.assertTrue(p["score"]["cadence_screen"])
            self.assertEqual(p["score"]["fresh_hz"], 45)
            self.assertEqual(p["score"]["repeat_hz"], 45)
            self.assertAlmostEqual(p["score"]["hook_cpu"]["Show"]["us_per_call"], 100)
        fire = self.capture("perffire")["sections"]
        self.assertEqual([p["phase"] for p in fire], ["aimed", "firing"])
        self.assertEqual(fire[1]["gun"][1]["shots"] - fire[1]["gun"][0]["shots"], 3)

    def test_rejects_false_new_projection_outdated_layout_and_a_camera_clock_gap(self):
        valid = self.capture("perfscale")["sections"][0]
        bad = copy.deepcopy(valid)
        bad["samples"][2]["vr"]["pair_path"]["latest"]["submission_ring_id"] = 1
        with self.assertRaisesRegex(ValueError, "publication and submission"):
            perf_measure.score(bad)
        bad = copy.deepcopy(valid)
        snap = bad["samples"][2]["vr"]["pair_path"]["latest"]
        snap["publication"] = snap["submission_publication"] = bad["samples"][1]["vr"]["pair_path"]["latest"]["publication"]
        with self.assertRaisesRegex(ValueError, "did not advance"):
            perf_measure.score(bad)
        bad = copy.deepcopy(valid)
        bad["samples"][2]["vr"]["pair_path"]["latest"]["eye_copy"]["width"] = 1792
        with self.assertRaisesRegex(ValueError, "unverified render"):
            perf_measure.score(bad)
        bad = copy.deepcopy(valid)
        bad["pulse"][1]["renderer"]["dynamic"] = True
        with self.assertRaisesRegex(ValueError, "renderer atlas"):
            perf_measure.score(bad)
        bad = copy.deepcopy(valid)
        del bad["camera"]["rows"][12]
        with self.assertRaisesRegex(ValueError, "missing or overwritten"):
            perf_measure.score(bad)

    def test_replay_separates_a_cadence_shortfall_and_checks_the_gpu_provenance(self):
        raw = self.capture("perffire")
        lab = Path(self.enterContext(tempfile.TemporaryDirectory()))
        key = "20261221-042200/001-perffire"
        result_path = bench_data.evidence(lab, key)
        folder = result_path.parent
        folder.mkdir(parents=True)
        digest = "b" * 64
        result_path.write_text(json.dumps(dict(trial="perffire", outcome="passed", context=dict(dll_sha256=digest))))
        measure = folder / "performance.json"
        measure.write_text(json.dumps(raw))
        report = bench_perf_window.replay(lab, key, "blit")
        self.assertTrue(report["block_eligible"])
        self.assertFalse(report["sections"][0]["gpu"]["available"])
        start, end = report["sections"][0]["measurement"]["gpu_qpc_window_ms"]
        trace = folder / "passes.csv"
        trace.write_text("pass,record_start_ms,batch_ms,submit_to_pass_us,gpu_us\n"
                         f"blit,{start + 10},{start + 10},0,500\n"
                         f"blit,{end - .2},{end - .1},99,3000\n")
        meta = folder / "passes.meta.json"
        identity = dict(id=key, pid=7, module_version=9, dll_sha256=digest, qpc_hz=1000000, clock="host-qpc-ms",
                        measurement_sha256=bench_data.digest(measure), trace_sha256=bench_data.digest(trace))
        meta.write_text(json.dumps(identity | {"module_version": 8}))
        self.assertFalse(bench_perf_window.replay(lab, key, "blit")["sections"][0]["gpu"]["available"])
        meta.write_text(json.dumps(identity))
        gpu = bench_perf_window.replay(lab, key, "blit")["sections"][0]["gpu"]
        self.assertEqual((gpu["samples"], gpu["median_gpu_ms"], gpu["outside_window_samples"]), (1, .5, 1))
        row = raw["sections"][0]
        for i, s in enumerate(row["samples"]):
            vr = s["vr"]
            vr["stereo_unique"] -= 3 * i
            for key in ("fresh", "fresh_with_two_eye_calls", "fresh_with_same_epoch_pose", "fresh_with_two_eye_calls_and_pose"):
                vr["pair_path"][key] -= 3 * i
        scored = perf_measure.score(row)
        self.assertAlmostEqual(scored["fresh_hz"], 42)
        self.assertFalse(scored["cadence_screen"])

    def test_cadence_publication_omissions_account_for_boundary_inventory(self):
        def sample(pictures, pub, fresh, missed):
            route = dict(fresh=fresh, fresh_with_two_eye_calls=fresh, fresh_with_same_epoch_pose=fresh,
                         fresh_with_two_eye_calls_and_pose=fresh, reused=fresh, failed=0, empty=0, incompatible=0,
                         xr_session_generation=1, takes=fresh, flat_or_fading=0, ring_publications_not_taken=missed,
                         takes_without_stereo_submission_before_replacement=0)
            route["latest"] = dict(id=pub + 100, submission_ring_id=pub + 100, publication=pub,
                                   submission_publication=pub, outcome="stereo", delivery="fresh")
            result = dict.fromkeys(bench_pairs.CADENCE_RING_COUNTS, 0)
            return result | dict(pair_path=route, pairs=pictures - 10, pictures=pictures, stereo_unique=fresh,
                                 pairs_after_wait=fresh, present_gaps=missed)

        samples = [sample(101, 100, 50, 5), sample(110, 110, 58, 7)]
        good = bench_pairs.publication_accounting(samples, [0., 1.], True)
        self.assertEqual((good["published"], good["submitted_fresh"], good["not_taken"]), (9, 8, 2))
        self.assertEqual((good["boundary_before"], good["boundary_after"], good["net_publication_excess"]), (1, 0, 1))
        self.assertEqual(good["windows"][0]["after_wait"], 8)
        old = copy.deepcopy(samples)
        old[-1]["pair_path"]["latest"]["submission_publication"] = 109
        self.assertIn("unmatched", bench_pairs.publication_accounting(old, [0., 1.], True)["issue"])
        bad = copy.deepcopy(samples)
        bad[-1]["pair_path"]["takes"] += 1
        self.assertIn("reconcile", bench_pairs.publication_accounting(bad, [0., 1.], True)["issue"])
        wrong = [samples[0], sample(1, 1, 51, 6), samples[1]]
        self.assertIn("reset", bench_pairs.publication_accounting(wrong, [0., .5, 1.], True)["issue"])
