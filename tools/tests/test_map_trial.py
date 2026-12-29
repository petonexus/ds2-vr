"""The trial of the map under closed hands, against a map that a pad moves and against faulty ones."""
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import map_trial
import stage as stages
import trial
from fake_map import MapPlayer, TipPlayer


class MapTrial(unittest.TestCase):
    def run_with(self, flaw=""):
        player = MapPlayer(flaw)
        try:
            trial.load("maphands")(player.stage)
        finally:
            self.assertEqual((player.pages, player.shown), ([], "eyes"), "the map is closed whatever happened")
        return player

    def test_a_map_that_goes_with_the_hands_passes(self):
        said = [call.kwargs["map_answers"] for call in self.run_with().stage.note.call_args_list if "map_answers" in call.kwargs][-1]
        self.assertEqual(said, {"right": "with the hand", "up": "with the hand", "apart": "nearer", "together": "farther"})

    def test_two_hands_carry_the_map(self):
        player = MapPlayer()
        trial.load("mapboth")(player.stage)
        self.assertEqual((player.both, player.pages), (True, []), "the switch is as it starts and the map closed")
        for flaw, says in (("alike", "two hands that turn give rx"), ("leaks", "two hands that turn give rt"), ("backwards", "turn round the right stick")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                trial.load("mapboth")(MapPlayer(flaw).stage)
        with self.assertRaisesRegex(stages.Unknown, "do not say which way the map turned"):
            trial.load("mapboth")(MapPlayer("still").stage)

    def test_the_tips_of_the_map_come_until_he_has_learned_them(self):
        player = TipPlayer()
        trial.load("maptip")(player.stage)
        self.assertEqual((player.pages, player.panel.fit["tips_seen"], player.panel.fit["tips_when"]), ([], 0, 1), "the map is closed and the tutorial as at the start")
        for flaw, says in (("never", "the tip of the map comes"), ("again", "opens again at once"), ("stays", "over by themselves"),
                           ("reads", "teaches nothing"), ("idle", "closes and stays"), ("once", "they come again"), ("slow", "have worked"), ("endless", "he has learned them"),
                           ("strict", "all the same"), ("talks", "Never shows none")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                trial.load("maptip")(TipPlayer(flaw).stage)

    def test_a_wrong_way_names_the_constant_to_turn_round(self):
        for flaw, says in (("against", "turn round the push .*against the hand"), ("swapped", "swap kZoomsIn and kZoomsOut")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with(flaw)

    def test_hands_that_do_the_wrong_thing_on_the_pad_fail(self):
        for flaw, says in (("deaf", "pushes the view the other way"), ("runs", "stops as the hand opens"), ("tabs", "changes no tab"),
                           ("holds", "a hand that the headset loses")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Failed, says):
                self.run_with(flaw)

    def test_a_picture_that_does_not_answer_is_unknown(self):
        for flaw, says in (("blank", "not the same in two pictures"), ("drifts", "not the same in two pictures"), ("still", "do not say where the map went"),
                           ("fast", "do not say where the map went"), ("closed", "did not open on the map"),
                           ("alone", "did not open on the map .*19")):
            with self.subTest(flaw), self.assertRaisesRegex(stages.Unknown, says):
                self.run_with(flaw)

    def test_a_map_that_came_nearer_is_looked_for_the_other_way_round_too(self):
        for forward, back, size in ((None, .8, 1.25), (None, None, None), (.8, None, .8)):
            with self.subTest(forward=forward, back=back), \
                 mock.patch.object(map_trial, "change", side_effect=[went and dict(size=went) for went in (forward, back)]):
                self.assertEqual(map_trial.grown("before", "after"), size)


if __name__ == "__main__":
    unittest.main()
