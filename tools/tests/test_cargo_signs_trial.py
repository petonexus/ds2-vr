"""The trials of what he asked for on 25 December 2026, against a game that does it and against faulty ones."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_signs import SignsPlayer


class CargoSigns(unittest.TestCase):
    def run_with(self, name, flaw=""):
        player = SignsPlayer(flaw)
        trial.load(name)(player.stage)
        return player

    def fails(self, name, *flaws):
        for flaw, says in flaws:
            with self.subTest(name + flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with(name, flaw)

    def test_the_list_opens_from_the_right_side_for_a_hand_that_reaches_there(self):
        player = self.run_with("listside")
        self.assertEqual((player.tally["opened"], player.ideas["idea.side"]), (3, 1))
        self.fails("listside", ("narrow", "opens the list from his right side"), ("hangs", "only hangs beside"), ("always", "only the middle of the back"),
                   ("deep_only", "short tracked reach"), ("position_only", "short position alone"))

    def test_the_label_is_there_at_arms_length_while_the_box_moves(self):
        for piece in "", "long":
            self.assertIsNone(self.run_with("labelfar", piece).mine)
        self.fails("labelfar", ("near", "while the box moves at arm's length"), ("far", "holds the box farther away"))

    def goal(self, flaw="", back=("11", "14", "12")):
        player = SignsPlayer(flaw)
        player.packed, player.arm = list(back), []
        trial.load("labelgoal")(player.stage)
        self.assertEqual((player.mine, player.tells, player.slaps["count"], player.ideas["idea.slap"]), (None, False, 0, 1))
        return player

    def test_each_piece_says_where_it_goes_or_nothing(self):
        for back, flaw, told in ((("11", "14", "12"), "", (True, True)), (("11", "14", "12"), "alike", (False, True)),
                                 (("13", "12", "11"), "", (False, False)), (("13", "11", "12"), "", (False, True))):
            with self.subTest(back=back, flaw=flaw):
                self.goal(flaw, back).stage.note.assert_called_with(changes=told[0], goes=told[1])

    def test_a_list_that_stays_closed_is_told_apart_and_the_label_judged(self):
        class Forgets(SignsPlayer):
            def frame_of_the_mod(self, seconds):  # one refused frame behind the back of the first reach
                super().frame_of_the_mod(seconds)
                self.came = self.came and not (began < self.time < began + 2)

            def answer(self, *words, patience=20):
                return {"ok": False} if words == ("gun", "equipment") and began < self.time < began + 2 else super().answer(*words, patience=patience)

        for player, opened in ((SignsPlayer(), [True, True]), (Forgets(), [False, True, True]), (SignsPlayer("deaf"), [False] * 4)):
            with self.subTest(opened):
                player.packed, player.arm, began = ["11", "14", "12"], [], player.time
                trial.load("labelgoal")(player.stage)
                seen = [call.kwargs["list_there"] for call in player.stage.note.call_args_list if "list_there" in call.kwargs][-1]
                self.assertEqual([row["there"]["open"] for row in seen], opened)
                self.assertEqual(bool(seen[0]["refused"]), isinstance(player, Forgets))
                player.stage.note.assert_called_with(changes=True, goes=True)

    def test_a_line_that_is_not_that_of_the_piece_is_caught(self):
        for flaw, says in (("nameless", "the place has a name"), ("nowhere", "as far away as a place"), ("always", "the label is as before"),
                           ("stale", "the line goes with the piece")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.goal(flaw)

    def test_a_copy_without_an_order_says_nothing_of_the_line(self):
        for flaw, back, says in (("freight", ("11", "14", "12"), "among 3 from his back, 1 of them tools"), ("", ("12", "13"), "2 of them tools"),
                                 ("lost", ("11",), "did not find the game's functions")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Unknown, says):
                self.goal(flaw, back)

    def test_a_slap_draws_the_gun_and_leaves_the_rest(self):
        player = self.run_with("gunslap")
        self.assertEqual(player.slaps, {"count": 2, "guns": 1, "drawn": 1})
        self.assertEqual((sorted(player.packed + player.arm), player.drawn), (["11", "12", "13", "14"], False))
        self.fails("gunslap", ("numb", "one slap is felt once"), ("leaves", "the slapped gun is drawn"), ("stuck", "puts the slapped gun away"))
        with self.assertRaisesRegex(stages.Unknown, "does not know it in the hand"):
            self.run_with("gunslap", "unknown")

    def test_what_he_reads_stays_until_the_wrist_goes_down(self):
        self.assertEqual(self.run_with("wriststays").ideas["idea.raised"], 1)
        self.fails("wriststays", ("glance", "looks far aside with the wrist up"), ("sticks", "a lowered wrist puts it away"))


if __name__ == "__main__":
    unittest.main()
