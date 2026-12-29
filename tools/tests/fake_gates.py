"""A game with pages on its own pad, marks in its world, a far view and a cord to carry, for the trials that only ask a question."""
import math
import shutil
import sys
import tempfile
import weakref
from pathlib import Path
from unittest import mock

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gate_trial
import scenes
import stage as stages
import wheel

VIEW = {"l": -54, "r": 44, "u": 55, "d": -55}, {"l": -44, "r": 54, "u": 55, "d": -55}
MARKS = [{"kind": 4, "category": 1, "place": [0, 10, 1.7], "radius": 0}, {"kind": 3, "category": 2, "place": [0, -10, 1.7], "radius": 5}]


class GatePlayer:
    """`fault` names what this game does otherwise: "deaf" pages that ignore View, "hold" pages that want it held, "restless" ones that
    never look the same twice, "elsewhere" a wheel that was left on another entry, "nowhere" one that opens no page, "alone" System
    without the map, "photo" the photo mode on LB with Menu, "idle" no step in the menu, "bare" no mark for it, "anew" a list that is being
    written at every second look, "use" a prompt on X, "near" no far view, "stuck" one that stays, "slack" a cord that is never taut,
    "odd" a byte that is no yes or no, "cordless" no cord."""

    def __init__(self, fault=None):
        self.fault, self.time, self.polls, self.calls, self.looks = fault, 0.0, 0, 0, 0
        self.shown, self.pages, self.photo_on = "eyes", (), False
        self.at, self.wheel_open, self.filtered = 2 if fault == "elsewhere" else len(wheel.ENTRIES) - 1, False, False
        self.at_ear, self.far, self.x, self.x_far = False, False, 0, 0
        self.items = [{"id": 12, "kind": "rifle"}] + ([] if fault == "cordless" else [{"id": 123, "kind": "cord"}])
        self.last, self.drawn, self.grip = 0, False, False
        self.straps, self.piece = False, None
        self.stage = stage = mock.create_autospec(stages.Stage, instance=True)
        stage.context, stage.folder, stage.clock = {}, Path(tempfile.mkdtemp(prefix="ds2vr_gates_")), lambda: self.time
        weakref.finalize(self, shutil.rmtree, stage.folder, True)
        stage.pause.side_effect = self.pause
        stage.ask.side_effect = self.ask
        stage.sim.side_effect = self.sim
        stage.hands.side_effect = self.hands
        stage.picture.side_effect = self.picture
        stage.eyes.side_effect = lambda: self.ask("vr", "on")
        stage.until.side_effect = lambda what, test, seconds: self.hold_to(gate_trial.comes(stage, test, seconds), what)
        stage.expect.side_effect = self.hold_to
        stage.unknown.side_effect, stage.broken.side_effect = self.ends(stages.Unknown), self.ends(stages.Broken)
        self.patch = mock.patch.object(gate_trial, "close", self.closes)

    @staticmethod
    def hold_to(value, what):
        if not value:
            raise stages.Failed(what)
        return value

    @staticmethod
    def ends(kind):
        def end(why):
            raise kind(why)
        return end

    def noted(self, name):
        """The last thing the trial wrote down under that name."""
        return [call.kwargs[name] for call in self.stage.note.call_args_list if name in call.kwargs][-1]

    def pause(self, seconds):
        self.time += seconds

    def closes(self, stage):
        self.hold_to(self.shown == "off" and not self.photo_on, "B reaches the pages only with VR off")
        self.pages, self.wheel_open = (), False

    @property
    def marked(self):
        return self.at_ear and self.grip and self.shown == "eyes"

    def hands(self, left=stages.REST["l"], right=stages.REST["r"]):
        self.at_ear = left == gate_trial.EAR

    def picture(self, name, count=1, full=False):
        self.hold_to(self.shown != "off", "the simulator has no picture without VR")
        self.looks += 1
        light = 40 + 20 * len(self.pages) + 60 * (self.fault == "restless" and self.looks % 2)
        image = Image.new("L", (64, 64), light)
        if self.filtered:
            image.paste(200, (0, 0, 16, 16))
        for side in ("left", "right"):
            image.save(self.stage.folder / f"{name}_{side}.png")
        return {"width": 64, "height": 64, "views": [{"fovDeg": view} for view in VIEW]}

    def sim(self, *lines):
        for line in lines:
            if line == "input clear":
                self.grip = False
            elif line.startswith("grip l "):
                self.grip = line.endswith("1")
            elif line == "btn x down":
                self.x += 1
            elif line == "btn x up":
                self.x = -self.x
            elif line.startswith("btn y press"):
                self.last = (self.last + self.grip) % len(self.items)
                self.drawn = self.grip or not self.drawn

    def held(self):
        if not self.drawn:
            return None
        item = self.items[self.last]
        return {**item, "state": 4 if item["kind"] == "cord" and self.grip and self.fault != "slack" else 2}

    def ask(self, *words, patience=20):
        head, *rest = words
        if head == "pad":
            return self.pad(*rest)
        if words == ("gun",):
            return {"ok": True, "gun": self.held()}
        if words == ("gun", "guard"):
            allowed = 205 if self.fault == "odd" else int(self.held()["kind"] == "cord")
            return {"ok": True, "allowed": allowed, "takes_damage": 0, "rates": [0, 0, 0, 0]}
        if words == ("menu",):
            return {"ok": True, "known": True, "ready": True, "pages": list(self.pages), "photo_mode": self.photo_on}
        if head == "markers":
            self.looks += 1
            if self.fault == "anew" and self.looks % 2:
                return {"ok": False, "why": "the list changed while it was read"}
            rows = [dict(mark) for mark in MARKS] if self.fault not in ("idle", "bare") else []
            return {"ok": True, "mission": self.fault != "idle", "used": 9, "mine": len(rows), "marks": rows}
        if head == "path":
            return {"ok": True, "count": 1, "frames": [[1, 0.0] + [0, 0, 1.7, 0, 1, 0, 0, 0, 1] * 3]}
        if head == "view":
            self.calls += 1
            half = .1 * math.tan(math.radians(10 if self.far else 40))
            return {"ok": True, "calls": self.calls, "last": {"record": {"frustum": {"near": .1, "left": -half, "right": half}}}}
        if head == "type":
            return {"ok": True, "fields": {"IsAllowGuard": 0x203, "Category": 0x39}}
        if words == ("arms", "inputs"):
            return {"ok": True, "offers": []}
        if words[:2] != ("vr", "status"):
            self.shown = "off" if rest == ["off"] else "screen" if self.pages else "eyes"
        return {"state": self.shown, "native_marks": self.marked, "ride_offer": "none", "prompt": "text" if self.fault == "use" else "nothing"}

    def pad(self, controls, ms=0):
        if controls == "status":
            self.polls += 1
            return {"connected": True, "xr": self.shown != "off", "polls": self.polls, "buttons": 0x4000 if self.x > 0 else 0}
        if self.shown != "off":
            return {"ok": False, "why": "the XR session owns the pad"}
        if controls != "hold":
            self.press(controls, int(ms))
        return {"ok": True}

    def press(self, button, ms):
        if button == "start" and not self.pages:
            self.pages = scenes.SYSTEM_ALONE if self.fault == "alone" else scenes.TERMINAL
        elif button == "lb+start":
            self.photo_on, self.pages = self.fault == "photo", () if self.fault == "photo" else scenes.TERMINAL
        elif button == "left":
            self.wheel_open = self.pages == scenes.TERMINAL
        elif button in ("up", "down") and self.wheel_open:
            self.at = (self.at + (1 if button == "up" else -1)) % len(wheel.ENTRIES)
        elif button == "a" and self.pages == scenes.TERMINAL and not (self.wheel_open and self.fault == "nowhere"):
            self.pages, self.wheel_open = (*self.pages, wheel.ENTRIES[self.at] if self.wheel_open else wheel.CARGO), False
        elif button == "back" and self.pages and self.fault != "deaf" and (self.fault != "hold" or ms >= 600):
            self.filtered = not self.filtered
        elif button == "rs" and self.fault != "near":
            self.far = not self.far or self.fault == "stuck"
        elif button == "x":
            self.x_far += self.far
        elif button == "b":
            self.photo_on, self.pages = False, scenes.TERMINAL if len(self.pages) > 3 else ()
