"""A terminal whose camera the game holds, with the development command `scene` that draws both eyes from it."""
import math
import sys
from pathlib import Path
from unittest import mock

import numpy
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import stage as stages

SCREEN = 9  # pixels between the two pictures of a flat screen that hangs in the room
BEHIND = 6  # and how many fewer of a world that is seen through it
VIEWS = [{"fovDeg": {"l": -54, "r": 40, "u": 44, "d": -55}}, {"fovDeg": {"l": -40, "r": 54, "u": 44, "d": -55}}]  # as his headset's
WIDTH = 960
ASIDE = round((math.tan(math.radians(54)) - math.tan(math.radians(40))) / (math.tan(math.radians(54)) + math.tan(math.radians(40))) * WIDTH)


class ScenePlayer:
    """`flaw`: "old" has no `scene` command, "same" gives both eyes one picture, "never" leaves the flat picture on the screen, "empty" draws
    nothing, "swapped" gives each eye the other's picture, "pushed" the same one, farther away, "stuck" does not leave the terminal, "slow" draws few pairs, "ends" stops while it
    warms up, "stays" goes on with its pairs afterwards, "world" shows them around the player, "moves" leaves the game's camera
    elsewhere, "faults" faults once drawn. All around: "refuses" does not take it, "flat" leaves it on the screen, "follows" turns the
    world with the head, "mirrored" turns the head the wrong way, "guessed" names no head, "off" stands elsewhere, "sways" shows the world
    4 degrees aside while the head turns, "late" has a head that is there before the picture, "plain" makes no pictures in between."""

    def __init__(self, folder, flaw="", offer="terminal_hold", pace=27, shots=False):
        self.shots = shots
        self.time, self.flaw, self.offer, self.pace = 0.0, flaw, offer, pace
        self.open_at = self.pair_at = self.off_at = None
        self.around, self.done, self.lasts = False, 0, 0  # done: pairs of the runs before this one
        self.turn = (0, 0, 0, 0)  # of the head: when it began, from where, to where, and for how long
        self.presses, self.was_drawn, self.piece, self.pairs = [], False, None, 0
        self.stage = mock.create_autospec(stages.Stage, instance=True)
        self.stage.folder = Path(folder)
        self.stage.context = {"scene": "interior", "scene_sha256": "fixture"}
        self.stage.clock = lambda: self.time
        self.stage.pause.side_effect = self.wait
        self.stage.ask.side_effect = self.ask
        self.stage.press.side_effect = self.press
        self.stage.head.side_effect = self.head
        self.stage.sim.side_effect = self.sim
        self.stage.picture.side_effect = self.picture
        self.stage.until.side_effect = self.until
        self.stage.expect.side_effect = self.expect
        self.stage.unknown.side_effect = self.unknown

    def noted(self):
        return {key: value for call in self.stage.note.call_args_list for key, value in call.kwargs.items()}

    def wait(self, seconds):
        self.time += seconds

    def until(self, what, test, seconds):
        end = self.time + seconds
        while not (value := test()):
            if self.time > end:
                raise stages.Failed(what)
            self.time += .05
        return value

    @staticmethod
    def expect(condition, text):
        if not condition:
            raise stages.Failed(text)

    @staticmethod
    def unknown(why):
        raise stages.Unknown(why)

    def press(self, button, ms=250):
        self.presses.append((button, ms))
        self.open_at = self.time if button == "x" else self.open_at if self.flaw == "stuck" else None

    def head(self, yaw=0, **_):
        self.turn = (self.time, yaw, yaw, 0)

    def sim(self, line):
        *_, yaw, _, _, ms = line.removeprefix("head to ").split()
        self.time += .03
        self.turn = (self.time, self.yaw, float(yaw), .1 if self.flaw == "late" else int(ms) / 1000)

    @property
    def turns(self):
        return self.time < self.turn[0] + self.turn[3]

    @property
    def yaw(self):
        began, start, end, lasts = self.turn
        return start + (end - start) * (self.time - began) / lasts if self.turns else end

    def pair(self):
        if self.pair_at is None or self.time > self.pair_at + self.lasts:
            return "off"
        if self.time < self.pair_at + 2:
            return "warming"
        self.was_drawn = True
        return "ended: a test" if self.flaw == "ends" else "drawing"

    def ask(self, *words, **_):
        self.time += .005
        page = self.open_at is not None and self.time > self.open_at + 1.2
        if self.pair_at is not None:
            self.pairs = int(max(0, self.time - self.pair_at - 2) * (9 if self.flaw == "slow" else self.pace))
        elif self.flaw == "stays":
            self.pairs += 1
        if words == ("vr", "status"):
            around = (self.flaw == "world" or self.around and self.flaw != "flat") and self.pair() == "drawing"
            return {"state": "screen" if self.open_at is not None and not around else "eyes", "ride_offer": self.offer,
                    "pairs": 100 + self.done + self.pairs, "heads_named": 40 + (self.pairs if self.around and self.flaw != "guessed" else 0),
                    "heads_guessed": 3, "own_made": 0 if self.flaw == "plain" else 2 * (self.done + self.pairs), "hidden_frames": {} if self.flaw == "old" else {"cut_frames": 7 + 2 * page}}
        if words == ("view", "pair"):
            return {"ok": True, "pulse": {"submitted_pairs": self.pairs}}
        if words == ("menu",):
            return {"ok": True, "known": True, "ready": True, "pages": [4] if page else []}
        if words == ("status",):
            return {"running": True, "faults": int(self.flaw == "faults" and self.was_drawn)}
        if words == ("view", "start"):
            return {"ok": True}
        if words == ("view",):
            half = .4 if page else .9
            return {"ok": True, "calls": int(self.time * 50), "last": {"view_count": 1, "record": {
                "position": [3 if self.flaw == "moves" and self.was_drawn else 2 if page else 0, 0, 1.6],
                "frustum": {"near": .1, "left": -.1 * half, "right": .1 * half}}}}
        if words[0] == "scene" and self.flaw != "old":
            if words[1:2] == ("pair",):
                if self.flaw == "refuses" and words[3:]:
                    return {"ok": False, "why": "a test"}
                self.around = self.pair_at is None and bool(words[3:]) if words[2] != "off" else self.around
                if words[2] != "off":
                    self.done, self.pairs = self.done + self.pairs, 0
                self.pair_at = None if words[2] == "off" else self.time
                self.lasts = 0 if words[2] == "off" else int(words[2]) / 1000
                return {"ok": True}
            told = {"ok": True, "states": [74], "camera": {"marked": False, "focus_m": None}, "pair": self.pair()}
            if self.shots and told["pair"] == "drawing":
                told["shot"] = {"run": 2 if self.around else 1,
                                "latest": {"tick_ms": round(self.time * 1000), "camera": [2, 0, 1.6], "eyes": [2, 0, 1.6]}}
            if self.pair_at is None or not self.around:
                return told
            # The camera faces 90 degrees to the left of +Y, and the screen stood before a head at 200.
            looks, faces = (self.yaw - 200) * (-1 if self.flaw == "mirrored" else 1), 0
            if self.flaw == "follows":
                faces = looks
            return told | {"shown": "around", "stand": {"at": [2 if self.flaw != "off" else 5, 0, 1.6], "faces": (90 + faces + 180) % 360 - 180,
                                                        "looks": (90 + looks + 180) % 360 - 180}}
        return {"ok": False, "why": "no such command"}

    def picture(self, name, *_, **__):
        """A wall of random upright marks with a nearer box, shifted for the right eye as a screen or as two eyes would. For the first
        moment of a pair the screen still has a flat picture, of one plain colour."""
        self.time += .05
        marks = numpy.random.default_rng(5).integers(0, 255, (320, WIDTH), dtype=numpy.uint8)
        if self.flaw == "sways" and self.turns:
            marks = numpy.roll(marks, round(math.copysign(30, self.turn[2] - self.turn[1])), 1)
        drawing = self.pair() == "drawing"
        early = drawing and not self.around and (self.flaw == "never" or self.time < self.pair_at + 2.3)
        deep = drawing and not early and self.flaw != "same"
        behind = 0 if not deep or self.around else -BEHIND if self.flaw == "swapped" else BEHIND
        right = numpy.roll(marks, behind - SCREEN - ASIDE, 1)
        if deep and self.flaw != "pushed":
            box = slice(96, 224), slice(384 - ASIDE, 640 - ASIDE)
            right[box] = numpy.roll(marks, behind - SCREEN - ASIDE - 14, 1)[box]
        if early or drawing and self.flaw == "empty":
            marks, right = (numpy.full_like(marks, 118) for _ in range(2))
        for eye, pixels in (("left", marks), ("right", right)):
            Image.fromarray(pixels).save(self.stage.folder / f"{name}_{eye}.png")
        apart = drawing and not early and not self.around
        layers = [{"type": "quad", "pixelsCoveredL": left, "pixelsCoveredR": right} for left, right in (((1, 0), (0, 1)) if apart else ((1, 1),))]
        return {"layerCount": len(layers), "layers": layers, "views": VIEWS, "head": {"pos": [0, 1.7, 0], "ypr": [self.yaw, 0, 0]}}
