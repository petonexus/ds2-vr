"""The trial of our own prompt pictures, played against a game that only pretends."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_prompt import PromptPlayer
import stage as stages
import trial


class PromptArt(unittest.TestCase):
    def test_our_pictures_come_with_the_switch_and_go_with_it(self):
        player = PromptPlayer()
        trial.load("promptart")(player.stage)
        self.assertEqual(player.own, 1, "ours are on afterwards, as at every opening")
        amber = next(call.kwargs["amber"] for call in player.stage.note.call_args_list if "amber" in call.kwargs)
        self.assertEqual(amber, {"game": 0, "ours": 200, "back": 0})
        self.assertEqual([call.kwargs["kinds"] for call in player.stage.note.call_args_list if "kinds" in call.kwargs], [3])

    def test_each_way_it_can_go_wrong_fails(self):
        for fault, words in (("unknown", "five functions"), ("none", "made pictures"), ("unseen", "stand in the interface"),
                             ("alike", "not one for two: 1 kinds"), ("twice", "A, L and R were asked for"), ("mixed", "not one for two: 2 kinds"), ("stays", "are back"), ("slow", "longer than a frame")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, words):
                player = PromptPlayer(fault)
                trial.load("promptart")(player.stage)
            self.assertEqual(player.own, 1)


if __name__ == "__main__":
    unittest.main()
