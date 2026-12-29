"""The trial that asks whether blue on the rocks needs a change of the form."""
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import blue_rocks
import stage as stages
from fake_one_eye import FormsPlayer
from fake_player import png


class BluePlayer(FormsPlayer):
    """`shows`: the visits whose pictures have the blue, by the start of their names. `eye`: the one that has it, in the last picture of a row alone."""
    def __init__(self, shows, eye="right"):
        super().__init__()
        self.shows, self.eye = shows, eye

    def pictures(self, capture, tag, failures, count):
        stems, stopped = super().pictures(capture, tag, failures, count)
        if any(f"-{one}" in tag for one in self.shows): (capture / f"{stems[-1]}_{self.eye}.png").write_bytes(png(104, 104, (0, 180, 240)))
        return stems, stopped


class BlueRocks(unittest.TestCase):
    def run_with(self, *shows, eye="right", scan=None):
        game = BluePlayer(shows, eye)
        with mock.patch.object(blue_rocks, "scan", side_effect=scan):
            try: blue_rocks.run(game.stage)
            finally: self.assertEqual(game.form, 4)
        return {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_blue_without_a_change_passes_in_either_eye_and_says_when(self):
        for eye in ("left", "right"):
            notes = self.run_with("stays1-2", eye=eye)
            self.assertEqual((list(notes["seen"]["stays"]), notes["seen"]["changes"], len(notes["rows"])), (["stays1-2"], {}, 27))
            self.assertAlmostEqual(notes["seen"]["stays"]["stays1-2"], 2, delta=.6)

    def test_a_scan_that_does_not_start_takes_nothing_from_the_answer(self):
        notes = self.run_with("stays0-1", scan=stages.Unknown("no scan starts in this scene"))
        self.assertEqual((notes["scan"], list(notes["seen"]["stays"])), ("no scan starts in this scene", ["stays0-1"]))

    def test_blue_after_changes_alone_fails_and_once_or_never_is_unknown(self):
        with self.assertRaisesRegex(stages.Failed, "without a change"): self.run_with("changes0-0.3", "changes2-1")
        for shows in ((), ("changes0-0.3", "changes0-1"), ("scan",)):
            with self.subTest(shows), self.assertRaisesRegex(stages.Unknown, "may be chance"): self.run_with(*shows)


if __name__ == "__main__":
    unittest.main()
