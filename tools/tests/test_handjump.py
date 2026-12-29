"""How `handjump`, `handreach`, `headway` and `headprice` measure: against a stand-in whose picture shows the hand or the head a known time late."""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path[:0] = [str(Path(__file__).resolve().parents[1]), str(Path(__file__).resolve().parent)]

import stage as stages
import trial
import versus
from fake_versus import HandPlayer, HeadPlayer


class HandTrials(unittest.TestCase):
    def compare(self, old, new, name="handjump"):
        player = HandPlayer()

        def load(run, dll):
            player.late = float(dll)
        with mock.patch.dict(os.environ, {"DS2VR_VERSUS": f"old={old};new={new}"}), mock.patch.object(versus.Versus, "load", load), \
                mock.patch.object(versus.machine, "pids", lambda names: []):
            try:
                trial.load(name)(player.stage)
            finally:
                notes = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}
        return notes

    def test_it_finds_the_delay_that_a_build_has(self):
        notes = self.compare(.050, .053)
        self.assertEqual([one["moves"] for one in notes["hand"].values()], [20, 20])
        self.assertAlmostEqual(notes["hand"]["old"]["mean_ms"], 50, delta=8)
        self.assertAlmostEqual(notes["later_ms"], 3, delta=3)

    def test_a_hand_that_is_much_later_does_not_pass(self):
        with self.assertRaisesRegex(stages.Failed, "not later"):
            self.compare(.050, .080)

    def reach(self, sooner, past=0):
        player = HandPlayer(late=.105)
        player.flat, player.sooner, player.past = False, sooner, past
        with mock.patch.object(versus.machine, "pids", lambda names: []):
            try:
                trial.load("handreach")(player.stage)
            finally:
                self.assertFalse(player.on, "the setting is left off")
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_a_reaching_hand_that_is_drawn_ahead_is_found_sooner(self):
        notes = self.reach(.025)
        self.assertEqual([one["moves"] for one in notes["hand"].values()], [16, 16])
        self.assertAlmostEqual(notes["later_ms"], -25, delta=4)
        self.assertEqual(notes["past"], [0, 0])

    def test_a_reaching_hand_that_is_as_late_as_before_does_not_pass(self):
        with self.assertRaisesRegex(stages.Failed, "sooner"):
            self.reach(.003)

    def test_a_hand_that_is_drawn_past_the_place_where_it_stops_does_not_pass(self):
        with self.assertRaisesRegex(stages.Failed, "stops where"):
            self.reach(.025, past=2)

    def lean(self, name="headway", **others):
        player = HeadPlayer()
        vars(player).update(others)
        with mock.patch.object(versus.machine, "pids", lambda names: []), player.card:
            try:
                trial.load(name)(player.stage)
            finally:
                self.assertFalse(player.on, "the setting is left off, as every opening starts")
        return {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_pictures_that_go_along_with_the_head_are_found_nearer(self):
        said = self.lean()
        mean = said["mean"]
        self.assertNotIn("again", said)
        self.assertLess(mean["fast with"], 1)
        self.assertGreater(mean["fast without"], 10)

    def test_a_look_during_which_the_game_took_the_camera_is_made_again(self):
        said = self.lean(flat=3)
        self.assertEqual(said["again"], "slow")
        self.assertTrue(all(row["eyes"] for rows in said["rows"].values() for row in rows))

    def test_pictures_that_stay_behind_the_head_do_not_pass(self):
        with self.assertRaisesRegex(stages.Failed, "a fifth less"):
            self.lean(gained=0)

    def test_sleeves_that_tremble_more_than_before_do_not_pass(self):
        with self.assertRaisesRegex(stages.Failed, "tremble no more"):
            self.lean(shakes=1)

    def test_what_a_pair_costs_more_is_found(self):
        said = self.lean("headprice")["more"]
        self.assertAlmostEqual(said["ms"], .1, delta=.02)
        self.assertEqual(len(said["each"]), 5)

    def test_pictures_that_cost_the_card_too_much_do_not_pass(self):
        with self.assertRaisesRegex(stages.Failed, "at most 0.3 ms more"):
            self.lean("headprice", more=.5)

    def test_no_price_is_taken_on_a_card_that_is_too_full(self):
        with self.assertRaisesRegex(stages.Unknown, "15700 MB"):
            self.lean("headprice", card_mb=15700)


if __name__ == "__main__":
    unittest.main()
