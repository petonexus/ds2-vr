"""A game with a prompt that always stands there, whose picture of a button can be one of ours."""
import os
import tempfile

from fake_player import Player


class PromptPlayer(Player):
    """A game with a prompt that always stands there. `fault` is what goes wrong with our pictures."""

    def __init__(self, fault=None):
        super().__init__()
        self.fault, self.own, self.made = fault, 1, 0  # ours are on at every opening
        self.saved = 0

    def answer(self, *words):
        if words[:2] == ("set", "prompts.own"):
            self.own = int(words[2])
            if self.own and self.fault != "none":
                self.made = 2 if self.fault == "twice" else 3
            return {"ok": True}
        reply = super().answer(*words)
        if words == ("vr", "status"):
            pictures = {"known": self.fault != "unknown", "made": self.made, "failed": self.fault == "none",
                        "slowest_us": 20000 if self.fault == "slow" else 700,
                        "tapped": [[], [], [5, 15], [5, 15, 16]][self.made], "held": []}
            return {**reply, "prompt": "text", "prompt_icons": {"own": self.own, "pictures": pictures}}
        return reply

    def save(self, name):
        from PIL import Image
        picture = Image.new("RGBA", (1000, 64), (0, 0, 0, 0))
        picture.paste((255, 255, 255, 255), (0, 0, 1000, 20))
        self.saved += 1  # the game's own notices come and go beside the prompt meanwhile
        picture.paste((255, 255, 0, 255), (100 * self.saved, 30, 100 * self.saved + 80, 62))
        shown = self.own and self.fault not in ("none", "unseen") or self.fault == "stays" and self.made
        if shown:
            left = 10, 5, 20, 10
            hands = [(0, 0, 10, 10)] * 3 if self.fault == "alike" else [(0, 0, 10, 10), left, left if self.fault in ("twice", "mixed") else (5, 0, 15, 5)]
            for top, hand in zip((22, 36, 50), hands):
                picture.paste((255, 255, 255, 255), (900, top, 920, top + 10))
                picture.paste((220, 164, 52, 230), (900 + hand[0], top + hand[1], 900 + hand[2], top + hand[3]))
        handle, path = tempfile.mkstemp(suffix=f"-{name}.png")
        os.close(handle)
        picture.save(path)
        return {"ok": True, "path": path}
