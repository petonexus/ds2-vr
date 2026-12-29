"""The alternate magazine trial uses offered slots and restores the same copy of the weapon."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_ammo import AmmoPartPlayer, ForeEndPlayer
import stage
import trial


class AmmoPart(unittest.TestCase):
    def run_trial(self, player):
        try:
            trial.load("ammopart")(player.stage)
        finally:
            self.assertEqual(player.slot, 4)
            self.assertFalse(player.drawn)
            self.assertFalse(player.pressed)

    def test_the_other_model_is_tested_and_the_exact_original_slot_returns(self):
        player = AmmoPartPlayer()
        self.run_trial(player)
        self.assertEqual(player.visits, [4, 12, 18, 4])  # slot 18 has the same model as the original
        self.assertEqual(player.stock[12], (7, 18))
        self.assertEqual((player.loaded, player.reserve), (8, 20))
        self.assertEqual(player.shots, 3)

    def test_no_native_part_after_a_button_probe_keeps_original_stock(self):
        player = AmmoPartPlayer()
        player.slots[12] = (47, "long", 0)
        with self.assertRaisesRegex(stage.Unknown, "confirmed original magazine"):
            self.run_trial(player)
        self.assertEqual(player.shots, 1)
        self.assertEqual(player.stock[12], (8, 19))
        self.assertEqual((player.loaded, player.reserve), (8, 20))

    def test_an_automatic_weapon_still_uses_single_round_probes(self):
        player = AmmoPartPlayer()
        player.automatic = True
        self.run_trial(player)
        self.assertEqual(player.shots, 3)
        self.assertEqual(player.stock[12], (7, 18))

    def test_a_part_that_appears_only_during_native_reload_is_proven(self):
        player = AmmoPartPlayer()
        player.parts_only_during_reload = True
        self.run_trial(player)
        self.assertEqual(player.visits, [4, 12, 18, 4])
        self.assertEqual(player.shots, 4)
        self.assertEqual(player.stock[12], (7, 17))
        self.assertEqual((player.loaded, player.reserve), (8, 20))

    def test_a_part_must_be_observed_during_native_reload(self):
        player = AmmoPartPlayer()
        player.parts_during_reload = False
        with self.assertRaisesRegex(stage.Unknown, "no original magazine entity"):
            self.run_trial(player)
        self.assertEqual(player.visits, [4, 12, 18, 4])

    def test_other_scenes_cannot_change_selection(self):
        player = AmmoPartPlayer()
        player.stage.context["scene"] = "open-ground"
        with self.assertRaisesRegex(stage.Broken, "slope-2 sandbox"):
            self.run_trial(player)
        player.stage.weapon.assert_not_called()

class ForeEnd(unittest.TestCase):
    def test_the_long_gun_uses_the_fore_end_and_restores_the_initial_slot(self):
        player = ForeEndPlayer()
        trial.load("twohand_long")(player.stage)
        self.assertEqual(player.visits, [4, 12, 18, 4])
        self.assertEqual(player.stock[12], (7, 20))
        self.assertEqual(player.shots, 1)
        self.assertFalse(player.drawn)

    def test_a_hand_beside_a_long_gun_must_not_aim(self):
        player = ForeEndPlayer()
        player.grabby = True
        with self.assertRaisesRegex(stage.Failed, "beside_the_gun_is_far"):
            trial.load("twohand_long")(player.stage)
        self.assertEqual(player.slot, 4)
        self.assertFalse(player.drawn)
        self.assertEqual(player.shots, 0)

    def test_aim_must_follow_the_displaced_fore_end(self):
        player = ForeEndPlayer()
        player.fixed_axis = True
        with self.assertRaisesRegex(stage.Failed, "leads the barrel right and up"):
            trial.load("twohand_long")(player.stage)
        self.assertEqual(player.slot, 4)
        self.assertFalse(player.drawn)

    def test_a_measured_transfer_keeps_one_fire_edge(self):
        player = ForeEndPlayer()
        trial.load("twohand_transfer")(player.stage)
        self.assertEqual(player.shots, 1)
        self.assertEqual(player.slot, 4)
        self.assertFalse(player.drawn)

    def test_a_second_native_request_during_held_trigger_is_a_failure(self):
        player = ForeEndPlayer()
        player.repeat_on_transfer = True
        with self.assertRaisesRegex(stage.Failed, "one accepted trigger edge"):
            trial.load("twohand_transfer")(player.stage)
        self.assertFalse(player.drawn)

    def test_native_aim_cannot_drop_under_a_continuous_trigger_after_grip_opens(self):
        player = ForeEndPlayer()
        player.drops_aim_on_transfer = True
        with self.assertRaisesRegex(stage.Failed, "native aim persists"):
            trial.load("twohand_transfer")(player.stage)
        self.assertFalse(player.drawn)

    def test_trigger_ending_before_the_support_break_is_inconclusive(self):
        player = ForeEndPlayer()
        player.trigger_ends_first = True
        with self.assertRaisesRegex(stage.Unknown, "no continuous physical trigger"):
            trial.load("twohand_transfer")(player.stage)
        self.assertFalse(player.drawn)

    def test_absent_model_158_is_inconclusive(self):
        player = ForeEndPlayer()
        player.slots[12] = (47, "long", 1)
        with self.assertRaisesRegex(stage.Unknown, "model 158"):
            trial.load("twohand_long")(player.stage)
        self.assertEqual(player.shots, 0)
        self.assertEqual(player.slot, 4)
        self.assertFalse(player.drawn)
