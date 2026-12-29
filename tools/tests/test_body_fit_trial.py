import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[i]) for i in (1, 0)]

from fake_body_fit import BodyFitPlayer
import stage
import trial


class BodyFitTrial(unittest.TestCase):
    def test_repeats_reference_and_restores_fit_in_each_posture(self):
        for scene in ("open-ground", "vehicle", "interior"):
            with self.subTest(scene=scene):
                player = BodyFitPlayer(scene)
                original = dict(player.panel.fit)
                trial.load("bodyfit")(player.stage)
                self.assertEqual(player.recenter_hits, 2)
                self.assertEqual(player.panel.fit, original)
                self.assertTrue(player.stage.look.called)

    def test_keeps_eye_height_while_nodding_and_moves_when_leaning(self):
        for fault, reason in (("nod_loses_height", "pitch alone"), ("head_ignores_lean", "tracked lean")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, reason):
                trial.load("bodyfit")(BodyFitPlayer(fault=fault).stage)

    def test_a_picture_of_another_pose_cannot_certify_the_measured_one(self):
        for scene in ("open-ground", "interior"):
            with self.subTest(scene=scene), self.assertRaisesRegex(stage.Unknown, "look_72 picture was not drawn for the measured head"):
                trial.load("bodyfit")(BodyFitPlayer(scene, fault="old_picture").stage)
        with self.assertRaisesRegex(stage.Unknown, "front picture was not drawn for the measured head"):
            trial.load("bodyfit")(BodyFitPlayer(fault="no_record").stage)

    def test_a_menu_over_the_picture_does_not_pass_as_the_measured_posture(self):
        with self.assertRaisesRegex(stage.Failed, "same first-person posture"):
            trial.load("bodyfit")(BodyFitPlayer(fault="menu_after_picture").stage)

    def test_keeps_the_wrists_under_fixed_tracked_hands(self):
        with self.assertRaisesRegex(stage.Failed, "fixed controllers"):
            trial.load("bodyfit")(BodyFitPlayer(fault="hand_loses_reference").stage)

    def test_averaging_cannot_hide_a_shoulder_above_the_eye(self):
        player = BodyFitPlayer(scene="interior", fault="shoulder_above_eye")
        with self.assertRaisesRegex(stage.Failed, "each shoulder stands below the eyes"):
            trial.load("bodyfit")(player.stage)

    def test_parked_truck_uses_the_native_chassis_reference(self):
        with self.assertRaisesRegex(stage.Failed, "native truck remains parked"):
            trial.load("bodyfit")(BodyFitPlayer(scene="vehicle", fault="drifting_cab").stage)

    def test_recenter_confirmation_needs_a_rigid_pose_and_fit_can_be_restored_on_failure(self):
        with self.assertRaisesRegex(stage.Failed, "recenter restores"):
            trial.load("bodyfit")(BodyFitPlayer(fault="label_only").stage)
        with self.assertRaisesRegex(stage.Failed, "start from the shifted tracked pose"):
            trial.load("bodyfit")(BodyFitPlayer(fault="small_motion_lost").stage)
        player = BodyFitPlayer(scene="interior", fault="wrong_fit")
        original = dict(player.panel.fit)
        with self.assertRaisesRegex(stage.Failed, "active height fit"):
            trial.load("bodyfit")(player.stage)
        self.assertEqual(player.panel.fit, original)
