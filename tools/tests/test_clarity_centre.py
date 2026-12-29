"""The middle and the sides of an eye are measured apart, by the angle of the eye's own field."""
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import clarity_centre as centre

FOV = [-.9425, .7679, .9599, -.9599]  # the left eye of the simulator's headset: 54 and 44 degrees, 55 up and down
RECORD = {"views": [{"fovDeg": dict(zip("lrud", np.degrees(FOV).tolist()))}] * 2,
          "submittedProjectionViews": [{"fovRadians": [.8 * angle for angle in FOV]}] * 2}  # the mod draws less than the headset shows


def checks(size=400, soft=()):
    """Grey squares, with the parts named in `soft` blurred."""
    y, x = np.indices((size, size))
    picture = np.where((x // 9 + y // 9) % 2, 180., 70.).astype(np.float32)
    wide = np.pad(picture, 3, "edge")
    blurred = sum(wide[3 + dy:3 + dy + size, 3 + dx:3 + dx + size] for dy in range(-3, 4) for dx in range(-3, 4)) / 49
    for mask in soft:
        picture = np.where(mask, blurred, picture)
    return picture


class Apart(unittest.TestCase):
    def test_a_soft_side_does_not_lower_the_middle(self):
        areas = centre.regions(400, 400, FOV)
        self.assertFalse((areas["middle"] & areas["sides"]).any())
        # The axis of a left eye is right of the picture's middle: there is more field outside.
        self.assertGreater(np.argwhere(areas["middle"])[:, 1].mean(), 215)
        sharp, soft = checks(), checks(soft=[areas["sides"]])
        for key, value in centre.sharpness(sharp, areas["middle"]).items():
            self.assertAlmostEqual(value, centre.sharpness(soft, areas["middle"])[key], places=3)
            self.assertLess(centre.sharpness(soft, areas["sides"])[key], .7 * centre.sharpness(sharp, areas["sides"])[key], key)

    def test_two_folders_are_compared_place_by_place(self):
        with tempfile.TemporaryDirectory() as root:
            areas = centre.regions(400, 400, FOV)
            for name, soft in (("a", [areas["middle"]]), ("b", [])):
                folder = Path(root, name)
                folder.mkdir()
                (folder / "result.json").write_text(json.dumps({"numbers": {}}), encoding="utf-8")
                for i in range(centre.STILLS):
                    (folder / f"still{i}.json").write_text(json.dumps(RECORD), encoding="utf-8")
                    for eye in ("left", "right"):
                        Image.fromarray(checks(soft=soft).astype("uint8")).save(folder / f"still{i}_{eye}.png")
            with mock.patch.object(centre, "regions", wraps=centre.regions) as regions:
                centre.measure(Path(root, "a"), "still0")
            np.testing.assert_allclose(regions.call_args.args[2], FOV, atol=1e-6)  # a picture covers the headset's field
            before, after = centre.table(Path(root, "a")), centre.table(Path(root, "b"))
            self.assertEqual(set(before), {f"still {part} {eye}" for part in ("middle", "sides") for eye in ("left", "right")})
            self.assertGreater(after["still middle left"]["outline"], 1.3 * before["still middle left"]["outline"])
            self.assertAlmostEqual(after["still sides right"]["outline"], before["still sides right"]["outline"], places=3)
            self.assertEqual(centre.main([Path(root, "a"), Path(root, "b")]), 0)


if __name__ == "__main__":
    unittest.main()
