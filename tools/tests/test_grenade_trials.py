"""Native thrown object identity, stock and input history on the fake player."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_grenade import GrenadePlayer
import stage as stages
import trial


class Grenade(unittest.TestCase):
    def test_cancel_and_exact_selection_leave_no_native_throwable(self):
        player = GrenadePlayer()
        trial.load("grenade_select")(player.stage)
        self.assertEqual(player.native["created"], 0)
        self.assertEqual(player.catalog["selected"], 0)

    def test_equipping_can_hydrate_the_active_ammo_without_consuming_stored_stock(self):
        player = GrenadePlayer()
        player.hydrate_on_draw = True
        trial.load("grenade_select")(player.stage)
        self.assertEqual(player.native["created"], 0)
        self.assertEqual(player.catalog["selected"], 0)

    def test_unexpected_creation_is_detected_separately_from_stock(self):
        player = GrenadePlayer()
        player.create_on_equip = True
        with self.assertRaisesRegex(stages.Failed, "selection creates no native throwable"):
            trial.load("grenade_select")(player.stage)
        self.assertEqual(player.catalog["selected"], 0)

    def test_a_cancel_that_equips_the_grenade_is_detected(self):
        player = GrenadePlayer()
        player.bad_cancel = True
        with self.assertRaisesRegex(stages.Failed, "lowering the highlighted wrist equips nothing"):
            trial.load("grenade_select")(player.stage)

    def test_a_single_native_creation_is_required_even_if_a_trigger_was_sent(self):
        for count in (0, 2):
            with self.subTest(count=count):
                player = GrenadePlayer()
                player.launches_per_pull = count
                with self.assertRaisesRegex(stages.Failed, "one matching throwable|one native creation"):
                    trial.load("grenade_launch")(player.stage)
                self.assertEqual(player.catalog["selected"], 0)


    def test_rejected_pad_pulse_records_stock_and_the_absence_of_native_creation(self):
        player = GrenadePlayer()
        player.launches_per_pull = 0
        original = player.answer

        def suppress(*words):
            result = original(*words)
            if words == ("pad", "status"):
                result["rt"] = 0
            return result

        player.stage.ask.side_effect = suppress
        with self.assertRaisesRegex(stages.Unknown, "no fresh native right-trigger poll"):
            trial.load("grenade_launch")(player.stage)
        notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual(notes["grenade_item_after"]["grenade_stock"], {"loaded": 4, "reserve": 2})
        self.assertEqual(notes["grenade_after"]["created"], 0)
        self.assertEqual([row["phase"] for row in notes["grenade_trigger_trace"][:3]], ["aimed", "pressed", "released"])
        self.assertEqual(player.catalog["selected"], 0)

    def test_native_accepted_fire_input_can_outlast_the_last_polled_right_trigger(self):
        player = GrenadePlayer()
        original = player.answer
        started = None

        def sampled_after_tap(*words):
            nonlocal started
            result = original(*words)
            if words == ("pad", "status"):
                return {**result, "rt": 0, "last_poll": round(player.time * 1000)}
            if words == ("arms", "grenade") and result["created"]:
                if started is None:
                    started = round(player.time * 1000) - 10
                return {**result, "fire_probe": True, "fire_model": 78, "fire_count": 1, "fire_tick": started}
            return result

        player.stage.ask.side_effect = sampled_after_tap
        trial.load("grenade_launch")(player.stage)
        evidence = next(call.kwargs["grenade_fire_evidence"] for call in player.stage.note.call_args_list
                        if "grenade_fire_evidence" in call.kwargs)
        self.assertTrue(evidence["native_fire_input"])
        self.assertFalse(evidence["xr_pad_press"])
        self.assertEqual(player.native["created"], 1)

    def test_a_native_fire_acknowledgement_from_before_this_pulse_does_not_qualify(self):
        player = GrenadePlayer()
        original = player.answer

        def stale_fire_report(*words):
            result = original(*words)
            if words == ("pad", "status"):
                return {**result, "rt": 0, "last_poll": round(player.time * 1000)}
            if words == ("arms", "grenade") and result["created"]:
                return {**result, "fire_probe": True, "fire_model": 78, "fire_count": 1, "fire_tick": 1}
            return result

        player.stage.ask.side_effect = stale_fire_report
        with self.assertRaisesRegex(stages.Unknown, "or fire input"):
            trial.load("grenade_launch")(player.stage)
        self.assertEqual(player.native["created"], 1)

    def test_one_creation_does_not_prove_one_consumed_unit(self):
        player = GrenadePlayer()
        player.consumed_per_pull = 2
        with self.assertRaisesRegex(stages.Failed, "exactly one unit of grenade stock"):
            trial.load("grenade_launch")(player.stage)
        self.assertEqual(player.native["created"], 1)
