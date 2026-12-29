import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_placement import PlacementPlayer
import stage as stages
import trial


class ToolsWheel(unittest.TestCase):
    def test_regular_terminal_has_its_own_open_cancel_cycle_and_no_order_confirmation(self):
        for offer, ms in (("terminal_hold", 1650), ("terminal_tap", 140)):
            player = PlacementPlayer.for_trial("terminalvisit")
            player.terminal_offer = offer
            trial.load("terminalvisit")(player.stage)
            sent = [c.args for c in player.stage.press.call_args_list]
            self.assertEqual(sent, [("x", ms), ("b", 180)] * 2)
            self.assertFalse(player.terminal_open)
            self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_private_interior_approach_stops_before_checking_the_offer(self):
        player = PlacementPlayer.for_trial("terminalvisit")
        player.stage.context["scene"] = "interior"
        trial.load("terminalvisit")(player.stage)
        self.assertEqual([c.kwargs["yaw"] for c in player.stage.head.call_args_list], [180, 200])
        self.assertEqual([c.args for c in player.stage.stick.call_args_list], [(0, 1), (0, 0)] * 2)
        self.assertEqual([c.args[0] for c in player.stage.press.call_args_list], ["x", "b"] * 2)

    def test_a_cinematic_or_unrelated_page_does_not_prove_a_terminal_access(self):
        player = PlacementPlayer.for_trial("terminalvisit")
        original = player.stage.ask.side_effect
        player.stage.ask.side_effect = lambda *words: ({"ok": True, "known": True, "ready": True, "pages": [19]}
                                                        if words == ("menu",) and player.terminal_open else original(*words))
        with self.assertRaises(stages.Failed):
            trial.load("terminalvisit")(player.stage)
        self.assertEqual([c.args[0] for c in player.stage.press.call_args_list], ["x"])

    def test_terminal_does_not_send_x_while_another_page_is_open(self):
        player = PlacementPlayer.for_trial("terminalvisit")
        original = player.stage.ask.side_effect
        player.stage.ask.side_effect = lambda *words: ({"ok": True, "known": True, "ready": True, "pages": [19]}
                                                        if words == ("menu",) else original(*words))
        with self.assertRaisesRegex(stages.Failed, "no page open"):
            trial.load("terminalvisit")(player.stage)
        player.stage.press.assert_not_called()

    def test_only_catches_the_new_ladder_and_stops_after_one_pull(self):
        player = PlacementPlayer.for_trial("toolsladderuse")
        trial.load("toolsladderuse")(player.stage)
        self.assertTrue(player.last_step)
        self.assertTrue(player.first_step)
        self.assertFalse(player.pressed.get(("grip", "l")))
        measured = next(c.kwargs["ladder_use"] for c in player.stage.note.call_args_list if "ladder_use" in c.kwargs)
        self.assertLess(measured["descent"]["advance_m"], -.12)
        self.assertEqual([e["hand"] for e in measured["further"]], ["r", "l"])
        self.assertTrue(all(e["advance_m"] < -.12 for e in measured["further"]))
        self.assertEqual(len(measured["pull"]), 12)
        self.assertGreater(measured["advance_m"], .12)
        self.assertFalse(player.climbing)
        self.assertEqual(player.commit_count, 1)
        self.assertTrue(player.stage.context["restore_private_scene"])
        self.assertFalse(player.pressed.get(("grip", "r")))

    def test_climb_never_credits_a_descent_when_only_the_pad_moved(self):
        p = PlacementPlayer.for_trial("toolsladderuse")
        p.block_down = True
        with self.assertRaisesRegex(stages.Failed, "down the same ladder"):
            trial.load("toolsladderuse")(p.stage)
        self.assertFalse(p.last_step)
        self.assertFalse(p.climbing)

    def test_an_accepted_but_level_preview_does_not_spend_a_ladder_for_the_climb_trial(self):
        player = PlacementPlayer.for_trial("toolsladderuse")
        player.grade = 0.2
        with self.assertRaises(stages.Unknown):
            trial.load("toolsladderuse")(player.stage)
        self.assertEqual(player.commit_count, 0)
        self.assertFalse(player.last_step)

    def test_ladder_near_the_native_50_degree_limit_still_requires_attachment(self):
        for slope, allowed in ((.63, False), (.686, True)):
            player = PlacementPlayer.for_trial("toolsladderuse")
            player.grade = slope
            if allowed:
                trial.load("toolsladderuse")(player.stage)
            else:
                with self.assertRaises(stages.Unknown):
                    trial.load("toolsladderuse")(player.stage)
            self.assertEqual((player.commit_count, player.last_step), (int(allowed), allowed))

    def test_climbing_checks_both_the_signed_step_and_the_registered_ladder_location(self):
        for displacement, sideways in ((.70, False), (0, True)):
            player = PlacementPlayer.for_trial("toolsladderuse")
            player.anchor_shift, player.sideways = displacement, sideways
            with self.assertRaisesRegex(stages.Failed, "placement frame|up the same ladder"):
                trial.load("toolsladderuse")(player.stage)
            self.assertFalse(player.climbing)

    def test_offset_mesh_records_its_error_separately_from_the_climb(self):
        p = PlacementPlayer.for_trial("toolsladderuse")
        p.mesh_offset = .7
        trial.load("toolsladderuse")(p.stage)
        evidence = {k: v for call in p.stage.note.call_args_list for k, v in call.kwargs.items()}
        self.assertAlmostEqual(evidence["mesh_distance_m"], .7)
        self.assertFalse(evidence["mesh_within_35cm"])
        self.assertTrue(p.last_step)

    def test_another_offer_or_ladder_can_never_count_as_a_climb(self):
        for key, same in ((79, True), (74, False)):
            player = PlacementPlayer.for_trial("toolsladderuse")
            player.offered_key, player.same_ladder = key, same
            with self.assertRaises((stages.Unknown, stages.Failed)):
                trial.load("toolsladderuse")(player.stage)
            self.assertFalse(player.last_step)
            self.assertFalse(player.climbing)
            self.assertEqual(player.materialization_count, 1)

    def test_field_post_walk_is_limited_to_its_named_copy_and_the_native_foot_path(self):
        player = PlacementPlayer.for_trial("toolscqpfield")
        trial.load("toolscqpfield")(player.stage)
        self.assertGreaterEqual(player.where[1], 42)
        self.assertEqual((player.commit_count, player.held[0]), (1, (0, 0)))
        self.assertTrue(player.stage.context["restore_private_scene"])
        for stuck in (False, True):
            player = PlacementPlayer.for_trial("toolscqpfield")
            if stuck:
                player.stuck = True
            else:
                player.stage.context["scene"] = "interior"
            with self.assertRaises(stages.Unknown):
                trial.load("toolscqpfield")(player.stage)
            self.assertEqual((player.commit_count, player.held[0]), (0, (0, 0)))
            self.assertEqual(player.forwarded, [])

    def test_access_at_a_new_post_waits_out_a_busy_selection_and_never_claims_a_materials_page(self):
        p = PlacementPlayer.for_trial("toolspostopen")
        ask = p.stage.ask.side_effect
        delay = [True]

        def intermittent(*words, **kwargs):
            if p.post and words == ("arms", "inputs") and delay:
                delay.pop()
                return {"ok": False, "why": "no stable local pad selection"}
            return ask(*words, **kwargs)

        p.stage.ask.side_effect = intermittent
        trial.load("toolspostopen")(p.stage)
        self.assertEqual(delay, [])
        notes = {k: v for c in p.stage.note.call_args_list for k, v in c.kwargs.items()}
        self.assertEqual(len(notes["terminal_pages"]), 2)
        self.assertNotIn("construction_pages", notes)
        self.assertFalse(p.terminal_open)
        self.assertEqual([c.args for c in p.stage.press.call_args_list if c.args[0] in ("b", "x")],
                         [("x", 1650), ("b", 180)] * 2)

    def test_bridge_uses_the_offered_project_and_only_visits_a_construction_terminal(self):
        for offered in (False, True):
            p = PlacementPlayer.for_trial("toolsbridge")
            if not offered:
                p.projects = [342, 341]
                with self.assertRaises(stages.Unknown):
                    trial.load("toolsbridge")(p.stage)
                self.assertFalse(p.forwarded)
                continue
            trial.load("toolsbridge")(p.stage)
            self.assertEqual((p.project, p.materialization_count), (348, 1))
            self.assertFalse(p.terminal_open)
            notes = {k: v for c in p.stage.note.call_args_list for k, v in c.kwargs.items()}
            self.assertEqual(notes["unit_spend"]["delta"], 1)
            self.assertEqual(len(notes["construction_pages"]), 2)
            path = notes["field_path"]
            distance = math.dist(path[0][:2], path[-1][:2])
            self.assertTrue(115 <= distance <= 135, distance)
            self.assertTrue(p.stage.context["restore_private_scene"])

    def test_refused_bridge_keeps_its_first_visible_preview_without_confirmation(self):
        player = PlacementPlayer.for_trial("toolsbridge")
        player.fixed_block_mask = 2
        with self.assertRaisesRegex(stages.Unknown, "weapon readiness"):
            trial.load("toolsbridge")(player.stage)
        player.stage.picture.assert_any_call("bridge-restriction", full=True)
        self.assertEqual(player.commit_count, 0)
        self.assertFalse(player.forwarded)

    def test_alternate_bridge_site_never_uses_the_gate_walk(self):
        for scene in ("slope", "open-ground"):
            p = PlacementPlayer.for_trial("toolsbridge")
            p.stage.context["scene"] = scene
            trial.load("toolsbridge")(p.stage)
            self.assertEqual(p.project, 348)
            self.assertFalse(any("field_path" in c.kwargs for c in p.stage.note.call_args_list))
            self.assertEqual((p.materialization_count, p.terminal_open), (1, False))

    def test_walk_to_the_built_post_stops_and_requires_a_construction_offer(self):
        for offer in ("construction_hold", "terminal_hold", "truck", "none"):
            p = PlacementPlayer.for_trial("toolscqpvisit")
            p.near_offer = offer
            if offer == "construction_hold":
                trial.load("toolscqpvisit")(p.stage)
            else:
                with self.assertRaises(stages.Unknown):
                    trial.load("toolscqpvisit")(p.stage)
            self.assertEqual((p.materialization_count, p.held[0]), (1, (0, 0)))
            actions = [c.args for c in p.stage.press.call_args_list if c.args[0] in ("b", "x")]
            self.assertEqual(actions, [("x", 850), ("b", 180)] * 2 if offer == "construction_hold" else [])
            self.assertFalse(p.terminal_open)

    def test_post_refused_only_after_a_native_press_and_unchanged_stock(self):
        player = PlacementPlayer.for_trial("toolscqpblock")
        trial.load("toolscqpblock")(player.stage)
        self.assertEqual((player.project, player.commit_count, player.materialization_count), (341, 0, 0))
        self.assertEqual((len(player.forwarded), player.tool_stock[105]), (1, 2))

    def test_regular_terminal_never_acts_on_a_construction_or_vehicle_offer_or_outside_a_copy(self):
        for offer, copy in (("construction_hold", True), ("truck", True), ("terminal_tap", False)):
            player = PlacementPlayer.for_trial("terminalvisit")
            player.terminal_offer = offer
            if not copy:
                player.stage.context.pop("scene_sha256")
            with self.assertRaises(stages.Unknown):
                trial.load("terminalvisit")(player.stage)
            player.stage.press.assert_not_called()

    def test_cancel_then_reopen_and_equip_only_once(self):
        player = PlacementPlayer()
        trial.load("toolswheel")(player.stage)
        self.assertEqual(player.cancelled, 1)
        self.assertEqual(player.equipped, [107])
        self.assertIsNone(player.tool)
        self.assertEqual(player.stage.note.call_args.kwargs["page"], 1)

    def test_no_ladder_on_any_page_is_inconclusive(self):
        player = PlacementPlayer()
        player.offer_pages = [[], [104, 109]]
        with self.assertRaisesRegex(stages.Unknown, "no ladder"):
            trial.load("toolswheel")(player.stage)
        self.assertEqual(player.tab, "")
        self.assertEqual(player.equipped, [])


class ToolsPlacementProbe(unittest.TestCase):
    def test_hand_acceptance_rejects_head_driven_preview_and_cancels(self):
        player = PlacementPlayer()
        player.tool = 107
        player.preview_uses = "head"
        with self.assertRaisesRegex(stages.Failed, "follows the right hand"):
            trial.load("toolsaim")(player.stage)
        self.assertFalse(player.pressed.get(("trigger", "l")))
        self.assertEqual(player.tool, 107)

    def test_hand_acceptance_passes_with_independent_hand_aim(self):
        player = PlacementPlayer()
        player.tool = 107
        player.preview_uses = "hand"
        trial.load("toolsaim")(player.stage)
        self.assertFalse(player.pressed.get(("trigger", "l")))
        self.assertEqual(player.tool, 107)

    def test_isolates_camera_and_hand_without_confirming(self):
        for source in ("head", "hand"):
            with self.subTest(source=source):
                player = PlacementPlayer()
                player.tool = 107
                player.preview_uses = source
                player.preview_delay = .8
                trial.load("toolsplace")(player.stage)
                outcomes = [call.kwargs["follows"] for call in player.stage.note.call_args_list if "follows" in call.kwargs]
                self.assertEqual(outcomes, [source])
                self.assertEqual(player.tool, 107)
                commands = [word for call in player.stage.sim.call_args_list for word in call.args]
                self.assertNotIn("trigger r 1", commands)
                self.assertIn("trigger l 0", commands)

    def test_a_visible_preview_left_after_release_fails(self):
        player = PlacementPlayer()
        player.tool = 107
        player.preview_sticks = True
        with self.assertRaisesRegex(stages.Failed, "releasing LT closes"):
            trial.load("toolsplace")(player.stage)


class NativePccInput(unittest.TestCase):
    def test_the_parked_board_or_motorcycle_is_left_before_selecting_the_kit(self):
        for name in ("open-ground", "field-02", "flock"):
            with self.subTest(scene=name):
                player = PlacementPlayer()
                player.stage.context["scene"] = name
                player.driving, player.riding_board = True, name == "open-ground"
                trial.load("toolscqp")(player.stage)
                self.assertFalse(player.driving)
                self.assertEqual(player.stage.press.call_args_list[0].args, ("x", 180))
                self.assertEqual(player.equipped, [104])

    def test_an_unrecognized_mount_gets_no_button_press(self):
        player = PlacementPlayer()
        player.stage.context["scene"] = "open-ground"
        player.driving = True
        with self.assertRaisesRegex(stages.Broken, "parked board"):
            trial.load("toolscqp")(player.stage)
        player.stage.press.assert_not_called()
    def test_two_copies_of_105_are_equipped_by_distinct_slots(self):
        player = PlacementPlayer()
        player.offer_pages = [[107, 105], [105]]
        trial.load("toolscqp")(player.stage)
        self.assertEqual(player.equipped, [105, 105])
        self.assertEqual(player.equipped_slots, [2, 3])
        self.assertIsNone(player.tool)

    def test_reference_angle_probe_stops_on_a_project_change_and_cannot_confirm(self):
        from placement_trial import compare_angle
        from unittest import mock
        for change in ("project", "angle", "hidden", "hold"):
            p = PlacementPlayer.for_trial("toolscqpfield")
            pressed = []
            def observe(*words, **kwargs):
                if words == ("vr", "status"):
                    return dict(state="off")
                if words == ("pad", "status"):
                    return dict(xr=False, lt=255, rt=0)
                if words == ("gun", "placement", "flat"):
                    moved = len(pressed) > 1
                    return dict(placement=dict(tool=105, project=342 if change=="project" and moved else 351,
                                               visible=change!="hidden", angle_rad=.2 if moved and change=="angle" else .3,
                                               attack_state=4, fire_queue=0))
                if words[0] == "pad" and words[1].startswith("lt"):
                    pressed.append(words[1])
                return dict(ok=change!="hold")
            p.stage.ask.side_effect = observe
            with mock.patch("native_control_evidence.flat_pad_ready"):
                compare_angle(p.stage, 105, 351)
            self.assertEqual(len(pressed), 1 if change in ("hidden", "hold") else 2)
            self.assertNotIn("rt", "+".join(pressed))
            self.assertTrue(any(c.args == ("pad", "cancel") for c in p.stage.ask.call_args_list))
            p.stage.eyes.assert_called_once()

    def test_repeated_tilts_require_new_releases_same_project_and_an_intact_kit(self):
        for defect in ("", "spend", "repeat", "project", "queue", "loaded", "unequipped"):
            with self.subTest(defect=defect):
                p = PlacementPlayer.for_trial("toolsangle")
                strokes = 0
                def stick(x, y, side="l"):
                    nonlocal strokes
                    if p.pressed.get(("trigger", "l")) and side == "r" and y > .8:
                        strokes += 1
                    p.stick(x, y, side)
                def read(*words):
                    d = p.answer(*words)
                    if words == ("gun", "equipment", "pcc"):
                        if strokes and defect == "spend":
                            d["models"][1]["carried"] = 0
                        if strokes and defect == "loaded":
                            d["models"][1]["loaded_units"] = 0
                        if defect == "unequipped" and not p.tool:
                            d["models"][1]["loaded_units"] = int(bool(strokes))
                    if words == ("gun", "placement") and strokes == 2 and (v := d.get("placement")):
                        if defect == "repeat":
                            v["angle_rad"] = .1
                        if defect == "project":
                            v["project"] = 342
                        if defect == "queue":
                            v["fire_queue"] = 1
                    return d
                p.stage.ask.side_effect = read
                p.stage.stick.side_effect = stick
                if defect not in ("", "unequipped"):
                    with self.assertRaises(stages.Failed):
                        trial.load("toolsangle")(p.stage)
                else:
                    trial.load("toolsangle")(p.stage)
                    self.assertEqual(strokes, 3)
                self.assertFalse(p.tool)
                self.assertEqual(p.right_stick, (0, 0))
                self.assertFalse(p.forwarded)

    def test_chiral_angle_trial_skips_the_ramp_and_never_confirms(self):
        for offered in (True, False):
            p = PlacementPlayer.for_trial("toolschiral")
            if offered:
                trial.load("toolschiral")(p.stage)
                self.assertEqual(p.cycles, 3)
            else:
                p.projects.remove(350)
                with self.assertRaises(stages.Unknown):
                    trial.load("toolschiral")(p.stage)
                self.assertEqual(p.cycles, 2)
            self.assertFalse(p.forwarded)
            self.assertFalse(p.tool)

    def test_pcc_uses_only_live_projects_for_angle_checks_and_never_confirms(self):
        for offered in (True, False):
            p = PlacementPlayer.for_trial("toolscqpfield")
            p.x_changes_project = True
            p.adjusts = True

            def answer(*words):
                row = p.answer(*words)
                if words[:2] == ("gun", "placement") and (v := row.get("placement")):
                    if offered and v.get("visible") and v.get("project") == 341:
                        v["angle_rad"] = .1 * p.adjusted
                return row

            p.stage.ask.side_effect = answer
            if offered:
                trial.load("toolsangle")(p.stage)
                self.assertEqual(p.cycles, 1)
            else:
                with self.assertRaises(stages.Unknown):
                    trial.load("toolsangle")(p.stage)
            self.assertFalse(p.forwarded)
            self.assertFalse(p.tool)
            self.assertEqual(p.right_stick, (0, 0))

    def test_ladder_adjustment_follows_a_visible_preview_without_confirming(self):
        p = PlacementPlayer.for_trial("toolsadjust")
        p.adjusts = False
        press = p.stage.press.side_effect

        def adjust(button, ms):
            if button == "x" and p.tool == 107 and p.pressed.get(("trigger", "l")):
                p.adjustments.append({"adjustment_pressed": 4})
                p.adjusted = 1
            else:
                press(button, ms)

        p.stage.press.side_effect = adjust
        trial.load("toolsadjust")(p.stage)
        self.assertEqual((p.adjusted, p.commit_count), (1, 0))
        self.assertIsNone(p.tool)
        self.assertNotIn("trigger r 1", [v for c in p.stage.sim.call_args_list for v in c.args])

    def test_a_project_switch_is_native_and_does_not_consume_the_pcc(self):
        player = PlacementPlayer()
        player.tool = 104
        trial.load("toolscqp")(player.stage)
        self.assertEqual((player.tool, player.project), (104, 321))
        commands = [word for call in player.stage.sim.call_args_list for word in call.args]
        self.assertNotIn("trigger r 1", commands)

    def test_a_project_change_without_a_fresh_cycle_request_cannot_prove_the_shortcut(self):
        player = PlacementPlayer()
        player.tool = 104
        ask = player.stage.ask.side_effect

        def stale(*words):
            data = ask(*words)
            if words == ("gun", "project"):
                data.update(cycle_requests=0, cycle_accepted=0)
            return data

        player.stage.ask.side_effect = stale
        with self.assertRaisesRegex(stages.Failed, "single fresh cycle"):
            trial.load("toolscqpx")(player.stage)

    def test_unchanged_native_project_is_inconclusive(self):
        player = PlacementPlayer()
        player.tool = 104
        player.x_changes_project = False
        with self.assertRaisesRegex(stages.Unknown, "did not change the PCC"):
            trial.load("toolscqpx")(player.stage)
        self.assertEqual((player.tool, player.project), (104, 320))
        trial.load("toolscqp")(player.stage)
        self.assertEqual((player.tool, player.project), (104, 321))


class NativePlacementCommit(unittest.TestCase):
    def test_ladder_can_find_a_site_across_the_slope_without_sending_rt_during_search(self):
        player = PlacementPlayer.for_trial("toolsconfirm")
        player.fixed_block_mask = 2
        turn = player.stage.point.side_effect

        def search(where):
            player.fixed_block_mask = 1 if where[0] < -1.65 and abs(where[2]) < .8 else 2
            return turn(where)

        player.stage.point.side_effect = search
        trial.load("toolsconfirm")(player.stage)
        self.assertEqual((player.commit_count, player.tool_stock[107]), (1, 1))
        self.assertEqual(len(player.forwarded), 1)

    def test_field_post_can_find_the_clear_side_of_a_narrow_boundary(self):
        player = PlacementPlayer.for_trial("toolscqpfield")
        turn = player.stage.point.side_effect

        def search(where):
            clear = where[0] < -2 and where[1] > 1 and .15 < where[2] < .55
            player.fixed_block_mask = 1 if clear else 2
            return turn(where)

        player.stage.point.side_effect = search
        trial.load("toolscqpfield")(player.stage)
        self.assertEqual((player.commit_count, len(player.forwarded)), (1, 1))

    def test_lateral_walk_follows_the_same_anchor_repays_no_unit_and_checks_the_neutral_stick(self):
        for switched in (False, True):
            p = PlacementPlayer.for_trial("toolsrope")
            p.tool_units[109] = 3
            ask = p.stage.ask.side_effect

            def answer(*words):
                result = ask(*words)
                if p.rope_attached and p.held[0][0] and switched and words == ("gun", "construction", "climb"):
                    result["attached_number"] += 1
                return result

            p.stage.ask.side_effect = answer
            if switched:
                with self.assertRaises(stages.Unknown):
                    trial.load("toolsropewalk")(p.stage)
            else:
                trial.load("toolsropewalk")(p.stage)
                self.assertEqual(p.world_buttons_while_attached, ["x"])
                self.assertFalse(p.rope_attached)
            self.assertEqual((p.held[0], p.tool_units[109]), ((0, 0), 2))

    def test_rope_pull_measures_both_ways_up_and_tells_a_deaf_hand_from_an_open_one(self):
        player = PlacementPlayer.for_trial("toolsropepull")
        trial.load("toolsropepull")(player.stage)
        report = next(call.kwargs["rope_pull"] for call in player.stage.note.call_args_list if "rope_pull" in call.kwargs)
        self.assertTrue(.3 < report["stick_up"]["metres_per_second"] <= .9 * player.climb_speed)  # each question takes time too
        for name, pulled in (("pull_0_r", .30), ("pull_1_l", .12)):
            self.assertEqual(report[name]["pulled_m"], pulled)
            self.assertAlmostEqual(report[name]["travel_m"], player.step, delta=.03)
        self.assertEqual((report["open_hand"]["asked"], player.rope_attached), (False, False))
        for fault, why in (("deaf", "asked the game to climb"), ("any_hand", "open hand"), ("turns_around", "looking up or down")):
            player = PlacementPlayer.for_trial("toolsropepull")
            setattr(player, fault, True)
            with self.assertRaisesRegex(stages.Failed, why):
                trial.load("toolsropepull")(player.stage)

    def test_rope_wall_needs_a_real_wall_and_sees_a_bounce_at_its_edge(self):
        def climb(**faults):
            player = PlacementPlayer.for_trial("toolsropewall")
            vars(player).update(faults)
            trial.load("toolsropewall")(player.stage)
            return next(call.kwargs["rope_pull"] for call in player.stage.note.call_args_list if "rope_pull" in call.kwargs)

        report = climb()
        self.assertLess(report["over_the_edge_m"], -.3)
        self.assertEqual({report[f"pull_{i}_{side}"]["mode"] for i, side in enumerate("rlrl")}, {1})
        with self.assertRaisesRegex(stages.Unknown, "no wall"):
            climb(wall_at=None)
        with self.assertRaisesRegex(stages.Failed, "back up"):
            climb(bounces=True)

    def test_a_look_over_the_shoulder_at_the_wall_wants_only_the_hands(self):
        trial.load("toolsropeback")(PlacementPlayer.for_trial("toolsropeback").stage)
        player = PlacementPlayer.for_trial("toolsropeback")
        player.whole = True
        with self.assertRaisesRegex(stages.Failed, "only his hands"):
            trial.load("toolsropeback")(player.stage)
        player = PlacementPlayer.for_trial("toolsropeback")
        player.packed = True
        with self.assertRaisesRegex(stages.Failed, "the pack on his back goes with him"):
            trial.load("toolsropeback")(player.stage)
        for left, problem in (("sensor", "the shoulder sensor"), ("pod", "the pod"), ("rack", "a rack on either arm")):
            player = PlacementPlayer.for_trial("toolsropeback")
            player.left_over = {left}
            with self.subTest(left), self.assertRaisesRegex(stages.Failed, problem):
                trial.load("toolsropeback")(player.stage)

    def test_one_anchor_unit_can_be_spent_while_the_package_remains(self):
        player = PlacementPlayer.for_trial("toolsrope")
        player.tool_stock[109] = 1
        player.tool_units[109] = 3
        trial.load("toolsrope")(player.stage)
        self.assertEqual((player.tool_stock[109], player.tool_units[109], player.materialization_count), (1, 2, 1))

    def test_post_on_another_named_copy_needs_the_same_offer_and_site(self):
        player = PlacementPlayer.for_trial("toolscqpbuild")
        player.stage.context["scene"] = "slope"
        trial.load("toolscqpbuild")(player.stage)
        self.assertEqual((player.project, player.commit_count, player.materialization_count), (341, 1, 1))
        self.assertTrue(player.stage.context["restore_private_scene"])
        for field in ("scene", "scene_sha256"):
            player = PlacementPlayer.for_trial("toolscqpbuild")
            player.stage.context.pop(field)
            with self.assertRaises(stages.Unknown):
                trial.load("toolscqpbuild")(player.stage)
            self.assertEqual(player.forwarded, [])

    def test_rope_spend_trial_proves_attachment_exit_and_one_unit_without_moving(self):
        player = PlacementPlayer.for_trial("toolsropespend")
        player.tool_stock[109], player.tool_units[109] = 1, 3
        trial.load("toolsropespend")(player.stage)
        for call in player.stage.stick.call_args_list:
            if len(call.args) == 2:
                self.assertEqual(call.args, (0, 0))
        self.assertEqual(player.world_buttons_while_attached, ["x"])
        proof = next(call.kwargs["unit_spend"] for call in player.stage.note.call_args_list if "unit_spend" in call.kwargs)
        self.assertEqual(proof["delta"], 1)

    def test_cqp_build_selects_an_offered_post_then_records_one_native_spend(self):
        player = PlacementPlayer.for_trial("toolscqpbuild")
        trial.load("toolscqpbuild")(player.stage)
        self.assertEqual((player.project, player.commit_count, player.materialization_count), (341, 1, 1))
        self.assertEqual(player.tool_stock[105], 1)
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_ladder_preview_on_direct_refusal_branch_does_not_attempt_confirmation(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 107)
        player.fixed_block_mask = 2
        with self.assertRaisesRegex(stages.Unknown, "weapon readiness"):
            trial.load("toolsconfirm")(player.stage)
        self.assertEqual(player.forwarded, [])
        self.assertEqual(player.tool_stock[107], 2)

    def test_ladder_refusal_trial_sends_rt_once_on_the_direct_refusal_branch(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 107)
        player.fixed_block_mask = 2
        trial.load("toolsladderblock")(player.stage)
        self.assertEqual(len(player.forwarded), 1)
        self.assertEqual((player.commit_count, player.tool_stock[107]), (0, 2))

    def test_ladder_trial_requires_distinct_native_creation_and_tool_spend(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 107)
        player.fixed_block_mask = 1
        trial.load("toolsconfirm")(player.stage)
        self.assertEqual(player.commit_count, 1)
        self.assertEqual(player.tool_stock[107], 1)
        self.assertEqual(player.materialization_count, 1)
        self.assertEqual(len(player.forwarded), 1)

    def test_anchor_rejection_has_its_own_verdict_at_an_all_blocked_site(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 109)
        player.fixed_block_mask = 1
        trial.load("toolsropeblock")(player.stage)
        self.assertEqual((player.commit_count, player.tool_stock[109]), (0, 2))
        self.assertEqual(len(player.forwarded), 1)

    def test_a_spend_after_the_old_400ms_window_exercises_and_leaves_the_same_rope(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 109)
        player.fixed_block_mask = 1
        player.accept_flagged_preview = True
        player.construction_delay = 1.7
        with self.assertRaisesRegex(stages.Failed, "accepted this attempt"):
            trial.load("toolsropeblock")(player.stage)
        self.assertEqual((player.commit_count, player.materialization_count, player.tool_stock[109]), (1, 1, 1))
        self.assertFalse(player.rope_attached)
        self.assertTrue(player.stage.context["restore_private_scene"])
        self.assertEqual(player.world_buttons_while_attached, ["x"])
        measured = next(call.kwargs["rope_use"] for call in player.stage.note.call_args_list if "rope_use" in call.kwargs)
        after_exit = next(call.kwargs["placement_after_exit"] for call in player.stage.note.call_args_list
                          if "placement_after_exit" in call.kwargs)
        self.assertTrue(measured["attached"]["same_structure"])
        self.assertGreaterEqual(measured["travel_m"], .12)
        self.assertLessEqual(measured["pause_drift_m"], .08)
        self.assertEqual((after_exit["climb"]["action"], after_exit["stock"][109], after_exit["offered"][109]), (1, 1, 1))

    def test_a_transient_attachment_without_a_factory_receipt_is_inconclusive(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 109)
        player.fixed_block_mask = 1

        def pause(seconds):
            player.wait(seconds)
            if player.forwarded:
                since_pull = player.time - player.forwarded[-1][0] / 1000
                player.rope_attached = .2 <= since_pull < 1.2

        player.stage.pause.side_effect = pause
        with self.assertRaisesRegex(stages.Unknown, "attached .* no matching native creation"):
            trial.load("toolsropeblock")(player.stage)
        self.assertEqual((player.commit_count, player.tool_stock[109]), (0, 2))
        self.assertEqual(player.world_buttons_while_attached, [])
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_walk_uses_a_steady_grounded_rope_and_samples_the_actual_stick_before_stopping(self):
        player = PlacementPlayer.for_trial("toolsrope")
        original = player.stage.stick.side_effect
        def steep(x, y, side="l"):
            if player.rope_attached and side == "l" and y > -.8:
                return original(0, 0, side)
            return original(x, y, side)
        player.stage.stick.side_effect = steep
        trial.load("toolsrope")(player.stage)
        measured = next(c.kwargs["rope_use"] for c in player.stage.note.call_args_list if "rope_use" in c.kwargs)
        self.assertLessEqual(measured["pulses"][-1]["stick_y"], -.8)
        self.assertIn("pad", measured["pulses"][-1]["trace"][0])
        self.assertGreaterEqual(len(measured["coast"]), 4)
        self.assertIn("pad", measured["coast"][-1])
        self.assertLessEqual(measured["rest_drift_m"], .05)
        self.assertGreaterEqual(measured["travel_m"], .12)
        self.assertEqual(player.held[0], (0, 0))

    def test_rope_coast_requires_fresh_neutral_xr_input(self):
        for override in ({"ly": 32767}, {"fresh": False}):
            with self.subTest(override=override):
                player = PlacementPlayer.for_trial("toolsrope")

                def answer(*words, **kwargs):
                    row = player.answer(*words, **kwargs)
                    if (words == ("pad", "status") and player.rope_attached and not row["ly"]
                            and player.where != [0, 0]):
                        row.update(override)
                    return row

                player.stage.ask.side_effect = answer
                with self.assertRaisesRegex(stages.Unknown, "fresh neutral XR"):
                    trial.load("toolsrope")(player.stage)
                self.assertFalse(player.rope_attached)

    def test_vertical_or_transitional_rope_never_receives_an_exit_button(self):
        for mode in (1, None):
            with self.subTest(mode=mode):
                player = PlacementPlayer()
                player.configure_build("slope-2", 109)
                player.fixed_block_mask = 0
                player.rope_mode = mode
                with self.assertRaisesRegex(stages.Unknown, "not on the ground"):
                    trial.load("toolsrope")(player.stage)
                self.assertEqual(player.world_buttons_while_attached, [])
                self.assertTrue(player.stage.context["restore_private_scene"])
                commands = [word for call in player.stage.sim.call_args_list for word in call.args]
                self.assertNotIn("click r down", commands)

    def test_lt_release_has_its_own_verdict_at_an_all_valid_site(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 107)
        player.fixed_block_mask = 0
        trial.load("toolscancel")(player.stage)
        self.assertEqual((player.commit_count, player.tool_stock[107]), (0, 2))
        self.assertEqual(player.forwarded, [])

    def test_a_control_history_that_lost_the_pull_cannot_prove_a_cancel(self):
        # S018/082 and 050014/043 built an anchor and yet recorded no fire request: VR had started again since the pull.
        later = [(9000 + i, 4 * (i % 2)) for i in range(80)]
        for name, history in (("new session", [(9000, 0)]), ("longer new session", later[:20]), ("pushed out", None)):
            with self.subTest(name):
                player = PlacementPlayer()
                player.configure_build("slope-2", 107)
                player.fixed_block_mask = 0
                original = player.stage.sim.side_effect

                def simulate(*lines):
                    original(*lines)
                    if "trigger r 0" in lines and any(event[1] & 2 for event in player.controls):
                        player.controls = player.controls + later if history is None else history

                player.stage.sim.side_effect = simulate
                with self.assertRaisesRegex(stages.Unknown, "pad trace"):
                    trial.load("toolscancel")(player.stage)
                self.assertEqual(player.commit_count, 0)

    def test_a_cancel_needs_the_pull_itself_in_the_control_history(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 107)
        player.fixed_block_mask = 0
        player.unseen_trigger = True
        with self.assertRaisesRegex(stages.Unknown, "never saw the right trigger"):
            trial.load("toolscancel")(player.stage)

    def test_a_spent_tool_without_native_creation_cannot_pass(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 107)
        player.fixed_block_mask = 1
        player.materialize = False
        with self.assertRaisesRegex(stages.Failed, "native ladder to materialize"):
            trial.load("toolsconfirm")(player.stage)
        self.assertEqual(player.commit_count, 1)

    def test_anchor_without_an_anchor_offer_is_inconclusive_without_triggering(self):
        player = PlacementPlayer()
        player.configure_build("slope-2", 107)
        with self.assertRaisesRegex(stages.Unknown, "climbing anchor"):
            trial.load("toolsrope")(player.stage)
        self.assertEqual(player.commit_count, 0)

    def test_terminal_only_opens_and_cancels_a_native_construction_offer(self):
        player = PlacementPlayer()
        player.terminal_offer = "terminal_hold"
        with self.assertRaisesRegex(stages.Unknown, "foundation"):
            trial.load("toolsterminal")(player.stage)
        player.stage.press.assert_not_called()
        player.terminal_offer = "construction_tap"
        trial.load("toolsterminal")(player.stage)
        self.assertFalse(player.terminal_open)
        self.assertEqual([call.args[0] for call in player.stage.press.call_args_list], ["x", "b", "x", "b"])

    def test_construction_offer_does_not_make_system_page_a_terminal(self):
        player = PlacementPlayer.for_trial("toolsterminal")

        def answer(*words, **kwargs):
            row = player.answer(*words, **kwargs)
            if words == ("menu",) and player.terminal_open:
                row["pages"] = [28]
            return row

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Failed, "settled native construction page"):
            trial.load("toolsterminal")(player.stage)
        self.assertEqual([call.args[0] for call in player.stage.press.call_args_list], ["x"])
