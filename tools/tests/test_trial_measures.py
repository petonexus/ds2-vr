"""The trials that measure something of their own: what each asks of the stage, and which answers it must refuse."""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_player import Player
import stage as stages
import trial


class Draw(unittest.TestCase):
    def failed(self, why, name):
        player = Player()
        setattr(player, name, False)
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("draw")(player.stage)

    def test_a_game_that_neither_draws_nor_puts_away_on_the_dpad_right_is_the_mods_fault(self):
        self.failed("the D-pad right to draw the gun: not after 5 s", "draws")
        self.failed("the D-pad right to put the gun away: not after 5 s", "holsters")


class Sharp(unittest.TestCase):
    def test_three_full_size_looks_of_a_head_at_rest_and_what_the_trial_knows_of_the_pairs(self):
        player = Player()
        trial.load("sharp")(player.stage)
        stage = player.stage
        self.assertEqual([(call.args, call.kwargs) for call in stage.look.call_args_list],
                         [((f"still{number}",), {"full": True}) for number in (1, 2, 3)])
        self.assertEqual(stage.head.call_args_list, [mock.call()], "the head is at rest")
        self.assertEqual(sorted(stage.note.call_args.kwargs), ["pairs", "pairs_per_second"])
        self.assertEqual(stage.note.call_args.kwargs["pairs_per_second"], 40)


class Frames(unittest.TestCase):
    def test_a_game_slower_than_the_headset_gets_its_last_pair_again_and_says_no_layer_is_loaded(self):
        player = Player()
        trial.load("frames")(player.stage)
        self.assertEqual(player.stage.note.call_args.kwargs, {"pairs": 400, "frames": 800, "repeated": 400, "frame_generation": False})
        self.assertFalse(player.stage.look.called, "no picture is taken while the frames are counted")

    def test_a_layer_that_is_loaded_is_not_what_the_trial_is_for(self):
        player = Player()
        player.layer = True
        with self.assertRaisesRegex(stages.Failed, "no frame-generation layer is loaded in this game"):
            trial.load("frames")(player.stage)

    def test_a_mod_that_does_not_say_whether_a_layer_is_loaded_fails(self):
        player = Player()
        player.layer = None
        with self.assertRaisesRegex(stages.Failed, "no frame-generation layer is loaded in this game"):
            trial.load("frames")(player.stage)

    def test_frames_with_no_new_pair_that_are_not_repeats_are_the_mods_fault(self):
        player = Player()
        player.counts = False
        with self.assertRaisesRegex(stages.Failed, "0 of the 400 frames with no new pair showed the last image again"):
            trial.load("frames")(player.stage)

    def test_a_game_that_draws_no_new_pair_fails_though_the_headset_goes_on(self):
        player = Player()
        answer = player.answer

        def frozen(*words, **how):
            reply = answer(*words, **how)
            player.pairs = 0  # the pairs the game drew are told as they were before
            return reply

        player.stage.ask.side_effect = frozen
        with self.assertRaisesRegex(stages.Failed, "the game drew 0 new pairs in 4 s"):
            trial.load("frames")(player.stage)

    def test_a_game_that_draws_a_pair_for_every_frame_has_nothing_to_repeat_and_proves_nothing(self):
        player = Player()
        player.rate = 1
        with self.assertRaisesRegex(stages.Unknown, "nothing to repeat"):
            trial.load("frames")(player.stage)


class Same(unittest.TestCase):
    def test_the_lenses_are_made_equal_for_the_trial_only(self):
        player = Player()
        trial.load("same")(player.stage)
        stage = player.stage
        self.assertEqual([call.args for call in stage.sim.call_args_list], [("fov 45 45 45",), ("fov profile",)])
        self.assertEqual(stage.ask.call_args_list[0].args, ("set", "eyes.separation", "0"))
        self.assertEqual([(call.args, call.kwargs) for call in stage.look.call_args_list],
                         [(("eyes",), {"same": True})])


class Hands(unittest.TestCase):
    def test_hands_that_the_game_does_not_draw_at_rest_are_a_scene_that_is_not_on_foot(self):
        player = Player()
        player.hands = (None, None)
        with self.assertRaisesRegex(stages.Broken, "not on foot"):
            trial.load("hands")(player.stage)

    def test_a_hand_drawn_away_from_its_controller_is_the_mods_fault(self):
        player = Player()
        player.astray = 0.1
        with self.assertRaisesRegex(stages.Failed, "should be 40 cm apart, and are 50 cm"):
            trial.load("hands")(player.stage)


class Fingers(unittest.TestCase):
    def test_with_cargo_on_the_back_both_hands_pressed_at_once_would_hold_the_straps_so_each_is_tried_alone(self):
        trial.load("fingers")(Player().stage)

    def test_a_hand_that_holds_a_strap_has_the_games_fingers_and_proves_nothing(self):
        player = Player()
        player.alone = True
        with self.assertRaisesRegex(stages.Unknown, "holds a strap"):
            trial.load("fingers")(player.stage)


class Reach(unittest.TestCase):
    def test_the_head_that_watches_a_hand_nods_about_its_neck_so_the_eyes_go_down_and_forward(self):
        player = Player()
        trial.load("reach")(player.stage)
        down = next(call.kwargs for call in player.stage.head.call_args_list if call.kwargs.get("pitch") == -60)
        self.assertLess(down["y"], 1.6)
        self.assertLess(down["z"], -0.04)


class Holding(unittest.TestCase):
    def test_a_back_without_straps_proves_nothing(self):
        player = Player()
        player.straps = False
        with self.assertRaisesRegex(stages.Unknown, "held no strap"):
            trial.load("holding")(player.stage)


class Buttons(unittest.TestCase):
    def failed(self, why, on_y):
        player = Player()
        player.on_y = on_y
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load("buttons")(player.stage)

    def test_a_game_whose_a_takes_nothing_is_the_mods_fault(self):
        self.failed("the piece has left the floor", "nothing")

    def test_an_a_that_opens_the_cargo_menu_is_the_mods_fault(self):
        self.failed("no menu opens: .*'pages': \\[5\\]", "menu")

    def test_an_a_that_puts_the_piece_in_the_hand_and_not_on_the_back_is_the_mods_fault(self):
        self.failed("both hands are empty, A takes it onto the back", "hand")

    def test_a_piece_that_goes_while_the_game_never_raised_pickup_ready_did_not_go_by_its_own_a(self):
        player = Player()
        player.raises = False
        with self.assertRaisesRegex(stages.Failed, r"PICKUP_READY, right then left, goes from 1 1 to 0 0: \[0, 0, 0, 0\]"):
            trial.load("buttons")(player.stage)

    def test_a_scene_without_a_free_piece_near_or_on_the_back_proves_nothing(self):
        player = Player()
        player.piece, player.back = [4, 5, 0.4], 0
        with self.assertRaisesRegex(stages.Broken, "no free piece"):
            trial.load("buttons")(player.stage)

    def test_menus_the_mod_cannot_read_tell_nothing(self):
        player = Player()
        unread = {"ok": True, "known": False, "pages": None}
        player.stage.ask.side_effect = lambda *words, **_: unread if words == ("menu",) else player.answer(*words)
        with self.assertRaisesRegex(stages.Unknown, "cannot read the game's menus"):
            trial.load("buttons")(player.stage)

    def test_hands_the_game_does_not_describe_are_a_scene_that_is_not_on_foot(self):
        player = Player()
        nothing = {"ok": True, "cargo": None, "held": None}
        player.stage.ask.side_effect = lambda *words, **_: nothing if words == ("arms",) else player.answer(*words)
        with self.assertRaisesRegex(stages.Broken, "not on foot"):
            trial.load("buttons")(player.stage)

    def test_three_taps_each_take_a_piece_the_back_gave_and_leave_it_as_it_was(self):
        player = Player()
        player.piece = [4, 5, 0.4]
        trial.load("buttons")(player.stage)
        self.assertEqual((player.back, player.put_down, player.in_hand), (1, 3, False))
        self.assertEqual(player.stage.sim.call_args_list.count(mock.call("btn a press 300")), 3)

    def test_a_tap_of_a_before_the_eyes_show_the_world_takes_nothing_and_a_tap_of_the_left_y_draws_the_weapon_and_opens_no_menu(self):
        player = Player()
        for shown in ("screen", "off"):
            player.shown = shown
            player.simulate("btn a press 300")
            self.assertEqual((player.back, player.piece is not None), (1, True), shown)
        player.shown = "eyes"
        player.simulate("btn y press 300")
        self.assertEqual((player.back, player.piece is not None, player.pages, player.drawn), (1, True, [], True))
        player.simulate("btn a press 300")
        self.assertEqual((player.back, player.piece), (2, None))

    def test_a_piece_that_lies_near_is_taken_first_and_ends_on_the_back_with_the_others(self):
        player = Player()
        trial.load("buttons")(player.stage)
        self.assertEqual((player.back, player.put_down), (2, 2))

    def test_a_right_hand_that_holds_a_piece_puts_it_down_first_and_the_tap_takes_it_too(self):
        player = Player()
        player.in_hand = True
        trial.load("buttons")(player.stage)
        self.assertEqual((player.back, player.put_down, player.in_hand), (2, 3, False))


class Head(unittest.TestCase):
    def test_a_camera_that_follows_the_head_by_half_is_the_mods_fault(self):
        player = Player()
        player.response = 0.5
        with self.assertRaisesRegex(stages.Failed, "35 degrees of yaw turned the camera by 17.5"):
            trial.load("head")(player.stage)


if __name__ == "__main__":
    unittest.main()
