import sys
import unittest
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parents[i]) for i in (1, 0)]

from fake_rider_body import CarrierPlayer, GearPlayer, SwayPlayer
import stage
import trial


class Board(unittest.TestCase):
    def test_a_rider_who_stays_under_his_eyes_passes(self):
        rider = SwayPlayer().stage
        trial.load("boardbody")(rider)
        self.assertTrue({"off-at-once", "off-soon", "off-later"} <= {call.args[0] for call in rider.look.call_args_list})

    def test_a_body_that_swings_or_leaves_the_board_is_caught(self):
        for fault, why, kind in (("jumps", "the eyes make no step in a bend", stage.Failed), ("floats", "as high over the board as straight on", stage.Failed),
                                 ("loose", "the rider stays under his eyes", stage.Failed), ("floating", "with his feet on the board", stage.Failed),
                                 ("tipping", "nor do his shoulders tip over", stage.Failed), ("lying", "his trunk stands upright in the view", stage.Failed),
                                 ("late", "only 0 samples of the rider", stage.Unknown),
                                 ("calm_game", "the game hardly threw the rider about", stage.Unknown), ("stuck", "he did not get off", stage.Unknown)):
            with self.subTest(fault=fault), self.assertRaisesRegex(kind, why):
                trial.load("boardbody")(SwayPlayer(fault).stage)


class Carrier(unittest.TestCase):
    def test_a_body_and_a_carrier_that_stay_pass(self):
        rider = CarrierPlayer()
        trial.load("carrierride")(rider.stage)
        self.assertFalse(rider.floats, "he is on foot again")

    def test_what_vanishes_during_the_ride_is_caught(self):
        for fault, why, kind in (("gone", "keeps from fading", stage.Failed), ("flat", "both eyes stay", stage.Failed),
                                 ("alone", "no floating carrier is offered", stage.Unknown)):
            with self.subTest(fault=fault), self.assertRaisesRegex(kind, why):
                trial.load("carrierride")(CarrierPlayer(fault).stage)


class Gear(unittest.TestCase):
    def test_a_pack_that_fades_only_before_the_eyes_passes(self):
        trial.load("owngear")(GearPlayer().stage)

    def test_a_pack_that_always_or_never_fades_is_caught(self):
        for fault, why in (("always", "behind him nothing fades"), ("never", "before his eyes from close by"), ("flying", "a thrown piece flies whole"), ("unasked", "the backpack is asked")):
            with self.subTest(fault=fault), self.assertRaisesRegex(stage.Failed, why):
                trial.load("owngear")(GearPlayer(fault).stage)

    def test_a_load_that_goes_over_either_shoulder_passes(self):
        trial.load("backload")(GearPlayer().stage)

    def test_a_load_that_stays_before_his_eyes_is_caught(self):
        for fault, why, kind in (("stubborn", "in the way goes", stage.Failed), ("rack", "the rack on that arm is in the way", stage.Failed),
                                 ("lost", "whole as he looks ahead or down", stage.Failed),
                                 ("short", "the right hand is at the rack", stage.Failed), ("blind", "what it reaches for stays whole", stage.Failed),
                                 ("unasked", "knows where all of it is", stage.Failed), ("bare", "nothing on his back", stage.Broken)):
            with self.subTest(fault=fault), self.assertRaisesRegex(kind, why):
                trial.load("backload")(GearPlayer(fault).stage)


if __name__ == "__main__":
    unittest.main()
