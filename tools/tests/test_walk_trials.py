"""The walking trials against the fake game: balance, walk, the view given back, crouch and the button that scans."""
import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_player import Player
import stage as stages
import trial


class Balance(unittest.TestCase):
    def test_the_lean_is_read_standing_walking_and_with_each_trigger_held_alone(self):
        player = Player()
        trial.load("balance")(player.stage)
        series = json.loads((player.stage.folder / "balance.json").read_text(encoding="ascii"))
        straps = {(sample["part"], sample["left_strap"], sample["right_strap"]) for sample in series}
        self.assertEqual(straps, {("standing", False, False), ("walking", False, False), ("left_trigger", True, False),
                                  ("right_trigger", False, True)})
        self.assertEqual([sum(sample["part"] == part for sample in series) for part in ("standing", "walking", "left_trigger")], [4, 16, 6])
        self.assertEqual({call.args for call in player.stage.pause.call_args_list}, {(0.25,)})
        self.assertEqual([call.args for call in player.stage.stick.call_args_list], [(0, 0.85), (0, 0)])

    def test_a_lean_that_never_runs_proves_nothing(self):
        player = Player()
        player.calm = True
        with self.assertRaisesRegex(stages.Unknown, "the lean does not run here"):
            trial.load("balance")(player.stage)

    def test_a_game_that_finds_no_player_to_read_is_the_mods_fault(self):
        player = Player()
        player.unseen = True
        with self.assertRaisesRegex(stages.Failed, "balance answers with the lean and the flags"):
            trial.load("balance")(player.stage)


class Walk(unittest.TestCase):
    def test_a_headset_that_walks_slower_than_the_screen_is_the_mods_fault(self):
        player = Player()
        player.slow = True
        with self.assertRaisesRegex(stages.Failed, "the headset walks at 1.73 m/s, the screen at 3.45"):
            trial.load("walk")(player.stage)

    def test_a_body_that_stops_turning_with_the_camera_after_a_run_is_the_mods_fault(self):
        player = Player()
        player.adrift = True
        with self.assertRaisesRegex(stages.Failed, "after the run the body faces where the camera looks again: 60.0 degrees apart"):
            trial.load("walk")(player.stage)

    def test_a_scene_where_the_player_does_not_walk_is_the_benchs(self):
        player = Player()
        player.stuck = True
        with self.assertRaisesRegex(stages.Broken, "the player does not walk here"):
            trial.load("walk")(player.stage)


class ViewBack(unittest.TestCase):
    def test_a_game_left_in_its_look_around_when_vr_goes_off_is_the_mods_fault(self):
        player = Player()
        player.stays = True
        with self.assertRaisesRegex(stages.Failed, "the look-around flag is down once VR is off: up True before, True after"):
            trial.load("viewback")(player.stage)


class ScanButton(unittest.TestCase):
    def test_a_page_a_tap_opened_that_does_not_close_is_the_benchs(self):
        player = Player()
        player.stuck_page = True
        with self.assertRaisesRegex(stages.Broken, "a page the taps opened does not close"):
            trial.load("scanbutton")(player.stage)

    def test_each_button_but_the_menus_is_tapped_once_the_pad_is_the_games_and_the_one_that_scans_is_named(self):
        player = Player()
        trial.load("scanbutton")(player.stage)
        asked = [call.args for call in player.stage.ask.call_args_list]
        taps = [words[1] for words in asked if words[0] == "pad" and len(words) == 3]
        self.assertEqual(taps, "lb rb rb up down left right x y b ls rs back b".split(),
                         "rb twice, for it crouches; start never; back last, and the map it opens closed with b")
        self.assertEqual(player.pages, [], "the world is free when the trial ends")
        self.assertEqual({words[2] for words in asked if words[0] == "pad" and len(words) == 3}, {"120"})
        self.assertLess(asked.index(("vr", "off")), asked.index(("pad", "lb", "120")), "VR is off before the first tap")
        self.assertEqual([call.args for call in player.stage.pause.call_args_list], [(1.5,)] * len(taps) + [(0.8,)],
                         "the game settles after VR, a scan has 1.5 s after each tap, and the page the last one opened 0.8 s to close")
        facts = player.stage.note.call_args.kwargs
        self.assertEqual(facts["raised"], ["lb"])
        self.assertEqual(facts["counts"]["lb"], [1, 2])
        self.assertEqual(facts["counts"]["rs"], [2, 2])

    def test_the_taps_wait_until_vr_is_off_and_the_pad_is_the_games(self):
        player = Player()
        trial.load("scanbutton")(player.stage)
        self.assertEqual(len(player.stage.until.call_args_list), 1)
        ready = player.stage.until.call_args.args[1]
        self.assertTrue(ready())
        player.leased = True  # VR says off, and its lease on the pad still stands
        self.assertFalse(ready())
        player.leased, player.shown = False, "eyes"
        self.assertFalse(ready())
        player.stage.ask.side_effect = lambda *words, patience=20: (  # a pad that is the game's already, with VR still on
            {"ok": True, "xr": False} if words[:2] == ("pad", "status") else player.answer(*words))
        self.assertFalse(ready())

    def test_a_game_where_no_tap_scans_proves_nothing(self):
        player = Player()
        player.binding = None
        with self.assertRaisesRegex(stages.Unknown, "no tap of any button raised the count of scans"):
            trial.load("scanbutton")(player.stage)

    def test_a_game_with_no_sensor_manager_to_read_proves_nothing(self):
        player = Player()
        player.manager = False
        with self.assertRaisesRegex(stages.Unknown, "scanner cannot read the sensor manager: no sensor manager"):
            trial.load("scanbutton")(player.stage)

    def test_a_pad_that_refuses_the_taps_is_the_benchs(self):
        player = Player()
        player.stage.ask.side_effect = lambda *words, patience=20: (
            {"ok": False, "why": "the XR session owns the pad"} if words[0] == "pad" and len(words) == 3 else player.answer(*words))
        with self.assertRaisesRegex(stages.Broken, "the game's pad refused a tap of lb: the XR session owns the pad"):
            trial.load("scanbutton")(player.stage)


class Crouch(unittest.TestCase):
    def test_a_crouch_is_not_added_twice_to_the_headset(self):
        player = Player()
        player.doubles = True
        with self.assertRaisesRegex(stages.Failed, "the eyes only go down once"):
            trial.load("crouch")(player.stage)

    def test_a_mod_that_does_not_crouch_on_the_head_is_the_mods_fault(self):
        player = Player()
        player.upright = True
        with self.assertRaisesRegex(stages.Failed, "a head 35 to 45 cm down crouches: the game's camera from 1.72 to 1.72 m"):
            trial.load("crouch")(player.stage)

    def test_a_view_that_stays_at_standing_while_the_game_crouches_is_the_mods_fault(self):
        player = Player()
        player.holds = True
        with self.assertRaisesRegex(stages.Failed, "the view goes down with the game's crouch: 1.72 and 1.72 m"):
            trial.load("crouch")(player.stage)


if __name__ == "__main__":
    unittest.main()
