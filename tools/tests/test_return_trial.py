"""tools/return_trial.py over a stand-in: what counts as a player who found the way back to his body."""
import shutil
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import return_trial
import stage as stages
from fake_return import ReturnPlayer


class ReturnTrial(unittest.TestCase):
    def run_with(self, **told):
        player = ReturnPlayer(**told)
        self.addCleanup(shutil.rmtree, player.folder, True)
        with player.patch:
            return_trial.run(player.stage)
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_the_way_back_passes_when_it_does_not_wait_for_the_notices_from_before(self):
        facts = self.run_with()
        self.assertEqual(facts["notices"], 12)
        self.assertAlmostEqual(facts["black_s"], 6, delta=2)
        self.assertIn(41, facts["way"][1]["states"] + facts["way"][0]["states"])

    def test_a_game_with_few_notices_gets_more_of_the_same(self):
        facts = self.run_with(kept=4)
        self.assertEqual(facts["notices"], 12)
        with self.assertRaisesRegex(stages.Failed, "s of black behind the choice"): self.run_with(kept=4, gives_up=False)

    def test_first_person_over_the_last_step_fails(self):
        with self.assertRaisesRegex(stages.Failed, "no first person while the player is down"):
            self.run_with(holds=False)

    def test_a_black_part_that_lasts_until_they_have_run_out_fails(self):
        with self.assertRaisesRegex(stages.Failed, "s of black behind the choice"):
            self.run_with(gives_up=False)
        with self.assertRaisesRegex(stages.Failed, "the game's menu after the way back"):  # and what comes after it is looked at all the same
            self.run_with(gives_up=False, menus=False)

    def test_a_notice_from_after_the_fall_that_is_dropped_too_fails(self):
        with self.assertRaisesRegex(stages.Failed, "after the fall is still shown"):
            self.run_with(skips=True)

    def test_a_notice_whose_panel_never_comes_up_fails(self):
        with self.assertRaisesRegex(stages.Failed, "after the fall is still shown"):
            self.run_with(panel=False)

    def test_a_menu_that_stays_shut_after_the_way_back_fails(self):
        with self.assertRaisesRegex(stages.Failed, "the game's menu after the way back"):
            self.run_with(menus=False)

    def test_the_choice_on_the_flat_screen_fails(self):
        with self.assertRaisesRegex(stages.Failed, "both eyes come up out of the body"):
            self.run_with(outside=False)

    def test_a_game_that_does_not_take_him_for_dead_or_that_has_no_notice_tells_nothing(self):
        for told, why in ((dict(dies=False), "for dead"), (dict(kept=0), "no notice is there"),
                          (dict(still=60), "cannot be done")):
            with self.subTest(why), self.assertRaisesRegex(stages.Unknown, why):
                self.run_with(**told)


if __name__ == "__main__":
    unittest.main()
