"""A comparison never transfers a flat-pad movement across a rope or session boundary."""
from pathlib import Path
import sys
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import rope_trial
import stage


class Strides(unittest.TestCase):
    """Pulls of run S046, 028: the seconds, the height and the mode of three samples each."""

    def bound(self, mode, *rows):
        return rope_trial.strides([{"seconds": at, "body_position": [0, 0, z], "rope_mode": mode} for at, z in rows])

    def test_the_games_own_bound_over_an_edge_is_told_from_a_climb(self):
        self.assertTrue(self.bound(0, (.484, .13), (.625, .18), (.75, .6)))
        self.assertFalse(self.bound(0, (.484, .13), (.532, .17), (.704, .2)))

    def test_a_step_up_a_wall_is_no_bound(self):
        self.assertFalse(self.bound(1, (.3, 0), (.4, .29)))


class FlatRope(unittest.TestCase):
    def setUp(self):
        self.stage = mock.create_autospec(stage.Stage, instance=True)
        self.stage.context = {"scene": "slope-2", "scene_sha256": "fixture"}
        self.clock = 0
        self.axis = 0
        self.y = 0.0
        self.attached = 123
        self.xr_time = None
        self.stage.eyes.side_effect = self.xr_started
        self.stage.ask.side_effect = self.ask
        self.stage.clock = lambda: self.clock
        self.stage.pause = self.wait
        self.stage.until.side_effect = lambda _, test, seconds: test()

    def xr_started(self):
        self.xr_time = self.clock

    def wait(self, seconds):
        self.clock += seconds
        if self.axis:
            self.y += .21

    def ask(self, *words, **kwargs):
        if words == ("vr", "status"):
            return dict(state="off")
        if words == ("gun", "construction", "climb"):
            return dict(ok=True, action=11, rope=True, rope_vertical=False,
                        attached_number=self.attached, body_position=[1, self.y, 2])
        if words == ("pad", "status"):
            return dict(xr=self.xr_time is not None, connected=True, polls=round(100 * self.clock), lx=0, ly=self.axis,
                        rx=0, ry=0, buttons=0, lt=0, rt=0)
        if words[0] == "pad":
            self.axis = int(words[1][3:]) if words[1].startswith("ly=") else 0
        return dict(ok=True)

    def test_only_measures_movement_on_the_same_grounded_attachment_then_restores_xr(self):
        report = rope_trial.flat_baseline(self.stage, self.ask("gun", "construction", "climb"))
        self.assertGreater(report["distance_m"], .12)
        self.assertEqual(len(report["trace"]), 1)
        self.assertEqual(len(report["coast"]), 5)
        self.assertTrue(all(v["pad"]["ly"] == 0 for v in report["coast"]))
        self.assertEqual(report["pause_drift_m"], 0)
        self.assertEqual(report["rest_drift_m"], 0)
        self.assertEqual(self.axis, 0)
        self.stage.neutral.assert_called_once()
        self.assertGreaterEqual(self.clock - self.xr_time, .6)
        self.assertTrue(report["xr_return"]["pad"]["xr"])
        self.assertEqual(report["xr_return"]["climb"]["attached_number"], 123)
        self.stage.eyes.assert_called_once()

    def test_no_inertia_result_if_the_anchor_changes_after_release(self):
        def wait(seconds):
            self.wait(seconds)
            if self.y and not self.axis:
                self.attached += 1

        self.stage.pause = wait
        report = rope_trial.flat_baseline(self.stage, self.ask("gun", "construction", "climb"))
        self.assertIn("interrupted", report)
        self.assertNotIn("pause_drift_m", report)
        self.stage.eyes.assert_called_once()

    def test_change_during_handoff_cancels_without_moving(self):
        start = self.ask("gun", "construction", "climb")
        self.attached += 1
        report = rope_trial.flat_baseline(self.stage, start)
        self.assertNotIn("distance_m", report)
        self.assertFalse(any(c.args[1].startswith("ly=") for c in self.stage.ask.call_args_list))
        self.stage.eyes.assert_called_once()

    def test_an_unknown_slope_or_noncopy_never_hands_over_the_controller(self):
        start = self.ask("gun", "construction", "climb")
        rope_trial.flat_baseline(self.stage, start | {"rope_vertical": True})
        rope_trial.flat_baseline(self.stage, start | {"attached_number": None})
        self.stage.context.clear()
        rope_trial.flat_baseline(self.stage, start)
        self.stage.ask.assert_not_called()
