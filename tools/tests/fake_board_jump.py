"""A player on the board whose knees and arms are a jump, and whose crouch is the turbo."""
import math

from fake_player import Player

A = 0x1000


class BoardJumpPlayer(Player):
    """The flaws of the jump: `deaf` no press, `arms` one with straight knees too, `twice` a second one, `heavy` a press that lifts nothing.
    Of the turbo: `slack` never on, `sticks` still on as he stands up, `parked` on without the trigger, `eager` on as he stands, `mute` says
    nothing. A tree stands three metres straight ahead, and a `stiff` board does not steer by it."""

    def __init__(self, flaw=""):
        super().__init__()
        self.flaw, self.low, self.presses, self.head_was, self.turbo, self.turbos = flaw, None, [], 1.7, False, 0
        self.driving = self.riding_board = True
        self.parked, self.ahead = list(self.where), self.yaw
        self.stage.context["scene"] = "open-ground"
        self.stage.sim_sample.side_effect = lambda *lines: self.stage.sim(*lines)

    def wait(self, seconds):
        if self.pressed.get(("trigger", "r")) and self.flaw != "stiff":
            self.yaw -= 40 * seconds * self.held[0][0]
        super().wait(seconds)
        self.stuck |= math.dist(self.where, self.parked) > 3 and abs(self.yaw - self.ahead) < 10

    def simulate(self, *lines):
        super().simulate(*lines)
        for line in lines:
            what, *rest = line.split()
            if what == "head" and rest[0] == "pose":
                self.head_was = float(rest[2])
                self.low = min(self.low or 9, self.head_was)
        pulled = bool(self.pressed.get(("trigger", "r"))) or self.flaw == "parked"
        turbo = pulled and (self.head_was < 1.5 or self.flaw == "eager" or self.flaw == "sticks" and self.turbo) and self.flaw != "slack"
        self.turbos += turbo and not self.turbo
        self.turbo = turbo
        hand = self.hands[0]
        if not hand:
            return
        if hand[1] - self.head_was < -.7 and self.head_was > 1.69:
            self.low = None  # he stands with his hands down
        bent = self.low is not None and self.head_was - self.low >= .06 or self.flaw == "arms"
        if hand[1] - self.head_was >= -.3 and bent and self.flaw != "deaf":
            self.low = None
            if not self.presses or self.time - self.presses[-1] > .5:
                self.presses += [self.time, self.time + .4] if self.flaw == "twice" else [self.time]

    def answer(self, *words, patience=20):
        said = super().answer(*words, patience=patience)
        if words == ("pad", "status"):
            said["buttons"] |= A * any(0 <= self.time - at < .15 for at in self.presses)
        if words == ("vr", "status") and self.flaw != "mute":
            said.update(board_turbo=self.turbo, board_turbos=self.turbos)
        if words[:2] == ("path", "marks") and self.flaw != "heavy":
            for frame in said["frames"]:
                frame[22] = max((2.4 * t * (1 - t) for at in self.presses if 0 <= (t := self.time - at) <= 1), default=0)
        return said
