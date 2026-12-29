"""A player who swings a crate: what the game answers to a blow with it."""
import math

from fake_cargo_grips import CargoBodyPlayer


class CrateBlowPlayer(CargoBodyPlayer):
    """A crate from the back into the right hand, and B with it in the hand is a blow, which flings it. Faults: `own` touches
    something in the air, `blind` looks for nobody, `late` only when the game's animation does, `quiet` begins no blow,
    `stuck` does not hear the switch."""

    def __init__(self, fault=""):
        super().__init__()
        self.back, self.fault, self.told, self.swinging, self.swung_at = 5, fault, 0, False, []
        self.left, self.off = [], False  # swings that the mod leaves to the game
        self.melee = {"count": 0, "tick": 0, "move": ""}
        self.stage.sim_sample.side_effect = self.simulate

    def tap_b(self, milliseconds):
        if self.in_hand and self.fault != "quiet":
            self.swung_at.append(self.time)
            self.left += [self.time] * (self.off and self.fault != "stuck")
            self.swinging, self.melee = True, {"count": self.melee["count"] + 1, "tick": round(1000 * self.time) + 1, "move": "cargo"}

    def arms(self):
        if self.swinging and self.time - self.swung_at[-1] > 1:  # the game flings it
            self.swinging = self.in_hand = False
        report = super().arms()
        report["cargo"]["right"]["held_id"] = "5" if self.in_hand else None
        report["melee"], report["held"]["action"] = dict(self.melee), 18 if self.swinging else 1
        return report

    def since(self, seconds):
        return sum(at + seconds <= self.time for at in self.swung_at if at not in self.left)

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "crate.blow"):
            self.off = words[2] == "0"
            return {"ok": True}
        if words == ("fists", "right", "crate"):
            self.told += 1
        if words == ("fists", "status"):
            looks = 9 * self.since({"blind": math.inf, "late": .42}.get(self.fault, .05))
            return {"ok": True, "thrown": len(self.swung_at), "all": {"sweeps": looks, "looks": looks, "by_fist": 0, "by_game": 0}}
        if words[0] == "fists" and any(" " in word for word in words):
            return {"ok": False, "error": "unknown command"}  # a word with a space goes to the game in quotes
        if words[0] == "fists":
            touches = self.since(.15) if self.fault == "own" else 0
            return {"ok": True, "reach": False, "fighting": self.swinging, "blows": len(self.swung_at), "touches": [0, touches]}
        return super().answer(*words, patience=patience)
