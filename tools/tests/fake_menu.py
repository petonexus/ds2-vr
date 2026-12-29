"""A game whose terminal opens as slowly as his, for the trial of the ways to it."""
import sys
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import stage as stages

PAGES = [2, 16, 28]


class MenuPlayer:
    """A game whose terminal opens `slow` seconds after the button, seen flat from the press on, or with both eyes for a moment."""

    def __init__(self, slow=1.41, flash=False, press=True):
        self.time, self.slow, self.flash, self.press, self.asked, self.open = 0.0, slow, flash, press, None, False
        self.straps, self.piece = False, None
        self.stage = mock.create_autospec(stages.Stage, instance=True)
        self.stage.ready = "eyes"
        self.stage.clock = lambda: self.time
        self.stage.pause.side_effect = self.stage.sim_sample.side_effect = lambda *_: self.wait(.011)
        self.stage.sim.side_effect = self.sim
        self.stage.ask.side_effect = self.ask
        self.stage.press.side_effect = lambda *_: setattr(self, "open", False) or setattr(self, "asked", None)
        self.stage.until.side_effect = lambda what, test, seconds: self.assert_true(test(), what)
        self.stage.expect.side_effect = self.assert_true

    def assert_true(self, value, what):
        if not value:
            raise stages.Failed(what)
        return value

    def wait(self, seconds):
        self.time += seconds

    def sim(self, *lines):
        self.time += .011
        right = [line.split() for line in lines if line.startswith("hand r grip pose")]
        touches = right and float(right[0][5]) > 1.2 and float(right[0][4]) < .16
        if self.asked is None and self.press and (touches or any(line.startswith("btn menu press 1300") for line in lines)):
            self.asked = self.time

    def ask(self, *words):
        self.time += .01
        since = self.time - self.asked if self.asked is not None else -1
        self.open = self.open or since > self.slow
        flat = self.open or (since >= .1 and not (self.flash and since > self.slow - .3))
        return {"vr": {"state": "screen" if flat else "eyes", "first_person": since < 0}, "menu": {"pages": PAGES if self.open else []},
                "pad": {"buttons": 0x10 if 0 <= since < .25 else 0}, "panel": {"open": False}}[words[0]]
