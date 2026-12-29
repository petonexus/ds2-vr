"""Somebody far from where the player gets off his board, for tools/foe_way.py."""
import math
import sys
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import foe_way
import stage as stages
from human_ride import apart, heading

START = (-2505.0, -877.0)


class FoePlayer:
    """`foe`: where he stands, or None. Faults: `through` a crate that touches him and strikes nobody, `wide` one that goes past, `kept` a
    hand that never lets go. A hit of his holds the player for three seconds at the start, and nobody reads the load then. `crates`: on the back. `wall`: metres before the camp where he walks against something while he goes straight at it."""
    piece = None  # no free crate lies within a step of him

    def __init__(self, fault="", foe=(-2760.0, -1390.0), scene="open-ground", at=START, crates=4, wall=0):
        self.fault, self.foe, self.at, self.back, self.wall = fault, foe, at, crates, wall
        self.time, self.room, self.head, self.push, self.rides, self.thumb = 0.0, 10.0, 0, (0, 0), scene == "open-ground", 0
        self.held, self.grip, self.hand, self.told, self.last, self.hit = False, 0, [(0, 0)], 0, "", None
        self.stage = mock.create_autospec(stages.Stage, instance=True)
        self.stage.ready, self.stage.context, self.stage.clock = "eyes", {"scene": scene}, self.clock
        self.stage.pause.side_effect = self.wait
        self.stage.ask.side_effect = self.ask
        self.stage.sim.side_effect = self.stage.sim_sample.side_effect = self.simulate
        self.stage.press.side_effect = lambda button, ms: setattr(self, "rides", self.rides and button != "x")
        self.stage.until.side_effect = lambda what, ready, seconds: ready() or self.end(stages.Broken)(what)
        self.stage.unknown.side_effect, self.stage.broken.side_effect = self.end(stages.Unknown), self.end(stages.Broken)
        self.stage.expect.side_effect = lambda value, text: value or self.end(stages.Failed)(text)

    @staticmethod
    def end(kind):
        def end(why): raise kind(why)
        return end

    def clock(self):
        self.time += .0005
        return self.time

    def wait(self, seconds):
        self.time += seconds
        way = self.room + self.head
        camp = foe_way.CAMPS["open-ground"]
        straight = abs(apart(way, heading(camp[0] - self.at[0], camp[1] - self.at[1]))) < 45
        if self.wall and straight and abs(math.dist(self.at, camp) - self.wall) < 1: return
        self.at = tuple(here + 4.7 * self.push[1] * seconds * turn(math.radians(way)) for here, turn in zip(self.at, (math.cos, math.sin)))

    def simulate(self, *lines):
        for line in lines:
            what, *said = line.split()
            if line.startswith("head pose"): self.head = float(said[4])
            elif line.startswith("hand r grip pose"): self.hand = [*self.hand[-12:], (float(said[3]), float(said[5]))]
            elif line.startswith("stick l"): self.push = float(said[1]), float(said[2])
            elif line.startswith("stick r"):
                push = round(float(said[1]))
                if push and not self.thumb: self.room -= 45 * push
                self.thumb = push
            elif line.startswith("grip r"):
                was, self.grip = self.grip, float(said[1])
                if self.held and was >= .4 > self.grip and self.fault != "kept": self.leave()

    def leave(self):
        """The crate goes the way that the hand went."""
        self.held, self.told = False, self.told + 1
        (x, z), (to_x, to_z) = self.hand[0], self.hand[-1]
        off = abs(apart(self.room + heading(z - to_z, x - to_x), heading(*(there - here for there, here in zip(self.foe, self.at)))))
        near = off < 20 and math.dist(self.at, self.foe) < 4 and self.fault != "wide"
        how = "struck somebody" if near and self.fault != "through" else "struck nobody and came down"
        self.last = f"throw: the right hand threw a piece at 6.0 m/s: {how}, after 500 ms and 3.0 m, at its nearest {.1 if near else 1.4} m from an enemy"

    def stunned(self):
        if self.hit is None and self.foe and math.dist(self.at, self.foe) < 15: self.hit = self.time
        return self.hit is not None and self.time - self.hit < 3

    def ask(self, *words):
        if words == ("vr", "status"): return {"state": "eyes", "first_person": True}
        if words == ("arms", "cargo") and self.stunned(): return {"ok": False, "why": "no stable current cargo inventory"}
        if words == ("arms", "cargo"): return {"ok": True, "back": ["1"] * self.back, "right": ["2"] if self.held else []}
        if words == ("arms", "drop"):
            if self.back and not self.held and not self.stunned(): self.held, self.back = True, self.back - 1
            return {"ok": True}
        if words == ("arms",):
            return {"held": {"action": 14 if self.rides else 1, "cargo_right": self.held}, "cargo": {"throws": {"told": self.told, "last": self.last}}}
        if words == ("fists", "status"):
            near = self.foe and math.dist(self.at, self.foe) < 15
            return {"ok": True, "enemies": int(bool(near)), **({"nearest": [*self.foe, 110.0]} if near else {})}
        if words == ("path",): return {"count": 9}
        assert words[0] == "path", words
        way = math.radians(self.room)
        return {"frames": [[0] * 14 + [math.cos(way), math.sin(way), 0, 0, 0, 1, *self.at, 110, math.cos(way), math.sin(way), 0] + [0] * 4]}
