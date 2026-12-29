"""The trial of a ladder that both hands make long and short, against a game that follows them and against faulty ones."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_ladder_length import LengthPlayer


class LadderLength(unittest.TestCase):
    def run_with(self, flaw="", long_first=False):
        player = LengthPlayer(flaw)
        player.adjusted = int(long_first)
        try:
            trial.load("ladderlength")(player.stage)
        finally:
            self.assertIsNone(player.tool, "the hands are empty whatever happened")
        return player

    def test_hands_make_it_long_and_short_again_with_one_press_each(self):
        for long_first in (False, True):
            with self.subTest(long_first=long_first):
                player = self.run_with(long_first=long_first)
                self.assertEqual((len(player.adjustments), player.adjusted, player.commit_count), (2, int(long_first), 0))

    def test_a_preview_that_a_hitch_took_away_is_pulled_up_again(self):
        player = self.run_with("lapse")
        self.assertEqual((len(player.adjustments), player.adjusted, player.commit_count), (2, 0, 0))

    def test_hands_that_press_too_little_too_much_or_too_soon_fail(self):
        for flaw, says in (("deaf", r"press X once and no more \(0 times\)"), ("twice", r"press X once and no more \(2 times\)"), ("eager", r"ask for no other length \(0 to 1, 1 presses\)"), ("shuts", "the preview stays as both hands close"),
                           ("oneway", "change it back with one press"), ("weak", "for the button, but not for hands"), ("plants", "none was spent")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with(flaw)

    def test_hands_that_open_with_the_trigger_held_lay_nothing(self):
        for flaw, says in (("lays", r"after one change with the trigger held lay nothing.*laid 1"), ("hides", "the preview stays .*preview False"),
                           ("breath", r"until the preview is gone lays nothing \(laid 1"),
                           ("late", "lets go of after that lays nothing either")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with(flaw)

    def test_a_ladder_with_one_length_or_no_preview_is_unknown(self):
        for flaw, says in (("single", "has only one here"), ("far", "no ladder with a length at this site"), ("refused", "accepts no ladder round here")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Unknown, says):
                self.run_with(flaw)


if __name__ == "__main__":
    unittest.main()
