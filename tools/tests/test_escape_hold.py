"""A press, an active hold, an accepted move and a release are four independent observations."""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import figures_way
import gpu_meter
import stage as stages
import trial


class Held:
    def __init__(self, fault=""):
        self.fault, self.now, self.buttons, self.sent = fault, 0., [], None
        self.moving, self.metres = False, 0.
        self.back, self.retreats = False, []
        self.punch, self.writes = int(fault == "enabled"), []
        self.balancing = False
        self.braced_at, self.first_touch, self.moving_at_b = None, None, []
        self.stage = s = mock.create_autospec(stages.Stage, instance=True)
        s.pid, s.first = 100, {"runtime": "xr-sim", "sim_pid": 100}
        s.sim_folder = Path("dummy-copy")
        s.folder = s.sim_folder / "trials" / "001-escapehold"
        s.context, s.reload, s.clock = {"scene": "vehicle"}, mock.Mock(), lambda: self.now
        s.pause.side_effect, s.stick.side_effect = self.wait, self.stick
        s.ask.side_effect, s.press.side_effect = self.ask, self.press
        s.sim.side_effect = self.sim
        s.neutral.side_effect = lambda: self.stick(0, 0)
        def stop(why): raise stages.Unknown(why)
        def bad(why): raise stages.Broken(why)
        def check(ok, why):
            if not ok: raise stages.Failed(why)
        s.unknown.side_effect, s.broken.side_effect, s.expect.side_effect = stop, bad, check

    def stick(self, x, y):
        self.moving, self.back = y > 0, y < 0
        if self.back: self.retreats.append(self.now - self.sent)

    def sim(self, *commands):
        if commands == ("trigger l 1", "trigger r 1"):
            self.balancing = True
            self.braced_at = self.metres

    def wait(self, seconds):
        self.now += seconds
        if self.back and self.fault != "no walk" and self.now - self.sent >= 2.1:
            self.metres -= 1.6 * seconds
        if self.moving:
            self.metres += 3 * seconds
            if self.fault == "carried" and self.sent is not None: self.metres += 8

    def row(self, stage):
        x = 2440. if self.fault == "elsewhere" else 2365.5
        return [0] * 14 + [-.707, -.707] + [0] * 4 + [x + .76 * self.metres, 669. - .65 * self.metres, 107.] + [0] * 9

    def press(self, name, duration):
        assert name == "b" and self.ask("arms").get("clung") is True
        self.buttons.append(name)
        self.moving_at_b.append(self.moving)
        self.sent = self.now
        self.up = self.now + duration / 1000

    def ask(self, *words, patience=20):
        since = self.now - self.sent if self.sent is not None else -1.
        seen = since >= .02
        down = self.sent is not None and self.now < self.up and self.fault != "lost"
        released = self.fault != "stuck" and seen and since >= .09
        animates = self.fault in ("swing", "no walk", "regrab", "held swing", "extra move", "stale swing", "late swing")
        swing = animates and seen and (since < 2.1 or self.fault == "late swing")
        if animates:
            released = since >= 1.05 and self.fault != "held swing"
        if self.fault == "regrab" and since >= 1.4:
            released = False
        falling = self.fault == "fall" and self.first_touch is not None and self.now < self.first_touch + 3.
        if words == ("panel",): return {"fit": {"punch_on_b": self.punch}}
        if words[:3] == ("panel", "set", "punch_on_b"):
            self.writes.append(int(words[3]))
            self.punch = int(words[3])
            return {"ok": True}
        if words == ("arms",):
            if self.metres >= 15 and self.first_touch is None: self.first_touch = self.now
            falling = self.fault == "fall" and self.first_touch is not None and self.now < self.first_touch + 3.
            filtered = seen and self.fault == "filtered"
            move = seen and self.fault != "no move" and not filtered
            current = {"count": 3 + int(move) + int(self.fault == "extra move" and since >= .6),
                       "native": 1 if self.fault == "combo" else 4,
                       "tick": round(1000 * self.sent) + 20 if move else 0,
                       "gate": {"chosen": int(seen), "filtered": int(filtered), "last": 1 if filtered else 4,
                                "restricted": int(seen and not self.punch), "unreadable": 0}}
            held = {"action": 12 if falling else 18 if swing else 1}
            if self.fault != "no context":
                guard = "00000400" if falling and self.balancing else "00000000"
                held["flags"] = " ".join(["00000000"] * 4 + [guard] + ["00000000"] * 4)
            sample = {"held": held, "held_at": round(1000 * self.now), "melee": current, "sampled": round(90 * self.now)}
            if not (released and self.fault == "stale"):
                sample["clung"] = self.fault != "never" and self.metres >= 15 and not released
            return sample
        if words == ("vr", "status"):
            eyes = self.fault != "screen" or self.metres < 6
            pairs = round(30 * (self.sent + .7 if self.fault == "stale swing" and since >= .7 else self.now))
            return {"state": "eyes" if eyes else "screen", "first_person": eyes, "pairs": pairs, "sample_tick_ms": round(1000 * self.now),
                    "blow_escape": 12 + int(seen and self.fault != "blocked")}
        if words == ("pad", "status"):
            return {"buttons": 0x2000 if down else 0, "lt": 255 if self.balancing else 0,
                    "ly": 32767 if self.moving else -28000 if self.back else 0,
                    "rt": 255 if self.balancing and self.fault != "no trigger" else 0}
        if words == ("balance",):
            if self.fault == "no context":
                raise stages.Broken("optional balance reply unavailable")
            return {"ok": True, "active": self.balancing, "unstable": falling, "left_strap": self.balancing,
                    "right_strap": self.balancing, "left_held": falling and self.balancing, "right_held": False}
        if words == ("vitals",):
            if falling or self.fault == "no context": return {"ok": False}
            return {"ok": True, "breath": {"current": 18.5, "maximum": 100.}, "stamina": {"current": 92.}}
        if words == ("path", "stop"): return {"ok": True}
        raise AssertionError(words)

    def visit(self, control=False, positive=False, balance=False, retreat=False):
        flags = {"DS2VR_TRIAL_RETREAT": str(int(retreat)),
                 "DS2VR_TRIAL_CONTROL": str(int(control)), "DS2VR_TRIAL_POSITIVE": str(int(positive)), "DS2VR_TRIAL_BALANCE": str(int(balance))}
        with mock.patch.dict(os.environ, flags), \
                mock.patch.object(figures_way, "find", return_value=10), \
                mock.patch.object(figures_way, "row", side_effect=self.row), \
                mock.patch.object(gpu_meter, "meter", mock.Mock(read=lambda: {"used_mb": 13000})):
            trial.load("escapehold")(self.stage)
        return {k: v for call in self.stage.note.call_args_list for k, v in call.kwargs.items()}


class EscapeHold(unittest.TestCase):
    def test_brace_before_the_pool_and_take_b_only_during_a_bounded_walk(self):
        game = Held("stuck")
        with self.assertRaises(stages.Unknown): game.visit(balance=True)
        self.assertLess(game.braced_at, 15)
        self.assertTrue(game.moving_at_b[0])
        self.assertLess(game.metres, 19.)
        self.assertFalse(game.moving)
        notes = {k: v for call in game.stage.note.call_args_list for k, v in call.kwargs.items()}
        self.assertTrue(notes["first_touch"]["local"])
        self.assertEqual(notes["first_touch"]["held_at"], round(game.first_touch * 1000))
        self.assertIn("ly", notes["escape_samples"][0])
        late = notes["after_hold"][-1]
        self.assertTrue(4 <= late["seconds"] <= 5 and late["clung"] and not late["b"])
        self.assertEqual(late["ly"], 0)

    def test_falling_is_observed_until_after_four_seconds_without_blind_button_presses(self):
        game = Held("fall")
        with self.assertRaises(stages.Unknown): game.visit(balance=True)
        self.assertFalse(game.buttons)
        notes = {k: v for call in game.stage.note.call_args_list for k, v in call.kwargs.items()}
        self.assertEqual(notes["first_touch"]["action"], 12)
        self.assertEqual(notes["after_hold"][-1]["action"], 1)
        self.assertGreaterEqual(notes["after_hold"][-1]["seconds"], 4.)
        self.assertNotIn("released", notes)

    def test_reports_guard_flags_and_straps_separately_when_vitals_are_unavailable(self):
        game = Held("fall")
        with self.assertRaises(stages.Unknown): game.visit(balance=True)
        notes = {k: v for call in game.stage.note.call_args_list for k, v in call.kwargs.items()}
        self.assertEqual(notes["before_hold"]["breath_current"], 18.5)
        now = notes["escape_samples"][0]
        self.assertEqual((now["lt"], now["rt"]), (255, 255))
        self.assertEqual(now["try_guard"], {"left": False, "right": True})
        self.assertTrue(now["context"]["balance"]["left_held"])
        self.assertFalse(now["context"]["balance"]["right_held"])
        self.assertIsNone(now["context"]["breath_current"])
        self.assertEqual(notes["after_hold"][-1]["context"]["breath_current"], 18.5)
        self.assertNotIn("released", notes)

    def test_optional_readings_do_not_affect_the_proof(self):
        game = Held("no context")
        notes = game.visit()
        self.assertTrue(notes["released"])
        first = notes["escape_samples"][0]
        self.assertIsNone(first["try_guard"])
        self.assertEqual(first["context"], {"balance": None, "breath_current": None})
        self.assertEqual(game.buttons, ["b"])

    def test_waits_through_swing_and_confirms_five_fresh_walking_samples(self):
        game = Held("swing")
        notes = game.visit(balance=True)
        self.assertEqual(game.buttons, ["b"])
        rows = notes["escape_samples"]
        self.assertTrue(any(row["action"] == 18 and row["clung"] and not row["b"] for row in rows))
        self.assertTrue(any(row["action"] == 18 and not row["clung"] and not row["b"] for row in rows))
        walking = rows[-6:]
        self.assertTrue(all(row["action"] == 1 and not row["clung"] and not row["b"] for row in walking))
        for previous, current in zip(walking, walking[1:]):
            self.assertGreaterEqual(current["tick"] - previous["tick"], 100)
            self.assertGreater(current["held_at"], previous["held_at"])
            self.assertGreater(current["pairs"], previous["pairs"])
            self.assertEqual(current["count"], previous["count"])
        self.assertTrue(notes["released"])

    def test_can_walk_away_after_release_and_return_the_stick_to_rest(self):
        game = Held("swing")
        notes = game.visit(balance=True, retreat=True)
        self.assertTrue(notes["released"])
        self.assertEqual(len(game.retreats), 1)
        self.assertGreaterEqual(game.retreats[0], 1.05)
        self.assertEqual(game.buttons, ["b"])
        self.assertGreater(notes["retreat_metres"], .12)
        self.assertFalse(game.back)
        self.assertTrue(all(not r["clung"] and not r["b"] and r["ly"] < 0 for r in notes["escape_samples"][-5:]))

    def test_authorized_stick_movement_without_a_step_cannot_prove_walking(self):
        game = Held("no walk")
        with self.assertRaisesRegex(stages.Unknown, "did not move"): game.visit(balance=True, retreat=True)
        self.assertFalse(game.back)

    def test_a_second_hold_before_walking_fails_the_proof(self):
        game = Held("regrab")
        with self.assertRaisesRegex(stages.Failed, "caught again"):
            game.visit()
        self.assertEqual(game.buttons, ["b"])

    def test_unfinished_or_invalid_swing_ends_without_another_press(self):
        for fault, why in (("held swing", "without returning"), ("late swing", "without returning"),
                           ("extra move", "another move"), ("stale swing", "fresh")):
            game = Held(fault)
            with self.subTest(fault), self.assertRaisesRegex(stages.Unknown, why):
                game.visit()
            self.assertEqual(game.buttons, ["b"])
            notes = {k: v for call in game.stage.note.call_args_list for k, v in call.kwargs.items()}
            self.assertNotIn("released", notes)
            self.assertLessEqual(notes["escape_samples"][-1]["tick"] - round(game.sent * 1000), 3050)

    def test_an_unexpected_drag_aborts_the_advance_and_any_further_presses(self):
        game = Held("carried")
        with self.assertRaisesRegex(stages.Unknown, "limit"): game.visit(balance=True)
        self.assertEqual(game.buttons, ["b"])
        self.assertFalse(game.moving)
        self.assertTrue(game.stage.context["restore_private_scene"])

    def test_balance_requires_both_actual_pad_triggers_during_b(self):
        game = Held()
        notes = game.visit(balance=True)
        self.assertTrue(notes["balance"])
        self.assertTrue(any(row["b"] and row["lt"] == row["rt"] == 255 for row in notes["escape_samples"]))
        game.stage.neutral.assert_called()
        failed = Held("no trigger")
        with self.assertRaises(stages.Unknown): failed.visit(balance=True)
        self.assertFalse(failed.buttons)
        failed.stage.neutral.assert_called()

    def test_keep_the_game_choice_even_if_the_gate_refuses_it(self):
        game = Held("filtered")
        with self.assertRaises(stages.Unknown):
            game.visit()
        notes = {k: v for call in game.stage.note.call_args_list for k, v in call.kwargs.items()}
        self.assertTrue(any(row["gate"]["last"] == 1 and row["gate"]["filtered"] > 0 for row in notes["escape_samples"]))
        self.assertFalse(game.writes)
        self.assertNotIn("released", notes)

    def test_positive_control_uses_only_the_simulator_and_puts_the_value_back(self):
        for fault in ("", "never", "combo"):
            game = Held(fault)
            if fault:
                with self.assertRaises((stages.Unknown, stages.Failed)): game.visit(positive=True)
            else:
                notes = game.visit(positive=True)
                self.assertTrue(notes["positive"])
                self.assertTrue(notes["released"])
            self.assertEqual(game.writes, [1, 0])
            self.assertEqual(game.punch, 0)
            self.assertTrue(game.stage.context["restore_private_scene"])

    def test_never_change_a_fit_outside_the_positive_simulator_control(self):
        for fault in ("headset", "other pid", "other run", "both"):
            game = Held()
            if fault == "headset": game.stage.first["runtime"] = "headset"
            if fault == "other pid": game.stage.first["sim_pid"] += 1
            if fault == "other run": game.stage.sim_folder = Path("somewhere-else")
            with self.subTest(fault), self.assertRaises(stages.Broken):
                game.visit(control=fault == "both", positive=True)
            self.assertFalse(game.writes)
            self.assertFalse(game.buttons)

    def test_walk_past_the_lookout_and_stop_for_the_hold(self):
        game = Held()
        notes = game.visit()
        self.assertGreaterEqual(game.metres, 15)
        self.assertLess(game.metres, 16)
        self.assertFalse(game.moving)
        self.assertGreater(notes["held_xyz"][0], 2375)
        self.assertLess(notes["held_xyz"][1], 661)
        self.assertGreater(len(notes["approach"]), 3)
        game.stage.picture.assert_any_call("figure")
        game.stage.picture.assert_any_call("ground")

    def test_do_not_chase_past_the_figure_or_outside_the_scene(self):
        for fault, limit in (("never", 36), ("elsewhere", .1), ("screen", 9)):
            game = Held(fault)
            with self.subTest(fault), self.assertRaises(stages.Unknown):
                game.visit()
            self.assertLess(game.metres, limit)
            if fault != "elsewhere": self.assertGreater(game.metres, 5)
            self.assertFalse(game.buttons)
            self.assertTrue(game.stage.context["restore_private_scene"])
            game.stage.neutral.assert_called()
            if fault == "never": game.stage.picture.assert_any_call("ground")

    def test_confirm_a_held_b_and_the_native_move_before_accepting_a_release(self):
        game = Held()
        notes = game.visit()
        self.assertEqual(game.buttons, ["b"])
        self.assertTrue(game.stage.context["restore_private_scene"])
        self.assertTrue(notes["released"])
        self.assertTrue(any(r["clung"] and r["b"] and r["native"] == 4 for r in notes["escape_samples"]))
        game.stage.neutral.assert_called()
        game.stage.ask.assert_any_call("path", "stop")

    def test_missing_or_previous_evidence_cannot_pass(self):
        for fault in ("never", "lost", "stuck", "stale", "blocked", "no move"):
            with self.subTest(fault):
                game = Held(fault)
                with self.assertRaises(stages.Unknown): game.visit()
                self.assertTrue(game.stage.context["restore_private_scene"])
                game.stage.neutral.assert_called()
                if fault == "never": self.assertFalse(game.buttons)

    def test_a_combo_instead_of_escape_fails(self):
        with self.assertRaisesRegex(stages.Failed, "move"): Held("combo").visit()

    def test_no_button_control_requires_a_hold_and_never_presses_b(self):
        game = Held()
        notes = game.visit(control=True)
        self.assertFalse(game.buttons)
        self.assertTrue(notes["control"])
        self.assertNotIn("released", notes)
        with self.assertRaises(stages.Unknown): Held("never").visit(control=True)

    def test_only_the_named_reloadable_copy_with_punch_off(self):
        for fault in ("wrong scene", "no copy", "enabled"):
            game = Held(fault)
            if fault == "wrong scene": game.stage.context["scene"] = "open-ground"
            if fault == "no copy": game.stage.reload = None
            with self.subTest(fault), self.assertRaises((stages.Broken, stages.Unknown)): game.visit()
            self.assertFalse(game.buttons)
            game.stage.sim.assert_not_called()


if __name__ == "__main__":
    unittest.main()
