import math

import numpy as np
from PIL import Image


def trial(stage):
    """With mirrored asymmetric lenses at one point the common rays agree on ground texture in open-ground."""
    stage.ask("set", "eyes.separation", "0")
    try:
        stage.sim("fov 54 55 44")
        stage.pause(1)
        stage.until("the game to show the last move", stage.shown, 10)
        record = stage.picture("lenses")
        angles = [tuple(round(view["fovDeg"][key], 2) for key in "lrud") for view in record["views"][:2]]
        if angles != [(-54, 44, 55, -55), (-44, 54, 55, -55)]:
            stage.broken(f"the simulator did not apply the test lenses: {angles}")
        left, right = (np.asarray(Image.open(stage.folder / f"lenses_{side}.png").convert("L"), dtype=np.float32)
                       for side in ("left", "right"))
        h, w = left.shape
        if left.shape != right.shape or (h, w) != (record["height"], record["width"]) or min(w, h) < 64:
            stage.broken(f"unexpected pair of images: {left.shape}, {right.shape}")
        outer, inner = (math.tan(math.radians(angle)) for angle in (54, 44))
        shift = round(w * (outer - inner) / (outer + inner))
        rows = slice(round(h * .64), round(h * .88))
        # Skip six pixels at either lens edge, where the blitter has no neighbouring samples.
        a, b = left[rows, shift + 6:w - 6], right[rows, 6:w - shift - 6]
        da, db = (np.diff(v, axis=1).ravel() for v in (a, b))
        if max(da.std(), db.std()) < .5:
            stage.unknown("too little texture to compare the ground")
        detail = float(np.corrcoef(da, db)[0, 1]) if min(da.std(), db.std()) > 0 else 0
        difference = float(np.abs(a - b).mean())
        stage.note(shift=shift, ground_gradient=round(detail, 3), luma_apart=round(difference, 2))
        stage.expect(detail > .50 and difference < 6, f"ground detail {detail:.2f}, {difference:.1f} levels apart")
    finally:
        stage.sim("fov profile")
