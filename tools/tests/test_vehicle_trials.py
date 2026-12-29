"""The trials of a box that goes onto a truck and off it again, and of a case picked up from the board, against games that do otherwise."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_vehicle import BedPlayer, RideCasePlayer


class VehicleTrials(unittest.TestCase):
    def ends(self, name, player, how, faults):
        for fault, said in faults.items():
            with self.subTest(fault), self.assertRaisesRegex(how, said):
                trial.load(name)(player(fault).stage)

    def test_a_box_goes_onto_the_truck_and_one_of_its_list_comes_off(self):
        player = BedPlayer()
        trial.load("truckcargo")(player.stage)
        self.assertEqual((player.carried, player.bed, player.held_box, player.moved), (["12", "13"], ["21", "23", "11"], "22", [1, 1]))
        self.assertFalse(player.driving)

    def test_a_truck_that_the_mod_or_the_game_does_not_give_is_no_answer(self):
        self.ends("truckcargo", BedPlayer, stages.Unknown, {
            "no_types": "types of the game's vehicles", "absent": "no bed of a truck", "full": "no room on the truck",
            "cramped": "hold no piece of this truck"})

    def test_a_box_that_goes_astray_fails(self):
        self.ends("truckcargo", BedPlayer, stages.Failed, {
            "numb": "the hand feels", "drops": "that box is on the truck", "loses": "'11': \\('right', None\\)", "stirs": "'21': \\('vehicle', 'back'\\)",
            "gets_in": "neither gets him in", "own_list": "the list shows what is on the truck: 2 of 4", "next_one": "the lit box is in his hand"})

    def test_a_case_beside_the_board_comes_along_with_one_press(self):
        for fault, told in ("", "told_right"), ("left_side", "told_left"):
            player = RideCasePlayer(fault)
            trial.load("ridepickup")(player.stage)
            self.assertEqual((player.told[told], player.driving), (1, False))
            self.assertIsNotNone(player.case)

    def test_a_board_that_offers_no_case_is_no_answer(self):
        self.ends("ridepickup", RideCasePlayer, stages.Unknown, {
            "silent": "offers no case from the board", "refused": "offers no case from the board", "afoot": "did not offer the board again",
            "swallowed": "not on him"})

    def test_a_case_that_the_ride_does_not_take_along_fails(self):
        self.ends("ridepickup", RideCasePlayer, stages.Failed, {
            "closed": "with the look set aside", "numb": "felt it", "deaf": "A takes the case", "thrown_off": "he stays on the board",
            "loses": "the same pieces as before", "doubles": "the same pieces as before"})

    def test_a_ride_trial_starts_on_the_board(self):
        player = RideCasePlayer()
        player.driving = False
        with self.assertRaisesRegex(stages.Broken, "start on the parked board"):
            trial.load("ridepickup")(player.stage)


if __name__ == "__main__":
    unittest.main()
