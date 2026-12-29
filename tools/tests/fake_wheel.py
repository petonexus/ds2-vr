"""A game whose wheel of items is held by the right hand's ray, as xr/gear_wheel.h does it, for the trial of the pointing hand."""
import math
import sys
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import stage as stages
from fake_player import multiply, rotate, turned
from wheel_trial import PIXEL, WHEEL, on_wheel


class WheelPlayer:
    """`takes` is what a closing hand gets from the item under the ray and the number of items: that item, unless told otherwise. For
    `busy` seconds after a gun went away the wrist is not read, and a stick that is up by then opens nothing until it was centred.
    `lost` is how many closing hands shut the wheel without a word to the game, as a frame that takes too long does. `stands` stops the
    walk while the wheel is open. `deaf` is a hand that takes nothing of what the stick lit, as before 26 December 2026. `slips` is what the wheel
    does in a stumble from the fourth metre to the fifth: "keeps" stays, "shuts" does not."""

    def __init__(self, models=(11, 12, 13, 13, 15), takes=lambda index, count: index, stays=False, busy=0, lost=0, stands=False, slips=None, deaf=False):
        self.models, self.takes, self.stays = list(models), takes, stays
        self.time, self.held, self.open, self.right, self.closed = 0.0, None, False, None, False
        self.straps, self.piece = False, None
        self.lit, self.deaf = None, deaf
        self.busy, self.free_at, self.lost, self.yaw = busy, 0.0, lost, 0.0  # which way the body faces, in radians
        self.stage = mock.create_autospec(stages.Stage, instance=True)
        self.stands, self.slips, self.push, self.gone = stands, slips, 0, 0.0
        self.stage.pause.side_effect = self.pause
        self.stage.sim.side_effect = self.sim
        self.stage.ask.side_effect = self.ask
        self.stage.clock = lambda: self.time
        self.stage.stick.side_effect = self.stick
        self.stage.hands.side_effect = self.hands
        self.stage.press.side_effect = self.press
        self.stage.until.side_effect = lambda what, test, seconds: self.assert_true(test(), what)
        self.stage.expect.side_effect = self.assert_true
        self.stage.unknown.side_effect = self.stage.broken.side_effect = lambda what: self.assert_true(False, what)

    def assert_true(self, value, what):
        if not value:
            raise stages.Failed(what)
        return value

    def stumbles(self):
        return bool(self.slips) and 4 < self.gone < 5

    def pause(self, seconds):
        self.time += seconds
        self.gone += 0 if self.stands and self.open else 3 * self.push * seconds
        self.open = self.open and not (self.slips == "shuts" and self.stumbles())

    def stick(self, x, y, side="l"):
        if side == "l":
            self.push = y
        elif self.open and math.hypot(x, y) > .6:
            self.lit = round(math.atan2(x, y) / math.tau * len(self.models)) % len(self.models)
        self.open = self.open or (side == "r" and y > .6 and self.time >= self.free_at)

    def hands(self, left=None, right=None):
        self.right = right
        self.open = self.open and left is not None

    def press(self, button, ms=250):
        if button == "y":
            self.held, self.free_at = None, self.time + self.busy

    def under(self):
        """The item under the ray, None in the middle of the wheel and beside it."""
        centre = on_wheel(0, 1, 0)
        top, side = ([(a - c) / (WHEEL * PIXEL / 2) for a, c in zip(on_wheel(i, 4, 1), centre)] for i in (0, 1))
        out = [side[1] * top[2] - side[2] * top[1], side[2] * top[0] - side[0] * top[2], side[0] * top[1] - side[1] * top[0]]
        way = rotate(multiply(turned(*self.right[3:]), turned(0, -40)), (0, 0, -1))
        ahead = sum(o * (c - h) for o, c, h in zip(out, centre, self.right[:3])) / sum(o * w for o, w in zip(out, way))
        at = [h + ahead * w - c for h, w, c in zip(self.right[:3], way, centre)]
        x, y = (sum(a * b for a, b in zip(at, axis)) / (WHEEL * PIXEL / 2) for axis in (side, top))
        if ahead <= 0 or not .4 <= math.hypot(x, y) <= 1:
            return None
        return round(math.atan2(x, y) / math.tau * len(self.models)) % len(self.models)

    def sim(self, *lines):
        if "grip r 1" in lines and self.open:
            index = self.under() if self.lit is None else None if self.deaf else self.lit
            self.open, self.lit = self.stays, None
            if index is not None and self.lost:
                self.lost -= 1
            elif index is not None:
                self.held = self.models[self.takes(index, len(self.models))]

    def faces(self):
        return self.yaw

    def ask(self, *words):
        if words == ("gun",):
            return {"gun": {"id": self.held} if self.held else None}
        if words[0] == "path":
            return {"count": 1, "frames": [[0] * 20 + [self.gone, 0, 0, -math.sin(self.faces()), math.cos(self.faces())]]}
        if words == ("arms",):
            return {"held": {"action": 12 if self.stumbles() else 1}}
        if words == ("vr", "status"):
            return {"wrist_monitor": {"blocked": {"actor": 0, "equipment": round(self.time * 90)}}}
        return {"open": self.open, "tab": "weapons", "page": 0, "models": self.models if self.open else []}


class LadderFromWheel(WheelPlayer):
    """A push down opens the tools, with a ladder among them. A left hand that closes on it shows its preview, which stays 1.5 s after that
    hand opened. Faults: `mute` is a wheel that keeps the grips of both hands until the right one opens, as up to 26 December 2026, `once`
    shows it one time only, and `lays` puts the ladder down as the left hand opens."""

    def __init__(self, fault="", models=(103, 107, 110)):
        super().__init__(models)
        self.fault, self.left, self.shown, self.up_until = fault, 0.0, 0, 0.0
        self.stage.until.side_effect = self.wait

    def wait(self, what, test, seconds):
        end = self.time + seconds
        while not (value := test()):
            self.assert_true(self.time < end, what)
            self.time += .05
        return value

    def stick(self, x, y, side="l"):
        super().stick(x, y if self.open else abs(y), side)

    def sim(self, *lines):
        super().sim(*lines)
        for line in lines:
            if line.startswith("grip l "):
                self.closes(float(line.split()[2]))

    def closes(self, left):
        if left > self.left and self.held == 107 and self.fault != "mute" and not (self.fault == "once" and self.shown):
            self.shown, self.up_until = self.shown + 1, math.inf
        elif left < self.left and self.up():
            self.up_until = self.time + 1.5
            self.held = None if self.fault == "lays" else self.held
        self.left = left

    def up(self):
        return self.held == 107 and self.time < self.up_until

    def ask(self, *words):
        if words == ("gun", "placement"):
            return {"placement": {"visible": True, "preview_position": [0, 0, -2]} if self.up() else None}
        return {"ok": True} if words[0] == "set" else super().ask(*words)
