"""The trials of the crate caught in the air (issue 141) and of the boomerang (issue 143): each answer is told apart from the others."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_air import BoomerangPlayer, CatchPlayer


def noted(player, name):
    return [call.kwargs[name] for call in player.stage.note.call_args_list if name in call.kwargs][-1]


class AirTrials(unittest.TestCase):
    def ends(self, name, player, faults, kind):
        for fault, why in faults.items():
            with self.subTest(name=name, fault=fault), self.assertRaisesRegex(kind, why):
                trial.load(name)(player(fault).stage)

    def test_a_crate_is_watched_first_and_then_caught(self):
        player = CatchPlayer()
        trial.load("aircatch")(player.stage)
        rows = noted(player, "tosses")
        self.assertEqual([(row["wait"], row["thrown"], row["back"]) for row in rows], [(None, 1, False), (.28, 1, True)])
        self.assertTrue(rows[0]["air"]["seen"], "what the game says of it in the air is written down with the switch off too")

    def test_a_crate_that_does_not_stay_in_the_hand_fails(self):
        self.ends("aircatch", CatchPlayer, {"floats": "in the hand a second later", "falls": "in the hand a second later",
                                              "loses": "the same pieces", "doubles": "the same pieces"}, stages.Failed)

    def test_a_toss_that_proves_nothing_is_no_answer(self):
        self.ends("aircatch", CatchPlayer, {"wide": "no closing hand met", "holds": "no toss left", "mute": "did not follow it"}, stages.Unknown)

    def test_the_boomerang_is_followed_there_and_back(self):
        for name in ("boomerang", "boomeranghand"):
            with self.subTest(name):
                player = BoomerangPlayer()
                trial.load(name)(player.stage)
                row = noted(player, "flight")
                self.assertEqual((row["created"], row["flights"], row["returns"], row["given_up"]), (1, 1, 1, 0))
                self.assertEqual(list(dict.fromkeys(look["where"] for look in row["seen"])), ["away", "back", "hand"])
                self.assertEqual((player.catalog["selected"], player.on), (0, name == "boomeranghand"), "it is put away again")

    def test_a_flight_that_the_mod_reads_wrongly_fails(self):
        for name in ("boomerang", "boomeranghand"):
            self.ends(name, BoomerangPlayer, {"twice": "makes one flying weapon", "blind": "reads that it flies", "lost": "that it is back"}, stages.Failed)
        self.ends("boomeranghand", BoomerangPlayer, {"aims": "aims nothing while it is away"}, stages.Failed)

    def test_no_boomerang_and_no_throw_are_no_answer(self):
        for name in ("boomerang", "boomeranghand"):
            self.ends(name, BoomerangPlayer, {"empty": "no boomerang is offered", "dud": "made no flying weapon"}, stages.Unknown)


if __name__ == "__main__":
    unittest.main()
