"""Check the eye-colour comparison using synthetic block averages, without opening a session."""
import colorsys
import sys
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from lab.trials.eyecolour import colours


class EyeColour(unittest.TestCase):
    def test_hue_follows_the_rgb_colour_wheel(self):
        samples = [(255, 127, 0), (0, 240, 120), (126, 0, 253), (9, 9, 9), (170, 30, 155)]
        hue, spread = colours(np.asarray([samples], dtype=float))
        np.testing.assert_allclose(hue[0], [colorsys.rgb_to_hsv(*rgb)[0] * 360 for rgb in samples])
        np.testing.assert_equal(spread[0], [max(rgb) - min(rgb) for rgb in samples])

    def test_one_level_across_a_sector_boundary_is_not_a_neon_leaf(self):
        samples = [(255, 254, 0), (254, 255, 0), (0, 255, 254), (0, 254, 255), (254, 0, 255), (255, 0, 254)]
        hue, _ = colours(np.asarray([samples], dtype=float))
        self.assertTrue(np.all(np.abs(hue[0, 0::2] - hue[0, 1::2]) < 1))
