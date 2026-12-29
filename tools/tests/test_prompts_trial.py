"""The trial that lists the game's prompts: what is offered where, and an open hand that goes down the list."""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_prompts import LOAD, REPAIR, TRUCK, WATER, PromptsPlayer


class Prompts(unittest.TestCase):
    def run_trial(self, player):
        trial.load("prompts")(player.stage)
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_every_view_is_listed_and_the_hand_goes_down_the_fullest_one(self):
        player = PromptsPlayer()
        said = self.run_trial(player)
        self.assertEqual({view: [row["function"] for row in rows["hand"]] for view, rows in said["prompts"].items()},
                         {"ahead": [168], "down": [168], "left": [168, 331, 193], "right": []})
        self.assertEqual(said["all_day"], {"X 168": [1, 1, 900, 900, 0, 0]}, "the crouch is no prompt")
        self.assertEqual(said["list"], {"lit": [0, 1, 2], "opened": 3, "pressed": 0})
        self.assertEqual(said["answers"], {"X 168": ["X"]}, "a tap ends it, for the game does it")
        player.stage.press.assert_not_called()

    def test_a_closed_hand_presses_the_lit_one_alone_and_holds_come_first(self):
        player = PromptsPlayer({0: [TRUCK, LOAD, REPAIR]})
        self.assertEqual(self.run_trial(player)["answers"], {"Y 181": ["Y"], "X 168": ["X"]})
        self.assertEqual(player.answered, ["Y", "X"], "what is not ready is not tried")
        with self.assertRaisesRegex(stages.Unknown, "none of them may be pressed"):
            self.run_trial(PromptsPlayer({0: [REPAIR, {**WATER, "ready": False}]}))

    def test_he_gets_out_of_the_truck_first(self):
        player = PromptsPlayer({0: [TRUCK, LOAD]}, cab=True)
        self.assertIn("Y 181", self.run_trial(player)["answers"])
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_walk_looks_for_two_at_once(self):
        with mock.patch.dict("os.environ", DS2VR_TRIAL_LEG="6"):
            said = self.run_trial(PromptsPlayer({0: [WATER, LOAD]}, walks=2))
            self.assertEqual((said["walked_to"], said["list"]["lit"]), (0, [0, 1]))
            with self.assertRaisesRegex(stages.Unknown, "no place on his way"):
                self.run_trial(PromptsPlayer({0: [WATER, LOAD]}, walks=90))

    def test_one_prompt_needs_no_list_and_none_is_no_answer(self):
        player = PromptsPlayer({0: [TRUCK]})
        self.assertNotIn("list", self.run_trial(player))
        self.assertFalse(player.opened)
        with self.assertRaisesRegex(stages.Unknown, "nothing that a hand could answer"):
            self.run_trial(PromptsPlayer({}))

    def test_a_list_that_does_wrong_fails(self):
        for fault, problem in (("sticky", "12 cm lower"), ("eager", "presses nothing"), ("deaf", "the list stands there"),
                               ("mute", "presses X and nothing else"), ("wrong", "presses Y and nothing else")):
            with self.subTest(fault):
                player = PromptsPlayer({0: [TRUCK, LOAD]} if fault == "wrong" else None, fault=fault)
                player.piece = None
                with self.assertRaisesRegex(stages.Failed, problem):
                    self.run_trial(player)
                self.assertFalse(player.pick, "the switch is off again")

    def test_a_piece_beside_the_hand_is_no_fault_of_the_list(self):
        player = PromptsPlayer(fault="deaf")
        player.piece = [-.43, .25, 1.4]
        with self.assertRaisesRegex(stages.Unknown, "a piece of cargo"):
            self.run_trial(player)


if __name__ == "__main__":
    unittest.main()
