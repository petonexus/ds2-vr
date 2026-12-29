"""The game's map as a picture that the pad moves, and hands on it as src/core/map_hands.h has them."""
import math
import numpy as np
from PIL import Image

import scenes
from fake_gates import VIEW
from fake_player import Player
from stage import REST

LB, RB = 0x0100, 0x0200


def land(size=900):
    """Hills of many sizes, always the same ones."""
    dice = np.random.default_rng(7)
    out = np.zeros((size, size), dtype=np.float32)
    for cells, light in ((18, 60), (45, 50), (130, 40)):
        rough = Image.fromarray(dice.random((cells, cells), dtype=np.float32) * light)
        out += np.asarray(rough.resize((size, size), Image.BICUBIC), dtype=np.float32)
    return Image.fromarray(np.clip(out + 40, 0, 255).astype(np.uint8))


class MapPlayer(Player):
    """The flaws: `against` a map that goes against the stick, `swapped` triggers that zoom the other way, `runs` a map that goes on
    after the hand opened, `deaf` hands that move nothing, `tabs` a grip that is the tab's button at once, `holds` a map that a lost
    hand keeps, `blank` one of a single colour, `still` one that does not move, `drifts` one that moves by itself, `fast` one that is
    far away after a short push, `closed` a menu with no map, `alone` one that only B closes,
    and, for two hands that carry it, `alike` only their zoom, `leaks` a turn that zooms too, and `backwards` one that turns the other way."""
    LAND = land()

    def __init__(self, flaw=""):
        super().__init__()
        self.flaw, self.at, self.size = flaw, [450.0, 450.0], 1.0
        self.both, self.turn, self.middle = True, 0., None
        self.took, self.span, self.last, self.tab_until, self.tab_side = [None, None], None, None, -10.0, 0
        self.stage.sim_sample.side_effect = lambda *lines: self.stage.sim(*lines)

    def presses(self, button, ms=250):
        if self.pages == [19] and button == "b":
            self.open, self.shown, self.pages = False, "eyes", []
        if self.pages == [19]:
            return
        super().presses(button, ms)
        if self.flaw == "alone" and self.pages:
            self.pages = [19]
        if self.flaw == "closed" and self.pages:
            self.pages = [2, 16, 19]

    def closed(self, side):
        return self.pressed.get(("grip", "lr"[side]), 0) > .6

    def simulate(self, *lines):
        was = [self.closed(0), self.closed(1)]
        super().simulate(*lines)
        for side in (0, 1):
            if self.closed(side) and not was[side]:
                self.took[side] = self.hands[side], self.time
            elif was[side] and not self.closed(side) and self.took[side]:
                if self.took[side][0] == self.hands[side] and self.time - self.took[side][1] <= .4:
                    self.tab_until, self.tab_side = self.time + .15, side
                self.took[side] = None
        if not all(self.took):
            self.span = None
        elif self.span is None:
            self.span = self.reach()
            self.middle = (self.hands[0][0] + self.hands[1][0]) / 2

    def reach(self):
        return math.dist(self.hands[0][:3], self.hands[1][:3])

    def keys(self):
        """What the mod gives the pad now: the left stick, both triggers and the two buttons of the tabs."""
        x = y = lt = rt = buttons = 0
        if self.pages != list(scenes.TERMINAL) or self.flaw == "deaf":
            return 0, 0, 0, 0, 0
        if self.span is not None:
            grown = self.reach() - self.span
            rt, lt = 255 * (grown >= .04), 255 * (grown <= -.04)
        elif self.took[1]:
            here = self.hands[1] or (self.last if self.flaw == "holds" else None)
            self.last = here
            if here:
                way = here[0] - self.took[1][0][0], here[1] - self.took[1][0][1]
                x, y = (18431 * ((v < -.04) - (v > .04)) for v in way)
                self.gone = x, y
        elif self.flaw == "runs":
            x, y = getattr(self, "gone", (0, 0))
        if self.time < self.tab_until:
            buttons |= (LB, RB)[self.tab_side]
        if self.flaw == "tabs":
            buttons |= LB * self.closed(0) | RB * self.closed(1)
        return x, y, lt, rt, buttons

    def turns(self):
        """1 while two hands turn it to the right."""
        if self.span is None or not self.both or self.flaw == "alike":
            return 0
        slope = math.degrees(math.atan2(self.hands[1][1] - self.hands[0][1], self.hands[1][0] - self.hands[0][0]))
        return (slope < -12) - (slope > 12)

    def wait(self, seconds):
        super().wait(seconds)
        x, y, lt, rt, _ = self.keys()
        pace = (0 if self.flaw == "still" else 4000 if self.flaw == "fast" else 120) * (-1 if self.flaw == "against" else 1) * seconds
        self.at[0] += pace * ((x > 0) - (x < 0))  # the view goes with the stick, and the land the other way
        self.at[1] -= pace * ((y > 0) - (y < 0))
        if self.flaw == "drifts":
            self.at[0] += 60 * seconds
        self.turn += (-40 if self.flaw == "backwards" else 0 if self.flaw == "still" else 40) * seconds * self.turns()
        self.size *= 2.4 ** (seconds * ((rt > 0) - (lt > 0)) * (-1 if self.flaw == "swapped" else 1))

    def picture(self, name, count=1, full=False):
        if not name.startswith("map"):
            return super().picture(name, count, full)
        x, y, (wide, tall) = *self.at, (180 / self.size, 89 / self.size)
        land = self.LAND.rotate(-self.turn, Image.BILINEAR, center=(x, y)) if self.turn else self.LAND
        eye = land.transform((360, 178), Image.EXTENT, (x - wide, y - tall, x + wide, y + tall), Image.BILINEAR)
        if self.flaw == "blank":
            eye = Image.new("L", (360, 178), 90)
        for box, light in (((188, 103), (150, 42)), 25), (((188, 83), (155, 8)), 120), (((284, 14), (60, 42)), 30), (((0, 0), (90, 14)), 200):
            eye.paste(light, (*box[0], box[0][0] + box[1][0], box[0][1] + box[1][1]))  # what the page has over its map stands still
        page = Image.new("L", (516, 552), 0)
        page.paste(eye, (126, 187))
        for side in ("left", "right"):
            page.save(self.stage.folder / f"{name}_{side}.png")
        return {"width": 516, "height": 552, "layerCount": 1, "views": [{"fovDeg": view} for view in VIEW]}

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "idea.mapboth"):
            self.both = words[2] == "1"
            return {"ok": True}
        said = super().answer(*words, patience=patience)
        if words == ("pad", "status"):
            x, y, lt, rt, buttons = self.keys()
            if self.span is not None and self.both and self.flaw != "alike":
                x = -18431 * ((self.hands[0][0] + self.hands[1][0]) / 2 - self.middle > .04)
            rt = 255 if self.flaw == "leaks" and self.turns() else rt
            said.update(lx=x, ly=y, lt=lt, rt=rt, rx=-20000 * self.turns(), ry=0, buttons=buttons)
        return said

    def place(self, left=REST["l"], right=REST["r"]):
        if self.hands[1]:
            self.last = self.hands[1]
        super().place(left, right)


class TipPlayer(MapPlayer):
    """The tips of the map, as src/core/tips.h has them. The flaws: `never` come, `again` at each map, `stays` on view, `reads` that teach
    him, `idle` hands that do too, `once` and no more, `slow` to learn, `endless` for who knows them, `strict` where they are to come
    always, and `talks` where never."""

    def __init__(self, flaw=""):
        super().__init__(flaw)
        self.panel.fit |= {"tips": 1., "tips_when": 1., "tips_seen": 1.}
        self.times, self.kept, self.closing, self.until, self.away, self.drawn = [1, 0], 1., (None, 0.), -1., -100., 0

    def known(self):
        return sum(times >= 3 for times in self.times)

    def comes(self):
        """How many tips a map that has just opened shows."""
        when = self.panel.fit["tips_when"]
        if self.flaw == "never" or not when and self.flaw != "talks" or self.flaw == "once" and self.drawn and not self.known():
            return 0
        return 2 if when == 2 and self.flaw != "strict" or self.flaw == "endless" and self.drawn else 2 - self.known()

    def wait(self, seconds):
        super().wait(seconds)
        fit, started = self.panel.fit, False
        if fit["tips_seen"] != self.kept:
            self.times, started = [3 * (fit["tips_seen"] > 0)] * 2, not fit["tips_seen"]
        mapped = self.pages == list(scenes.TERMINAL)
        kind = None if not mapped or not any(self.took) or not (any(self.keys()[:4]) or self.flaw == "idle") else 0 if all(self.took) else 1
        self.closing = kind, seconds + self.closing[1] * (kind == self.closing[0])
        if kind is not None and self.closing[1] >= .4 > self.closing[1] - seconds and self.flaw != "slow":
            self.times[kind] += 1
        if self.flaw == "reads" and self.drawn:
            self.times[0] = max(self.times[0], 1)
        fit["tips_seen"] = self.kept = float(sum(times > 0 for times in self.times))
        if not mapped:
            self.until = -1.
            return
        fresh = started or self.time - self.away >= 10 or self.flaw == "again" and self.until < 0
        self.away = self.time
        if fresh:
            self.until = self.time - seconds + 5 * self.comes()
        if self.time - seconds < self.until or self.flaw == "stays" and self.drawn:
            self.drawn += round(90 * seconds) + 1

    def answer(self, *words, patience=20):
        said = super().answer(*words, patience=patience)
        return said | {"site_hint_frames": 7, "ride_hint_frames": self.drawn} if words == ("vr", "status") else said
