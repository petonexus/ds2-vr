"""The trials of the issues 157, 158 and 159: a real answer, a fault of the mod, and "not answered", each told from the others."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_menus import MenusPlayer


class MenusTrial(unittest.TestCase):
    def runs(self, name, fault=None):
        self.player = player = MenusPlayer(fault)
        with player.patch:
            trial.load(name)(player.stage)
        return player

    def ends(self, kind, name, fault, words):
        with self.subTest(fault), self.assertRaisesRegex(kind, words):
            self.runs(name, fault)
        return self.player

    def test_the_load_is_put_in_order_once_and_nothing_is_lost(self):
        player = self.runs("loadsettle")
        self.assertEqual((player.noted("answer"), player.slots["back"], player.counts["in_order"]), ("moved", ["1", "2", "3"], 1))
        self.assertEqual(player.values, {"cargo.settle": 0}, "the switch is off again")
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_piece_that_goes_or_leaves_the_arm_fails(self):
        self.ends(stages.Failed, "loadsettle", "lost", "a piece missing")
        player = self.ends(stages.Failed, "loadsettle", "arm", "the same pieces on back")
        self.assertEqual(player.values, {"cargo.settle": 0}, "off after a fault as well")
        self.ends(stages.Failed, "loadsettle", "stubborn", "finds nothing to do")

    def test_a_load_that_never_moved_proves_nothing(self):
        self.assertEqual(self.ends(stages.Unknown, "loadsettle", "sorted", "from the start").noted("answer"), "in order already")
        self.ends(stages.Unknown, "loadsettle", "busy", "did not get to it")
        self.ends(stages.Unknown, "loadsettle", "none", "are not there")

    def test_a_like_is_given_once(self):
        player = self.runs("likeoffer")
        self.assertEqual((player.noted("answer"), player.like["given"], player.values), ("given", 1, {"like.thumb": 1}))
        self.ends(stages.Failed, "likeoffer", "again", "no second one")
        self.assertEqual(self.ends(stages.Failed, "likeoffer", "late", "one like").noted("answer"), "lost")
        self.ends(stages.Failed, "likeoffer", "asleep", "runs in first person")

    def test_no_structure_in_reach_is_no_answer(self):
        player = self.ends(stages.Unknown, "likeoffer", "alone", "0 things could get one, the nearest at 2.0 m")
        self.assertEqual((player.noted("answer"), player.like["given"]), ("nothing on offer", 0))

    def test_the_page_says_what_lies_under_the_mouse(self):
        for fault, answer in ((None, "lights"), ("dark", "over, but nothing lights"), ("empty", "nothing under it"), ("never", "the menus never ask")):
            with self.subTest(fault):
                player = self.runs("menupoint", fault)
                self.assertEqual((player.noted("answer"), player.mouse, player.shown, player.pages), (answer, None, "eyes", ()))
        self.assertEqual([row["first"] for row in self.runs("menupoint").noted("rows")], [1, 2, 0, 0])

    def test_a_page_that_cannot_be_read_or_a_device_that_changes_is_told(self):
        self.ends(stages.Unknown, "menupoint", "blind", "cannot be read")
        self.ends(stages.Unknown, "menupoint", "restless", "moves too much")
        self.ends(stages.Failed, "menupoint", "keys", "stays the last device")


if __name__ == "__main__":
    unittest.main()
