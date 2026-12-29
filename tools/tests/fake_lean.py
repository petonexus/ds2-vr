from fake_player import Player


class LeanPlayer(Player):
    """Is told how far he leans, and shakes the hand of that side."""
    other = both = even = stays = False  # the other hand shakes, both do, as much for any lean, or after it is over

    def __init__(self):
        super().__init__()
        self.calm, self.told, self.pulls, self.last = True, 0, 0, 0

    def simulator(self):
        state, lean = super().simulator(), self.told or (self.last if self.stays else 0)
        for side, name in enumerate(("hapticL", "hapticR")):
            own = side == int((lean > 0) != self.other)
            state[name]["peak"] = (.5 if self.even else abs(lean) * .8) if lean and (self.both or own) else 0
        return state

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "balance.lean"):
            self.told = float(words[2])
            self.last = self.told or self.last
            self.pulls += bool(self.told)
            return {"ok": True}
        reply = super().answer(*words, patience=patience)
        if words == ("panel",):
            reply.setdefault("fit", {}).setdefault("lean_light", 0)
        if words == ("vr", "status"):
            reply["balance"] = {"side": "none" if not self.told else "right" if self.told > 0 else "left", "pulls": self.pulls}
        return reply
