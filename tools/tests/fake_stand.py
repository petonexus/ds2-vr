"""The game's own automatic rest, for the trial that stands still."""
from fake_player import Player


class StandPlayer(Player):
    """Rests the figure after 90 still seconds, unless a worn headset speaks for the player. A rest in VR takes the eyes for 4 s."""

    def __init__(self, *, counts=False, counts_behind_panel=False, never=False):
        super().__init__()
        self.counts, self.counts_behind_panel, self.never, self.since = counts, counts_behind_panel, never, 0.0

    def answer(self, *words, patience=20):
        there = self.shown != "off" and not (self.counts or (self.counts_behind_panel and self.panel.open))
        if there or self.never:
            self.since = self.time
        rested = self.time - self.since - 90
        if words == ("gun", "construction", "climb"):
            return {"ok": True, "action": 8 if rested >= 0 else 1}
        reply = super().answer(*words, patience=patience)
        if words == ("vr", "status") and self.shown == "eyes" and 0 <= rested < 4:
            reply = {**reply, "state": "screen", "screen_reason": "the game owns the camera"}
        return reply
