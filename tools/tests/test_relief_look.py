"""lab/trials/relieflook.py over a stand-in game: a card that has time, one that has not, and changes that are seen."""
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import relief_look
import stage as stages
from fake_one_eye import ReliefPlayer


class ReliefLook(unittest.TestCase):
    def play(self, **how):
        (game := ReliefPlayer(**how)).run_trial(relief_look.run)
        return game

    def test_both_while_they_fit_one_while_not_and_both_again(self):
        opened, original = [], relief_look.Image.open
        def remember(*args, **kwargs):
            image = original(*args, **kwargs)
            opened.append(image)
            self.addCleanup(image.close)
            return image
        with mock.patch.object(relief_look.Image, "open", side_effect=remember):
            game = self.play()
        self.assertTrue(opened and all(image.fp is None for image in opened), "even counted-only captures are closed")
        rows = game.stage.note.call_args.kwargs["rows"]
        self.assertEqual((game.reliefs, game.on, game.form, game.rides_too), (2, 0, 4, 1))
        self.assertEqual({len(rows["ground_one"]["left"]["row"]), len(rows["sun_both"]["right"]["row"])}, {24, 32})

    def test_without_a_sun_the_rest_is_told_and_it_stays_unknown(self):
        with self.assertRaisesRegex(stages.Unknown, "the rest passed"): self.play(dims=0, dark=True)

    def test_a_card_that_always_has_time_tells_nothing(self):
        with self.assertRaisesRegex(stages.Unknown, "had time for both"): self.play(strong=True)

    def test_both_that_do_not_come_back_that_come_and_go_or_that_dim_the_sun_fail(self):
        for how, says in (({"sticks": True}, "both are back"), ({"restless_": True}, "both eyes are drawn while|without a change|and stay"), ({"dims": .7}, "lose a fifth")):
            with self.subTest(how), self.assertRaisesRegex(stages.Failed, says): self.play(**how)

    def test_what_is_left_at_a_change_is_told_against_the_weaker_kind(self):
        self.assertEqual(relief_look.kept([10] * 6 + [8] + [9] * 6), .889)
        self.assertEqual(relief_look.kept([10] * 6 + [9.5] + [9] * 6), 1)


if __name__ == "__main__":
    unittest.main()
