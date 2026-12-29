"""A game with the wheel's Actions, as ds2/vr_actions.inl does them."""
import json
import math
import tempfile
from pathlib import Path
from unittest import mock

import numpy as np
from PIL import Image

import action_trial
from scope_match import Picture
from action_trial import BACK, CALL, LOOK_FAR, PHOTO
from fake_wheel import WheelPlayer

ROUND = {side: {"around": 0, "inside": 1, "edge": 0, "middle": [0, 0]} for side in ("left", "right")} | {"apart": 0, "differs": 0}


def land():
    """Rock and snow over the whole view, at tangents: noise of several sizes."""
    chance, light, size = np.random.default_rng(3), np.zeros((1536, 1536)), 1536
    for cells in (24, 96, 384):
        coarse = np.asarray(Image.fromarray(chance.random((cells, cells)).astype(np.float32)).resize((size, size), Image.BICUBIC), float)
        light += coarse * 255 / 3
    line = np.linspace(-1.9, 1.9, size)
    return Picture(light, line[None], -line[:, None])


LAND = land()
VIEW = {"l": -54, "r": 44, "u": 55, "d": -55}, {"l": -44, "r": 54, "u": 55, "d": -55}


class ActionPlayer(WheelPlayer):
    """`fault` names what goes wrong: "sticks" a circle that no button shuts, "flat" one that never opens, "black" photos of nothing,
    "none" no photo, "held" a View button that stays, "other" a call on another button, "order" a wheel that leaves the tools out,
    "slow" a game that names the items of a tab only after a second, "shuts" a wheel that goes away at A, "stuck" one that stays at its tab.
    "closed", "wrong" and "turns" a push to the right that opens nothing, another tab, or turns him as well. "soon" a photo at once, "border" one with black at a side, "squeezed" one that is not as high as it should be, "silent" one that no count comes before, "unseen" one that no wrist shows. The circle's: "three" times as large, "beside" the middle of the view, "sky" with nothing to see, and
    while the head turns "back" that jumps back, "wide" that is gone for a frame, "grows", "still" that shows one picture on and on,
    "skips" where the head itself jumps ahead, "stands" where it does not turn, "game" with no frame of the mod's own."""

    def __init__(self, fault=None, projects=False):
        super().__init__()
        self.fault = fault
        self.tabs = ["weapons", *([] if fault == "order" else ["tools"]), *(["projects"] if projects else []), "actions"]
        self.tab, self.far, self.frames, self.pressed_at = 0, False, 0, None
        self.chosen, self.named_at = False, 0
        self.counts = self.cards = self.card = 0
        self.hands_up = False
        self.folder = Path(tempfile.mkdtemp(prefix="ds2vr_actions_"))
        self.looks, self.speed, self.due, self.drawn, self.made = (0, 0), 0, None, 0, 0
        self.stage.folder = self.folder
        self.stage.head.side_effect = lambda yaw=0, pitch=0, **_: setattr(self, "looks", (yaw, pitch))
        self.stage.picture.side_effect = lambda name, full=False: self.shot(self.tag(name), self.looks, self.far, 1032 if full else 516)
        self.stage.look.side_effect = lambda name, *_, **__: self.tag(name)
        self.stage.burst.side_effect = self.burst
        self.stage.until.side_effect = self.until
        self.stage.sim_folder = self.folder
        self.slots = [LOOK_FAR, PHOTO, CALL]
        self.patch = mock.patch.object(action_trial, "measure", self.measured)

    def pause(self, seconds):
        super().pause(seconds)
        self.frames += round(90 * seconds) if self.far else 0
        self.cards += round(90 * seconds) if self.time < self.card and self.hands_up else 0
        if self.due is not None and self.time >= self.due:
            self.due = None
            self.photo()

    def until(self, what, test, seconds):
        for _ in range(round(seconds * 10)):
            if test():
                return
            self.pause(.1)
        self.assert_true(test(), what)

    def tag(self, name):
        """The simulator cuts the name of a picture at the first space, and the stage waits for one that never comes."""
        self.assert_true(" " not in name, f"no picture from the simulator: it calls {name!r} {name.split(' ')[0]!r}")
        return name

    def measured(self, stage, name):
        self.tag(name)
        return ROUND if self.far else ROUND | {"apart": 1}

    def faces(self):
        return self.yaw + math.radians(self.looks[0])  # the body goes along with the head

    def shot(self, name, looks, circle, wide=1032, radius=.36):
        """What the eyes see. The land is flat here: a turn of the head is a shift."""
        for side, view in zip(("left", "right"), VIEW):
            left, right, up, down = (math.tan(math.radians(view[key])) for key in "lrud")
            high = wide * 1104 // 1032
            x = (left + (np.arange(wide) + .5) / wide * (right - left))[None]
            y = (up + (np.arange(high) + .5) / high * (down - up))[:, None]
            to, over = -math.tan(math.radians(looks[0])) + (.03 if self.fault == "beside" and circle else 0), math.tan(math.radians(looks[1]))
            scale = (3 if self.fault == "three" else 4) if circle else 1
            light = LAND.read(x / scale + to, y / scale + over)
            if self.fault == "sky":
                light = light * 0 + 150 + 20 * y
            if circle:
                light = np.where(np.hypot(x, y) < radius, light + 20, 0)
            Image.fromarray(np.clip(light, 0, 255).astype(np.uint8)).save(self.folder / f"{name}_{side}.png", compress_level=1)
        record = {"views": [{"fovDeg": view} for view in VIEW], "head": {"ypr": [*looks, 0]}}
        (self.folder / f"{name}.json").write_text(json.dumps(record))
        return record

    def burst(self, count):
        for i in range(count):
            ahead = 13 / 90 if self.fault == "skips" and i > 9 else 0
            yaw = self.looks[0] + (self.fault != "stands") * self.speed * (self.time + i / 90 + ahead - self.since)
            circle, seen = self.far and not (self.fault == "wide" and i == 9), yaw
            if self.fault in ("back", "still"):
                seen = yaw + .8 if self.fault == "back" and i == 9 else self.looks[0] if self.fault == "still" else yaw
            self.shot(f"rest_f{100 + i}", (seen, self.looks[1]), circle, 516, radius=.37 if self.fault == "grows" and i > 12 else .36)
            path = self.folder / f"rest_f{100 + i}.json"
            path.write_text(json.dumps(json.loads(path.read_text()) | {"head": {"ypr": [yaw, self.looks[1], 0]}}))
        self.drawn, self.made = self.drawn + count, self.made + (0 if self.fault == "game" else count * 2 // 3)

    def stick(self, x, y, side="l"):
        was = self.open
        super().stick(x, y, side)
        if self.open and not was:
            self.tab = 0
        if side == "r" and x > .6 and not was:
            self.open, self.tab = self.fault != "closed", 0 if self.fault == "wrong" else len(self.tabs) - 1
            self.yaw -= .8 if self.fault == "turns" else 0

    def hands(self, left=None, right=None):
        super().hands(left, right)
        self.hands_up = left is not None and left[1] > 1.3 and right is None

    def photo(self):
        if self.fault == "none":
            return
        folder = self.folder / "profile" / "Pictures" / "Death Stranding 2 VR"
        folder.mkdir(parents=True, exist_ok=True)
        half = math.tan(math.radians(44))
        x, y = np.meshgrid((np.arange(800) + .5) / 400 - 1, 1 - (np.arange(600) + .5) / 300)
        light = LAND.read(x * half, y * half * (.68 if self.fault == "squeezed" else .75))
        if self.fault == "border":
            light[:, 780:] = 0
        light = (light * (self.fault != "black")).astype(np.uint8)
        Image.fromarray(light).save(folder / f"{len(list(folder.iterdir()))}.png")
        self.card = self.time + 8 if self.fault != "unseen" else 0

    def press(self, button, ms=250):
        if button == "a" and self.open:
            self.open = self.fault != "shuts"
            self.tab = (self.tab + (self.fault != "stuck")) % len(self.tabs)
            self.named_at = self.time + (1 if self.fault == "slow" else 0)
        elif button == "x" and self.fault != "sticks":
            self.far = self.chosen = False
        else:
            super().press(button, ms)

    def sim(self, *lines):
        for words in (line.split() for line in lines):
            if words[:2] == ["head", "pose"]:
                self.looks, self.speed = (float(words[5]), float(words[6])), 0
            elif words[:2] == ["head", "orbit"]:
                self.speed, self.since = float(words[2]), self.time
        if "grip r 1" in lines and self.open and self.tabs[self.tab] == "actions":
            models, self.models = self.models, self.slots
            index, self.open, self.models = self.under(), False, models
            self.act(self.slots[index])
            return

    def act(self, slot):
        if slot == LOOK_FAR:
            self.far = self.chosen = self.fault != "flat"
        elif slot == PHOTO:
            self.due, self.counts = self.time + 3, self.counts + 90 * (self.fault != "silent")
            if self.fault == "soon":
                self.due = None
                self.photo()
        elif slot == CALL:
            self.pressed_at = self.time

    def ask(self, *words):
        if words == ("vr", "status"):
            return {"scope_frames": self.frames, "photo_count_frames": self.counts, "photo_card_frames": self.cards, "pairs": round(30 * self.time), "frames": self.drawn, "own_made": self.made}
        if words == ("pad", "status"):
            down = self.pressed_at is not None and (self.fault == "held" or self.time - self.pressed_at < .12)
            return {"buttons": (0x1000 if self.fault == "other" else BACK) if down else 0}
        if words == ("gun", "equipment") and self.open and self.time < self.named_at:
            return {"open": True, "pending": False}
        if words == ("gun", "equipment"):
            actions = self.tabs[self.tab] == "actions"
            return {"open": self.open, "tab": self.tabs[self.tab], "page": 0, "models": ([0] * len(self.slots) if actions else self.models) if self.open else [],
                    "slots": self.slots if actions else list(range(len(self.models)))}
        return super().ask(*words)
