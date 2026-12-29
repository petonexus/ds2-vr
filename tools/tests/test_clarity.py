"""Changing an input slider is insufficient evidence that either eye used the requested raster."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage
import trial
from fake_clarity import ClarityPlayer


class Clarity(unittest.TestCase):
    def setUp(self):
        self.player = ClarityPlayer()
        self.fit = self.player.panel.fit
        self.fit.update(render_scale_percent=75, sharpness_percent=80)
        self.original = dict(self.fit)

    def run_trial(self):
        try:
            trial.load("clarity")(self.player.stage)
        finally:
            self.assertEqual(self.fit, self.original)

    def test_control_repeats_and_full_size_brackets(self):
        self.run_trial()
        records = self.player.stage.note.call_args.kwargs["clarity"]
        self.assertEqual([r["scale"] for r in records], [60, 60, 65, 60, 70, 60])
        self.assertEqual([r["input"][0] for r in records], [920, 920, 992, 920, 1072, 920])
        self.assertEqual(len(self.player.stage.look.call_args_list), 6)
        self.assertEqual(records[0]["capture"], [2064, 2208])
        for call in self.player.stage.look.call_args_list:
            self.assertEqual(call.kwargs, {"full": True})

    def test_rejects_an_old_tile_a_changed_transfer_or_an_unfiltered_copy(self):
        for corrupt in (lambda d: d.update(dlss_input_right=920),
                        lambda d: d.update(dlss_input_height=1040),
                        lambda d: d.update(native="shared"),
                        lambda d: d.update(pose="wrong_lease"),
                        lambda d: d["eye_copy"].update(transfer="pq_2020"),
                        lambda d: d["eye_copy"].update(pixel_matched=False),
                        lambda d: d["eye_copy"].update(detail_percent=0),
                        lambda d: d.update(eye_copy=None)):
            with self.subTest(corrupt=corrupt):
                self.player.mutate = lambda scale, latest: scale == 65 and corrupt(latest)
                with self.assertRaises((stage.Failed, stage.Unknown)):
                    self.run_trial()

    def test_movement_or_stale_submission_invalidates_the_comparison(self):
        def stale(scale, latest):
            if scale == 70:
                latest["publication"] = 1
        self.player.mutate = stale
        with self.assertRaises((stage.Failed, stage.Unknown)):
            self.run_trial()
        def move(scale, latest):
            if scale == 65:
                self.player.where[0] += .5
        self.player.mutate = move
        with self.assertRaises((stage.Failed, stage.Unknown)):
            self.run_trial()

    def test_distinguishes_the_compositor_size_from_the_submitted_eye_rect(self):
        self.player.rect = [0, 0, 2064, 2208]
        with self.assertRaisesRegex(stage.Unknown, "submitted"):
            self.run_trial()

    def test_the_soft_picture_behind_the_eyes_changes_nothing_but_one_over_them_does(self):
        eyes, quad = dict(type="projection", layerFlags=0), dict(type="quad", layerFlags=0)
        self.player.layers = [quad, eyes]
        self.run_trial()
        for over in ([eyes, quad], [dict(quad, layerFlags=2), eyes], [quad, eyes, quad]):
            with self.subTest(over=over):
                self.player.layers = over
                with self.assertRaisesRegex(stage.Unknown, "projection"):
                    self.run_trial()

    def test_capture_error_still_restores_both_controls(self):
        self.player.stage.look.side_effect = RuntimeError("capture failed")
        with self.assertRaisesRegex(RuntimeError, "capture failed"):
            self.run_trial()
