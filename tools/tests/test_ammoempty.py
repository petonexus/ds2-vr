"""The empty-trigger trial requires both native stock and the right OpenXR controller."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_ammo import EmptyPlayer, HeldPlayer, ReloadGatePlayer
import stage
import trial


class EmptyTrigger(unittest.TestCase):
    def test_a_naturally_empty_gun_cannot_prove_the_reload_gate(self):
        player = ReloadGatePlayer()
        player.refuse, player.refusals = False, 7
        with self.assertRaisesRegex(stage.Unknown, "refusal counter did not increase"):
            trial.load("reloadgate")(player.stage)
        self.assertEqual((player.shots, player.loaded, player.reserve), (3, 0, 2))

    def test_the_empty_watch_does_not_skip_a_short_native_reload(self):
        player = ReloadGatePlayer()
        player.brief_reload = True
        with self.assertRaisesRegex(stage.Failed, "no native reload before B"):
            trial.load("reloadgate")(player.stage)
        self.assertEqual((player.shots, player.loaded, player.reserve), (3, 0, 2))

    def test_a_native_refusal_with_empty_stock_is_followed_by_one_button_reload(self):
        player = ReloadGatePlayer()
        trial.load("reloadgate")(player.stage)
        self.assertEqual((player.refusals, player.shots, player.loaded, player.reserve), (1, 3, 2, 0))
        self.assertFalse(player.drawn)

    def test_an_ammunition_mode_change_is_not_evidence_of_consumption_or_dry_fire(self):
        player = EmptyPlayer()
        player.fault = "another_mode"
        with self.assertRaisesRegex(stage.Unknown, "ammunition mode"):
            trial.load("ammoempty")(player.stage)
        self.assertEqual((player.shots, player.dry), (1, 0))

    def test_one_held_trigger_tracks_end_and_transfer_on_the_same_long_gun(self):
        for reload in (False, True):
            p = HeldPlayer()
            p.auto = reload
            trial.load("ammoheld")(p.stage)
            self.assertEqual((p.shots, p.ends, p.slot), (3, 1, 4))
            self.assertTrue(p.stage.context["restore_private_scene"])
            self.assertFalse(p.pulled)
        for fault, failure in (("no_end", stage.Failed), ("single", stage.Unknown)):
            p = HeldPlayer()
            p.fault = fault
            with self.assertRaises(failure):
                trial.load("ammoheld")(p.stage)
            self.assertFalse(p.pulled)
            self.assertFalse(p.drawn)

    def test_three_long_gun_magazines_verify_zero_before_dry_pulls(self):
        p = HeldPlayer()
        trial.load("ammolongempty")(p.stage)
        self.assertEqual((p.shots, p.ends, p.dry, p.slot), (9, 3, 2, 4))
        self.assertTrue(p.stage.context["restore_private_scene"])
        self.assertFalse(p.pulled)
        self.assertFalse(p.drawn)

    def test_only_a_witnessed_extra_reserve_can_extend_the_dry_fire_observation(self):
        p = HeldPlayer()
        p.supplies = 1
        trial.load("ammofeed")(p.stage)
        self.assertEqual((p.shots, p.ends, p.dry, p.slot), (12, 4, 2, 4))
        self.assertTrue(p.stage.context["restore_private_scene"])
        for vanish in (True, False):
            p = HeldPlayer()
            p.supplies = 4
            old = p.stage.ask.side_effect

            def without_transfer(*words):
                reply = old(*words)
                if vanish and words == ("gun", "ammo") and p.shots >= 9:
                    reply["reserve"] = 0
                return reply

            p.stage.ask.side_effect = without_transfer
            with self.assertRaises(stage.Unknown):
                trial.load("ammofeed")(p.stage)
            self.assertEqual((p.shots, p.dry, p.slot), (9 if vanish else 18, 0, 4))
            self.assertFalse(p.pulled)

    def test_sixth_partial_magazine_still_needs_a_matching_reserve_transfer(self):
        p = HeldPlayer()
        p.supplies, p.last_supply = 3, 2
        trial.load("ammofeed")(p.stage)
        self.assertEqual((p.shots, p.ends, p.dry, p.slot), (17, 6, 2, 4))
        self.assertFalse(p.pulled)

    def test_next_fresh_pull_after_waiting_fires_once(self):
        p = HeldPlayer()
        trial.load("ammogate")(p.stage)
        self.assertEqual((p.shots, p.ends, p.slot), (4, 1, 4))

    def test_holding_past_the_reload_does_not_count_an_extra_round_as_success(self):
        p = HeldPlayer()
        p.fault = "resume"
        with self.assertRaisesRegex(stage.Failed, "fresh pull"):
            trial.load("ammogate")(p.stage)
        self.assertEqual(p.shots, 4)
        self.assertFalse(p.pulled)
        self.assertFalse(p.drawn)

    def test_first_native_refill_still_signals_the_end_of_the_magazine(self):
        for refill in (True, False):
            player = EmptyPlayer()
            player.auto = refill
            trial.load("ammolast")(player.stage)
            self.assertEqual((player.shots, player.ends, player.dry), (3, 1, 0))
            self.assertEqual(player.loaded, 2 if refill else 0)
            self.assertTrue(player.stage.context["restore_private_scene"])
            self.assertFalse(player.drawn)
        for fault in ("early_end", "no_end", "missing_taps"):
            player = EmptyPlayer()
            player.fault = fault
            with self.assertRaises(stage.Failed):
                trial.load("ammolast")(player.stage)
            self.assertFalse(player.drawn)
            self.assertFalse(player.pressed)

    def test_recalled_grenade_is_never_aimed_and_the_original_slot_returns(self):
        player = EmptyPlayer()
        player.slots[4] = (91, "other", 0)
        player.chosen = 91
        player.stock[18] = (3, 2)
        trial.load("ammoempty")(player.stage)
        self.assertEqual((player.chosen, player.slot, player.shots, player.dry), (91, 4, 5, 4))
        self.assertEqual(player.visits, [4, 12, 18, 4])

    def test_native_refill_is_counted_only_after_the_last_shot_and_preserves_the_total(self):
        player = EmptyPlayer()
        player.auto = True
        trial.load("ammoempty")(player.stage)
        self.assertEqual((player.shots, player.loaded, player.reserve, player.dry), (5, 0, 0, 2))
        bad = EmptyPlayer()
        bad.auto, bad.fault = True, "extra"
        with self.assertRaises(stage.Failed):
            trial.load("ammoempty")(bad.stage)
        self.assertEqual(bad.shots, 3)

    def test_holds_and_fresh_pulls_only_after_the_last_round(self):
        player = EmptyPlayer()
        trial.load("ammoempty")(player.stage)
        self.assertTrue(player.stage.context["restore_private_scene"])
        self.assertEqual((player.loaded, player.reserve, player.dry), (0, 0, 4))
        self.assertFalse(player.drawn)

    def test_an_unknown_feed_never_counts_as_empty(self):
        player = EmptyPlayer()
        player.ammo_available = False
        with self.assertRaises(stage.Unknown):
            trial.load("ammoempty")(player.stage)
        self.assertEqual((player.dry, player.shots), (0, 0))

    def test_no_shots_on_a_different_scene_or_without_a_save_copy(self):
        for scene, checksum in (("interior", "f" * 64), ("slope-2", None)):
            player = EmptyPlayer()
            player.stage.context.update(scene=scene, scene_sha256=checksum)
            with self.assertRaises(stage.Broken):
                trial.load("ammoempty")(player.stage)
            self.assertEqual(player.shots, 0)

    def test_a_missing_pulse_or_a_repeating_pulse_fails(self):
        for fault in ("miss", "repeat", "silent", "last"):
            with self.subTest(fault=fault):
                player = EmptyPlayer()
                player.fault = fault
                with self.assertRaises(stage.Failed):
                    trial.load("ammoempty")(player.stage)
                self.assertFalse(player.drawn)
                self.assertFalse(player.pressed)
