"""World controls, the wrist and interaction prompts against the fake game."""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_equipment_catalog import EquipmentCatalogPlayer
from fake_placement import RopePlayer
from fake_player import Player
from fake_strap_pull import StrapPullPlayer
from fake_strike import ButtonPlayer
import stage as stages
import trial


class Bloom(unittest.TestCase):
    def test_active_bloom_uses_a_separate_input_and_filter_in_stereo(self):
        for missing in ("bloom_tiles", "bloom_captures", "curves_softened"):
            player = Player()

            def status(*words):
                answer = player.answer(*words)
                if words == ("post",):
                    answer[missing] = 0
                return answer

            player.stage.ask.side_effect = status
            with self.assertRaisesRegex(stages.Failed, "bloom"):
                trial.load("effects")(player.stage)

    def test_bloom_disabled_in_the_game_needs_no_copy(self):
        player = Player()

        def status(*words):
            answer = player.answer(*words)
            if words == ("post",):
                answer["mask"] &= ~4
                answer["bloom_tiles"] = answer["bloom_captures"] = 0
            return answer

        player.stage.ask.side_effect = status
        trial.load("effects")(player.stage)


class Speed(unittest.TestCase):
    def test_the_trial_reports_the_active_target_and_only_its_own_waits(self):
        player = Player()
        def status(*words):
            seen = player.answer(*words)
            return dict(seen, pair_limit_hz=45, pair_waits=50 + int(player.time) * 4,
                        pair_wait_us=80_000 + int(player.time) * 6250)
        player.stage.ask.side_effect = status
        trial.load("speed")(player.stage)
        notes = player.stage.note.call_args.kwargs
        self.assertEqual((notes["target_hz"], notes["waits"], notes["wait_ms"]), (45, 40, 62.5))

    def test_older_builds_report_no_limit(self):
        player = Player()
        trial.load("speed")(player.stage)
        self.assertEqual(player.stage.note.call_args.kwargs["target_hz"], 0)


class Wrist(unittest.TestCase):
    def test_tracking_the_wrist_does_not_prove_a_vital_read_was_submitted(self):
        player = Player()
        player.stage.ask.side_effect = lambda *words: dict(player.answer(*words), vital_frames=0)
        with self.assertRaisesRegex(stages.Failed, "a submitted wrist reading"):
            trial.load("wrist")(player.stage)

    def test_submitted_vitals_do_not_replace_the_monitor_layer_check(self):
        for pose in (None, [0, 1.7, -1.2]):
            player = Player()

            def picture(name):
                frame = player.picture(name)
                if name == "wrist-quick":
                    frame["layers"] = [] if pose is None else [{"type": "quad", "sizeM": [0.08, 0.035], "pose": pose}]
                return frame

            player.stage.picture.side_effect = picture
            with self.assertRaisesRegex(stages.Failed, "monitor layer at the wrist"):
                trial.load("wrist")(player.stage)

    def test_turning_the_hand_is_enough_without_looking_down(self):
        player = Player()
        player.glances = True
        with self.assertRaisesRegex(stages.Failed, "a submitted wrist reading"):
            trial.load("wrist")(player.stage)

    def test_orders_close_when_looking_away(self):
        player = Player()

        def picture(name):
            frame = player.picture(name)
            if name == "wrist-moved":
                frame["layers"].append({"type": "quad", "sizeM": [0.567, 0.414], "pose": [0, 1.7, -1.2]})
            return frame

        player.stage.picture.side_effect = picture
        with self.assertRaisesRegex(stages.Failed, "orders panel closes"):
            trial.load("wrist")(player.stage)

    def test_the_trial_verifies_the_monitor_goes_away_again(self):
        player = Player()
        trial.load("wrist")(player.stage)
        self.assertFalse(player.screen)


class Prompt(unittest.TestCase):
    def test_prompt_backs_out_only_on_a_settled_terminal(self):
        for pages, known, ready, expected in (([19], True, True, 0), ([77], True, True, 0),
                                               ([10], True, True, 1), ([10], True, False, 0),
                                               ([4], True, True, 1), ([4], True, False, 0),
                                               ([2, 16, 28], False, True, 0), ([2, 16, 28], True, False, 0),
                                               ([2, 16, 28], True, True, 1)):
            player = Player()

            def reply(*words):
                if words == ("menu",):
                    return dict(ok=True, pages=[] if player.stage.press.called else pages, known=known, ready=ready)
                return player.answer(*words)

            player.stage.ask.side_effect = reply
            with self.subTest(pages=pages, known=known, ready=ready):
                trial.load("prompt")(player.stage)
                self.assertEqual(player.stage.press.call_count, expected)
                if expected:
                    player.stage.press.assert_called_with("b")

    def test_the_interaction_screen_is_never_confirmed_as_an_offline_notice(self):
        import scenes
        self.assertIsNone(scenes.answer((4,), True))
        self.assertEqual(scenes.answer((4,), True, leaving=True), "b")
        self.assertIsNone(scenes.answer((10,), True))
        self.assertEqual(scenes.answer((10,), True, leaving=True), "b")

    def test_a_prompt_stands_in_the_view_only_while_the_game_offers_one(self):
        player = Player()
        seen = lambda: player.answer("vr", "status")
        self.assertEqual((seen()["prompt"], seen()["prompt_light"]), ("nothing", 0))
        player.simulate("btn x down")
        shown = seen()
        self.assertEqual((shown["prompt"], shown["prompt_light"]), ("text", 1))
        self.assertGreater(shown["prompt_frames"], 0)
        player.simulate("btn x up")
        self.assertEqual((seen()["prompt"], seen()["prompt_light"]), ("nothing", 0))


class StrapPull(unittest.TestCase):
    def test_a_counter_and_a_flag_for_the_other_shoulder_are_not_a_valid_pull(self):
        player = StrapPullPlayer()
        player.wrong_side = True
        with self.assertRaisesRegex(stages.Failed, "l_pulled selects only the expected native strap"):
            trial.load("strap_pull")(player.stage)

    def test_each_side_releases_and_the_manual_trigger_still_reaches_the_native_strap(self):
        player = StrapPullPlayer()
        trial.load("strap_pull")(player.stage)
        self.assertEqual(player.stage.note.call_args.kwargs["manual_released"]["triggers"], [0, 0])


class Steering(unittest.TestCase):
    def test_the_board_ignores_tilt_and_keeps_the_actual_stick(self):
        for fault in ("", "truck", "gain", "tilt"):
            player = Player()
            player.stage.context = {"scene": "open-ground"}
            player.driving = True
            player.riding_board = fault != "truck"

            def status(*words):
                reply = player.answer(*words)
                if words == ("pad", "status"):
                    if fault == "gain" and player.held[0][0]:
                        reply["lx"] = 21202
                    if fault == "tilt" and all(player.hands) and player.hands[0][1] != player.hands[1][1]:
                        reply["lx"] = 32767
                return reply

            player.stage.ask.side_effect = status
            with self.subTest(fault=fault):
                if fault:
                    with self.assertRaises(stages.Failed):
                        trial.load("steer")(player.stage)
                else:
                    trial.load("steer")(player.stage)
                self.assertEqual(player.held[0], (0, 0))
                self.assertFalse(any(player.pressed["grip", side] for side in "lr"))
                self.assertEqual(player.pressed["trigger", "l"], 0)

    def test_steering_takes_no_pedal_and_releases_both_hands(self):
        player = Player()
        player.driving = True
        trial.load("steer")(player.stage)
        self.assertEqual(player.held[0], (0, 0))
        self.assertTrue(all(player.pressed.get(("grip", side)) == 0 for side in "lr"))
        self.assertEqual(player.pressed["trigger", "l"], 0)

    def test_a_synthetic_pedal_or_swapped_direction_fails_and_releases(self):
        for wrong in ("pedal", "direction", "brake", "stick pedal", "brake turn"):
            player = Player()
            player.driving = True

            def status(*words):
                reply = player.answer(*words)
                if words == ("pad", "status"):
                    if wrong == "pedal":
                        reply["rt"] = 255
                    elif wrong == "direction":
                        reply["lx"] *= -1
                    elif wrong == "brake":
                        reply["lt"] = 0
                    elif wrong == "stick pedal" and player.held[0][0]:
                        reply["rt"] = 255
                    elif wrong == "brake turn" and reply["lt"]:
                        reply["lx"] = 32767
                return reply

            player.stage.ask.side_effect = status
            with self.subTest(wrong=wrong):
                with self.assertRaises(stages.Failed):
                    trial.load("steer")(player.stage)
                self.assertEqual(player.held[0], (0, 0))
                self.assertFalse(any(player.pressed["grip", side] for side in "lr"))
                self.assertEqual(player.pressed["trigger", "l"], 0)

    def test_neutral_requires_a_new_poll_of_the_connected_xr_controller(self):
        for missing in ("connected", "fresh", "xr", "polls"):
            player = Player()
            player.driving = True

            def status(*words):
                reply = player.answer(*words)
                if words == ("pad", "status"):
                    reply[missing] = 0
                return reply

            player.stage.ask.side_effect = status
            with self.subTest(missing=missing), self.assertRaisesRegex(stages.Unknown, "poll"):
                trial.load("steer")(player.stage)

    def test_this_trial_requires_a_parked_vehicle(self):
        with self.assertRaisesRegex(stages.Broken, "parked vehicle"):
            trial.load("steer")(Player().stage)


class Dismount(unittest.TestCase):
    def test_a_board_camera_that_stays_stereo_but_blocks_walking_is_not_a_clean_exit(self):
        for blocked in (True, False):
            with self.subTest(blocked=blocked):
                p = Player()
                p.driving = p.riding_board = True
                p.stuck = blocked
                p.stage.context["scene"] = "open-ground"

                def observed(*words):
                    value = p.answer(*words)
                    if words == ("vr", "status"):
                        value.update(flat_or_fading=3, stereo_unique=40 + int(45 * p.time))
                    return value

                p.stage.ask.side_effect = observed
                if blocked:
                    with self.assertRaisesRegex(stages.Failed, "walking"):
                        trial.load("dismount")(p.stage)
                else:
                    trial.load("dismount")(p.stage)
                    self.assertGreater(p.where[1], .25)
                self.assertIn(mock.call("path", "stop"), p.stage.ask.call_args_list)
                self.assertEqual(p.speed, 0)

    def test_the_driver_is_on_foot_after_one_x(self):
        player = Player()
        player.driving = True
        trial.load("dismount")(player.stage)
        player.stage.press.assert_called_once_with("x", 180)
        self.assertFalse(player.driving)

    def test_a_press_with_no_change_of_action_is_a_failure(self):
        player = Player()
        player.driving = True
        player.stage.press.side_effect = None
        with self.assertRaisesRegex(stages.Failed, "on foot"):
            trial.load("dismount")(player.stage)

    def test_an_unreadable_or_transitional_menu_is_not_a_clear_view(self):
        for missing in ("known", "ready"):
            player = Player()
            player.driving = True

            def answer(*words):
                reply = player.answer(*words)
                if words == ("menu",):
                    reply[missing] = False
                return reply

            player.stage.ask.side_effect = answer
            with self.subTest(missing=missing), self.assertRaisesRegex(stages.Failed, "settle"):
                trial.load("dismount")(player.stage)

    def test_the_board_camera_yields_to_the_on_foot_view(self):
        player = Player()
        player.driving = True

        def answer(*words):
            result = player.answer(*words)
            if words == ("vr", "status") and not player.driving and 1.25 < player.time < 2.4:
                result.update(state="screen", first_person=False)
            return result

        player.stage.ask.side_effect = answer
        player.stage.sleep = player.wait
        player.stage.until.side_effect = lambda *args: stages.Stage.until(player.stage, *args)
        trial.load("dismount")(player.stage)
        self.assertGreater(player.time, 2.4)

    def test_board_exit_checks_presentations_between_the_start_and_the_settled_view(self):
        for flat in (0, 3):
            with self.subTest(flat=flat):
                player = Player()
                player.driving = player.riding_board = True
                player.stage.context["scene"] = "open-ground"

                def transport(*words):
                    result = player.answer(*words)
                    if words == ("vr", "status"):
                        result.update(flat_or_fading=8 + (0 if player.driving else flat),
                                      stereo_unique=40 if player.driving else 51)
                    return result

                player.stage.ask.side_effect = transport
                if flat:
                    with self.assertRaisesRegex(stages.Failed, "flat or fading"):
                        trial.load("dismount")(player.stage)
                else:
                    trial.load("dismount")(player.stage)

    def test_board_exit_needs_projection_counters(self):
        player = Player()
        player.driving = player.riding_board = True
        player.stage.context["scene"] = "open-ground"
        with self.assertRaisesRegex(stages.Unknown, "projection counters"):
            trial.load("dismount")(player.stage)

    def test_on_foot_is_the_wrong_start_for_this_trial(self):
        player = Player()
        with self.assertRaisesRegex(stages.Broken, "parked"):
            trial.load("dismount")(player.stage)
        player.stage.press.assert_not_called()


class Mapback(unittest.TestCase):
    def run_it(self, **knobs):
        player = Player()
        player.piece = None  # no free piece within a step, where a held Y would be the cargo menu
        for knob, value in knobs.items():
            setattr(player, knob, value)
        trial.load("mapback")(player.stage)
        return player

    def test_a_tap_draws_the_weapon_and_opens_no_menu_and_a_hold_takes_the_backpack_off_and_on_again(self):
        player = self.run_it()
        self.assertEqual((player.drawn, player.backpack, player.pages, player.shown, player.open), (False, True, [], "eyes", False))
        self.assertEqual(player.stage.sim.call_args_list.count(mock.call("btn y press 200")), 2)
        player.stage.weapon.assert_not_called()  # a third-person toggle cannot prove first-person stow

    def test_the_second_y_waits_for_a_slow_draw_to_finish(self):
        player = Player()
        player.piece = None
        native = player.dpad_right
        ready = 0

        def tap():
            nonlocal ready
            if player.drawn and player.time < ready:
                return
            native()
            ready = player.time + 2.1

        def answer(*words):
            result = player.answer(*words)
            if words == ("gun",) and player.drawn and player.time < ready:
                result["gun"]["state"] = 1
            return result

        player.dpad_right = tap
        player.stage.sleep = player.wait
        player.stage.until.side_effect = lambda *args: stages.Stage.until(player.stage, *args)
        player.stage.ask.side_effect = answer
        trial.load("mapback")(player.stage)
        self.assertFalse(player.drawn)
        player.stage.weapon.assert_not_called()

    def test_a_hold_does_not_draw_the_weapon_on_release(self):
        player = Player()
        player.piece, held = None, player.release_y
        def draws_on_release():
            held()
            player.drawn = True
        player.release_y = draws_on_release
        with self.assertRaisesRegex(stages.Failed, "a backpack hold never draws"):
            trial.load("mapback")(player.stage)

    def test_a_game_that_cannot_put_the_weapon_away_breaks_the_trial(self):
        with self.assertRaisesRegex(stages.Broken, "the weapon stayed out"):
            self.run_it(holsters=False)

    def test_a_hold_of_the_left_y_that_leaves_the_backpack_on_is_the_mods_fault(self):
        with self.assertRaisesRegex(stages.Failed, "the backpack off after the left Y held"):
            self.run_it(toggles_pack=False)

    def test_a_backpack_that_does_not_come_back_is_the_mods_fault_and_is_tried_once_more(self):
        player = Player()
        player.piece, released = None, player.release_y
        def once():
            released()
            player.toggles_pack = False
        player.release_y = once
        with self.assertRaisesRegex(stages.Failed, "the backpack on again after the left Y held"):
            trial.load("mapback")(player.stage)
        self.assertEqual(player.stage.sim.call_args_list.count(mock.call("btn y down")), 3)

    def test_a_menu_that_opens_with_the_hold_is_the_mods_fault_and_no_y_is_held_in_it(self):
        player = Player()
        player.piece, held = None, player.release_y
        def release():
            held()
            player.pages = [5]
        player.release_y = release
        with self.assertRaisesRegex(stages.Failed, "no menu opens as the backpack goes off"):
            trial.load("mapback")(player.stage)
        self.assertEqual(player.stage.sim.call_args_list.count(mock.call("btn y down")), 1)

    def test_no_backpack_or_a_free_piece_near_at_the_start_is_broken(self):
        for knobs in ({"backpack": False}, {"piece": Player().piece}):
            with self.subTest(knobs=list(knobs)), self.assertRaisesRegex(stages.Broken, "with the backpack on and no free piece"):
                self.run_it(**knobs)


class RopeWalk(unittest.TestCase):
    def test_no_release_in_transition_or_without_a_stable_slope(self):
        for vertical in (True, None):
            player = RopePlayer()
            player.vertical = vertical
            with self.assertRaises(stages.Unknown):
                trial.load("ropeleave")(player.stage)
            player.stage.press.assert_not_called()

    def test_no_step_or_release_off_the_rope_or_above_a_drop(self):
        for attached, vertical in ((False, False), (True, True), (True, None)):
            player = RopePlayer()
            player.rope, player.vertical = attached, vertical
            with self.assertRaises(stages.Unknown):
                trial.load("ropewalk")(player.stage)
            player.stage.press.assert_not_called()
            player.stage.stick.assert_not_called()

    def test_stalled_rope_still_centres_the_stick_and_does_not_pass(self):
        player = RopePlayer()
        player.stuck_on_rope = True
        with self.assertRaisesRegex(stages.Failed, "moves"):
            trial.load("ropewalk")(player.stage)
        self.assertEqual(player.held[0], (0, 0))
        player.stage.press.assert_not_called()


class SceneOffers(unittest.TestCase):
    def test_terminal_presence_is_recorded_without_acting_on_it(self):
        player = EquipmentCatalogPlayer()
        original = player.stage.ask.side_effect
        player.stage.ask.side_effect = lambda *w: ({"ride_offer": "construction_hold"}
                                                  if w == ("vr", "status") else
                                                  {"held": {"action": 1}} if w == ("arms",) else
                                                  {"ok": True, "action": 1, "offers": []}
                                                  if w == ("arms", "inputs") else original(*w))
        trial.load("sceneoffers")(player.stage)
        rows = player.stage.note.call_args.kwargs["scene_samples"]
        self.assertEqual([row["ride_offer"] for row in rows], ["construction_hold"] * 2)
        player.stage.press.assert_not_called()
        player.stage.sim.assert_not_called()

    def test_quiet_snapshot_keeps_unavailable_offers_and_does_not_leave_a_vehicle(self):
        player = EquipmentCatalogPlayer()
        original = player.stage.ask.side_effect
        player.stage.ask.side_effect = lambda *w: ({"ok": False, "why": "no menu"}
                                                  if w == ("arms", "inputs") else original(*w))
        with self.assertRaises(stages.Unknown):
            trial.load("sceneoffers")(player.stage)
        rows = player.stage.note.call_args.kwargs["scene_samples"]
        self.assertEqual([s["controls"]["ok"] for s in rows], [False, False])
        player.stage.press.assert_not_called()
        player.stage.stick.assert_not_called()
        player.stage.sim.assert_not_called()

    def test_a_change_of_native_action_is_not_a_stable_snapshot(self):
        player = EquipmentCatalogPlayer()
        original = player.stage.ask.side_effect
        states = iter([14, 1])
        player.stage.ask.side_effect = lambda *w: ({"ok": True, "held": {"action": next(states)}}
                                                  if w == ("arms",) else original(*w))
        with self.assertRaises(stages.Unknown):
            trial.load("sceneoffers")(player.stage)


class EquipmentCatalog(unittest.TestCase):
    def test_unknown_models_survive_beyond_the_first_page_without_any_inputs(self):
        player = EquipmentCatalogPlayer()
        trial.load("equipment_catalog")(player.stage)
        self.assertEqual(player.catalog["rows"][-1]["model"], 89)
        self.assertIn(mock.call(equipment=player.catalog), player.stage.note.call_args_list)
        self.assertEqual(player.stage.note.call_args.kwargs["targets"]["grenade"]["status"], "absent")
        player.stage.sim.assert_not_called()
        player.stage.press.assert_not_called()

    def test_a_partial_selector_keeps_the_independent_builder_counts(self):
        player = EquipmentCatalogPlayer()
        player.catalog["coverage"] = "partial"
        original = player.stage.ask.side_effect
        stock = {"ok": True, "selector_available": True,
                 "models": [{"id": i, "carried": int(i == 104), "offered": 0} for i in range(104, 113)]}
        player.stage.ask.side_effect = lambda *args, **kw: (
            stock if args == ("gun", "equipment", "builders") else original(*args, **kw))
        with self.assertRaises(stages.Unknown):
            trial.load("equipment_catalog")(player.stage)
        self.assertIn(mock.call(builder_inventory=stock), player.stage.note.call_args_list)
        self.assertEqual(player.stage.note.call_args.kwargs["targets"]["pcc"]["status"], "unknown")
        player.stage.press.assert_not_called()

    def test_an_incomplete_catalog_cannot_establish_absence(self):
        player = EquipmentCatalogPlayer()
        player.catalog["coverage"] = "partial"
        with self.assertRaisesRegex(stages.Unknown, "partial native catalog"):
            trial.load("equipment_catalog")(player.stage)
        targets = player.stage.note.call_args.kwargs["targets"]
        self.assertEqual(targets["grenade"]["status"], "unknown")
        self.assertEqual(targets["ladder"]["status"], "found")

    def test_complete_inventory_does_not_make_external_selector_rows_known(self):
        player = EquipmentCatalogPlayer()
        player.catalog["coverage"] = "partial"
        player.catalog["inventory_coverage"] = "complete"
        with self.assertRaisesRegex(stages.Unknown, "partial native catalog"):
            trial.load("equipment_catalog")(player.stage)
        targets = player.stage.note.call_args.kwargs["targets"]
        self.assertEqual(targets["pcc"]["status"], "unknown")
        self.assertEqual(targets["pcc"]["inventory_status"], "absent")
        self.assertEqual(targets["ladder"]["inventory_status"], "found")
        self.assertEqual(targets["carrier"]["inventory_status"], "unclassified")

    def test_mounted_catalog_uses_only_the_verified_exit(self):
        player = EquipmentCatalogPlayer()
        player.driving = True
        player.stage.context["scene"] = "vehicle"
        trial.load("equipment_catalog")(player.stage)
        player.stage.press.assert_called_once_with("x", 180)
        player.stage.sim.assert_not_called()


class Equipment(unittest.TestCase):
    def test_switch_and_recall_without_a_third_person_fallback(self):
        player = Player()
        trial.load("equipment")(player.stage)
        self.assertFalse(player.drawn)
        player.stage.weapon.assert_not_called()

    def test_a_slow_draw_reaches_ready_before_the_trial_switches(self):
        player = Player()
        pending = 27  # the first draw took 4.16 seconds, later draws just 1.1

        def answer(*words):
            nonlocal pending
            result = player.answer(*words)
            if words == ("gun",) and result.get("gun") and pending:
                result["gun"]["state"] = 1
                pending -= 1
            return result

        player.stage.ask.side_effect = answer
        trial.load("equipment")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_modifier_that_only_holsters_fails_the_switch(self):
        player = Player()
        player.cycles = False
        with self.assertRaisesRegex(stages.Failed, "select a different item"):
            trial.load("equipment")(player.stage)

    def test_forgetting_the_cycled_item_breaks_recall(self):
        player = Player()
        player.remembers = False
        with self.assertRaisesRegex(stages.Failed, "recalls the selected item"):
            trial.load("equipment")(player.stage)
        self.assertFalse(player.drawn)


class Strike(unittest.TestCase):
    def test_the_right_b_strikes_only_with_the_setting_and_then_three_times_of_three(self):
        player = ButtonPlayer()
        trial.load("strike")(player.stage)
        self.assertEqual(player.stage.sim.call_args_list.count(mock.call("btn b press 150")), 6)
        self.assertEqual(player.stage.note.call_args.kwargs["struck"], [[24, 26, 114]] * 3)
        self.assertEqual(player.panel.fit["punch_on_b"], 0)  # as he had it

    def test_a_button_that_strikes_against_the_setting_is_caught(self):
        with self.assertRaisesRegex(stages.Failed, "only the gesture is to strike"):
            trial.load("strike")(ButtonPlayer("always").stage)

    def test_a_fighting_gate_that_stays_shut_in_first_person_is_the_mods_fault(self):
        with self.assertRaisesRegex(stages.Failed, "a strike after a tap of the right B"):
            trial.load("strike")(ButtonPlayer("never").stage)

    def test_a_strike_that_never_ends_proves_no_second_one(self):
        player = ButtonPlayer()
        player.strike_for = 100
        with self.assertRaisesRegex(stages.Failed, "the strike over"):
            trial.load("strike")(player.stage)

    def test_a_strike_already_going_a_gun_drawn_or_no_look_around_flag_is_broken(self):
        for knob, value in (("struck", 1.0), ("drawn", True)):  # a strike begun as the trial looks; a gun out
            player = ButtonPlayer()
            setattr(player, knob, value)
            with self.subTest(knob), self.assertRaisesRegex(stages.Broken, "bare-handed, with no strike going"):
                trial.load("strike")(player.stage)
        player = ButtonPlayer()
        words = player.flags
        player.flags = lambda near: " ".join(f"{int(w, 16) & ~4:08x}" if i == 0 else w for i, w in enumerate(words(near).split()))
        with self.assertRaisesRegex(stages.Broken, "not looking around in first person"):
            trial.load("strike")(player.stage)


class Magazine(unittest.TestCase):
    def test_right_b_reloads_between_two_aimed_shots(self):
        player = Player()
        trial.load("magazine")(player.stage)
        self.assertEqual(player.shots, 2)
        self.assertEqual(player.stage.sim.call_args_list.count(mock.call("btn b press 150")), 1)
        self.assertFalse(player.drawn)

    def test_a_button_that_does_nothing_is_not_a_reload(self):
        player = Player()
        player.tap_b = lambda ms: None
        with self.assertRaisesRegex(stages.Failed, "reloading"):
            trial.load("magazine")(player.stage)
        self.assertFalse(player.drawn)
        self.assertFalse(player.pressed)

    def test_a_weapon_change_during_reload_invalidates_the_trial(self):
        player = Player()
        tap = player.tap_b

        def switch(ms):
            tap(ms)
            player.chosen += 1

        player.tap_b = switch
        with self.assertRaisesRegex(stages.Failed, "same weapon"):
            trial.load("magazine")(player.stage)
        self.assertFalse(player.drawn)

    def test_a_counter_reset_or_a_second_shot_during_reload_is_a_failure(self):
        for change in (-1, 1):
            with self.subTest(change=change):
                player = Player()
                tap = player.tap_b

                def extra(ms):
                    tap(ms)
                    player.shots += change

                player.tap_b = extra
                with self.assertRaisesRegex(stages.Failed, "shot count"):
                    trial.load("magazine")(player.stage)
                self.assertFalse(player.drawn)


class Handload(unittest.TestCase):
    def test_the_support_hand_loads_a_magazine_without_a_button(self):
        player = Player()
        seen = []
        def picture(name, **_):
            if name == "spare-in-hand":
                seen.append((player.pressed.get(("grip", "l")), player.shots, player.hands[0][:3]))
        player.stage.picture.side_effect = picture
        trial.load("handload")(player.stage)
        self.assertEqual(len(seen), 1)
        self.assertEqual(seen[0][:2], (1, 1))
        self.assertTrue(1.20 < seen[0][2][1] < 1.26)
        self.assertEqual(sum("grip l 1" in c.args for c in player.stage.sim.call_args_list), 2)
        self.assertEqual(player.shots, 2)
        self.assertFalse(player.drawn)
        self.assertFalse(player.pressed)
        self.assertFalse(any("btn " in cmd for call in player.stage.sim.call_args_list for cmd in call.args))

    def test_a_revolver_says_nothing_of_a_spare_in_the_hand(self):
        player = Player()

        def drum(*words):
            return {"ok": True, "available": False, "drum": True} if words == ("gun", "magazine") else player.answer(*words)

        player.stage.ask.side_effect = drum
        with self.assertRaisesRegex(stages.Unknown, "revolver"):
            trial.load("handload")(player.stage)
        self.assertFalse(player.pressed)
        self.assertFalse(player.drawn)

    def test_an_earlier_spare_cannot_prove_the_current_presentation(self):
        player = Player()

        def stale(*words):
            data = player.answer(*words)
            if words == ("vr", "status"):
                data.update(spare_held=4, spare_ready=3, spare_pairs=3, empty_pairs=2)
            return data

        player.stage.ask.side_effect = stale
        with self.assertRaisesRegex(stages.Failed, "both eyes"):
            trial.load("handload")(player.stage)
        self.assertFalse(player.pressed)
        self.assertFalse(player.drawn)

    def test_opening_the_support_hand_must_reach_the_game(self):
        player = Player()
        player.tap_b = lambda ms: None
        with self.assertRaisesRegex(stages.Failed, "reload on release"):
            trial.load("handload")(player.stage)
        self.assertFalse(player.drawn)
        self.assertFalse(player.pressed)

    def test_a_shot_on_release_is_a_failure_even_if_the_reload_starts(self):
        player = Player()
        tap = player.tap_b

        def fire(ms):
            tap(ms)
            player.shots += 1

        player.tap_b = fire
        with self.assertRaisesRegex(stages.Failed, "shot count"):
            trial.load("handload")(player.stage)
        self.assertFalse(player.drawn)
        self.assertFalse(player.pressed)


class ReloadIntegrity(unittest.TestCase):
    def test_two_single_shots_do_not_allow_an_extra_bullet_before_or_after_either_pull(self):
        for name in ("magazine", "handload"):
            for fault in ("before", "after"):
                with self.subTest(trial=name, fault=fault):
                    player = Player()
                    def pause(seconds):
                        if (fault == "before" and seconds == 1 and not player.shots or
                                fault == "after" and seconds == 0.7 and player.shots == 2):
                            player.shots += 1
                        player.wait(seconds)
                    player.stage.pause.side_effect = pause
                    with self.assertRaisesRegex(stages.Failed, "shot count"):
                        trial.load(name)(player.stage)
                    self.assertFalse(player.drawn)

    def test_a_late_extra_shot_must_not_be_counted_as_a_successful_reload(self):
        for name in ("magazine", "handload"):
            with self.subTest(trial=name):
                player = Player()
                def pause(seconds):
                    if seconds == 1 and player.reloading_until:
                        player.shots += 1
                    player.wait(seconds)
                player.stage.pause.side_effect = pause
                with self.assertRaisesRegex(stages.Failed, "shot count"):
                    trial.load(name)(player.stage)
                self.assertFalse(player.drawn)

    def test_the_same_weapon_must_be_present_on_the_second_shot(self):
        for name in ("magazine", "handload"):
            with self.subTest(trial=name):
                player = Player()
                def read(*words):
                    r = player.answer(*words)
                    if words == ("gun",) and player.pulled and player.reloading_until:
                        r["gun"]["id"] += 1
                    return r
                player.stage.ask.side_effect = read
                with self.assertRaisesRegex(stages.Failed, "same weapon"):
                    trial.load(name)(player.stage)
                self.assertFalse(player.drawn)

    def test_even_a_failed_input_clear_must_attempt_to_holster(self):
        for name in ("magazine", "handload"):
            with self.subTest(trial=name):
                player = Player()
                def simulate(*words):
                    if "input clear" in words:
                        raise OSError("simulator went away")
                    player.simulate(*words)
                player.stage.sim.side_effect = simulate
                with self.assertRaisesRegex(OSError, "went away"):
                    trial.load(name)(player.stage)
                self.assertFalse(player.drawn)
