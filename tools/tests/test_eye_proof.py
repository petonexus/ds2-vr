import json
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import eye_proof_measure as replay
from eye_proof_measure import bundle, expected_box, widths
from fake_eye_proof import proof


class EyeProofTests(unittest.TestCase):
    def setUp(self):
        self.folder = Path(self.enterContext(tempfile.TemporaryDirectory())) / "proof"

    def test_recognizes_motion_and_refuses_wrong_pose_and_repeated_pictures(self):
        doc = proof(self.folder, moving=True)
        packet, steps = bundle(self.folder, pid=7, run=1, motion=True)
        self.assertEqual(len(packet["frames"]), 3)
        self.assertTrue(all(.32 < step < .35 for step in steps))
        with self.assertRaisesRegex(ValueError, "head path"):
            bundle(self.folder, motion=False)
        with self.assertRaisesRegex(ValueError, "process"):
            bundle(self.folder, pid=2)
        doc["frames"][1]["publication"] = doc["frames"][0]["publication"]
        self.write(doc)
        with self.assertRaisesRegex(ValueError, "repeated"):
            bundle(self.folder)

    def write(self, doc):
        (self.folder / "capture.json").write_text(json.dumps(doc), encoding="utf-8")

    def test_refuses_swapped_eyes_and_incomplete_plane(self):
        doc = proof(self.folder)
        doc["frames"][0]["eyes"].reverse()
        self.write(doc)
        with self.assertRaisesRegex(ValueError, "crossed eyes"):
            bundle(self.folder)
        doc["frames"][0]["eyes"].reverse()
        self.write(doc)
        (self.folder / doc["frames"][-1]["file"]).write_bytes(b"")
        with self.assertRaisesRegex(ValueError, "incomplete"):
            bundle(self.folder)

    def test_pitch_is_not_a_horizontal_pan(self):
        doc = proof(self.folder, moving=True)
        for row in doc["frames"]:
            for eye in row["eyes"]:
                _, amplitude, _, w = eye["orientation"]
                eye["orientation"] = [amplitude, 0, 0, w]
                eye["position"][0] = -.0315 if eye is row["eyes"][0] else .0315
                eye["position"][2] = 0
        self.write(doc)
        with self.assertRaisesRegex(ValueError, "horizontal pan"):
            bundle(self.folder, motion=True)

    def test_two_valid_bursts_from_distinct_processes_do_not_make_a_trial(self):
        trial = self.folder
        parent = trial / "eye-copy"
        parent.mkdir(parents=True)
        still = proof(parent / "still", pid=7, run=1)
        pan = proof(parent / "pan", pid=8, run=2, moving=True)
        records = {name: dict(run=doc["run"], ids=[row["id"] for row in doc["frames"]], extent=[80, 96])
                   for name, doc in (("still", still), ("pan", pan))}
        context = dict(scene="slope-2", scene_sha256="a"*64, graphics_sha256="b"*64)
        (trial / "result.json").write_text(json.dumps(dict(trial="eyecopy", outcome="passed", context=context,
            numbers={"eye_copy": records})), encoding="utf-8")
        anchor = trial / "anchor"
        anchor.mkdir()
        (anchor / "result.json").write_text(json.dumps(dict(trial="clarityextent", outcome="passed", context=context,
            numbers={"clarity": [{"name": "extent60_0"}]})), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "process"):
            replay.verify_trial(trial, anchor / "extent60_0.json")
        pan["pid"] = 7
        (parent / "pan" / "capture.json").write_text(json.dumps(pan), encoding="utf-8")
        self.assertEqual(len(replay.verify_trial(trial, anchor / "extent60_0.json")), 2)
        pan["frames"][-1]["publication"] -= 1
        (parent / "pan" / "capture.json").write_text(json.dumps(pan), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "repeated"):
            replay.verify_trial(trial, anchor / "extent60_0.json")

    def test_edge_widening_does_not_read_as_sharpness_gain_or_global_brightness(self):
        x = np.arange(64)-32.4
        sharp = np.tile(40+160/(1+np.exp(-x/.6)), (48, 1))
        soft = np.tile(40+160/(1+np.exp(-x/1.25)), (48, 1))
        result = widths(sharp, soft)
        self.assertGreaterEqual(result["retained"], 6)
        self.assertGreater(result["width_change_px"], 2)
        self.assertAlmostEqual(widths(sharp, sharp*.88+6)["width_change_px"], 0)

    def test_ground_reference_rounds_to_the_recorded_target_encoding(self):
        linear = np.array([[[0.18, .35, .60]]])
        srgb = replay.encode_srgb(linear)
        np.testing.assert_array_equal(replay.target_codes(linear, 29), np.rint(255*srgb))
        np.testing.assert_allclose(replay.target_codes(linear, 28), 255*replay.encode_srgb(np.rint(255*linear)/255))

    def test_pq_shoulder_does_not_dim_the_peak_by_eighteen_percent(self):
        peak = replay.pq_to_sdr(np.ones((1, 1, 3)))
        np.testing.assert_array_equal(replay.target_codes(peak, 29), np.full((1, 1, 3), 255))

    def test_pq_neutral_at_the_knee_keeps_the_residual_shoulder(self):
        mid = (.75 * 203 / 10000)**(2610/16384)
        encoded = ((3424/4096 + (2413/128)*mid)/(1+(2392/128)*mid))**(2523/32)
        np.testing.assert_allclose(replay.pq_to_sdr(np.full((1, 1, 3), encoded)), .71625, atol=.000002)

    def test_reports_a_tail_of_widening_even_when_most_contours_hold(self):
        x = np.arange(64)-32.4
        sharp = np.tile(40+160/(1+np.exp(-x/.6)), (48, 1))
        partially_soft = sharp.copy()
        partially_soft[32:] = 40+160/(1+np.exp(-x/1.25))
        result = widths(sharp, partially_soft)
        self.assertAlmostEqual(result["width_change_px"], 0)
        self.assertGreater(result["width_change_p05_p95_px"][1], 2)

    def test_quantization_sensitivity_does_not_certify_single_code_widening(self):
        x = np.arange(64)-32.4
        sharp = np.rint(np.tile(40+160/(1+np.exp(-x/.6)), (48, 1)))
        shifted = sharp.copy()
        shifted[:, 31] += 1
        weak = widths(sharp, shifted, sensitivity=True)
        self.assertEqual(weak["widened_beyond_code_uncertainty"], 0)
        blurred = np.rint(np.tile(40+160/(1+np.exp(-x/1.25)), (48, 1)))
        strong = widths(sharp, blurred, sensitivity=True)
        self.assertGreater(strong["widened_beyond_code_uncertainty"], 0)
        self.assertGreater(strong["central_width_change_p50_px"], 1)

    def test_same_optical_grid_projects_exact_positions_relative_to_the_band(self):
        w, h = 80, 96
        fov = [-.8, .7, -.8, .8]
        degrees = dict(zip(("l", "r", "d", "u"), np.degrees(fov)))
        eye = dict(fov=fov, position=[-.0315, 1.7, 0], orientation=[0, 0, 0, 1])
        anchor = dict(width=w, height=h, head=dict(quat=[0, 0, 0, 1]), views=[dict(fovDeg=degrees)]*2)
        row = dict(eyes=[eye]*2, extent=[w,h], crop=[0,40,w,26])
        self.assertEqual(expected_box(anchor, 0, row, (22, 44, 15, 19)), (22, 4, 15, 19))
