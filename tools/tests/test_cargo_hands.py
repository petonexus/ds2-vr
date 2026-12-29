"""The trials that hold a piece of cargo in both hands, and leave one on a limb, against a synthetic piece."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_cargo_grips import CargoBodyPlayer, CargoListPlayer


class CargoHands(unittest.TestCase):
    def run_with(self, name, **flaw):
        player = CargoBodyPlayer(**flaw)
        player.back = 9
        trial.load(name)(player.stage)
        return player

    def test_both_hands_hold_a_case_from_the_ground_and_the_left_one_keeps_it(self):
        self.assertEqual(self.run_with("cargoboth").handed_over, 1)

    def test_a_ground_out_of_reach_of_the_players_floor_fails(self):
        with self.assertRaisesRegex(stages.Failed, "first squeeze at the floor"):
            self.run_with("cargoboth", below=.31)

    def test_an_end_that_the_left_arm_cannot_reach_is_no_place_for_it(self):
        with self.assertRaisesRegex(stages.Broken, "reaches no end of the case"):
            self.run_with("cargoboth", wide=3)

    def test_a_case_that_hangs_before_the_hand_comes_to_the_chest_first(self):
        """S133/003: turned over, its ends were 76 and 81 cm from the left shoulder."""
        self.run_with("cargoboth", hangs=.18)

    def test_a_left_hand_that_holds_nothing_fails(self):
        with self.assertRaisesRegex(stages.Failed, "the left hand holds it too"):
            self.run_with("cargoboth", deaf=True)

    def test_a_piece_that_does_not_turn_with_the_left_hand_fails(self):
        with self.assertRaisesRegex(stages.Failed, "turns with the left hand"):
            self.run_with("cargoboth", stiff=True)

    def test_a_piece_that_falls_when_the_right_hand_opens_fails(self):
        with self.assertRaisesRegex(stages.Failed, "the left hand keeps it"):
            self.run_with("cargoboth", limp=True)

    def test_a_case_held_by_the_grip_alone_is_offered_for_a_blow(self):
        self.run_with("boxgrip")

    def test_a_case_that_only_the_trigger_offers_for_a_blow_fails(self):
        with self.assertRaisesRegex(stages.Failed, "offered for a blow, by the Grip alone"):
            self.run_with("boxgrip", reserved=True)

    def test_a_piece_without_a_known_handle_is_still_held_in_both(self):
        self.assertEqual(self.run_with("cargoboth", bare=True).handed_over, 1)

    def test_a_small_piece_stays_on_the_arm_and_comes_off_again(self):
        player = self.run_with("cargolimb")
        self.assertEqual((player.put_on, player.off_body), (1, 1))

    def test_hips_that_the_mod_does_not_know_fail(self):
        with self.assertRaisesRegex(stages.Failed, "at the canteen and at the holster"):
            self.run_with("cargolimb", blind=True)

    def test_a_piece_that_cannot_be_taken_off_the_arm_fails(self):
        with self.assertRaisesRegex(stages.Failed, "takes it off the arm"):
            self.run_with("cargolimb", stuck=True)

    def test_after_a_large_piece_the_next_one_is_tried(self):
        self.assertEqual(self.run_with("cargolimb", large=2).put_on, 1)

    def test_a_back_without_a_small_piece_is_unknown(self):
        with self.assertRaisesRegex(stages.Unknown, "no room on the arm for any piece"):
            self.run_with("cargolimb", large=9)

    def test_a_piece_that_slips_from_the_arm_fails(self):
        with self.assertRaisesRegex(stages.Failed, "on the arm if it fits"):
            self.run_with("cargolimb", smooth=True)

    def list_with(self, **flaw):
        player = CargoListPlayer(**flaw)
        player.back = 3
        trial.load("cargolist")(player.stage)
        return player

    def test_the_stick_walks_the_list_that_opens_beside_the_carrier(self):
        self.assertEqual(self.list_with().pages, [])

    def test_a_list_that_never_opens_is_broken(self):
        with self.assertRaisesRegex(stages.Broken, "opened no list beside the carrier"):
            self.list_with(offered=False)

    def test_a_stick_that_still_walks_in_the_list_fails(self):
        with self.assertRaisesRegex(stages.Failed, r"down, down and up in the list: \[0, 0, 0\]"):
            self.list_with(walks=True)


if __name__ == "__main__":
    unittest.main()
