"""A stand-in game whose render scale moves, with the settings file that the mod keeps in its private profile."""
import json

from fake_player import Player
from fake_versus import VersusPlayer


class CardPlayer(VersusPlayer):
    def __init__(self, own=True, size=2016, grows=100, stays=False, saves=True, draws=True):
        super().__init__(own=own)
        self.size, self.grows, self.stuck_scale, self.saves, self.draws, self.largest = size, grows, stays, saves, draws, 80
        self.panel.fit["render_scale_percent"] = 80
        self.evidence = self.stage.folder
        self.stage.folder = self.evidence / "20261224-000000/trials/001-cardcheck"
        self.profile = self.evidence / "20261224-000000/profile/AppData/Local/ds2vr"
        self.stage.folder.mkdir(parents=True), self.profile.mkdir(parents=True)

    def answer(self, *words, patience=20):
        scale = self.panel.fit["render_scale_percent"]
        found = super().answer(*words, patience=patience)
        if words[:2] == ("panel", "set"):
            if self.stuck_scale and float(words[3]) < scale:
                self.panel.fit["render_scale_percent"] = scale  # a mod that takes no way back
            self.largest = max(self.largest, scale := round(self.panel.fit["render_scale_percent"]))
            if self.saves:
                (self.profile / "fit.json").write_text(json.dumps({"version": 4, "own_render_scale_percent": scale}), encoding="utf-8")
        if words == ("view", "pair"):  # both eyes side by side, in multiples of eight as the game's
            part = (scale if self.draws else 80) / 100
            found = {"pulse": {"dlss": True, "viewport": [0, 0, 16 * round(self.size * part / 9), 8 * round(self.size * part / 8)]}}
        if words == ("vr", "status"):
            found |= {"ok": True, "panel": self.panel.open, "one_eye": False, "render_scale_percent": scale, "eye_height": self.size, "xr_failures": 0,
                      "game_memory": {"used_mb": 9000 + 700 * (self.time > 40) + self.grows * (self.largest > 80)}}  # the place itself fills it at first, as on 24 December
        return found


class RankPlayer(Player):
    """A game that says what rank its textures got on the card, and holds a pace."""
    def __init__(self, pace=30, ranked=17, refused=0):
        super().__init__()
        self.pace, self.ranks = pace, dict(own_ranked=ranked, own_rank_refused=refused)

    def answer(self, *words, patience=20):
        found = super().answer(*words, patience=patience)
        return found | self.ranks | {"pairs": round(self.pace * self.time)} if words == ("vr", "status") else found
