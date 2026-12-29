"""tools/dark_trial.py over a stand-in: the same measure in the headset and with VR off."""
import shutil
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import dark_trial
import return_trial
import stage as stages
from fake_return import EACH, LOADS, ReturnPlayer


class DarkTrial(unittest.TestCase):
    def run_with(self, flat, **told):
        player = ReturnPlayer(gives_up=not flat, **told)
        self.addCleanup(shutil.rmtree, player.folder, True)
        pad = mock.Mock(flat=lambda stage: setattr(player, "off", True), headset=lambda stage: setattr(player, "off", False),
                        tap=lambda stage, button, ms: player.press(button, ms))
        with player.patch, mock.patch.multiple(dark_trial, image_base=return_trial.image_base, os=return_trial.os, gate_trial=pad):
            dark_trial.run(player.stage, flat)
        self.assertFalse(player.off, "VR is on again for the checks after the trial")
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_both_ways_write_down_what_the_game_says_and_make_nothing_up(self):
        for flat in (False, True):
            with self.subTest(flat=flat):
                facts = self.run_with(flat, says=(7, 8))
                self.assertEqual((facts["flat"], facts["line"], sorted(facts["told"])), (flat, 0, [14, 15]))
                self.assertEqual([one["what"] for one in facts["told"].values()], [54, 55])
                self.assertTrue(all(one["made"] <= one["begun"] <= one["over"] for one in facts["told"].values()), facts["told"])
                self.assertEqual([one["marks"][-1] for one in facts["told"].values()], [(one["over"], 7) for one in facts["told"].values()])
                self.assertGreater(facts["dark_s"], LOADS)

    def test_the_dark_without_a_word_of_the_game_is_its_loading_alone(self):
        self.assertAlmostEqual(self.run_with(True)["dark_s"], LOADS, delta=1.5)
        self.assertGreater(self.run_with(True, says=(7, 7.5, 8))["dark_s"], LOADS + EACH)

    def test_the_scene_after_the_dark_is_not_yet_the_world(self):
        for flat in (False, True):
            with self.subTest(flat=flat): self.assertEqual(self.run_with(flat, rises=7)["way"][-1]["states"], [])

    def test_a_player_who_does_not_come_back_or_does_not_die_is_told(self):
        with self.assertRaisesRegex(stages.Failed, "is back in his body"): self.run_with(False, holds=False, says=(7,))
        with self.assertRaisesRegex(stages.Unknown, "for dead"): self.run_with(True, dies=False)


if __name__ == "__main__":
    unittest.main()
