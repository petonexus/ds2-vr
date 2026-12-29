"""A truck before a water and a walk behind it, for tools/figures_trial.py."""
import math
import sys
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import figures_way
import stage as stages

START, SOUTH = (2444.4, 898.4), 170.0  # where the scene begins, and the heading of the headset's room in degrees


class FiguresPlayer:
    """`sinks`: the truck stays in the water. `wall`: metres before the place where he walks against something for as long as he goes straight
    at it. `away`: the pictures that only the flat screen shows."""

    def __init__(self, sinks=False, wall=0, away=()):
        self.time, self.at, self.faces, self.head, self.push, self.gas, self.rides = 0.0, START, 150.0, 0, (0, 0), 0, True
        self.sinks, self.wall, self.away, self.pictures = sinks, wall, away, []
        self.piece, self.nod, self.stage = None, 0, mock.create_autospec(stages.Stage, instance=True)
        self.stage.ready, self.stage.clock = "eyes", lambda: self.time
        self.stage.pause.side_effect = self.wait
        self.stage.ask.side_effect = self.ask
        self.stage.sim.side_effect = lambda line: setattr(self, "gas", float(line.split()[-1]))
        self.stage.stick.side_effect = lambda x, y: setattr(self, "push", (x, y))
        self.stage.neutral.side_effect = lambda: self.__dict__.update(gas=0, push=(0, 0))
        self.stage.press.side_effect = lambda button, ms: setattr(self, "rides", self.rides and button != "x")
        self.stage.until.side_effect = lambda what, ready, seconds: ready() or self.end(stages.Broken)(what)
        self.stage.head.side_effect = lambda yaw, pitch=0: self.__dict__.update(head=yaw, nod=pitch)
        self.stage.picture.side_effect = lambda name, full=False: self.pictures.append((name, round(self.head), self.nod))
        self.stage.unknown.side_effect = self.end(stages.Unknown)
        self.stage.expect.side_effect = lambda value, text: value or self.end(stages.Failed)(text)

    @staticmethod
    def end(kind):
        def end(why): raise kind(why)
        return end

    def wait(self, seconds):
        self.time += seconds
        speed, way = (10 * self.gas, self.faces) if self.rides else (4.7 * self.push[1], SOUTH + self.head)
        if self.rides: self.faces -= 40 * self.push[0] * seconds
        gone = [here + speed * seconds * turn(math.radians(way)) for here, turn in zip(self.at, (math.cos, math.sin))]
        if self.rides and self.sinks and math.dist(gone, figures_way.BANK) < 20: return
        left = (figures_way.toward([0] * 20 + list(self.at), figures_way.THERE) - way + 180) % 360 - 180
        if not self.rides and abs(math.dist(self.at, figures_way.THERE) - self.wall) < 1 and abs(left) < 45: return
        self.at = tuple(gone)

    def ask(self, *words):
        if words[0] == "vr": return {"state": "screen" if self.pictures and self.pictures[-1][0] in self.away else "eyes"}
        if words[0] == "arms": return {"held": {"action": 14 if self.rides else 1}}
        if words == ("path",): return {"count": 9}
        height = 110 if math.dist(self.at, START) < 40 else 108 if math.dist(self.at, figures_way.BANK) < 8 or not self.rides else 105.8
        ways = [turn(math.radians(way)) for way in (SOUTH, self.faces) for turn in (math.cos, math.sin)]
        return {"frames": [[0] * 14 + [*ways[:2], 0, 0, 0, 1, *self.at, height, *ways[2:], 0] + [0] * 4]}
