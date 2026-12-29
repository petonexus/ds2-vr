"""A game that hangs the drawn shoulders under the head, for the trial that looks down past a low hand."""
from fake_player import Player


class GlancePlayer(Player):
    """Faults: `falls` leaves the trunk of a crouch 20 cm ahead in a look down to the left, `own` shows the game's own body there."""

    def __init__(self, fault=""):
        super().__init__()
        self.fault = fault

    def answer(self, *words, patience=20):
        if words == ("arms", "stance"):
            return {"ok": True, "stance": int(self.crouched), "requested": int(self.crouched)}
        row = super().answer(*words, patience=patience)
        if words != ("arms",):
            return row
        wrong, eyes = self.crouched and self.turned[0] > 10, [0, 0, 1.26 if self.crouched else 1.72]
        row["retarget"]["current"]["anchor"] = {"eyes": eyes}
        for side, out in ("left", -1), ("right", 1):
            row["written"]["joints"][f"{side}_shoulder"] = {"model": [.2 * out, .2 * (wrong and self.fault == "falls") - .1, eyes[2] - .25]}
        if wrong and self.fault == "own":
            row["written"]["joints"] = None
        return row
