"""A game that writes words over the cargo after a scan and notices in the corner, and one whose player dies again and again."""
import math
from pathlib import Path
from unittest import mock

import dark_trial
import faint_trial
import news_trial
from fake_return import EACH, IMAGE, LIFE, LOG, MACHINES, STATES, ReturnPlayer

EAR, SHOWS, WORDS = (.14, 1.66, .07), 4, 8  # the right hand at its ear, seconds that a notice takes, and that the words stay


class Places:
    """The file with the places of the game, for every module that asks for it."""

    def __init__(self, player):
        system = mock.Mock(environ={"DS2VR_TRIAL_PLACES": str(Path(player.folder) / "places.json")})
        pad = mock.Mock(flat=lambda stage: setattr(player, "off", True), headset=lambda stage: setattr(player, "off", False),
                        tap=lambda stage, button, ms: player.press(button, ms))
        self.all = [player.patch, mock.patch.multiple(dark_trial, image_base=lambda pid: IMAGE, os=system, gate_trial=pad),
                    mock.patch.object(faint_trial, "gate_trial", pad), mock.patch.object(news_trial, "os", system)]
        if isinstance(player, NewsPlayer): self.all += [mock.patch.object(news_trial.cargo_hands, "drop", player.drop),
                                                        mock.patch.object(news_trial, "written", player.written)]

    def start(self): return [one.start() for one in self.all]

    def stop(self): return [one.stop() for one in reversed(self.all)]

    def __enter__(self): self.start()

    def __exit__(self, *_): self.stop()


class NewsPlayer(ReturnPlayer):
    """`fault` for the words: "never" they do not come, "always" they come with the switch off too, "blind" nothing draws them, "ear" they are
    taken for the ear's, "stay" they do not go, "nameless" none stands over a piece, "restless" the scene moves there, "bare" no piece comes
    off the back, "stuck-foot" he does not step back, "short" the game lists no piece from 1.5 m on. For the notices: "hidden" none is drawn, "stuck" one never runs out, "loud" the setting does
    nothing, "ghost" the corner goes on drawing, "chatty" the ordinary ones show to who wants the important ones, "wasted" one runs out unseen while a gun is aimed, "lost" it never comes afterwards."""

    def __init__(self, fault=None, kept=4):
        super().__init__(kept=kept)
        self.patch = Places(self)
        self.fault, self.scans, self.arm, self.since, self.idea, self.notes = fault, 1, False, -99.0, True, 2
        self.frames = {"word_frames": 0, "ear_frames": 0, "notice_frames": 0}
        self.up, self.begun = False, None  # whether a notice is up in the game, and since when
        self.aims, self.aimed = False, False  # now, and ever
        self.stage.sim.side_effect = lambda *lines: [self.aim(line) for line in lines]
        self.stage.hands.side_effect = self.reach
        self.ahead, self.push, self.pictures = None, 0, {}  # metres to a free piece, the left stick, and whether words were in each picture
        self.stage.folder = Path(self.folder)
        self.stage.stick.side_effect = lambda x, y, side="l": setattr(self, "push", y)
        self.stage.picture.side_effect = lambda name, **_: self.pictures.update({name: self.marks()})

    def aim(self, line):
        if line.startswith("grip r") or line == "input clear": self.aims = line == "grip r 1"
        self.aimed |= self.aims

    def drop(self, stage): self.ahead = None if self.fault == "bare" else .6

    def written(self, folder, first, second, record, at=0.0):
        noise = 500 if self.fault == "restless" else 9
        return noise + 900 * (self.pictures[first] != self.pictures[second] and self.fault != "nameless")

    def reach(self, left=None, right=None):
        there = bool(right) and math.dist(right[:3], EAR) < .1
        if there and not self.arm: self.scans, self.since = self.scans + 1, self.time
        self.arm = there

    def marks(self):
        on = self.idea or self.fault == "always"
        return on and self.fault != "never" and (0 <= self.time - self.since < WORDS or self.fault == "stay" and self.since > 0)

    def wait(self, seconds):
        self.time += seconds
        if self.ahead and self.fault != "stuck-foot": self.ahead -= self.push * seconds * 2
        if self.marks() and self.fault != "blind": self.frames["ear_frames" if self.fault == "ear" else "word_frames"] += 1
        waiting = [at for at in self.flags() if not self.memory[at] & 4]
        waits = self.aims and self.fault != "wasted" or self.aimed and self.fault == "lost"
        self.up = bool(waiting) and not waits and bool(self.notes or self.fault == "loud")
        seen = self.up and not self.aims and (self.notes != 1 or self.fault == "chatty" or 1 <= self.memory[waiting[0] - 0xC] & 0xFF <= 3)
        if self.up:
            if self.begun is None: self.begun, self.memory[waiting[0]] = self.time, self.memory[waiting[0]] | 2
            elif self.time > self.begun + SHOWS and self.fault != "stuck": self.begun, self.memory[waiting[0]] = None, self.memory[waiting[0]] | 4
        if seen and self.fault != "hidden" or self.fault == "ghost": self.frames["notice_frames"] += 1

    def ask(self, *words):
        if words[:2] == ("vr", "status"):
            self.wait(.01)
            return {"state": "eyes", "native_marks": self.marks(), "native_notices": self.up, **self.frames}
        if words == ("arms",):
            at = self.ahead and not (self.fault == "short" and self.ahead > 1.5) and {"x": .2, "y": self.ahead, "z": .1} or None
            return {"cargo": {"ready": True, "right": {"nearest_at": at}}, "held": {"cargo_right": None}}
        if words[0] == "scanner": return {"ok": True, "scans": self.scans, "running": False}
        if words[:2] == ("set", "idea.cargowords"): self.idea = words[2] == "1"
        elif words[:3] == ("panel", "set", "game_notices"): self.notes = int(words[3])
        else: return super().ask(*words)
        return {"ok": True}


class MortalPlayer(ReturnPlayer):
    """He dies as often as his blood is gone. `fault`: "third" he does not come back from the third death, "slow" its dark is long, "shut" no menu
    opens after it, "far" he never comes close to his body, "always" his body is held when he is in it, too, "unmarked" nothing that the game writes
    over it is drawn, "unlit" no light is in the dark."""

    def __init__(self, fault=None):
        super().__init__(says=(7, 8))
        self.patch = Places(self)
        self.fault, self.deaths, self.near, self.kept, self.at = fault, 0, 0.0, 0, (0, 0)
        self.stage.folder = Path(self.folder)
        self.stage.stick.side_effect = lambda x, y, side="l": setattr(self, "at", (x, y))

    def wait(self, seconds):
        before = self.died
        if self.fault == "slow" and self.deaths == 3 and self.chosen and self.time > self.chosen + 7 and not self.says and self.near >= 0:
            self.says, self.near = [8 + 2 * n for n in range(6)], -1
        if self.fault == "third" and self.deaths == 3 and self.chosen: self.chosen = max(self.chosen, self.time - 3)
        super().wait(seconds)
        if before is None and self.died is not None: self.deaths += 1
        if self.left is not None and self.time > self.left + 2:
            self.died = self.chosen = self.left = None
            self.says = [7, 8]
            self.menus = self.fault != "shut" or self.deaths < 3
        if self.deaths and self.states() == 1 << 10 and self.at[1] > 0: self.near += seconds
        if self.fault in ("unmarked", "unlit"): self.drawn["way_frames" if self.fault == "unmarked" else "dark_frames"] = 0
        if self.fault != "far" and self.near > 3 and self.states() == 1 << 10 or self.fault == "always": self.kept += 1

    def ask(self, *words):
        if words[0] == "people":
            self.wait(.01)
            return {"ok": True, "body_kept": self.kept, "outside_others": 0}
        if words[0] == "set": return {"ok": True}
        return super().ask(*words)


FAINT = 0xE000000  # the game's machine of a faint


class FaintPlayer(ReturnPlayer):
    """He faints when his breath is taken: two seconds down, then the dark, whose loading ends after LOADED and which then waits for two notices of
    the game. `fault`: "stands" nothing makes him faint, "dies" he dies of it, "stuck" the light never comes back, "unlit" no light is in the dark."""
    DOWN, LOADED = 2, 8

    def __init__(self, fault=None):
        super().__init__()
        self.patch, self.fault, self.fainted = Places(self), fault, None
        self.memory |= {MACHINES + 0x28: FAINT, FAINT: IMAGE + 0x32A4, FAINT + 0x50: 0xFFFF}

    def past(self): return -1 if self.fainted is None else self.time - self.fainted

    def dark(self): return self.DOWN <= self.past() < (self.LOADED + 2 * EACH if self.fault != "stuck" else 1e9)

    def states(self): return 0 if self.past() < 0 else 1 << 41 if self.fault == "dies" else 1 << 42 if self.past() < self.DOWN else self.dark() << 15

    def eyes(self): return not self.off and not self.states() and not 0 <= self.past() < self.LOADED + 2 * EACH + 4

    def wait(self, seconds):
        smothered = self.memory.get(LIFE + 0x198, 0) & 4 and self.memory.get(LIFE + 0x16C) == 0
        if smothered and self.fainted is None and self.fault != "stands": self.fainted = self.time
        super().wait(seconds)
        if self.dark() and not self.off and self.fault != "unlit": self.drawn["dark_frames"] += 1
        if self.past() >= self.LOADED and self.memory[LOG + 0x900] == 14:
            for number in 14, 15: self.memory |= {LOG + 0x30 + number * 0x28 + at: value for at, value in ((8, 40 + number), (0xC, number), (0x10, 3), (0x1C, 1), (0x20, 2))}
            self.memory[LOG + 0x900] = 16
        for n in range(self.memory[LOG + 0x900] - 14):
            since = self.past() - self.LOADED - n * EACH
            self.memory[LOG + 0x30 + (14 + n) * 0x28 + 0x1C] = 1 if since < 0 else 3 if since < EACH else 7
        self.memory |= {STATES + 0x20: self.states(), FAINT + 0x50: 0 if self.past() < self.DOWN and self.past() >= 0 else 2 if self.dark() else 0xFFFF}
