"""A stand-in game with the care action: two hands or the D-pad begin it, and it looks at the pod before it holds it."""
import math

from fake_player import Player


class CarePlayer(Player):
    """`stays` is the phase that the action never leaves by itself: 1 only looks at the pod, 2 holds it and takes no end."""

    def __init__(self, stays=0, loose=False):
        """`loose`: the pod stays where the game has it, whatever the hands do."""
        super().__init__()
        self.loose, self.grips = loose, [(-.08, 1.0, -.2), (.08, 1.0, -.2)]
        self.stays, self.action, self.began, self.closed = stays, 1, 0.0, set()
        self.offered = self.stale = False  # stale: the button was down before the game had offered anything
        self.stage.sim_sample.side_effect = self.sample

    def sample(self, *lines):
        self.time += .02
        self.grips = [tuple(map(float, line.split()[4:7])) for line in lines]
        self.held[0] = (0, abs(float(lines[0].split()[5]) - 1) * 20)  # the height of the left hand moves the stick

    def phase(self):
        return 0 if self.action != 7 else 2 if self.stays != 1 and self.time - self.began > .2 else 1

    def start(self):
        if self.action == 1:
            self.action, self.began = 7, self.time

    def end(self):
        if self.phase() == 2 and not self.stays:
            self.action = 1

    def presses(self, button, ms=250):
        super().presses(button, ms)
        if button == "x":
            self.end()

    def simulate(self, *lines):
        super().simulate(*lines)
        for line in lines:
            if line.startswith("grip "):
                _, side, value = line.split()
                (self.closed.add if value == "1" else self.closed.discard)(side)
        if len(self.closed) == 2:
            self.start()
        elif not self.closed and any(line.startswith("grip ") for line in lines):
            self.end()

    def answer(self, *words, patience=20):
        if words == ("path", "marks", "latest"):
            frame = [0.0] * 29
            frame[6] = frame[15] = 1.0
            return {"frames": [frame]}
        if words == ("pad", "status"):
            return {"ok": True, "ly": int(self.held[0][1] * 32767)}
        if words[0] != "care":
            return super().answer(*words, patience=patience)
        if words[1] == "ask":
            down = self.held[1][1] < 0
            self.stale = down and (self.stale or not self.offered)
            self.offered = True
            if down and not self.stale:
                self.start()
        if words[1] == "leave":
            self.action = 1
        phase = self.phase()
        stage = 0 if phase < 2 else 3 if self.time - self.began > 3 else 1
        left, right = self.grips
        tip = math.atan2(right[1] - left[1], right[0] - left[0]) / 2
        middle = [0, .2, 1] if self.loose else [(left[0] + right[0]) / 2, -(left[2] + right[2]) / 2, (left[1] + right[1]) / 2]
        pod = {"state": "the pod goes with the hands", "part": 1.0, "at": middle, "turned": [0, 0 if self.loose else math.sin(tip), 0, 1 if self.loose else math.cos(tip)]}
        return {"ok": True, "pod": pod, "action": self.action, "active": self.action == 7, "offered": self.offered, "asked": True, "stick": True,
                "locked": False, "ahead": self.held[0][1], "pace": 2.0, "least": 1.0, "most": 5.0, "counts": stage == 3,
                "phase": phase, "wanted": phase, "stage": stage, "takes": 0, "ends": 0}
