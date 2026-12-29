"""The trials of the list behind the back and of the label on a box, against a load that does what they hope and against faulty ones."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_pack import PackPlayer


class PackTrial(unittest.TestCase):
    def run_with(self, name, flaw="", large=()):
        player = PackPlayer(flaw, large)
        trial.load(name)(player.stage)
        return player

    def test_the_list_is_read_and_closed_and_then_one_piece_goes_out_and_back(self):
        player = self.run_with("backlist")
        self.assertEqual(player.tally, {"opened": 3, "taken": 1, "refused": 0})
        self.assertEqual(sorted(player.packed + player.arm), ["11", "12", "13", "14"])
        self.assertTrue(player.stage.context["restore_private_scene"])

    def test_a_list_that_only_the_last_row_does_not_fit_gives_the_one_before(self):
        self.assertEqual(self.run_with("backlist", large=("14",)).stowed, "13")

    def test_a_list_with_a_flaw_fails(self):
        for flaw, says in (("deaf", "the list for a hand"), ("stick", "turn or crouch nobody|light the rows"), ("first", "the lit piece comes into the right hand"),
                           ("double", "and each once"), ("loses", "no other piece leaves him"), ("lingers", "the list to go with the piece"), ("unlisted", "each piece on his back has one row")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with("backlist", flaw)

    def test_a_piece_of_the_back_that_is_there_twice_fails_at_once(self):
        with self.assertRaisesRegex(stages.Failed, "none is there twice"):
            self.run_with("backlist", "double", ("14",))

    def test_what_the_scene_does_not_offer_is_unknown(self):
        for name, flaw, large, says in (("backlist", "bare", (), "the list is empty"), ("backlist", "falls", (), "did not go back on him"),
                                        ("backlist", "", ("11", "12", "13", "14"), "none of these 4 pieces"),
                                        ("backlistfull", "", (), "each of the 4 pieces"), ("cargolabel", "unread", (), "could not read the weight"),
                                        ("cargolabel", "caseless", (), "or the condition")):
            with self.subTest(name + flaw), self.assertRaisesRegex(stages.Unknown, says):
                self.run_with(name, flaw, large)

    def test_a_piece_that_does_not_fit_stays_and_so_does_the_list(self):
        player = self.run_with("backlistfull", large=("12",))
        self.assertEqual((player.tally["refused"], player.tally["taken"], player.packed), (1, 0, ["11", "12", "13"]))
        for flaw, says in (("gives", "stays where it is"), ("shuts", "the list stays")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with("backlistfull", flaw, ("12",))

    def test_a_shove_from_below_and_the_last_line_each_arrange_the_load_once(self):
        player = self.run_with("loadshove")
        self.assertEqual((player.order, player.tally["taken"]), ({"done": 0, "in_order": 2, "refused": 0}, 0))
        for flaw, says in (("limp", "shove: the load is arranged once"), ("rash", "only rests there arranges nothing"), ("twice", "is arranged once"),
                           ("mute", "the list says what became of it"), ("lineless", "the last line of the list"), ("misplaces", "the same pieces")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with("loadshove", flaw)
        with self.assertRaisesRegex(stages.Unknown, "did not get to it"):
            self.run_with("loadshove", "busy")

    def test_a_list_that_ends_with_the_line_for_the_load_still_gives_a_piece(self):
        player = PackPlayer()
        player.arranges = True
        trial.load("backlist")(player.stage)
        self.assertEqual((player.stowed, player.order["in_order"]), ("14", 0))

    def test_the_label_comes_before_the_eyes_and_goes_with_the_box(self):
        self.assertIsNone(self.run_with("cargolabel").mine)
        self.assertIsNone(self.run_with("cargolabel", "tool").mine)
        for flaw, says in (("blind", "held at rest before the eyes has its label"), ("late", "it goes with the box"), ("clings", "a hand that opens"),
                           ("eager", "beside the thigh has no label"), ("strange", "a weight and a condition that can be")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with("cargolabel", flaw)


if __name__ == "__main__":
    unittest.main()
