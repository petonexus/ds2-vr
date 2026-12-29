"""Different launcher ceilings must be witnessed by the renderer and the final copy."""
import sys
import json
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from clarity_extent import geometry_for, run
from clarity_extent_compare import Reject, verify_capture_geometry
from clarity_measure import projection_profile
from fake_extent import ExtentPlayer
from perf_measure import renderer_profile
from pair_flow_measure import measured_profile
from stage import Failed


class MeasuredGeometry(unittest.TestCase):
    def test_the_three_actual_eye_dimensions_have_distinct_inputs(self):
        expected = {(1536, 1728): (920, 1040), (1792, 2016): (1072, 1208), (2048, 2304): (1224, 1384)}
        for size, drawn in expected.items():
            self.assertEqual(geometry_for(size, 60), (size, drawn))
        self.assertEqual(geometry_for((1792, 2016), 55), ((1792, 2016), (984, 1112)))

    def test_proof_does_not_substitute_the_baseline_extent(self):
        size, drawn = geometry = geometry_for((1792, 2016), 60)
        status = dict(state="eyes", first_person=True, panel=False, wrist_seen=False, frame_generation=False,
                      ofxr_clock=False, render_scale_percent=60, sharpness_percent=65, eye_width=size[0],
                      eye_height=size[1], sample_tick_ms=1, separation_mm=63)
        copy = dict(pixel_matched=True, detail_percent=65, source_width=size[0], source_height=size[1], width=size[0],
                    height=size[1], transfer="pq_2020", view_format=24)
        item = dict(outcome="stereo", delivery="fresh", native="two_eyes", pose="same_epoch", pose_serial=1,
                    sent_lease=1, drawn_lease=1, source_epoch=0, submission_epoch=0, publication=1,
                    dlss_input_left=drawn[0], dlss_input_right=drawn[0], dlss_input_height=drawn[1],
                    dlss_output_left=size[0], dlss_output_right=size[0], dlss_output_height=size[1], eye_copy=copy)
        status["pair_path"] = dict(xr_session_generation=1, fresh=1, latest=item)
        self.assertIsNotNone(projection_profile(status, 60, geometry))
        self.assertIsNone(projection_profile(status, 60))
        status.update(pair_limit_hz=45, display_period_ns=11111111, pair_path_qpc_hz=10000000)
        stage = SimpleNamespace(ask=lambda *_: status)
        self.assertIsNone(measured_profile(stage))
        self.assertEqual(measured_profile(stage, launcher=True)["eye_size"], list(size))
        item["dlss_input_right"] = 920
        self.assertIsNone(projection_profile(status, 60, geometry))
        self.assertIsNone(measured_profile(stage, launcher=True))

    def test_native_pulse_retains_the_requested_tile_and_actual_atlas(self):
        geometry = geometry_for((1792, 2016), 60)
        pulse = dict(dlss=True, renderer=dict(aa=8, dynamic=False, scale=.598), viewport=[0, 0, 2144, 1208],
                     output=dict(requested=.598, count=2, sizes=[3584, 2016, 3584, 2016],
                                 first=[0, 0, 2144, 1208], second=[0, 0, 1072, 1208]))
        self.assertTrue(renderer_profile(pulse, 60, geometry))
        pulse["output"]["sizes"] = [3072, 1728, 3072, 1728]
        self.assertFalse(renderer_profile(pulse, 60, geometry))

    def test_four_looks_use_actual_extent_and_keep_the_original_panel_values(self):
        player = ExtentPlayer()
        before = player.panel.fit.copy()
        player.run_trial(run)
        self.assertEqual(player.panel.fit, before)
        self.assertEqual(player.stage.look.call_count, 4)

    def test_timing_uses_the_full_existing_score_without_any_captures(self):
        player = ExtentPlayer()
        before = player.panel.fit.copy()
        player.run_trial(lambda stage: run(stage, timing=True))
        result = json.loads((player.stage.folder / "extent-performance.json").read_text(encoding="utf-8"))
        self.assertEqual([row["phase"] for row in result["sections"]], ["still", "turn"])
        self.assertTrue(all(row["score"]["cadence_screen"] for row in result["sections"]))
        self.assertFalse(player.stage.look.called)
        self.assertFalse(player.stage.picture.called)
        self.assertEqual(player.panel.fit, before)

    def test_missing_mip_extra_invalidates_the_extent_before_any_look(self):
        player = ExtentPlayer()
        player.extra = 0
        before = player.panel.fit.copy()
        with self.assertRaisesRegex(Failed, "valid DLSS, copy and mip bias"):
            player.run_trial(run)
        self.assertFalse(player.stage.look.called)
        self.assertEqual(player.panel.fit, before)

    def test_saved_post_compositor_geometry_detects_a_wrong_right_rect_or_pose(self):
        fov = [-.94, .77, .96, -.96]
        row = dict(name="extent60_0", angles=fov * 2)
        geometry = (1792, 2016)
        views = [dict(eye=i, imageArrayIndex=i, layer=0, imageRect=[0, 0, *geometry],
                      position=[(.063 * i) - .0315, 1.7, 0], orientation=[0, 0, 0, 1], fovRadians=fov) for i in range(2)]
        capture = dict(capturePoint="post_compositor", layerCount=1, width=2064, height=2208,
                       views=[{"fovDeg": [51, 44, 55, -55]}] * 2, submittedProjectionViews=views)
        with patch("clarity_extent_compare.read", return_value=capture):
            reference = verify_capture_geometry(Path(), [row], geometry)
        views[1] = dict(views[1], imageRect=[0, 0, 1536, 1728])
        original = reference[0], [views[0], dict(views[1], imageRect=[0, 0, *geometry])]
        with patch("clarity_extent_compare.read", return_value=capture):
            with self.assertRaisesRegex(Reject, "eye rectangle"):
                verify_capture_geometry(Path(), [row], geometry, original)
            views[1] = dict(views[1], imageRect=[0, 0, *geometry], position=[.08, 1.7, 0])
            with self.assertRaisesRegex(Reject, "pose"):
                verify_capture_geometry(Path(), [row], geometry, original)
