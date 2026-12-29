"""Adversarial cases for the private visor catalog trial."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_wrist_plans import RehearsalPlayer
import stage
import trial


class WristPlansTrial(unittest.TestCase):
    def test_the_real_stage_sequence_preserves_the_ordinary_file_and_language(self):
        player = RehearsalPlayer()
        before = player.ordinary.read_bytes()
        trial.load("wristplans")(player.stage)
        self.assertEqual(player.ordinary.read_bytes(), before)
        self.assertEqual(player.panel.language, "en")
        self.assertIsNone(player.panel.plan)
        self.assertFalse(player.panel.open)

    def test_a_visually_truncated_picker_fails_with_the_correct_reported_count(self):
        player = RehearsalPlayer()
        player.panel.hide_last = True
        with self.assertRaisesRegex(stage.Failed, "entire checklist row or control rehearsal"):
            trial.load("wristplans")(player.stage)
        self.assertIsNone(player.panel.plan)

    def test_a_missing_middle_sheet_row_cannot_hide_behind_a_correct_title_and_count(self):
        player = RehearsalPlayer()
        panel = player.panel
        original = panel.answer

        def omit(words):
            if (panel.plan and panel.plan["id"] == "construction" and panel.language == "pt-BR"
                    and words == ("where", "check.4")):
                return {"ok": False}
            return original(words)

        panel.answer = omit
        with self.assertRaisesRegex(stage.Failed, "entire checklist row or control check.4"):
            trial.load("wristplans")(player.stage)
        self.assertEqual(panel.language, "en")
        self.assertIsNone(panel.plan)

    def test_lost_marks_fail_even_if_the_right_list_title_returns(self):
        player = RehearsalPlayer()
        player.panel.drop_result = True
        with self.assertRaisesRegex(stage.Failed, "kept result"):
            trial.load("wristplans")(player.stage)
        self.assertEqual(player.panel.language, "en")
        self.assertIsNone(player.panel.plan)

    def test_outside_the_trial_evidence_tree_no_catalog_can_be_installed(self):
        player = RehearsalPlayer()
        player.stage.folder = player.stage.sim_folder
        with self.assertRaisesRegex(stage.Broken, "private trial evidence"):
            trial.load("wristplans")(player.stage)
        self.assertFalse(player.panel.choices)

    def test_a_headset_runtime_is_refused_before_loading_a_catalog(self):
        player = RehearsalPlayer()
        player.runtime["headset"] = True
        with self.assertRaisesRegex(stage.Broken, "private simulator runtime"):
            trial.load("wristplans")(player.stage)
        self.assertFalse(player.panel.choices)
