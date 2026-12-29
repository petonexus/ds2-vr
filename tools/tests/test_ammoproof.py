"""Exercise the official ammo trial with an independently modelled fake game."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_ammo import AmmoPlayer
import stage
import trial


class AmmoProof(unittest.TestCase):
    def run_trial(self, player):
        try:
            trial.load("ammoproof")(player.stage)
        finally:
            self.assertFalse(player.drawn)
            self.assertFalse(player.pressed)

    def test_both_reload_routes_and_cancel_have_independent_native_evidence(self):
        player = AmmoPlayer()
        self.run_trial(player)
        evidence = next(call.kwargs["native_ammo"] for call in player.stage.note.call_args_list if "native_ammo" in call.kwargs)
        for name in ("before_button", "before_gesture", "after_gesture"):
            with self.subTest(shot=name):
                self.assertEqual(evidence[name]["after"]["loaded"], evidence[name]["before"]["loaded"] - 1)
        control, gesture = (evidence[name] for name in ("button", "completed_lift"))
        for phase in (control, gesture):
            self.assertEqual(phase["native_states"], [4, 8, 4])
            self.assertEqual(phase["after"]["loaded"], phase["before"]["loaded"] + 1)
            self.assertEqual(phase["after"]["reserve"], phase["before"]["reserve"] - 1)
            self.assertIn([True, False], phase["native_parts"])
        self.assertEqual(control["reload_request_edges"], [])
        self.assertEqual(len(gesture["reload_request_edges"]), 1)
        cancelled = evidence["cancelled_lift"]
        self.assertEqual(cancelled["native_states"], [4])
        self.assertEqual(cancelled["reload_request_edges"], [])
        self.assertEqual(cancelled["before"]["loaded"], cancelled["after"]["loaded"])
        self.assertEqual(player.shots, 3)

    def test_native_animation_with_fake_stock_transfer_fails(self):
        player = AmmoPlayer()
        player.refill = lambda: setattr(player, "loaded", player.capacity)
        with self.assertRaisesRegex(stage.Failed, "stock transfer"):
            self.run_trial(player)

    def test_native_acceptance_does_not_prove_gesture_dispatch(self):
        player = AmmoPlayer()
        player.record_reload = lambda: None
        with self.assertRaisesRegex(stage.Failed, "dispatched reload"):
            self.run_trial(player)

    def test_more_than_one_gesture_request_fails(self):
        player = AmmoPlayer()
        pulse = player.record_reload
        player.record_reload = lambda: (pulse(), pulse())
        with self.assertRaisesRegex(stage.Failed, "dispatched reload"):
            self.run_trial(player)

    def test_a_gesture_request_that_stays_pressed_after_reload_fails(self):
        player = AmmoPlayer()
        player.record_reload = lambda: player.gun_controls.append([player.tick(), 128])
        with self.assertRaisesRegex(stage.Failed, "release the dispatched reload"):
            self.run_trial(player)

    def test_releasing_before_insertion_must_not_begin_native_reload(self):
        player = AmmoPlayer()
        real_release = player.magazine_grip

        def accepts_early(pressure):
            began = player.magazine_start
            real_release(pressure)
            if began and not pressure:
                player.tap_b(90)

        player.magazine_grip = accepts_early
        with self.assertRaisesRegex(stage.Failed, "cancelled_lift must stay on aim"):
            self.run_trial(player)

    def test_a_different_copy_of_the_same_weapon_fails(self):
        player = AmmoPlayer()
        refill = player.refill

        def replace():
            refill()
            player.instance += 1

        player.refill = replace
        with self.assertRaisesRegex(stage.Failed, "same native weapon instance"):
            self.run_trial(player)

    def test_unobserved_original_part_is_inconclusive(self):
        player = AmmoPlayer()
        player.parts = [None, False]
        with self.assertRaisesRegex(stage.Unknown, "no original magazine entity"):
            self.run_trial(player)

    def test_long_reload_keeps_request_coverage_despite_busy_control_history(self):
        player = AmmoPlayer()
        tap, answer = player.tap_b, player.answer
        last_tick, bit = 0, 0

        def long_reload(ms):
            tap(ms)
            if player.pending_reload:
                player.reloading_until = player.time + 1.9

        def busy_controls(*words):
            nonlocal last_tick, bit
            while last_tick + 15 <= player.tick():
                last_tick += 15
                bit ^= 16
                previous = player.gun_controls[-1]
                player.gun_controls.append([max(last_tick, previous[0]), (previous[1] & 128) | bit])
            return answer(*words)

        player.tap_b = long_reload
        player.stage.ask.side_effect = busy_controls
        self.run_trial(player)
        evidence = next(call.kwargs["native_ammo"] for call in player.stage.note.call_args_list if "native_ammo" in call.kwargs)
        self.assertEqual(evidence["button"]["reload_request_edges"], [])
        self.assertEqual(len(evidence["completed_lift"]["reload_request_edges"]), 1)

    def test_history_gap_cannot_pass_a_gesture(self):
        player = AmmoPlayer()
        pulse = player.record_reload
        player.record_reload = lambda: [pulse() for _ in range(33)]
        with self.assertRaisesRegex(stage.Unknown, "history lost the start"):
            self.run_trial(player)

    def test_probe_or_stock_absence_is_inconclusive(self):
        for absence in ("ammo_available", "reserve"):
            with self.subTest(absence=absence):
                player = AmmoPlayer()
                setattr(player, absence, 0)
                with self.assertRaises(stage.Unknown):
                    self.run_trial(player)
