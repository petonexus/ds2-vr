"""A stand-in game for `handstop`: a fist that turns before his eyes and stops."""
import json

import numpy as np
from PIL import Image

import hand_stop
from fake_one_eye import FormsPlayer

FIST_AT = {side: (120 / 240, 176 / 240, 90 / 224, 140 / 224) for side in ("left", "right")}  # of a picture, for `handreplay`


def his(folder):
    """Two seconds of a hand that stands, as tools/motion_log.py --export writes them for `handreplay`."""
    path = folder / "his.jsonl"
    path.write_text("".join(json.dumps({"t": i / 45, "lines": [f"hand r grip pose 0.04 1.49 -0.36 {i % 2} 0 0"], "quick": .02}) + "\n" for i in range(90)), encoding="utf-8")
    return str(path)


class StopPlayer(FormsPlayer):
    """A dark fist that turns and stops before light ground. For .08 s soon after, the pictures show it so many pixels aside, or the arms or the drawn eye
    are so many metres aside, or the `base` of the arms with the arms. `hidden`: it is not in the picture."""
    STARTS = FormsPlayer.STARTS | {"own.past_late": 1}
    FIST = np.random.default_rng(3).integers(0, 60, (56, 50), np.uint8)

    def __init__(self, pictures=0, arms=0, eyes=0, base=0, hidden=False):
        super().__init__()
        self.off, self.hidden, self.away, self.began, self.asked_at, self.told = {"pictures": pictures, "arms": arms, "eyes": eyes, "base": base}, hidden, False, -1e9, 0, {}

    def aside(self, what, at): return self.off[what] if .8 <= at - self.began < .88 else 0

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("hand r "): self.away = line == hand_stop.AWAY
            if line.startswith(f"hand r to grip {hand_stop.AFTER}"): self.began = self.time
            if line.startswith("capture next"):
                assert 1 <= int(line.split()[2]) <= 32, "the simulator keeps 32 pictures in a row at most"
                self.asked_at = self.time
        super().simulate(*lines)

    def answer(self, *words, patience=20):
        if words[0] == "set": self.told[words[1]] = float(words[2])
        if words[:2] == ("path", "marks"):
            count = int(30 * self.time)
            rows = range(count - 16 if words[2] == "latest" else int(words[2]), count)[:64]
            return {"recording": True, "count": count, "frames": [[n + 1, 0, *[0] * 18, 0, 0, 0, 0, 1, 0, 0, 0, 1] for n in rows],
                    "marks": [[round(1000 * (n + 1) / 30) + 1, n + 1, self.aside("eyes", (n + 1) / 30), 0, 1.795] for n in rows]}
        found = super().answer(*words, patience=patience)
        if words == ("arms",):
            now, back = found["retarget"]["current"], found["written"]
            base = self.aside("base", self.time)
            now["anchor"] = back["anchor"] = now["anchor"] | {"eyes": [now["anchor"]["eyes"][0] + base, *now["anchor"]["eyes"][1:]]}
            out = self.aside("arms", self.time) + base
            for one, key in ((now["right"], "wrist"), (back["fingertips"]["right"]["middle"], "model")): one[key] = [one[key][0] + out, *one[key][1:]]
        return found

    def pictures(self, capture, tag, failures, count):
        found = super().pictures(capture, tag, failures, count)
        for number, stem in enumerate(found[0]):
            at = self.asked_at + number / self.SENT
            left, picture = 90 + round(60 * max(0, self.began + .7 - at)) + self.aside("pictures", at), np.full((240, 224), 190, np.uint8)
            if not (self.away or self.hidden): picture[120:176, left:left + 50] = self.FIST
            for eye in ("left", "right"): Image.fromarray(picture).save(capture / f"{stem}_{eye}.png", compress_level=1)
        return found
