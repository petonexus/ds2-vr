"""The trials of hands on an edge, of jumps with a gun and of the last grenade against stand-in games: they pass a mod that does it, and no other."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_armed import ArmedEdgePlayer, GunJumpPlayer, LastGrenadePlayer
from fake_edge import EdgePlayer, FarEdgePlayer
import edge_trial
import stage as stages
import trial


class Ledge(unittest.TestCase):
    def fails(self, player, kind, why):
        with self.assertRaisesRegex(kind, why):
            trial.load("ledge")(player.stage)

    def test_a_pull_on_the_edge_climbs(self):
        player = EdgePlayer()
        trial.load("ledge")(player.stage)
        self.assertEqual([call.args[0] for call in player.stage.look.call_args_list], ["a-light-for-the-free-hand", "on-the-edge"])

    def test_a_scene_with_nothing_to_climb_proves_nothing(self):
        self.fails(EdgePlayer(walks=None), stages.Unknown, "offers nothing to climb")

    def test_an_edge_far_from_the_start_is_found_by_its_place(self):
        for known in (True, False):
            player = FarEdgePlayer()
            player.stage.ask("path", "start")
            with self.subTest(known=known):
                if known:
                    self.assertTrue(edge_trial.find(player.stage, player.places)["offered"])
                else:
                    self.assertRaises(stages.Unknown, edge_trial.find, player.stage)

    def test_what_the_mod_can_get_wrong(self):
        far, eager, deaf, blind, hasty = EdgePlayer(), EdgePlayer(), EdgePlayer(), EdgePlayer(), EdgePlayer()
        far.reach, eager.need, deaf.need, blind.reach, hasty.one = 1.0, 0.0, 9.0, -1.0, True
        self.fails(far, stages.Failed, "closes short of the edge")
        self.fails(eager, stages.Failed, "only rests on it")
        self.fails(deaf, stages.Failed, "both make the game climb")
        self.fails(blind, stages.Failed, "both hands are on the edge")
        self.fails(hasty, stages.Failed, "one that pulls is not enough")

    def test_with_something_out_only_the_pull_puts_it_away(self):
        trial.load("ledgearmed")(ArmedEdgePlayer().stage)
        for fault, why in (("dark", "offered whatever is out"), ("keeps", "a pull puts it away"), ("rushes", "nobody climbs yet"), ("short", "a pull puts it away"),
                           ("hasty", "without a pull")):
            with self.subTest(fault), self.assertRaisesRegex(stages.Failed, why):
                trial.load("ledgearmed")(ArmedEdgePlayer(fault).stage)


class Hands(unittest.TestCase):
    def test_a_jump_with_a_gun_and_the_last_grenade(self):
        for name, player, faults in (("p_gunjump", GunJumpPlayer, {"heavy": "lift the body", "aimed": "an aimed gun"}),
                                     ("p_lastgrenade", LastGrenadePlayer, {"late": "as the hand opens", "forearm": "where the hand was", "stays": "empty hand put down",
                                                                              "gives": "does not come into the hand"})):
            trial.load(name)(player().stage)
            for fault, why in faults.items():
                with self.subTest(fault), self.assertRaisesRegex((stages.Failed, stages.Unknown), why):
                    trial.load(name)(player(fault).stage)


if __name__ == "__main__":
    unittest.main()
