"""The trials of the wheel's Actions tell each thing that works from one that does not."""
import shutil
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import trial
from fake_actions import ActionPlayer


class ActionTrial(unittest.TestCase):
    def runs(self, name, **what):
        player = ActionPlayer(**what)
        self.addCleanup(shutil.rmtree, player.folder, True)
        with player.patch:
            trial.load(name)(player.stage)
        return player

    def says(self, name, cases):
        for fault, words in cases:
            with self.subTest(fault), self.assertRaisesRegex(Exception, words):
                self.runs(name, fault=fault)

    def test_each_tile_does_what_it_says(self):
        for projects in (False, True):
            for name in ("actioncall", "actionfar", "actionphoto"):
                self.assertFalse(self.runs(name, projects=projects).far)

    def test_the_photos_stay_with_the_evidence(self):
        """The profile that they were saved to goes with the run."""
        folder = self.runs("actionphoto").folder
        for photo in ("photo.png", "photo-again.png"):
            self.assertTrue((folder / photo).is_file(), photo)

    def test_a_game_that_reads_the_items_slowly_is_no_shut_wheel(self):
        self.runs("actionphoto", fault="slow")
        self.says("actionphoto", (("shuts", "A shut the wheel after"), ("stuck", "A turns to the next tab")))

    def test_a_tile_that_does_something_else_fails(self):
        self.says("actioncall", (("order", "by the tools to the actions"), ("held", "lets it go"), ("other", "presses View, nothing else"),
                                 ("closed", "within four pushes"), ("wrong", "to the right opens the actions"), ("turns", "turns nobody")))
        self.says("actionfar", (("flat", "one round picture"), ("sticks", "the circle shuts")))
        self.says("actionphoto", (("none", "a photo in Pictures"), ("black", "no black border"), ("border", "no black border"), ("soon", "time to go down"), ("silent", "the view counts down"), ("unseen", "stands at the left wrist"),
                                  ("squeezed", "lies where the eye saw it")))

    def test_the_circle_is_measured_by_the_land(self):
        self.says("actionfar", (("three", "enlarges 3"), ("beside", "not the middle of the view"), ("sky", "too little in the middle")))

    def test_the_circle_goes_along_with_the_head(self):
        self.says("actionfar", (("back", "jumps back"), ("wide", "a frame without the circle"), ("grows", "radius changes"), ("still", "as far as the head"), ("stands", "did not turn evenly")))
        for fault, words in ((None, "about 16 of these"), ("game", "none was made"), ("skips", "about 16 of these")):
            seen = next(call.kwargs["actions"] for call in self.runs("actionfar", fault=fault).stage.note.call_args_list if "actions" in call.kwargs)
            self.assertIn(words, seen["turn"]["own frames"])
            self.assertEqual(seen["turn"]["judged"], [[0, 9], [12, 23]] if fault == "skips" else [[0, 23]])


if __name__ == "__main__":
    unittest.main()
