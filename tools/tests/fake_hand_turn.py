"""A hand that turns over, for `handturn`: a stand-in whose pictures have a known number of dots."""
import numpy as np
from PIL import Image

from fake_versus import VersusPlayer


def scene(dots=0, size=(276, 258)):
    """A dark glove before light ground, with so many dots of the ground in it, far from each other and from its edge."""
    a = np.full((*size, 3), 190, np.uint8)
    a[60:200, 90:190] = 25
    for number in range(dots):
        a[70 + 10 * (number // 8), 100 + 10 * (number % 8)] = 190
    return a


class TurningHand(VersusPlayer):
    """Its first pictures of a burst, while the hand turns, have `without` dots, or `with_` when the setting is on."""
    on, without, with_ = False, 24, 4

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "own.hands"):
            self.on = words[2] != "0"
            return {"ok": True}
        return super().answer(*words, patience=patience)

    def pictures(self, capture, tag, failures, count):
        found = super().pictures(capture, tag, failures, count)
        for number, stem in enumerate(found[0]):
            moving = number < count - 8
            Image.fromarray(scene((self.with_ if self.on else self.without) if moving else 0)).save(capture / f"{stem}_left.png")
        return found
