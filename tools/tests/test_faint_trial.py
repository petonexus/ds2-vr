"""tools/faint_trial.py over a stand-in: the parts of the dark add up, in the headset and with VR off, and each fault is told by its own words."""
import shutil
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_news import FaintPlayer
from fake_return import EACH


class FaintTrial(unittest.TestCase):
    def runs(self, name, fault=None):
        player = FaintPlayer(fault)
        self.addCleanup(shutil.rmtree, player.folder, True)
        with player.patch: trial.load(name)(player.stage)
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}, player

    def test_both_ways_say_what_each_second_waited_for(self):
        for name, flat in ("faintdark", False), ("faintflat", True):
            with self.subTest(name):
                facts, player = self.runs(name)
                seconds = facts["seconds"]
                self.assertEqual(facts["flat"], flat)
                self.assertAlmostEqual(seconds["fade"], player.DOWN, delta=.6)
                self.assertAlmostEqual(seconds["before the notices"], player.LOADED - player.DOWN, delta=.6)
                self.assertAlmostEqual(seconds["notices"], 2 * EACH, delta=.6)
                self.assertAlmostEqual(seconds["dark"], seconds["before the notices"] + seconds["notices"], delta=.1)
                self.assertEqual(sorted(facts["told"])[-2:], [14, 15])
                self.assertFalse(player.off, "VR is on again for the checks after the trial")
                self.assertEqual("picture" in facts["at"], not flat)

    def test_both_eyes_that_come_late_are_counted_apart(self):
        self.assertGreater(self.runs("faintdark")[0]["seconds"]["to the end"], 3)
        self.assertLess(self.runs("faintflat")[0]["seconds"]["to the end"], 1)

    def test_what_goes_wrong_is_told(self):
        for fault, words, kind in (("stands", "nothing made him faint", stages.Unknown), ("dies", "he died of it", stages.Unknown),
                                   ("stuck", "the light and the player come back", stages.Failed), ("unlit", "light that breathes", stages.Failed)):
            with self.subTest(fault), self.assertRaisesRegex(kind, words): self.runs("faintdark", fault)


if __name__ == "__main__":
    unittest.main()
