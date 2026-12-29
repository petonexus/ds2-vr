"""The trial that takes a piece of cargo by its handle, by an edge and not by a face, against a synthetic piece."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_cargo_grips import CargoGripPlayer


class CargoGrips(unittest.TestCase):
    def run_with(self, **flaw):
        player = CargoGripPlayer(**flaw)
        player.back = 3
        trial.load("cargogrip")(player.stage)
        return player

    def test_a_piece_is_held_by_an_edge_and_by_its_handle(self):
        player = self.run_with()
        self.assertEqual((player.hold["by_edge"], player.hold["by_handle"]), (1, 1))
        self.assertGreaterEqual(player.hold["refused"], 1)

    def test_after_a_piece_without_a_handle_the_next_one_is_tried(self):
        self.assertEqual(self.run_with(plain=1).hold["by_handle"], 1)

    def test_a_back_without_a_handle_is_unknown(self):
        with self.assertRaisesRegex(stages.Unknown, "has a known handle"):
            self.run_with(plain=9)

    def test_a_face_that_holds_fails(self):
        with self.assertRaisesRegex(stages.Failed, "middle of a large face"):
            self.run_with(faces=True)

    def test_a_piece_that_floats_beside_the_glove_fails(self):
        with self.assertRaisesRegex(stages.Failed, "the edge lies in the glove that is drawn: 25.0 cm"):
            self.run_with(floats=.25)

    def test_a_piece_that_turns_as_it_is_taken_fails(self):
        with self.assertRaisesRegex(stages.Failed, "turned as it lay"):
            self.run_with(turns=.3)

    def test_a_piece_that_trembles_in_a_moving_hand_fails(self):
        with self.assertRaisesRegex(stages.Failed, "follows a moving hand as one held by its handle"):
            self.run_with(trembles=.05)

    def test_what_nothing_measured_is_unknown_and_not_zero(self):
        with self.assertRaisesRegex(stages.Unknown, "let_go"):
            self.run_with(unmeasured=True)


if __name__ == "__main__":
    unittest.main()
