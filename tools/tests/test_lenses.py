import math
import sys
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_player import Player
import stage
import trial


class AsymmetricFields(unittest.TestCase):
    def check_scene(self, shift=0, blank=False):
        player = Player()

        def scene(name):
            a, b = (math.tan(math.radians(v)) for v in (54, 44))
            delta = round((a - b) / (a + b) * 320) + shift
            image = np.random.default_rng(52).integers(10, 230, size=(240, 640), dtype=np.uint8)
            if blank:
                image.fill(80)
            for side, start in (("left", 0), ("right", delta)):
                Image.fromarray(image[:, start:start+320]).save(player.stage.folder / f"{name}_{side}.png")
            return {"width": 320, "height": 240, "views": [{"fovDeg": dict(l=-54, r=44, u=55, d=-55)},
                                                          {"fovDeg": dict(l=-44, r=54, u=55, d=-55)}]}

        player.stage.picture.side_effect = scene
        self.addCleanup(lambda: player.stage.sim.assert_called_with("fov profile"))
        trial.load("lenses")(player.stage)

    def test_a_displaced_centre_still_shows_the_same_surface(self):
        self.check_scene()

    def test_a_wrong_ground_texture_fails(self):
        with self.assertRaisesRegex(stage.Failed, "ground"):
            self.check_scene(shift=8)

    def test_a_featureless_picture_proves_nothing(self):
        with self.assertRaises(stage.Unknown):
            self.check_scene(blank=True)
