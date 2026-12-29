"""A game whose player dies when his blood is gone and comes back once its notices have run out, which they do only off first person."""
import json
import struct
import sys
import tempfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import return_trial
import stage as stages

IMAGE, STATES, LIST, FIRST, BODY, PARTS, LIFE, LOG, MISSIONS, MACHINES, WAY, DATA = (0x1000000 * n for n in range(1, 13))
PLACES = {"states": [0x10, 0x20], "players": [0x18, 0x40], "remote": 0x70, "body": 0x48, "life": [0x50, 0x58], "owner": 0xA0, "blood": 0xD8,
          "notices": [0x20, 0x10, 0], "made": 0x900, "first": 0x30, "each": 0x28, "number": 0xC, "urgency": 0x10, "time": 0x18, "flags": 0x1C, "kinds": 0x20, "up": 0x90A,
          "what": 8, "faint": [0x28, 0x38, 0x28, 0], "faint_stage": 0x50, "faint_table": 0x32A4, "breath": 0x16C, "smothered": 0x198, "way": [0x28, 0x38, 0x10, 0], "stage": 0x58, "data": 0x78, "phase": 0xB4, "cause": 0x148}
EACH, LOADS, SCENE = 2.9, 5, 6  # seconds that a notice takes, that the last step takes without any, and that the scene behind the choice takes


class ReturnPlayer:
    """The last step waits only after a death with a cause, and only for notices of a kind that is shown there. `kept`: notices that the game has.
    `gives_up`: the mod takes those from before the death out of the line. `outside`: both eyes are up at the choice.
    `menus`: the menu opens again once he stands. `skips`: a notice from after the fall is dropped too. `panel`: the notices' panel comes up. `holds`: the mod gives the picture back behind it. With it off, first person stays over the last step and stops the notices.
    `says`: seconds after the choice at which the game says something of its own. `rises`: seconds of the scene behind the last step. `still`: seconds without a frame of the game once the choice is made."""

    def __init__(self, holds=True, outside=True, gives_up=True, kept=14, dies=True, still=2.0, menus=True, skips=False, panel=True, says=(), rises=0):
        self.time, self.holds, self.gives_up, self.outside, self.dies, self.died, self.chosen, self.left, self.still = 0.0, holds, gives_up, outside, dies, None, None, None, still
        self.memory = {IMAGE + 0x10: STATES, IMAGE + 0x18: LIST, IMAGE + 0x20: PARTS, IMAGE + 0x28: MISSIONS, LIST + 0x40: FIRST, LIST + 0x38: 2,
                       FIRST: FIRST + 0x100, FIRST + 8: FIRST + 0x200, FIRST + 0x170: 1, FIRST + 0x270: 0, FIRST + 0x248: BODY, BODY + 0x50: PARTS + 0x800,
                       PARTS + 0x858: LIFE, LIFE + 0xA0: BODY, LIFE + 0xD8: struct.unpack("<I", struct.pack("<f", 80.0))[0], PARTS + 0x10: LOG,
                       MISSIONS + 0x38: MACHINES, MACHINES + 0x10: WAY, WAY + 0x78: DATA, WAY + 0x58: 0xFFFF, LOG + 0x900: kept}
        for n in range(kept): self.memory |= {LOG + 0x30 + n * 0x28 + 0xC: n, LOG + 0x30 + n * 0x28 + 0x10: 2, LOG + 0x30 + n * 0x28 + 0x1C: 15, LOG + 0x30 + n * 0x28 + 0x20: 1}
        self.straps, self.piece, self.menus, self.page, self.fell, self.skips, self.panel = False, None, menus, 0, False, skips, panel
        self.says, self.rises, self.off = list(says), rises, False  # and whether VR is off
        self.drawn = {"way_frames": 0, "dark_frames": 0}  # of the headset: what the game writes over the body, and the light in the dark
        self.stage = mock.create_autospec(stages.Stage, instance=True)
        self.stage.ready, self.stage.pid, self.stage.context = "eyes", 1, {}
        self.stage.clock = lambda: self.time
        self.stage.pause.side_effect = self.wait
        self.stage.ask.side_effect = self.ask
        self.stage.press.side_effect = self.press
        self.stage.until.side_effect = self.until
        self.stage.game_menu.side_effect = lambda: self.press("menu", 1300)
        self.stage.expect.side_effect = self.expect
        self.stage.unknown.side_effect = lambda why: self.expect(False, why, stages.Unknown)
        self.stage.broken.side_effect = lambda why: self.expect(False, why, stages.Broken)
        self.folder = tempfile.mkdtemp()
        places = Path(self.folder) / "places.json"
        places.write_text(json.dumps(PLACES))
        self.patch = mock.patch.multiple(return_trial, image_base=lambda pid: IMAGE, os=mock.Mock(environ={"DS2VR_TRIAL_PLACES": str(places)}))

    def expect(self, value, text, kind=stages.Failed):
        if not value: raise kind(text)

    def flags(self): return [LOG + 0x30 + n * 0x28 + 0x1C for n in range(self.memory[LOG + 0x900])]

    def until(self, what, test, seconds):
        end = self.time + seconds
        while not test(): self.expect(self.time < end, what)

    def press(self, button, ms=250):
        if button == "menu" and self.menus and not self.states(): self.page = int(ms > 1000)
        if button == "x" and ms > 1000 and self.states() == 1 << 10 and self.chosen is None: self.chosen = self.time

    def states(self):
        if self.died is None: return 0
        if self.left is not None: return (1 << 6) * (self.time < self.left + self.rises)
        if self.time < self.died + 2: return 1 << 41
        return 1 << 10 | (1 << 6 if self.time < self.died + 7 or self.chosen and self.time <= self.chosen + SCENE else 0)  # a scene before the choice, and one after

    def last(self): return self.chosen is not None and self.left is None and self.time > self.chosen + SCENE

    def eyes(self): return not self.off and (not self.states() and not self.page or (self.outside and self.states() == 1 << 10 if not self.last() else not self.holds))

    def wait(self, seconds):
        self.time += seconds
        if self.died is None and self.dies and not self.memory[LIFE + 0xD8]: self.died = self.time
        if self.states() and not self.fell and self.gives_up:
            for at in self.flags(): self.memory[at] |= 6
        self.fell = bool(self.states())
        last = self.last()
        if self.says and self.chosen and self.time > self.chosen + self.says[0]:
            number = self.memory[LOG + 0x900]
            self.memory |= {LOG + 0x30 + number * 0x28 + at: value for at, value in ((8, 40 + number), (0xC, number), (0x10, 5), (0x1C, 1), (0x20, 2))} | {LOG + 0x900: number + 1}
            self.says.pop(0)
        if self.skips and self.fell:
            for at in self.flags(): self.memory[at] |= 4
        caused = self.memory.get(DATA + 0x148, 0) & 0xFFFF == 0x101
        waiting = [at for at in self.flags() if caused and not self.memory[at] & 4 and self.memory[at + 4] & 2]
        if waiting and not self.eyes():
            if self.memory[waiting[0]] & 2 and int(self.time / EACH) > int((self.time - seconds) / EACH): self.memory[waiting[0]] |= 4
            self.memory[waiting[0]] |= 2
        if last and not waiting and self.time > self.chosen + SCENE + LOADS: self.left, self.memory[LIFE + 0xD8] = self.time, 1
        if self.eyes() and self.states() == 1 << 10: self.drawn["way_frames"] += 1
        if last and not self.off: self.drawn["dark_frames"] += 1
        self.memory |= {STATES + 0x20: self.states(), LOG + 0x90A: int(self.panel and any(self.memory[at] & 6 == 2 for at in waiting)), DATA + 0xB4: 3 if last else 0,
                        WAY + 0x58: 1 if self.last() else 0 if self.states() & 1 << 10 else 0xFFFF}

    def ask(self, *words):
        self.wait(.01)
        if words[0] == "read" and self.chosen and self.time < self.chosen + self.still:
            self.wait(1.5)
            return {"ok": False, "why": "no frame of the game came in time"}
        if words[0] == "read": return {"ok": True, "value": self.memory.get(int(words[1], 16), 0)}
        if words[0] == "write":
            self.memory[int(words[1], 16)] = int(words[2])
            return {"ok": True}
        return {"menu": {"pages": self.page}, "vr": {"state": "off" if self.off else "eyes" if self.eyes() else "screen", **self.drawn}, "vitals": {"blood": {"value": 80}}}[words[0]]
