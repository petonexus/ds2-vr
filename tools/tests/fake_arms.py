from fake_lean import LeanPlayer


class SpreadPlayer(LeanPlayer):
    """Spread arms can start a hold on a walk or when leaning. At rest a new hold needs a warning."""
    always = reactive_only = never = one = keeps = drops = False

    def __init__(self):
        super().__init__()
        self.opened, self.holding = 0, False

    def answer(self, *words, patience=20):
        reply = super().answer(*words, patience=patience)
        wide = all(self.hands) and self.hands[0][0] < -.45 and self.hands[1][0] > .45
        begins = self.always or (abs(self.speed) > .3 and not self.reactive_only) or abs(self.told) >= .5
        now = not self.never and (wide and (begins or self.holding and not self.drops) or self.keeps and self.holding)
        self.opened, self.holding = self.opened + (now and not self.holding), now
        if words == ("balance",):
            reply.update(left_held=now, right_held=now and not self.one)
        if words == ("vr", "status"):
            reply["balance"]["arms_opened"] = self.opened
        return reply
