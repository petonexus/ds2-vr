"""A game whose own list of signs opens while D-pad down is held."""
import json
import tempfile
from pathlib import Path
from unittest import mock

import sign_trial
import stage as stages

IMAGE, GAME, LISTS = 0x1000000, 0x2000000, 0x3000000
PLACES = {"lists": [0x10, 0x58, 0], "signs": {"count": 0x9B, "flags": 0x9C, "first": 0xA0, "each": 0x28, "most": 71}}


class SignPlayer:
    """`first`, `flat`: whether the list opens there. It opens after 0.4 s of the direction and closes with it."""

    def __init__(self, first=False, flat=True, count=3):
        self.time, self.opens, self.since, self.vr, self.asked = 0.0, {"first": first, "flat": flat}, None, True, []
        self.memory = {IMAGE + 0x10: GAME, GAME + 0x58: LISTS, LISTS + 0x9B: count}
        for n in range(count): self.memory |= {LISTS + 0xA0 + n * 0x28 + byte: value for byte, value in enumerate((31, 40 + n, 18))}
        self.piece = None  # as test_trial.py asks of every game
        self.stage = mock.create_autospec(stages.Stage, instance=True)
        self.stage.pid = 1
        self.stage.clock = lambda: self.time
        self.stage.pause.side_effect = self.wait
        self.stage.ask.side_effect = self.ask
        self.stage.stick.side_effect = self.stick
        self.stage.expect.side_effect = self.expect
        self.stage.unknown.side_effect = lambda why: self.expect(False, why, stages.Unknown)
        self.stage.broken.side_effect = lambda why: self.expect(False, why, stages.Broken)

    def expect(self, value, text, kind=stages.Failed):
        if not value: raise kind(text)

    def wait(self, seconds): self.time += seconds

    def stick(self, x, y, side="l"): self.since = self.time if side == "r" and y < 0 else None

    def flags(self):
        down = self.since is not None and self.time - self.since > .4
        return 2 | int(down and self.opens["first" if self.vr else "flat"])

    def ask(self, *words):
        self.asked.append(words)
        if words[:2] == ("pad", "down"): self.since = self.time
        if words[0] != "read": return {"ok": True}
        at = int(words[1], 16)
        return {"ok": True, "value": self.flags() if at == LISTS + 0x9C else self.memory[at]}

    def screen(self, vr): return lambda stage: setattr(self, "vr", vr) or setattr(self, "since", None)

    def run_trial(self, script):
        with tempfile.TemporaryDirectory() as folder:
            named = Path(folder) / "places.json"
            named.write_text(json.dumps(PLACES))
            with mock.patch.multiple(sign_trial, image_base=lambda pid: IMAGE, os=mock.Mock(environ={"DS2VR_TRIAL_PLACES": str(named)})), \
                    mock.patch.multiple(sign_trial.gate, flat=self.screen(False), headset=self.screen(True)):
                script(self.stage)
        return self.stage.note.call_args.kwargs["signs"]
