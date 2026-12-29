"""The trials of a lent blow and of a crate that strikes as it is thrown pass a game that does so, and catch one that does not."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_strike import ComboPunchPlayer, LentPunchPlayer, StillPlayer, StrikePlayer


class Strike(unittest.TestCase):
    def fails(self, name, player, why, kind=stages.Failed):
        with self.assertRaisesRegex(kind, why):
            trial.load(name)(player.stage)

    def test_each_fist_has_a_lent_blow_and_then_the_games_own(self):
        player = LentPunchPlayer()
        trial.load("lentpunch")(player.stage)
        self.assertGreater(player.lent, 20)
        self.assertEqual(player.lend, 2)  # as every opening starts

    def test_a_blow_that_is_not_lent_or_not_alone_is_caught(self):
        self.fails("lentpunch", LentPunchPlayer("refuses"), "first punches of an opening have one too: 0 lent")
        self.fails("lentpunch", LentPunchPlayer("late"), "first punches of an opening have one too")
        self.fails("lentpunch", LentPunchPlayer("both"), "one blow for each fist")
        self.fails("lentpunch", LentPunchPlayer("stays"), "begins the blows itself again")

    def test_a_game_that_has_begun_blows_says_nothing_about_the_first(self):
        self.fails("lentpunch", LentPunchPlayer("worn"), "run it FRESH", stages.Unknown)

    def test_twenty_punches_leave_him_where_he_is(self):
        player = StillPlayer()
        trial.load("stillpunch")(player.stage)
        self.assertEqual((player.lent, player.lend), (20, 2))

    def test_a_punch_that_moves_or_turns_him_is_caught(self):
        self.fails("stillpunch", StillPlayer("steps"), "stay where they are .*'body_cm': 30")
        self.fails("stillpunch", StillPlayer("turns"), "stay where they are .*'body_deg': 11")
        self.fails("stillpunch", StillPlayer("refuses"), "has a lent blow: 0 of 20")

    def test_a_game_that_moves_nobody_says_nothing(self):
        self.fails("stillpunch", StillPlayer("calm"), "own blow moved nothing here either", stages.Unknown)

    def test_the_third_punch_is_a_kick_only_with_the_switch(self):
        player = ComboPunchPlayer()
        trial.load("combopunch")(player.stage)
        self.assertEqual((player.row["kicks_came"], player.combo), (4, 0))
        self.fails("combopunch", ComboPunchPlayer("deaf"), "with punch.combo 2 the third punch is a kick")
        self.fails("combopunch", ComboPunchPlayer("shy"), "with punch.combo 2 the third punch is a kick")
        self.fails("combopunch", ComboPunchPlayer("stays"), "with punch.combo 0 every punch is a fist")
        self.fails("combopunch", ComboPunchPlayer("extra"), "one blow for each punch")

    def test_a_thrown_crate_is_a_blow_and_each_throw_has_its_line(self):
        player = StrikePlayer()
        trial.load("boxthrow")(player.stage)
        self.assertEqual((player.told, player.on), (2, True))

    def test_a_crate_that_the_game_takes_for_a_mere_one_is_caught(self):
        self.fails("boxthrow", StrikePlayer("mere"), "with cargo.strikes 1: .*did not take it for a blow")
        self.fails("boxthrow", StrikePlayer("phantom"), "with cargo.strikes 1: .*struck somebody")
        self.fails("boxthrow", StrikePlayer("deaf"), "with cargo.strikes 0: .*struck nobody")
        self.fails("boxthrow", StrikePlayer("mute"), "the line of the throw")
        self.fails("boxthrow", StrikePlayer("down"), "was not thrown", stages.Unknown)


if __name__ == "__main__":
    unittest.main()
