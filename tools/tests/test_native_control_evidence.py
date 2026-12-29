import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from fake_human import RaisedArmsPlayer
from fake_native_control import GuardImpactPlayer, NativeControlPlayer
from guard_impact_evidence import same_attack_reduced
from native_control_evidence import breath_motion, guard_result, is_dodge, dodge_requests
import stage
import trial


class NativeControlEvidence(unittest.TestCase):
    def test_strap_pose_alone_cannot_establish_guard(self):
        self.assertEqual(guard_result({132, 133, 134, 135}), (False, False))
        self.assertEqual(guard_result({125, 126, 138}), (False, True))
        self.assertEqual(guard_result({125, 126, 127, 137, 138}), (True, True))
        live_both = {125, 126, 127, 131, 132, 133, 134, 135, 136, 137, 138, 140}
        self.assertEqual(guard_result(live_both), (True, True))
        self.assertTrue(dodge_requests(live_both))
        self.assertFalse(dodge_requests({125, 132, 133, 134, 135}))

    def test_guard_impact_retains_the_hit_until_blood_is_readable_after_reaction(self):
        player = GuardImpactPlayer()
        player.blood_unavailable_after_hit = .55
        trial.load("guard_impact")(player.stage)
        self.assertEqual(player.last_blood, 70)
        self.assertEqual(len(player.hits), 2)
        self.assertEqual(player.stage.sim.call_args.args, ("input clear",))

    def test_a_late_blood_gauge_is_waited_for_on_both_hits(self):
        player = GuardImpactPlayer()
        player.gauge_delay = [.6, .6]
        trial.load("guard_impact")(player.stage)
        phases = {k: v for call in player.stage.note.call_args_list for k, v in call.kwargs.items() if k.endswith("_hit")}
        self.assertEqual([phases[k]["blood_after"] for k in ("unguarded_hit", "guarded_hit")], [(80, 100), (70, 100)])

    def test_a_gauge_that_never_shows_the_guarded_hit_cannot_prove_the_guard(self):
        player = GuardImpactPlayer()
        player.gauge_delay = [0, 60]
        with self.assertRaisesRegex(stage.Unknown, "blood gauge did not move"):
            trial.load("guard_impact")(player.stage)
        self.assertEqual(player.stage.sim.call_args.args, ("input clear",))

    def test_a_gauge_that_never_shows_the_control_hit_does_not_blame_the_mod(self):
        player = GuardImpactPlayer()
        player.gauge_delay = [60, 60]
        with self.assertRaisesRegex(stage.Unknown, "blood gauge did not move"):
            trial.load("guard_impact")(player.stage)

    def test_a_reducer_that_lets_nothing_through_explains_an_unchanged_gauge(self):
        player = GuardImpactPlayer()
        player.blocks_everything = True
        trial.load("guard_impact")(player.stage)
        self.assertEqual(player.last_blood, 80)

    def test_a_second_hit_landing_during_the_blood_read_is_not_counted_as_one(self):
        player = GuardImpactPlayer()
        player.hit_during_read = True
        with self.assertRaisesRegex(stage.Unknown, "followed by another"):
            trial.load("guard_impact")(player.stage)

    def test_raised_arms_guard_and_nothing_else_does(self):
        player = RaisedArmsPlayer()
        trial.load("guard_arms")(player.stage)
        self.assertEqual(player.choice["state"], 0x101, "the last jump is an ordinary one")
        for fault, why in (("deaf", "raised arms 1"), ("eager", "a wrist that is read"), ("sticky", "nothing stays pressed"),
                           ("rest", "lowered arms 1")):
            with self.subTest(fault), self.assertRaisesRegex(stage.Failed, why):
                trial.load("guard_arms")(RaisedArmsPlayer(fault).stage)

    def test_guard_reduction_needs_matched_native_input_and_classified_side(self):
        neutral = {"kind": 15, "before": [20, 8, 0, 0], "after": [20, 8, 0, 0]}
        guarded = {"kind": 15, "before": [20, 8, 0, 0], "after": [10, 4, 0, 0], "left": True, "right": False}
        self.assertTrue(same_attack_reduced(neutral, guarded))
        self.assertFalse(same_attack_reduced(neutral, {**guarded, "kind": 16}))
        self.assertFalse(same_attack_reduced(neutral, {**guarded, "before": [18, 8, 0, 0]}))
        self.assertFalse(same_attack_reduced(neutral, {**guarded, "left": False}))
        self.assertFalse(same_attack_reduced({**neutral, "after": [12, 4, 0, 0]}, guarded))

    def test_step_has_a_matching_native_request_and_selected_state(self):
        self.assertTrue(is_dodge({"request": 2, "state": 0x106}))
        self.assertTrue(is_dodge({"request": 11, "state": 0x10C}))
        self.assertFalse(is_dodge({"request": 11, "state": 0xC}))
        self.assertFalse(is_dodge({"request": 5, "state": 0x106}))

    def test_straps_never_unlock_the_guarded_dodge_click(self):
        player = NativeControlPlayer()
        player.strap_only = True
        with self.assertRaisesRegex(stage.Unknown, "not confirmed"):
            trial.load("dodge_native")(player.stage)
        self.assertEqual(player.choice["count"], 1)
        self.assertEqual(player.stage.sim.call_args.args, ("input clear",))

    def test_a_slide_off_an_edge_after_a_step_is_tried_again_and_a_control_that_stays_away_is_not(self):
        for name, maker in (("dodge_native", NativeControlPlayer), ("guard_arms", RaisedArmsPlayer)):
            for slides, refuses in ((1, False), (2, False), (3, False), (0, True), (1, True)):
                with self.subTest(name, slides=slides, refuses=refuses):
                    player = maker()
                    player.slides, player.refuses = slides, refuses
                    if slides < 3 and not refuses:
                        trial.load(name)(player.stage)
                        self.assertEqual(player.choice["state"], 0x101)
                        continue
                    with self.assertRaisesRegex(stage.Failed, "selects one native jump"):
                        trial.load(name)(player.stage)

    def test_flat_pad_failure_keeps_the_baseline_reason_and_sends_no_rb(self):
        player = NativeControlPlayer()
        original = player.answer

        def no_flat_pad(*words, **kwargs):
            result = original(*words, **kwargs)
            if words == ("pad", "status") and player.shown == "off":
                result["connected"] = False
            return result

        player.stage.ask.side_effect = no_flat_pad
        with self.assertRaisesRegex(stage.Unknown, "neutral native pad"):
            trial.load("breath_native")(player.stage)
        self.assertFalse(any(c.args[:2] == ("pad", "rb") for c in player.stage.ask.call_args_list))
        self.assertEqual(player.shown, "eyes")

    def test_missing_breath_offer_keeps_only_the_short_stance_controls(self):
        player = NativeControlPlayer()
        player.breath_available = False
        with self.assertRaisesRegex(stage.Unknown, "neither stance"):
            trial.load("breath_native")(player.stage)
        pulses = [c.args[-1] for c in player.stage.ask.call_args_list if c.args[:2] == ("pad", "rb")]
        self.assertEqual(pulses, ["120", "120"])
        self.assertFalse(player.crouched)
        self.assertEqual(player.shown, "eyes")

    def test_held_shoulder_without_native_breath_is_inconclusive_and_restores_controls(self):
        player = NativeControlPlayer()
        player.breath_actuates = False
        with self.assertRaisesRegex(stage.Unknown, "did not show breath drain"):
            trial.load("breath_native")(player.stage)
        pulses = [c.args[-1] for c in player.stage.ask.call_args_list if c.args[:2] == ("pad", "rb")]
        self.assertEqual(pulses, ["1500", "120", "1500", "120"])
        self.assertFalse(player.crouched)

    def test_flat_breath_uses_the_native_reader_even_when_the_watch_has_no_stereo_gauge(self):
        player = NativeControlPlayer()
        trial.load("breath_native")(player.stage)
        calls = [call.args for call in player.stage.ask.call_args_list]
        flat = calls.index(("vr", "off"))
        self.assertIn(("vitals",), calls[:flat])
        self.assertIn(("arms", "vitals"), calls[flat + 1:])
        self.assertNotIn(("vitals",), calls[flat + 1:])

    def test_a_native_hold_can_be_proved_in_the_only_stance_where_it_is_offered(self):
        player = NativeControlPlayer()
        player.breath_only_crouched = True
        trial.load("breath_native")(player.stage)
        proof = [call.kwargs["breath_proven"] for call in player.stage.note.call_args_list if "breath_proven" in call.kwargs][-1]
        self.assertEqual(proof, {"stance_0": {"offered": False, "native_hold": False},
                                 "stance_1": {"offered": True, "native_hold": True}})
        self.assertFalse(player.crouched)

    def test_only_native_active_hold_and_gauge_recovery_prove_breath(self):
        base = {"breath": (100, 100), "flags": []}
        held = {"breath": (84, 100), "flags": [157]}
        released = {"breath": (97, 100), "flags": []}
        self.assertTrue(breath_motion(base, [held], [released, released]))
        resized_hold = {**held, "breath": (84, 98)}
        resized_release = {**released, "breath": (94, 97)}
        self.assertTrue(breath_motion(base, [resized_hold], [resized_release, resized_release]))
        capacity_only = {**held, "breath": (84, 84)}
        self.assertFalse(breath_motion(base, [capacity_only], [resized_release, resized_release]))
        self.assertFalse(breath_motion(base, [{**held, "flags": [155]}], [released, released]))
        self.assertFalse(breath_motion(base, [held], [{**released, "flags": [157]}]))
        self.assertFalse(breath_motion(base, [held], [released, {**released, "flags": [157]}]))
        self.assertFalse(breath_motion(base, [held], [released, {**released, "breath": (90, 120)}]))
