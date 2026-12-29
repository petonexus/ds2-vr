"""What stands near, why a site is refused, the shot from a vehicle, a sign and the other tools from the wheel, each against a game made up here."""
import json
import os
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_world import Carrier, Near, Rider, Signer, Site, Sprayer, Thumb, Tipped


class Ends(unittest.TestCase):
    def fails(self, text, kind=stages.Failed):
        return self.assertRaisesRegex(kind, text)


class Standing(Ends):
    def run_with(self, **how):
        player = Near(**how)
        trial.load("standing")(player.stage)
        return player.stage.note.call_args.kwargs["wanted"]

    def test_names_the_nearest_of_each_kind(self):
        self.assertEqual(self.run_with(), {"watchtower": None, "catapult": None, "zipline": {"away": 40, "up": 3}, "fixed gun": None,
                                           "search light": {"away": 800, "up": 5}})

    def test_a_list_that_is_not_there_says_nothing(self):
        with self.fails("cannot be read", stages.Unknown): self.run_with(read=False)

    def test_entries_that_are_no_structures(self):
        with self.fails("nearly every entry"): self.run_with(left_out=30)

    def test_a_list_that_comes_and_goes(self):
        with self.fails("holds still"): self.run_with(shrinks=20)


class SiteWhy(Ends):
    def run_with(self, **how):
        player = Site(**how)
        trial.load("sitewhy")(player.stage)
        self.assertEqual(player.fired, 0)
        self.assertIsNone(player.tool)
        return player.stage.note.call_args_list

    def sites(self, notes):
        return next(call.kwargs["sites"] for call in notes if "sites" in call.kwargs)

    def test_names_the_checks_of_each_of_the_three(self):
        sites = self.sites(self.run_with())
        self.assertEqual(set(sites), {"watchtower", "zipline", "catapult"})
        for site in sites.values():
            self.assertEqual(site["shown"], 10)
            self.assertTrue(0 < site["good"] < 10)
            self.assertEqual(set(site["refused_by"]), {46, 5})

    def test_a_mark_that_an_aim_before_left_up_is_not_counted_again(self):
        for site in self.sites(self.run_with(good=False)).values():
            self.assertEqual((site["good"], site["refused_by"]), (0, {46: [0], 5: [5]}))

    def test_one_that_is_not_offered(self):
        self.assertEqual(self.sites(self.run_with(offers=(342, 347, 341)))["catapult"], "not offered")

    def test_a_refusal_without_a_mark(self):
        with self.fails("names its check"): self.run_with(silent=True)

    def test_a_building_that_came_up(self):
        with self.fails("nothing was built"): self.run_with(builds=True)

    def test_none_of_the_three(self):
        with self.fails("offers none", stages.Unknown): self.run_with(offers=(341, 348))


class RideFire(Ends):
    def run_with(self, fault=""):
        player = Rider(fault)
        try:
            trial.load("ridefire")(player.stage)
        finally:
            self.assertFalse(player.on)
            self.assertEqual(player.right, (0, 0))
        return player.stage.note.call_args.kwargs["ride_fire"]

    def test_the_gun_answers(self):
        self.assertEqual(self.run_with()["changed_down"], ["state"])

    def test_faults(self):
        for fault, text in {"dead": "Fire is down", "sticks": "only then", "always": "only then", "aside": "only then", "steers": "no stick", "turns": "nobody turns",
                            "mute": "answers the button"}.items():
            with self.subTest(fault), self.fails(text): self.run_with(fault)

    def test_a_vehicle_without_a_gun_leaves_it_open(self):
        with self.fails("still not known", stages.Unknown): self.run_with("unarmed")

    def test_on_foot(self):
        with self.fails("parked truck", stages.Broken): self.run_with("foot")


class SignPut(Ends):
    def run_with(self, fault=None):
        player = Signer(fault)
        try:
            trial.load("signput")(player.stage)
        finally:
            self.assertFalse(player.on)
        return player

    def test_one_sign_stands_and_comes_first(self):
        player = self.run_with()
        self.assertEqual((player.told["asked"], player.told["world"]), (1, 8))
        self.assertNotIn(player.used[0], Signer.VIEWS[5])

    def test_faults(self):
        for fault, text in {"absent": "does not offer Sign", "grabs": "still closed", "nameless": "names each", "helps": "no call for help", "lost": "taken and stands",
                            "twice": "one more", "forgets": "first by now", "full": "refuses every sign", "fixed": "next kind"}.items():
            with self.subTest(fault), self.fails(text): self.run_with(fault)

    def test_never_in_his_own_save(self):
        player = Signer()
        player.stage.context = {}
        with self.fails("only on a copy"): trial.load("signput")(player.stage)


class ToolsMore(Ends):
    def run_with(self, **how):
        player = Carrier(**how)
        trial.load("toolsmore")(player.stage)
        self.assertIsNone(player.tool)
        return player

    def test_the_spray_comes_into_the_hand_and_goes(self):
        player = self.run_with()
        self.assertEqual(player.equipped, [121])
        self.assertIn(121, sum(player.offer_pages, []), "the wheel is left as the mod starts it")
        self.assertEqual(self.run_with(without=(220,)).equipped, [121])

    def test_faults(self):
        with self.fails("as they were"): self.run_with(fault="always")
        with self.fails("keep their order"): self.run_with(fault="mixes")
        with self.fails("not in the tools"): self.run_with(fault="strikes")
        with self.fails("own name"): self.run_with(fault="nameless")
        with self.fails("all that the game offers him"): self.run_with(fault="hides")
        with self.fails("all that the game offers him"): self.run_with(fault="mute")

    def test_none_carried(self):
        with self.fails("carries none", stages.Unknown): self.run_with(more=())


class Spray(Ends):
    def run_with(self, fault=""):
        player = Sprayer(fault)
        trial.load("sprayhand")(player.stage)
        self.assertEqual((player.tool, player.on), (None, True), "it is put away, and the switch as the mod starts it")
        return player

    def test_the_hand_aims_and_turns_it(self):
        player = self.run_with()
        self.assertEqual([call.args[0] for call in player.stage.picture.call_args_list],
                         ["spray-left-start", "spray-left-shifted", "spray-left-untracked", "spray-left-restored"])
        notes = {k: v for call in player.stage.note.call_args_list for k, v in call.kwargs.items()}
        self.assertEqual(notes["wrist_proof"], "confirmed")
        self.assertEqual(notes["repair"], {"status": "confirmed", "same_case": True, "control_stayed_still": True,
                                           "before_percent": 60, "after_percent": 65})
        self.assertNotIn("sample", notes["after_torso_fire"]["spray_load"])
        self.assertNotIn("cohort", notes["after_torso_fire"]["spray_load"])
        captured = json.loads((player.stage.folder / "spray-left-shifted.json").read_text(encoding="utf-8"))
        self.assertTrue(captured["bar_covers_both_eyes"])
        self.assertNotIn("handL", captured)
        self.assertNotIn("layers", captured)

    def test_faults(self):
        for fault, text in {"deaf": "holds it up", "stuck": "spray himself", "always": "turned off", "hidden": "left wrist",
                            "right": "left wrist", "spoils": "case improves", "unchanged": "case improves",
                            "lingers": "bar disappears", "silent": "trigger reached", "fixed-wrist": "follows only the left grip",
                            "ignores-tracking": "only its grip is untracked", "under-watch": "above the left grip",
                            "not-submitted": "captured frame has the expected left wrist bar", "right-eye-empty": "visible in both eyes",
                            "leaks-trigger": "control keeps the trigger released"}.items():
            with self.subTest(fault), self.fails(text): self.run_with(fault)

    def test_no_spare_case_still_proves_the_wrist(self):
        for fault, reason in {"empty": "nothing in the worn slots", "unreadable-inventory": "no complete fresh read of the carried load",
                              "unreadable-piece": "some carried pieces or their cases could not be read",
                              "no-percent": "some carried pieces or their cases could not be read",
                              "intact": "no measured worn case", "no-case": "no measured worn case"}.items():
            with self.subTest(fault):
                player = self.run_with(fault)
                notes = {k: v for call in player.stage.note.call_args_list for k, v in call.kwargs.items()}
                self.assertEqual(notes["wrist_proof"], "confirmed")
                self.assertEqual(notes["repair"], {"status": "not_tested", "reason": reason})

    def test_a_different_case_can_become_worst_while_the_same_case_repairs(self):
        player = self.run_with("two-cases")
        notes = {k: v for call in player.stage.note.call_args_list for k, v in call.kwargs.items()}
        self.assertEqual(notes["after_torso_fire"]["spray_worst"], 62)
        self.assertEqual(notes["repair"]["after_percent"], 65)

    def test_the_control_and_the_original_case_are_required(self):
        for fault, reason in {"swaps-case": "the same worn case was not read", "stale": "the same worn case was not read",
                              "drifts": "condition changed during the control"}.items():
            with self.subTest(fault), self.fails(reason, stages.Unknown):
                self.run_with(fault)

    def test_never_in_his_own_save(self):
        player = Sprayer()
        player.stage.context = {}
        with self.fails("named save copy", stages.Unknown): trial.load("sprayhand")(player.stage)


class RainSprayer(Sprayer):
    def __init__(self, exposure, scene="flock"):
        super().__init__("intact")
        self.exposure, self.exposed = exposure, 0
        self.stage.context["scene"] = scene
        self.stage.clock = lambda: self.time

    def wait(self, seconds):
        super().wait(seconds)
        if seconds < .98 or self.tool != 121 or self.pressed.get(("grip", "r")):
            return
        self.exposed += 1
        if self.exposure == "worn" and self.exposed == 2:
            self.percent = 75
        if self.exposure == "different cohort":
            self.cohort += 1
            self.percent = 65

    def answer(self, *words, **kwargs):
        reply = super().answer(*words, **kwargs)
        if words == ("vr", "status") and self.tool == 121:
            if self.exposure == "stale":
                reply["spray_load"]["sample"] = 1
            if self.exposure == "other case" and self.exposed:
                reply["spray_worst"] = 75
                reply["wrist_case"]["percent"] = 75
        return reply


class SprayExposure(Ends):
    def run_exposure(self, player, seconds):
        with patch.dict(os.environ, {"DS2VR_TRIAL_EXPOSE": str(seconds)}):
            trial.load("sprayhand")(player.stage)
        return self.notes(player)

    def notes(self, player):
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_ends_on_the_first_wear_and_checks_the_same_case_with_a_quiet_control(self):
        player = RainSprayer("worn")
        notes = self.run_exposure(player, 90)
        observed = notes["exposure"]
        self.assertEqual(observed["status"], "worn")
        self.assertEqual([row["second"] for row in observed["samples"]], [0, 1, 2])
        self.assertEqual([row["worst_percent"] for row in observed["samples"]], [100, 100, 75])
        self.assertTrue(all(row["quiet"] and row["same_group"] for row in observed["samples"]))
        self.assertTrue(all("cohort" not in row and "sample" not in row for row in observed["samples"]))
        self.assertEqual(notes["repair"]["before_percent"], 75)
        self.assertEqual(notes["repair"]["after_percent"], 80)

    def test_timeout_and_zero_option_leave_repair_unclaimed(self):
        notes = self.run_exposure(RainSprayer("dry", "vehicle"), 3)
        self.assertEqual(notes["exposure"]["status"], "no_wear")
        self.assertEqual([row["second"] for row in notes["exposure"]["samples"]], [0, 1, 2, 3])
        self.assertEqual(notes["repair"]["status"], "not_tested")
        notes = self.run_exposure(RainSprayer("dry", "vehicle"), 0)
        self.assertNotIn("exposure", notes)

    def test_a_worse_case_in_the_same_group_stops_exposure_without_claiming_repair(self):
        notes = self.run_exposure(RainSprayer("other case"), 90)
        self.assertEqual(notes["exposure"]["status"], "worn")
        self.assertEqual(len(notes["exposure"]["samples"]), 2)
        self.assertEqual(notes["exposure"]["samples"][-1]["tracked_percent"], 100)
        self.assertEqual(notes["repair"]["status"], "not_tested")

    def test_stale_or_replaced_cargo_never_confirms_wear(self):
        for mode in ("stale", "different cohort"):
            player = RainSprayer(mode)
            with self.subTest(mode), self.fails("same fresh carried load", stages.Unknown):
                self.run_exposure(player, 90)
            self.assertEqual(self.notes(player)["exposure"]["status"], "lost_group")
            self.assertFalse(any("trigger r 1" in call.args for call in player.stage.sim.call_args_list))

    def test_validates_the_duration_before_touching_the_game(self):
        for seconds in (-1, 151, "rain"):
            player = RainSprayer("dry")
            with self.subTest(seconds), self.fails("0 to 150", stages.Broken):
                self.run_exposure(player, seconds)
            player.stage.ask.assert_not_called()
            player.stage.sim.assert_not_called()


class ThumbUp(Ends):
    def test_a_fist_with_its_thumb_up_on_each_hand(self):
        player = Thumb()
        trial.load("thumbup")(player.stage)
        self.assertTrue(player.on, "the switch as the mod starts it")
        self.assertEqual([call.kwargs[side]["thumb_over_the_fist"] for call, side in zip(player.stage.note.call_args_list, ("left", "right"))], [10, 10])

    def test_faults(self):
        for fault, text in {"flat": "over the fist", "points": "index finger closes", "always": "turned off", "resting": "no thumb up", "leaning": "leans keeps"}.items():
            with self.subTest(fault), self.fails(text): trial.load("thumbup")(Thumb(fault).stage)


class WorldTip(Ends):
    def test_the_tips_of_a_ladder(self):
        player = Tipped()
        trial.load("worldtip")(player.stage)
        self.assertEqual((player.tool, player.fit), (None, {"tips": 1., "tips_when": 1., "tips_seen": 0.}))

    def test_faults(self):
        for fault, text in {"never": "comes as he takes it", "endless": "over by themselves", "reads": "teaches nothing"}.items():
            with self.subTest(fault), self.fails(text): trial.load("worldtip")(Tipped(fault).stage)


if __name__ == "__main__":
    unittest.main()
