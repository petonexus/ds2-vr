"""The trial of the gun's own magazine against a small gun that drops, takes, loads and counts, and against guns that cheat."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_own_magazine import MagazinePlayer, ModelPlayer
import own_magazine_trial
import stage as stages
import trial

class OwnMagazineTrial(unittest.TestCase):
    def run_trial(self, gun, name="ownmagazine"):
        original = gun.fit.copy()
        try:
            trial.load(name)(gun)
        finally:
            self.assertEqual((gun.drawn, gun.fit, gun.slot), (False, original, 4))

    def test_both_reloads_count_one_magazine_and_every_round(self):
        gun = MagazinePlayer()
        self.run_trial(gun)
        self.assertEqual(gun.pictures, [f"m{model}-{step}" for model in (158, 47) for step in ("out", "hand", "dry")])
        self.assertEqual({key: gun.steps[key] for key in ("drop", "seat", "rack", "restore")},
                         {"drop": 4, "seat": 4, "rack": 4, "restore": 0})
        self.assertEqual(gun.loaded + gun.reserve + gun.shots, 45)
        for model in (158, 47):
            self.assertEqual(gun.notes[f"ammo_{model}"]["dry"]["after"]["model"], model)
        self.assertEqual([row["magazine"]["available"] for row in gun.notes["offered"]], [False, True, True])

    def test_no_extra_gun_can_replace_either_required_gun_or_its_magazine(self):
        for slot, model in ((12, 158), (13, 47)):
            for missing in ("gun", "magazine"):
                with self.subTest(model=model, missing=missing):
                    gun = MagazinePlayer()
                    gun.fit.update(magazine_on_b=0, physical_reload=0)
                    gun.wheel[14] = 19
                    if missing == "gun":
                        del gun.wheel[slot]
                    else:
                        gun.no_magazine.add(model)
                    with self.assertRaisesRegex(stages.Failed, str(model)):
                        self.run_trial(gun)
                    self.assertIn("steps_19_button", gun.notes)
                    self.assertIn("steps_19_dry", gun.notes)

    def test_partial_panel_change_is_checked_and_undone(self):
        gun = MagazinePlayer()
        ask = gun.ask

        def ignore_setting(*words):
            if words == ("panel", "set", "physical_reload", "0"):
                return {"ok": True, "fit": gun.fit.copy()}
            return ask(*words)

        gun.ask = ignore_setting
        with self.assertRaisesRegex(stages.Failed, "physical_reload"):
            self.run_trial(gun)
        self.assertFalse(gun.pictures)

    def test_a_gun_that_cheats_fails(self):
        for change, why in (({"empties": 2}, "each step once"), ({"takes_reserve": False}, "loaded the gun from its reserve"),
                            ({"racks_itself": True}, "to be bolt"), ({"refills_dry": True}, "did not run dry|was a shot")):
            with self.subTest(change), self.assertRaisesRegex((stages.Failed, stages.Unknown), why):
                gun = MagazinePlayer()
                vars(gun).update(change)
                self.run_trial(gun)

    def test_what_interrupts_a_reload_loses_nothing(self):
        gun = MagazinePlayer()
        self.run_trial(gun, "ownmagazine_edges")
        self.assertEqual((gun.loaded + gun.reserve + gun.shots, gun.place), (45, "in"))
        for change, why in (({"keeps_pieces": True}, "to be in"), ({"loses_rounds": 1}, "every round is still there")):
            with self.subTest(change), self.assertRaisesRegex(stages.Failed, why):
                gun = MagazinePlayer()
                vars(gun).update(change)
                self.run_trial(gun, "ownmagazine_edges")

    def test_the_system_page_without_the_map_closes_with_b(self):
        gun = MagazinePlayer()
        self.run_trial(gun, "ownmagazine_edges")
        self.assertEqual((gun.loaded + gun.reserve + gun.shots, gun.into_menu), (45, []))
        self.assertIn("pages [19], b to close them", "".join(gun.notes["timeline"]))

    def test_a_menu_that_stays_open_gets_no_other_button(self):
        gun = MagazinePlayer()
        gun.menu_stays = True
        with self.assertRaisesRegex(stages.Failed, "no reload, the trigger held"):
            trial.load("ownmagazine_edges")(gun)
        self.assertEqual((gun.into_menu, gun.fit["auto_reload"], gun.context["restore_private_scene"]), ([], 1, True))
        self.assertIn("cleanup", gun.notes["timeline"][-1])

    def test_vr_off_inside_the_system_page_names_the_step_that_ends_the_game(self):
        gun = MagazinePlayer()
        trial.load("ownmagazine_vroff")(gun)
        self.assertEqual((gun.pictures, gun.into_menu), (["page-in", "page-out"], ["weapon"] * 2))
        for place, why in (("in", "no reload"), ("out", "a magazine out")):
            with self.subTest(place):
                gun = MagazinePlayer()
                gun.dies_in = place
                with self.assertRaisesRegex(stages.Broken, "stopped answering"):
                    trial.load("ownmagazine_vroff")(gun)
                self.assertIn(f"the trigger held: {why}", "".join(gun.notes["timeline"][-6:]))


class CreatedModels(unittest.TestCase):
    def test_measure_existing_physical_magazines_without_granting_ammunition(self):
        gun = ModelPlayer()
        gun.fit["physical_reload"] = 0
        original = gun.fit.copy()
        trial.load("ownmagazine")(gun, physical=True)
        self.assertEqual(gun.notes["verified_models"], [158, 47])
        self.assertTrue(gun.notes["physical"])
        for model in (158, 47):
            self.assertIs(gun.notes[f"contact_{model}_dry"]["mount_captured"], True)
        self.assertFalse(gun.requests or gun.drawn)
        self.assertEqual(gun.fit, original)
        self.assertEqual(gun.loaded + gun.reserve + gun.shots, 45)

    def test_all_shotgun_wells_are_behind_the_grip(self):
        gun = ModelPlayer()
        models = (*range(28, 36), 147, 148, 155, 156, 225)
        self.run_models(gun, models, physical=True)
        self.assertEqual(gun.notes["verified_models"], list(models))
        self.assertTrue(all(gun.notes[f"contact_{m}_dry"]["mount_error_mm"] < 1 for m in models))

    def test_the_physical_trial_exercises_ten_different_wells(self):
        gun = ModelPlayer()
        trial.load("ownmagazine_physical")(gun)
        self.assertIs(gun.notes["physical"], True)
        self.assertEqual(sorted(gun.notes["verified_models"]), [10, 20, 24, 26, 28, 39, 40, 42, 44, 48])

    def test_physical_reloads_capture_both_contacts_and_restore_the_old_mode(self):
        gun = ModelPlayer()
        gun.fit["physical_reload"] = 0
        self.run_models(gun, (10, 39), physical=True)
        self.assertIs(gun.notes["physical"], True)
        self.assertEqual(gun.notes["verified_models"], [10, 39])
        for model in (10, 39):
            for name in ("button", "dry"):
                contact = gun.notes[f"contact_{model}_{name}"]
                self.assertEqual(contact["loaded"], 0 if name == "dry" else 4)
                self.assertTrue(contact["mount_captured"])
                self.assertLess(contact["mount_error_mm"], 1)

    def test_a_fallback_or_a_bad_joint_cannot_pass_for_physical_contact(self):
        for fault in ({"mount_captured": False}, {"mount_error_mm": None}, {"mount_error_mm": 55.0},
                      {"mount_rotation_cos": .9}, {"mount_rotation_cos": True}, {"mount_error_mm": float("nan")}):
            with self.subTest(fault=fault):
                gun = ModelPlayer()
                gun.fit["physical_reload"] = 0
                ask = gun.ask

                def wrong(*words):
                    reply = ask(*words)
                    if words == ("gun", "magazine") and reply["place"] == "hand" and not reply["loaded"]:
                        reply.update(fault)
                    return reply

                gun.ask = wrong
                with self.assertRaises((stages.Failed, stages.Unknown)):
                    self.run_models(gun, (39,), physical=True)
                self.assertEqual(gun.notes["verified_models"], [])
                self.assertIn("steps_39_button", gun.notes)

    def test_empty_scopes_lower_then_require_a_new_squeeze_before_firing(self):
        for model in (24, 26, 27):
            with self.subTest(model=model):
                gun = ModelPlayer()
                sim, aim = gun.sim, []

                def watch(*lines):
                    aim.extend((line, gun.loaded) for line in lines if line.startswith("trigger l "))
                    if "trigger l 1" in lines:
                        self.assertEqual(gun.place, "in")
                    sim(*lines)

                gun.sim = watch
                self.run_models(gun, (model,))
                self.assertIn(("trigger l 0", 0), aim)
                self.assertEqual(aim[-1], ("trigger l 1", 2))
                self.assertEqual(gun.notes[f"ammo_{model}"]["dry"]["after"]["state"], 4)

    def test_a_lowered_ordinary_rifle_is_not_an_aimed_dry_sample(self):
        gun = ModelPlayer()
        ask = gun.ask

        def lowered(*words):
            reply = ask(*words)
            if words == ("gun", "ammo") and not reply["loaded"]:
                reply["state"] = 2
            return reply

        gun.ask = lowered
        with self.assertRaises(stages.Unknown):
            self.run_models(gun, (10,))
        self.assertEqual(gun.notes["verified_models"], [])

    def test_a_late_pipe_reply_cannot_hold_an_automatic_pistol_for_the_next_round(self):
        gun = ModelPlayer()
        sim, pulls = gun.sim, []

        def late(*lines):
            sim(*lines)
            for line in lines:
                if line.startswith("trigger r pull"):
                    pulls.append(line)
                elif line == "trigger r 1" and gun.place == "in":
                    gun.pause(.12)

        gun.sim = late
        own_magazine_trial.prove_models(gun, (40,))
        self.assertEqual(pulls, ["trigger r pull 50"] * 3)
        self.assertEqual(gun.notes["verified_models"], [40])

    def run_models(self, gun, models=None, *, physical=False):
        original = gun.fit.copy()
        try:
            if models is None:
                trial.load("ownmagazine_models")(gun)
            else:
                own_magazine_trial.prove_models(gun, models, physical=physical)
        finally:
            self.assertEqual(gun.fit, original)
            self.assertFalse(gun.drawn or gun.trigger or gun.aim or gun.grip or gun.armed)
            self.assertEqual(gun.wheel[12], 158)
            if gun.requests:
                self.assertEqual(gun.requests[-2:], [("gun.reload_trial", 0), ("gun.give", 0)])
                self.assertTrue(gun.context["restore_private_scene"])

    def test_each_new_model_consumes_the_trial_stock_in_two_reloads(self):
        gun = ModelPlayer()
        self.run_models(gun)
        models = [10, 24, 28, 39, 44]
        self.assertEqual(gun.notes["verified_models"], models)
        self.assertEqual(gun.requests[:-2], [(key, m) for m in models for key in ("gun.reload_trial", "gun.give")])
        for model in models:
            for action in ("button", "dry"):
                steps = gun.notes[f"steps_{model}_{action}"]
                self.assertEqual((steps["seat"], steps["rack"]), (1, int(model != 39)))
            ammo = gun.notes[f"ammo_{model}"]
            self.assertEqual(ammo["button"]["before"]["reserve"], 2)
            after = ammo["dry"]["after"]
            self.assertEqual((after["model"], after["loaded"], after["reserve"]), (model, 1, 0))

    def test_the_trade_stays_in_its_slot_even_when_an_older_twin_is_offered_first(self):
        gun = ModelPlayer()
        gun.wheel = {4: 43, 13: 24, 12: 158}
        self.run_models(gun, (10, 24))
        self.assertEqual(gun.notes["verified_models"], [10, 24])
        self.assertEqual([s["ammo"]["instance"] for s in gun.notes["model_stock"]], [12, 12])
        self.assertEqual(gun.wheel, {4: 43, 13: 24, 12: 158})

    def test_the_old_twin_cannot_stand_in_for_a_missing_traded_slot(self):
        gun = ModelPlayer()
        gun.wheel = {4: 43, 13: 24, 12: 158}
        ask = gun.ask

        def missing(*words):
            reply = ask(*words)
            if words == ("gun", "slot") and gun.slot == 12 and gun.wheel[12] == 24:
                reply["model"] = 47
            return reply

        gun.ask = missing
        with self.assertRaises(stages.Failed):
            self.run_models(gun, (10, 24))
        self.assertEqual(gun.notes["verified_models"], [10])
        self.assertNotIn("ammo_24", gun.notes)

    def test_incomplete_feed_is_rejected_before_firing(self):
        gun = ModelPlayer()
        ask = gun.ask

        def incomplete(*words):
            reply = ask(*words)
            if words == ("gun", "ammo"):
                reply.pop("feed", None)
            return reply

        gun.ask = incomplete
        with self.assertRaises(stages.Unknown):
            self.run_models(gun, (10,))
        self.assertFalse(gun.shots)

    def test_other_mount_variants_use_the_same_two_proofs(self):
        gun = ModelPlayer()
        trial.load("ownmagazine_variants")(gun)
        self.assertEqual(gun.notes["verified_models"], [20, 26, 40, 42, 48])
        for model in gun.notes["verified_models"]:
            self.assertEqual(gun.notes[f"ammo_{model}"]["button"]["after"]["reserve"], 2)
            self.assertEqual(gun.notes[f"ammo_{model}"]["dry"]["after"]["reserve"], 0)
        self.assertFalse(gun.drawn or gun.trigger or gun.aim or gun.grip or gun.armed)
        self.assertTrue(gun.context["restore_private_scene"])

    def test_no_requests_on_an_unverified_copy_or_invalid_batch(self):
        for change, models in (({"scene": "other"}, (10,)), ({"scene_sha256": ""}, (10,)),
                               ({"scene_sha256": "x" * 64}, (10,)), ({}, ()), ({}, (10, 10)), ({}, (10, 0))):
            with self.subTest(change=change, models=models):
                gun = ModelPlayer()
                gun.context.update(change)
                with self.assertRaises(stages.Broken):
                    self.run_models(gun, models)
                self.assertFalse(gun.requests)

    def test_only_a_newly_created_model_with_its_own_magazine_counts(self):
        for change in ({"missing": 28}, {"already": 28}, {"no_magazine": {28}}, {"takes_reserve": False}):
            with self.subTest(change=change):
                gun = ModelPlayer()
                vars(gun).update(change)
                with self.assertRaises((stages.Failed, stages.Unknown)):
                    self.run_models(gun, (10, 28))
                self.assertEqual(gun.notes["verified_models"], [] if "takes_reserve" in change else [10])

    def test_wrong_type_or_ammunition_never_starts_the_first_shot(self):
        for change in (dict(kind="long"), dict(model=42), dict(available=False), dict(consumes_reserve=False),
                       dict(consumes_rounds=False), dict(reserve=0), dict(reserve=4), dict(reserve=3.0),
                       dict(loaded=4), dict(capacity=1, loaded=1), dict(capacity=None)):
            with self.subTest(change=change):
                gun = ModelPlayer()
                ask = gun.ask

                def altered(*words):
                    reply = ask(*words)
                    if words == ("gun", "slot" if "kind" in change else "ammo") and gun.wheel[gun.slot] == 39:
                        reply.update(change)
                    return reply

                gun.ask = altered
                with self.assertRaises(stages.Unknown if "reserve" in change else (stages.Unknown, stages.Failed)):
                    self.run_models(gun, (39,))
                self.assertFalse(gun.shots)

    def test_repeated_trade_or_instance_switch_never_fires(self):
        for fault in ("old trade", "new instance", "other slot on aim"):
            with self.subTest(fault=fault):
                gun = ModelPlayer()
                ask = gun.ask

                def altered(*words):
                    reply = ask(*words)
                    if fault == "old trade" and words == ("log", "300"):
                        return {"lines": ["[1] gun.give: gun 10 is carried now, in the place of 158"]}
                    if fault == "new instance" and words == ("gun", "ammo") and gun.aim:
                        reply["instance"] += 1
                    if fault == "other slot on aim" and words == ("gun", "slot") and gun.aim:
                        reply["slot"] = 13
                    return reply

                gun.ask = altered
                with self.assertRaises(stages.Failed):
                    self.run_models(gun, (10,))
                self.assertFalse(gun.shots)
                self.assertFalse(gun.notes["verified_models"])

    def test_arming_or_disarming_refused_still_runs_cleanup(self):
        for value in ("24", "0"):
            with self.subTest(value=value):
                self.check_refusal(value)

    def check_refusal(self, value):
        gun = ModelPlayer()
        ask = gun.ask
        rejected = False

        def refused(*words):
            nonlocal rejected
            if not rejected and words == ("set", "gun.reload_trial", value):
                rejected = True
                return {"ok": False}
            return ask(*words)

        gun.ask = refused
        with self.assertRaises(stages.Broken):
            self.run_models(gun, (24,))
        if value == "24":
            self.assertNotIn(("gun.give", 24), gun.requests)


if __name__ == "__main__":
    unittest.main()
