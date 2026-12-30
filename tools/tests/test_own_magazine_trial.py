"""The trial of the gun's own magazine against a small gun that drops, takes, loads and counts, and against guns that cheat."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_own_magazine import MagazinePlayer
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


if __name__ == "__main__":
    unittest.main()
