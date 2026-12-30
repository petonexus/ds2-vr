"""Run the private xr-sim script against a fake panel and actual Stage method signatures."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_wrist_locale import LocalePlayer
import stage
import trial


class WristLocaleTrial(unittest.TestCase):
    def test_switches_inside_vr_and_restores_a_previous_marked_sheet_and_language(self):
        player = LocalePlayer()
        player.panel.language = "pt-BR"
        trial.load("wristlocale")(player.stage)
        player.stage.sim.assert_any_call("trigger r 1")
        self.assertEqual(player.panel.language, "pt-BR")
        self.assertEqual(player.panel.data["title"], "Prior sheet")
        self.assertEqual(player.panel.data["items"][0]["mark"], "ok")
        self.assertIsNone(player.panel.selected)
        self.assertFalse(player.panel.open)

    def test_a_fake_language_change_with_the_same_live_copy_fails_and_restores(self):
        player = LocalePlayer()
        player.panel.ignore_language = True
        with self.assertRaisesRegex(stage.Failed, "the VR language row changes"):
            trial.load("wristlocale")(player.stage)
        self.assertEqual(player.panel.data["title"], "Prior sheet")
        self.assertIsNone(player.panel.selected)

    def test_a_clipped_checklist_row_fails_before_marking(self):
        player = LocalePlayer()
        player.panel.cut_last = True
        with self.assertRaisesRegex(stage.Failed, "entire checklist row"):
            trial.load("wristlocale")(player.stage)
        self.assertFalse(player.panel.open)

    def test_a_reported_open_panel_without_a_submitted_checklist_layer_fails(self):
        player = LocalePlayer()
        player.panel_layer = False
        with self.assertRaisesRegex(stage.Failed, "the compositor submits the rehearsal"):
            trial.load("wristlocale")(player.stage)
        self.assertFalse(player.panel.open)

    def test_new_quads_with_old_reader_ticks_do_not_pass(self):
        player = LocalePlayer()
        player.stale_reads = True
        with self.assertRaisesRegex(stage.Failed, "fresh native monitor read"):
            trial.load("wristlocale")(player.stage)
        self.assertEqual(player.panel.language, "en")

    def test_no_native_orders_is_unknown_and_restores_after_both_languages(self):
        player = LocalePlayer()
        player.has_orders = False
        with self.assertRaisesRegex(stage.Unknown, "revealed order"):
            trial.load("wristlocale")(player.stage)
        self.assertEqual(player.panel.language, "en")
        self.assertEqual(player.panel.data["title"], "Prior sheet")

    def test_missing_destinations_and_different_cargo_are_inconclusive(self):
        for field, replacement, why in (("destinations", 0, "destination"), ("weight_kg", 50, "changed"),
                                        ("warning_at_kg", 46, "changed"), ("weight_state", 0, "changed"),
                                        ("weight_state", None, "changed")):
            with self.subTest(field=field):
                player = LocalePlayer()
                answer = player.stage.ask.side_effect

                def changed(*words, **kwargs):
                    row = answer(*words, **kwargs)
                    details = row.get("wrist_monitor", {}).get("last_details")
                    if details:
                        details["destinations"] = 1
                        if details["language"] == "pt-BR":
                            details[field] = replacement
                    return row

                player.stage.ask.side_effect = changed
                with self.assertRaisesRegex(stage.Unknown, why):
                    trial.load("wristlocale")(player.stage)
                self.assertEqual(player.panel.language, "en")
                self.assertIsNone(player.panel.selected)
