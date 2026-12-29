"""What a circle does while the head turns, judged by numbers alone."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from scope_match import stretches, turn_verdict

# 24 December 2026, 24 frames in a row: where the head looked, where the land in the circle lay and how well it fitted, and the middle
# of the circle in the left eye and in the right one. While the simulator saved the pictures its head skipped 13 frames' way, between
# the tenth and the eleventh, and its compositor went on showing the older circle for two.
RUN = [
    (-0.0237, -0.0345, 0.847, -0.0055, -0.0022, -0.0085, -0.002),
    (-0.0221, -0.034, 0.846, -0.0072, -0.0021, -0.0103, -0.0022),
    (-0.0206, -0.0305, 0.844, -0.0036, -0.002, -0.0067, -0.002),
    (-0.019, -0.029, 0.838, -0.0036, -0.002, -0.0067, -0.002),
    (-0.0175, -0.026, 0.849, -0.002, -0.002, -0.0051, -0.0021),
    (-0.0159, -0.0245, 0.837, -0.002, -0.002, -0.0051, -0.0021),
    (-0.0143, -0.024, 0.842, -0.0036, -0.002, -0.0067, -0.002),
    (-0.0128, -0.0225, 0.84, -0.0036, -0.002, -0.0067, -0.002),
    (-0.0112, -0.0215, 0.856, -0.0036, -0.002, -0.0067, -0.002),
    (-0.0097, -0.0195, 0.861, -0.0036, -0.002, -0.0067, -0.002),
    (0.0108, -0.0145, 0.859, -0.0264, -0.0021, -0.0295, -0.0022),
    (0.0123, -0.0105, 0.847, -0.023, -0.0022, -0.0261, -0.0022),
    (0.0139, 0.0015, 0.89, -0.0019, -0.002, -0.005, -0.0021),
    (0.0154, 0.002, 0.894, -0.0036, -0.002, -0.0067, -0.002),
    (0.017, 0.0035, 0.865, -0.0036, -0.002, -0.0067, -0.002),
    (0.0185, 0.0055, 0.87, -0.0036, -0.002, -0.0067, -0.002),
    (0.0201, 0.0075, 0.881, -0.0036, -0.002, -0.0066, -0.002),
    (0.0216, 0.0075, 0.885, -0.0054, -0.0022, -0.0084, -0.002),
    (0.0232, 0.011, 0.856, -0.0036, -0.002, -0.0066, -0.002),
    (0.0247, 0.013, 0.874, -0.0036, -0.002, -0.0066, -0.002),
    (0.0263, 0.015, 0.89, -0.0036, -0.002, -0.0066, -0.002),
    (0.0278, 0.015, 0.89, -0.0054, -0.0021, -0.0084, -0.0019),
    (0.0294, 0.0185, 0.856, -0.0036, -0.002, -0.0066, -0.0019),
    (0.0309, 0.02, 0.876, -0.0036, -0.002, -0.0066, -0.002),
]


def verdict(rows, numbers=None):
    rounds = [{"around": .0105, "inside": 1.0, "radius": .3606, "middle": list(row[at:at + 2])} for row in rows for at in (3, 5)]
    return turn_verdict(rounds, [row[1:3] for row in rows], [row[0] for row in rows], numbers or range(len(rows)))


def changed(rows, change, frames):
    return [change(*row) if i in frames else row for i, row in enumerate(rows)]


class Turn(unittest.TestCase):
    def test_a_jump_of_the_head_splits_the_row(self):
        self.assertEqual(stretches([row[0] for row in RUN], range(24)), [range(0, 10), range(12, 24)])
        self.assertEqual(verdict(RUN), "")

    def test_what_the_circle_does_by_itself_still_fails(self):
        aside = lambda head, land, fit, a, b, c, d: (head, land, fit, a - .02, b, c - .02, d)
        back = lambda head, land, *rest: (head, land - .006, *rest)
        for frames in ({4}, {5, 6}, {15}, {18, 19}):
            self.assertIn("middle changes", verdict(changed(RUN, aside, frames)), frames)
            self.assertIn("jumps back", verdict(changed(RUN, back, frames)), frames)

    def test_a_gap_in_the_numbers_splits_too(self):
        self.assertEqual(stretches([row[0] for row in RUN[12:]], [*range(6), *range(9, 15)]), [range(0, 6)])  # four are left after the gap

    def test_too_little_in_a_row_says_nothing(self):
        self.assertIsNone(verdict(RUN[7:14]))
        self.assertIsNone(verdict([(0, *row[1:]) for row in RUN]))


if __name__ == "__main__":
    unittest.main()
