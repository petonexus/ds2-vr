from fake_player import Player


class MeleePlayer(Player):
    def __init__(self):
        super().__init__()
        self.melee = {"count": 0, "tick": 0, "move": ""}

    def wait(self, seconds):
        super().wait(seconds)
        if self.in_hand and self.swing_steps >= 5 and self.pressed.get(("grip", "r"), 0) >= .6:
            self.tap_b(90)
            self.swing_steps = 0

    def tap_b(self, milliseconds):
        before = self.struck
        super().tap_b(milliseconds)
        if self.struck != before:
            self.melee = {"count": self.melee["count"] + 1, "tick": round(1000 * self.time),
                          "move": "cargo" if self.in_hand else "combo"}

    def arms(self):
        report = super().arms()
        report["melee"] = self.melee
        if self.time - self.struck < self.strike_for:
            report["held"]["action"] = 18
        return report
