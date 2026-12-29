"""A stand-in game with prompts on X, Y and B, and a mod that lists them to an open hand that reaches out."""
import math

from fake_player import Player

TRUCK = {"button": "X", "function": 168, "key": 5, "hold": False, "ready": True, "name": "Get on"}
WATER = {"button": "Y", "function": 331, "key": 280, "hold": False, "ready": True, "name": ""}
REPAIR = {"button": "B", "function": 193, "key": 72, "hold": True, "ready": False, "name": "Repair"}
LOAD = {"button": "Y", "function": 181, "key": 9, "hold": True, "ready": True, "name": "Load"}
BITS = {"X": 0x4000, "Y": 0x8000, "B": 0x2000}


class PromptsPlayer(Player):
    """`at` says which prompts are there for each way that the head looks. Faults: `deaf` shows no list, `sticky` never leaves the
    first row, `eager` presses with the open hand, `wrong` always presses X, `mute` never presses. `walks`: metres that he has to walk ahead
    before the game offers what it does in `at`. `cab`: he sits in the truck at first."""

    def __init__(self, at=None, fault="", walks=0, cab=False):
        super().__init__()
        self.walks, self.driving, self.closed = walks, cab, None
        self.at, self.fault = {0: [TRUCK], 60: [TRUCK, WATER, REPAIR]} if at is None else at, fault
        self.pick, self.top, self.opened, self.answered = False, None, 0, []

    def simulate(self, *lines):
        super().simulate(*lines)
        there = self.there()
        if "grip r 1" in lines and (lit := self.reach(there)) is not None and self.fault != "mute":
            self.closed = "X" if self.fault == "wrong" else there[lit]["button"]
            self.answered.append(self.closed)
        elif "grip r 0" in lines:
            self.closed = None

    def wait(self, seconds):
        super().wait(seconds)
        self.reach(self.there())  # the list goes with the hand, whoever asks for it

    def there(self):
        far = math.hypot(*self.where[:2]) < self.walks
        return [] if self.driving or far else self.at.get(self.turned[0], [])

    def answer(self, *words, patience=20):
        there = self.there()
        if words[:2] == ("set", "prompts.pick"):
            self.pick = words[2] == "1"
            return {"ok": True}
        if words == ("arms", "inputs"):
            return {"ok": True, "action": 1, "offers": [{key: row[key] for key in ("function", "key")} for row in there]}
        if words == ("pad", "status"):
            said = super().answer(*words, patience=patience)
            return {**said, "buttons": said["buttons"] | BITS.get(self.closed, 0)}
        if words != ("vr", "status"):
            return super().answer(*words, patience=patience)
        lit = self.reach(there)
        return {**super().answer(*words, patience=patience), "input_offers": {"rows": [[168, 116, 1, 1, 900, 900, 0, 0], [195, 112, 1, 1, 9, 9, 0, 0]]},
                "prompts": {"on": self.pick, "offered": there, "shown": lit is not None, "lit": lit or 0, "opened": self.opened,
                            "pressed": int(self.fault == "eager" and self.opened > 0)}}

    def reach(self, there):
        """The lit row, or None without a list. The mod measures a hand from the eyes and along the way that the head looks, and takes the
        left one first."""
        yaw = math.radians(self.turned[0])
        out = [hand for hand in self.hands if hand and -hand[0] * math.sin(yaw) - hand[2] * math.cos(yaw) >= .35 and -.65 <= hand[1] - 1.7 <= .15]
        if not (self.pick and len(there) > 1 and out and self.fault != "deaf"):
            self.top = None
            return None
        y = out[0][1]
        self.opened += self.top is None
        self.top = y if self.top is None else self.top
        return 0 if self.fault == "sticky" else min(round((self.top - y) / .12), len(there) - 1)
