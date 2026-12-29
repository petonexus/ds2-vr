"""A stand-in game that keeps as many textures as it is given."""
from fake_player import Player


class StorePlayer(Player):
    most = 4500

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "textures.cap"):
            self.most = int(words[2]) or 6000
            return {"ok": True}
        found = super().answer(*words, patience=patience)
        kept = min(5900, self.most)
        return found | {"pairs_per_second": 30, "game_memory": {"used_mb": 7000 + kept}, "texture_store": {"most_mb": self.most, "kept_mb": kept}} if words == ("vr", "status") else found
