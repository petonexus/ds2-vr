"""A player whose suit brings its own hands, for the trial of the gloves-only view."""
from fake_player import Player


class GlovesPlayer(Player):
    parts = ({"part": 3, "reach": "hand", "side": "left", "shown": False, "kept": True},
             {"part": 52, "reach": "arm", "side": "left", "shown": True, "kept": True},
             {"part": 53, "reach": "arm", "side": "right", "shown": True, "kept": True})
    state = "shown"

    def __init__(self):
        super().__init__()
        self.panel.fit = {**self.panel.fit, "gloves_only": 0}

    def answer(self, *words, patience=20):
        reply = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            on = bool(self.panel.fit["gloves_only"])
            reply["vehicle_fade"] = {"gloves": {"on": on, "state": self.state if on else "off", "body_hidden": on and self.state == "shown",
                                                "fingers": list(self.parts)}}
        return reply
