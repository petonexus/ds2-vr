"""The trial of the ground before the board at full speed, against pictures with a shadow that ends at a level line and without."""
import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import board_strip
import stage as stages
import trial
from fake_board_strip import BoardStripPlayer


class BoardStrip(unittest.TestCase):
    def ride(self, *flaw, **how):
        self.player = player = BoardStripPlayer(*flaw, **how)
        try:
            trial.load("boardstrip")(player.stage)
        finally:
            self.noted = {key: value for call in player.stage.note.call_args_list for key, value in call.kwargs.items()}

    def sorts(self, cut=()):
        """What `lines` has to say, by what the simulator really wrote. The last picture is not of the ride."""
        names, of = ("drawn", "made 1", "made 2"), [(number - 1) % 3 for number in self.player.written[:-1]]
        return {names[i]: [of.count(i) * (i in cut), of.count(i)] for i in range(3) if i in of}

    def test_a_whole_shadow_passes_and_every_picture_has_its_kind(self):
        self.ride()
        self.assertEqual(self.noted["lines"], self.sorts())
        self.assertEqual(len(self.noted["pictures"]), board_strip.MOST)
        self.assertEqual(self.player.refused, 0, "nothing is asked for while the simulator writes")

    def test_orders_that_get_lost_cost_only_their_time(self):
        self.ride("lossy")
        self.assertEqual(self.noted["lines"], self.sorts())
        self.assertEqual((len(self.noted["pictures"]), self.player.refused), ((self.noted["orders"] + 1) // 2, 0))

    def test_a_line_in_a_made_picture_is_noted_and_in_a_drawn_one_it_fails(self):
        self.ride(cut=(1, 2))
        self.assertEqual(self.noted["lines"], self.sorts((1, 2)))
        with self.assertRaisesRegex(stages.Failed, "level line in a picture that the game drew"): self.ride(cut=(0,))
        self.assertEqual(self.noted["lines"], self.sorts((0,)))

    def test_the_way_it_was_before_can_be_asked_for(self):
        with mock.patch.dict(os.environ, {"DS2VR_TRIAL_SET": "own.ride=0"}): self.ride()
        self.assertEqual(self.noted["switches"], {"own.ride": "0"})

    def test_what_cannot_be_judged_is_unknown(self):
        for flaw, why in (("usual", "no pictures of its own"), ("bare", "no shadow"), ("slow", "full speed"), ("stale", "one refresh off"),
                          ("wall", "at least 1 picture that the game drew and 2 made ones")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Unknown, why): self.ride(flaw)

    def test_a_refresh_between_two_polls_that_cannot_be_told_has_no_kind(self):
        self.assertEqual(board_strip.kinds([(3, 2, 0), (4, 2, 0), (5, 3, 0), (7, 4, 0), (8, 5, 0), (9, 5, 0), (10, 6, 1)]),
                         {4: "drawn", 5: "made 1", 8: "made", 9: "drawn", 10: "past"})


if __name__ == "__main__":
    unittest.main()
