"""The trials of the watch over a menu (#137), its arrow to the goal (#139) and the mark from afar (#154): each fault is told by its own words."""
import contextlib
import shutil
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_watch import ArrowPlayer, PullPlayer, TouchPlayer


class WatchTrial(unittest.TestCase):
    def runs(self, name, kind, fault=None):
        player = kind(fault)
        self.addCleanup(shutil.rmtree, getattr(player, "folder", ""), True)
        with getattr(player, "patch", contextlib.nullcontext()):
            trial.load(name)(player.stage)
        return player

    def says(self, name, kind, cases, how=stages.Failed):
        for fault, words in cases:
            with self.subTest(fault), self.assertRaisesRegex(how, words):
                self.runs(name, kind, fault)

    def test_one_view_for_each_touch(self):
        player = self.runs("watchview", TouchPlayer)
        self.assertEqual((len(player.pressed), player.open), (2, False))
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_touch_that_does_more_or_less_fails(self):
        self.says("watchview", TouchPlayer, (
            ("carried", "opened the menu presses nothing"), ("again", "once and never Start|let go again"), ("start", "once and never Start"), ("deaf", "once and never Start"),
            ("sticks", "View is let go"), ("eager", "does something else"), ("bare", "a label hangs")))

    def test_the_arrow_points_to_the_mark_whichever_way_he_is_turned(self):
        player = self.runs("goalarrow", ArrowPlayer)
        rows = player.noted("arrows")
        self.assertEqual([row["wanted"] for row in rows], [32, 82, 322])  # 45 to the mark, less 40 to the room's front, and the turn with the look at the wrist
        self.assertTrue(all(abs(row["off"]) <= 2.5 for row in rows), rows)
        self.assertEqual([row["arrow"]["here"] for row in self.runs("goalarrow", ArrowPlayer, "inside").noted("arrows")], [True] * 3)

    def test_a_wrong_arrow_fails(self):
        self.says("goalarrow", ArrowPlayer, (
            ("head", "along the floor to the mark"), ("room", "along the floor to the mark"), ("mirror", "along the floor to the mark"),
            ("wander", "the metres to the mark"), ("far", "the metres to the mark"), ("shy", "an arrow beside the goal"),
            ("keen", "no arrow for a goal without a place"), ("shut", "panel with the goal is open")))
        self.says("goalarrow", ArrowPlayer, (("bare", "stays away, as it should"), ("idle", "cannot be told")), stages.Unknown)

    def test_a_pull_marks_what_is_in_the_middle(self):
        player = self.runs("marktrigger", PullPlayer)
        self.assertEqual((player.marks, player.far), (2, False))
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_pull_that_does_something_else_fails(self):
        self.says("marktrigger", PullPlayer, (
            ("shuts", "the circle stays open"), ("deaf", "one pull presses X once"), ("twice", "one pull presses X once"), ("body", "marks what is in the middle|goes with the head"),
            ("lost", "marks what is in the middle"), ("level", "ray goes with the head"), ("off", "is there and on"), ("sticks", "the circle shuts"),
            ("bare", "shows in the circle"), ("hidden", "show as the circle closes"), ("stays", "go by themselves"), ("blind", "drawn over the view"),
            ("taken", "offers no mark here"), ("sky", "nothing stands in the middle")))

    def test_two_pushes_of_both_hands_open_the_circle(self):
        player = self.runs("lookpush", PullPlayer)
        self.assertEqual((player.far, player.by_hand), (False, True), "and the switch is as it starts")
        self.says("lookpush", PullPlayer, (("one", "one move forward opens nothing"), ("blunt", "two moves forward open"), ("always", "with the switch off"),
                                           ("sticks", "the circle shuts")))


if __name__ == "__main__":
    unittest.main()
