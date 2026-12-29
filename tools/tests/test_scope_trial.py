"""The trial of the scope tells a scope that works from one that stays, one that is lost and a game without the gun."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import given_gun
import stage as stages
import trial
from fake_ammo import HeavyPlayer, MaserPlayer, ScopePlayer


class ScopeTrial(unittest.TestCase):
    def test_what_it_says(self):
        looks = "one round picture"
        for fault, says in ((None, None), ("stuck", "closes"), ("lost", "stays open"), ("shards", looks), ("strip", looks), ("two", looks),
                            ("restless", "one pull is one shot"), ("shaky", "one pull is one shot"), ("blind", "the last round closes it"),
                            ("refuses", "not offered")):
            with self.subTest(fault):
                player = ScopePlayer()
                if fault:
                    setattr(player, fault, True)
                if says is None:
                    trial.load("scope")(player.stage)
                else:
                    with self.assertRaisesRegex(Exception, says):
                        trial.load("scope")(player.stage)
                self.assertEqual(player.trades[-1], 0, "the old gun is asked back")

    def test_the_games_own_vibration_is_no_shot_and_hides_none(self):
        player = ScopePlayer()
        player.faint = .24
        trial.load("scope")(player.stage)
        player = ScopePlayer()
        player.faint, player.shaky = .24, True
        with self.assertRaisesRegex(Exception, "one pull is one shot"):
            trial.load("scope")(player.stage)

    def test_a_reload_with_rounds_left_closes_the_scope(self):
        trial.load("scopedrop")(ScopePlayer().stage)
        player = ScopePlayer()
        player.blind = True
        with self.assertRaisesRegex(Exception, "it closes for the reload"):
            trial.load("scopedrop")(player.stage)

    def test_each_launcher_is_held_with_both_hands_and_fired(self):
        trial.load("launchers")(ScopePlayer().stage)
        for fault, says in (("loose", "the closed left hand holds each"), ("silent", "one pull fires"), ("refuses", "the game makes them"), ("bare", "shows the rounds of each launcher")):
            with self.subTest(fault):
                player = ScopePlayer()
                setattr(player, fault, True)
                with self.assertRaisesRegex(Exception, says):
                    trial.load("launchers")(player.stage)

    def test_a_gun_that_charges_fires_as_the_finger_opens(self):
        trial.load("maser")(MaserPlayer().stage)
        for fault, says in (("drops", "goes on charging"), ("leaks", "goes on charging"), ("eager", "half a charge"), ("deaf", "letting go fires"),
                            ("twice", "one release is one shot"), ("extra", "one release is one shot"), ("bare", "shows no rounds"), ("refuses", "the game makes gun 59")):
            with self.subTest(fault):
                player = MaserPlayer()
                setattr(player, fault, True)
                with self.assertRaisesRegex(Exception, says):
                    trial.load("maser")(player.stage)

    def test_a_count_from_after_the_hold_says_nothing_about_the_hold(self):
        player = MaserPlayer()
        player.hides = True
        with self.assertRaisesRegex(stages.Unknown, "end of the hold of short, long, finger: whether it fired early"):
            trial.load("maser")(player.stage)

    def test_the_scene_stays_only_where_the_log_tells_that_the_old_gun_is_back(self):
        for name, kind in (("maser", MaserPlayer), ("smokeeyes", ScopePlayer), ("launchers", ScopePlayer), ("shots", ScopePlayer), ("scopes", ScopePlayer), ("scope", ScopePlayer)):
            for twin in (False, True):
                with self.subTest(name, twin=twin):
                    player = kind()
                    player.twin = twin
                    trial.load(name)(player.stage)
                    self.assertIs(player.stage.context["restore_private_scene"], twin)
                    self.assertEqual("given_gun_stays" in {key for call in player.stage.note.call_args_list for key in call.kwargs}, twin)

    def test_only_the_whole_way_there_and_back_is_a_return(self):
        now, already, none = "is carried now", "is carried already", "found no long gun to trade"
        for ways, back in ((((24, now, 47), (47, now, 24)), True),
                           (((39, now, 47), (44, now, 39), (36, now, 44), (47, now, 36)), True),
                           (((24, now, 47), (47, already, 0)), False),
                           (((39, now, 47), (44, none, 0), (36, now, 37), (70, now, 36), (37, now, 70)), False),  # S047: the 47 stayed away
                           (((39, now, 47), (44, already, 0), (70, now, 44), (44, now, 70)), False),
                           (((24, now, 47), (37, now, 24)), False), (((24, now, 47),), False)):
            lines = [f"[{second}] gun.give: gun {to} {how}, in the place of {was}" for second, (to, how, was) in enumerate(ways, 1)]
            with self.subTest(ways):
                self.assertIs(given_gun.whole(["", *lines]), back)
                self.assertFalse(given_gun.whole(["", lines[0], *lines]), "a trade that never came leaves the line before it")

    def test_a_gun_that_does_not_go_away_has_its_scene_loaded_again(self):
        for name, kind in (("maser", MaserPlayer), ("smokeeyes", ScopePlayer), ("launchers", ScopePlayer)):
            with self.subTest(name):
                player = kind()
                stows = player.stage.weapon.side_effect

                def weapon(out):
                    if player.trades[-1:] == [0]:  # all pulls passed, and the hand does not let go
                        raise stages.Broken("the game says nothing about the hands")
                    return stows(out)

                player.stage.weapon.side_effect = weapon
                with self.assertRaisesRegex(stages.Broken, "nothing about the hands"):
                    trial.load(name)(player.stage)
                self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_pull_with_each_kind_of_gun_counts_and_is_felt(self):
        for fault, says in ((None, None), ("silent", "each pull counts"), ("numb", "the hand feels"), ("refuses", "the game makes them")):
            with self.subTest(fault):
                player = ScopePlayer()
                if fault:
                    setattr(player, fault, True)
                if says is None:
                    trial.load("shots")(player.stage)
                else:
                    with self.assertRaisesRegex(Exception, says):
                        trial.load("shots")(player.stage)
                self.assertEqual(player.trades[-1], 0, "the old gun is asked back")

    def test_each_rifle_has_its_circle_and_one_shot(self):
        trial.load("scopes")(ScopePlayer().stage)
        for fault, says in (("stuck", "ends the circle"), ("two", "one round picture"), ("refuses", "the game makes them"), ("silent", "one pull is one shot")):
            with self.subTest(fault):
                player = ScopePlayer()
                setattr(player, fault, True)
                with self.assertRaisesRegex(Exception, says):
                    trial.load("scopes")(player.stage)
                self.assertEqual(player.trades[-1], 0, "the old gun is asked back")

    def test_a_heavy_gun_comes_off_the_ground_in_his_eyes(self):
        for fault, says in ((None, None), ("played", "the scene stays out"), ("stays", "in the hand again"), ("quiet", "no scene of a heavy gun")):
            with self.subTest(fault):
                player = HeavyPlayer()
                if fault:
                    setattr(player, fault, True)
                if says is None:
                    trial.load("heavygun")(player.stage)
                else:
                    with self.assertRaisesRegex(Exception, says):
                        trial.load("heavygun")(player.stage)
                self.assertEqual(player.trades[-1], 0, "the old gun is asked back")
                self.assertTrue(player.stage.context["restore_private_scene"], "the gun may lie on the ground")


if __name__ == "__main__":
    unittest.main()
