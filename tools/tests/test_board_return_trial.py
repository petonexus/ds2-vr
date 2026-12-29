import sys
import unittest
from pathlib import Path
from unittest.mock import call

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_board_return import BoardButtonPlayer, BoardReturnPlayer


class BoardReturnTrial(unittest.TestCase):
    def test_b_after_the_board_must_reach_the_game_without_advancing_the_body(self):
        player = BoardButtonPlayer()
        trial.load("boardbutton")(player.stage)
        self.assertEqual(player.presses_seen, 32)
        self.assertEqual(player.panel.fit["punch_on_b"], 1)
        for fault, why in (("step", "zero displacement"), ("strike", "native fighting move"), ("lost", "32 distinct presses")):
            player = BoardButtonPlayer(fault)
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("boardbutton")(player.stage)
            self.assertEqual(player.panel.fit["punch_on_b"], 1)

    def test_two_automatic_exits_remount_and_then_walk(self):
        player = BoardReturnPlayer()
        trial.load("boardreturn")(player.stage)
        self.assertEqual(player.stage.press.call_args_list, [call("x", 180)] * 3)
        self.assertFalse(player.driving)
        self.assertEqual(player.visit, 2)
        self.assertFalse(any(ask.args[:2] == ("vr", "board-return") for ask in player.stage.ask.call_args_list))
        facts = {key: value for note in player.stage.note.call_args_list for key, value in note.kwargs.items()}
        self.assertEqual(facts["remount_projection_delta"]["flat_or_fading"], 0)
        self.assertEqual(facts["remount_native_camera"]["rows"][0]["selected_set"], 183)
        self.assertEqual(facts["second_exit_projection_delta"]["flat_or_fading"], 0)
        self.assertGreaterEqual(facts["walk_m"], 0.2)

    def test_forward_after_the_board_goes_where_the_view_looks(self):
        player = BoardReturnPlayer()
        player.drift = 90  # the body goes sideways of the view, as in the headset test
        with self.assertRaisesRegex(stages.Failed, "forward walks where the view looks"):
            trial.load("boardreturn")(player.stage)
        facts = {key: value for note in player.stage.note.call_args_list for key, value in note.kwargs.items()}
        self.assertGreaterEqual(facts["board_turn_deg"], 60)

    def test_a_right_stick_that_does_not_turn_the_view_proves_nothing(self):
        player = BoardReturnPlayer()
        player.stage.stick = lambda *args, **kwargs: None
        with self.assertRaisesRegex(stages.Unknown, "right stick turned the view"):
            trial.load("boardreturn")(player.stage)

    def test_remount_with_flat_pairs_fails_after_the_second_exit_and_walk(self):
        player = BoardReturnPlayer()
        player.mount_flat = 3
        with self.assertRaisesRegex(stages.Failed, "remount presents no flat"):
            trial.load("boardreturn")(player.stage)
        self.assertEqual(player.stage.press.call_count, 3)
        self.assertTrue(any("walk_m" in note.kwargs for note in player.stage.note.call_args_list))

    def test_presentation_must_include_the_native_rider_camera(self):
        for fault in ("unknown_clip", "popped_lease", "no_selection", "native_fallback"):
            with self.subTest(fault=fault), self.assertRaisesRegex(stages.Failed, "verified board camera"):
                player = BoardReturnPlayer()
                player.mount_fault = fault
                trial.load("boardreturn")(player.stage)
                self.assertEqual(player.stage.press.call_count, 3)

    def test_missing_remount_trace_does_not_skip_the_second_exit_or_walk(self):
        player = BoardReturnPlayer()
        player.entry_trace_missing = True
        with self.assertRaisesRegex(stages.Unknown, "no native camera trace"):
            trial.load("boardreturn")(player.stage)
        self.assertEqual(player.stage.press.call_args_list, [call("x", 180)] * 3)
        self.assertTrue(any("walk_m" in note.kwargs for note in player.stage.note.call_args_list))

    def test_leaves_x_alone_without_a_native_board_offer(self):
        player = BoardReturnPlayer()
        player.offer_present = False
        with self.assertRaisesRegex(stages.Unknown, "did not select a native board entry"):
            trial.load("boardreturn")(player.stage)
        player.stage.press.assert_called_once_with("x", 180)

    def test_rejects_a_flat_projection_or_an_unconfirmed_exit(self):
        for flat, commit, why in ((1, True, "flat, fading"), (0, False, "must confirm")):
            player = BoardReturnPlayer()
            player.exit_flat, player.commit = flat, commit
            with self.subTest(flat=flat, commit=commit), self.assertRaisesRegex(stages.Failed, why):
                trial.load("boardreturn")(player.stage)
            player.stage.press.assert_called_once_with("x", 180)

    def test_second_exit_cannot_borrow_a_confirmed_selection_from_the_first(self):
        player = BoardReturnPlayer()
        player.keep_first_selection = True
        with self.assertRaisesRegex(stages.Failed, "same board visit"):
            trial.load("boardreturn")(player.stage)
        self.assertEqual(player.stage.press.call_count, 3)
