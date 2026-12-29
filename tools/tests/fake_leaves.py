"""A meadow in both eyes, for the trial that compares their plants: strips of leaves at known distances."""
import json
import math

import numpy as np
from PIL import Image

from fake_player import Player

SIDE = (54, 44)  # degrees outward and inward, as the simulator's lenses
SIZE = (480, 1032)
AWAY = (2, 5, 10, 30)  # metres


def meadow(blurred=0, green=True, seed=3):
    """Two pictures of the same leaves. `blurred`: how much the right eye's up to 14 m are smeared."""
    rng = np.random.default_rng(seed)
    height, width = SIZE
    out, inn = (math.tan(math.radians(angle)) for angle in SIDE)
    scale = width / (out + inn)
    left, right = np.zeros((height, width)), np.zeros((height, width))
    tall = height // len(AWAY)
    for i, metres in enumerate(AWAY):
        field = rng.random((tall, width + 800))
        field = (field + np.roll(field, 1, 1) + np.roll(field, 1, 0)) / 3
        shift = round((out - inn) * scale + .063 * scale / metres)
        rows = slice(i * tall, (i + 1) * tall)
        left[rows] = field[:, :width]
        right[rows] = field[:, shift:shift + width]
        if metres < 14:
            for _ in range(blurred):
                right[rows] = (right[rows] + np.roll(right[rows], 1, 1) + np.roll(right[rows], -1, 1)) / 3
    colour = np.array([.5, .8, .4] if green else [.7, .7, .7])
    return [(np.clip(.15 + .85 * eye[..., None], 0, 1) * colour * 255).astype(np.uint8) for eye in (left, right)]


class LeafPlayer(Player):
    """A game whose left eye may write its leaves over the right eye's (`shared`) also with places of its own."""

    def __init__(self, shared=False, green=True):
        super().__init__()
        self.shared, self.green, self.own = shared, green, "1"
        answer = self.stage.ask.side_effect

        def ask(*words, **how):
            if words[:2] == ("set", "leaves.own"):
                self.own = words[2]
                return {"ok": True}
            return answer(*words, **how)
        self.stage.ask.side_effect = ask
        self.stage.look.side_effect = self.meadow

    def meadow(self, name, **_):
        for eye, picture in zip(("left", "right"), meadow(4 if self.shared and self.own == "1" else 0, self.green)):
            Image.fromarray(picture).save(self.stage.folder / f"{name}_{eye}.png")
        views = [dict(pos=[x, 1.7, 0], fovDeg=dict(l=-a, r=b, u=55, d=-55)) for x, a, b in ((0, *SIDE), (.063, *SIDE[::-1]))]
        (self.stage.folder / f"{name}.json").write_text(json.dumps({"views": views}), encoding="utf-8")
