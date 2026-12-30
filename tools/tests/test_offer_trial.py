"""The trials of hands that use or collect what the game offers, against a game that takes them and against faulty ones."""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_offers import DoorPlayer, GatherPlayer, TerminalPlayer


class OfferTrial(unittest.TestCase):
    PLAYERS = {"reachtap": DoorPlayer, "reachhold": TerminalPlayer, "lowcollect": GatherPlayer}

    def run_with(self, name, flaw=""):
        player = self.PLAYERS[name](flaw)
        try:
            trial.load(name)(player.stage)
        finally:
            self.assertFalse(player.pressed.get(("grip", "r")), "the hand is open whatever happened")
            self.assertEqual(player.pages, [], "no page stays open")
        return player

    def fails(self, name, *cases):
        for flaw, says in cases:
            with self.subTest(name + " " + flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with(name, flaw)

    def test_a_closed_hand_taps_once_at_the_door(self):
        self.assertTrue(self.run_with("reachtap").driving)
        self.fails("reachtap", ("sticks", "comes up by itself"), ("twice", "presses X once"), ("deaf", "presses X once"), ("stays", "he gets in"),
                   ("uncounted", "looks at the game's offers all the time"), ("misses", "nearly every look"), ("holds", "the truck wants a tap"))

    def test_a_closed_hand_holds_x_before_the_terminal(self):
        def notes(player):
            return {name: value for call in player.stage.note.call_args_list for name, value in call.kwargs.items()}

        player = self.run_with("reachhold")
        self.assertTrue(player.stage.context["restore_private_scene"])
        self.assertTrue(notes(player)["page"])
        bare = notes(self.run_with("reachhold", "pageless"))
        self.assertEqual((bare["page"], bare["back"]), (False, False), "a terminal without a page counts as opened")
        self.fails("reachhold", ("taps", "a hand that stays closed opens"), ("keeps", "lets it go as it opens"), ("eager", "for a moment does not open"),
                   ("flickers", "in one piece"), ("uncounted", "wants a hold"))

    def test_a_low_open_hand_collects_while_he_walks(self):
        self.assertFalse(self.run_with("lowcollect").there)
        self.fails("lowcollect", ("always", "never presses Y"), ("standing", "while he stands"), ("deaf", "taps Y while he walks"),
                   ("long", "taps Y while he walks"), ("both", "only that hand feels it"), ("greedy", "something else as well, the low hand"))

    @mock.patch.dict("os.environ", DS2VR_TRIAL_STANDING="1")
    def test_a_parked_hand_must_reach_to_collect_at_rest(self):
        player = self.run_with("lowcollect")
        self.assertFalse(player.there)
        self.assertEqual(player.speed, 0)
        self.assertTrue(player.stage.context["restore_private_scene"])
        self.fails("lowcollect", ("standing", "without a reach"), ("walk_only", "once from rest"), ("long", "once from rest"),
                   ("both", "only that hand feels it"))
        with self.assertRaisesRegex(stages.Unknown, "exclusive crystal offer"):
            self.run_with("lowcollect", "cargo")

    def test_a_longer_way_finds_what_lies_farther(self):
        with self.assertRaisesRegex(stages.Unknown, "offered nothing to collect"):
            self.run_with("lowcollect", "far")
        with mock.patch.dict("os.environ", DS2VR_TRIAL_LEG="9"):
            self.assertFalse(self.run_with("lowcollect", "far").there)

    def test_what_the_scene_does_not_offer_is_unknown(self):
        for name, flaw, says in (("reachhold", "tap", "wants its button held"), ("reachhold", "nothing", "wants its button held"),
                                 ("lowcollect", "bare", "offered nothing to collect"), ("lowcollect", "cargo", "rightly kept still"),
                                 ("lowcollect", "left", "still offers to collect"), ("lowcollect", "rides", "start on foot")):
            with self.subTest(name + " " + flaw), self.assertRaisesRegex(stages.Unknown, says):
                self.run_with(name, flaw)


if __name__ == "__main__":
    unittest.main()
