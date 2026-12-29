"""A crate that comes down into the hand that tossed it, and a boomerang, for the trials of issues 141 and 143."""
from fake_equipment_catalog import EquipmentCatalogPlayer
from fake_grenade import GrenadePlayer
from fake_human import FlingPlayer, Followed


class CatchPlayer(FlingPlayer):
    """A closing hand has the crate back between .3 and .7 s after it left. Faults: `floats` a game whose move leaves it in the air, `falls` one
    whose crate is gone again a moment later, `wide` a crate that no hand meets, `holds` a toss that never leaves the hand, `mute` a mod
    that says nothing of the air, `loses` one whose back is a piece short afterwards, `doubles` one that has the crate there as well."""

    def __init__(self, fault=""):
        super().__init__()
        self.fault, self.on, self.left, self.closed, self.taken_at = fault, False, None, False, None
        self.air = {"tries": [0, 0], "caught_by": -1, "refusal": None, "seen": []}
        if fault == "holds":
            self.flaw = "weak"

    def cargo(self):
        grip, thrown = self.pressed.get(("grip", "r"), 0), self.did["right"]["thrown"]
        closing, self.closed = grip >= .7 and not self.closed, grip >= (.4 if self.closed else .7)
        self.grabs = self.left is None
        if self.left is not None and closing and self.on and .3 < self.time - self.left < .7 and self.fault != "wide":
            self.air["tries"] = [0, 1]
            if self.fault == "floats":
                self.air["refusal"] = "the game left it in the air"
            else:
                self.air["caught_by"], self.grabs, self.taken_at = 1, True, self.time
                self.piece, self.left = self.wrist(self.hands[1], 1), None
        if self.fault == "falls" and self.taken_at is not None and self.time - self.taken_at > .2:
            self.in_hand, self.grabs, self.taken_at, self.left = False, False, None, -9
        report = super().cargo()
        if self.did["right"]["thrown"] > thrown:
            self.left = self.time
            self.air = {"tries": [0, 0], "caught_by": -1, "refusal": None, "seen": [{"ms": 0, "state": 4, "e8": 0, "ec": 0}]}
        return report if self.fault == "mute" else {**report, "air": dict(self.air)}

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "cargo.catch"):
            self.on = words[2] == "1"
        elif words == ("arms", "drop"):
            self.left = None
        if words == ("arms", "cargo"):
            here, caught = self.answer("arms")["held"]["cargo_right"], self.taken_at is not None
            return {"ok": True, "back": ["2", "3"][caught and self.fault == "loses":] + ["1"] * (caught and self.fault == "doubles"), "left": [], "right": ["1"] * bool(here)}
        return super().answer(*words, patience=patience)


class BoomerangPlayer(Followed, GrenadePlayer):
    """It flies for 2.5 s and is in the hand again. Faults: `empty` offers none, `dud` a throw that makes nothing, `twice` one that makes two,
    `blind` a mod that cannot read the flight, `lost` a weapon that never comes back, `aims` a closed hand that aims while it is away."""
    FLIES, GIVEN_UP = 2.5, 10

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.on, self.left, self.armed, self.thrown = fault, False, None, False, 0
        self.catalog["items"][-1].update(model=138, detail=22, kind="boomerang", hand_grenade=False)
        self.catalog["rows"][-1].update(model=138, detail=22, equip_offered=fault != "empty")

    def age(self):
        return self.time - self.left if self.left is not None else 99

    def away(self):
        return self.age() < (self.GIVEN_UP if self.fault == "lost" else self.FLIES)

    def simulate(self, *lines):
        self.head_line(lines)
        super(GrenadePlayer, self).simulate(*lines)
        pressed = lambda what, side: self.pressed.get((what, side), 0)
        was, self.armed = self.armed, bool(self.catalog["selected"]) and (pressed("grip", "r") > .5 if self.on else
                                                                        pressed("trigger", "l") > .5 and pressed("trigger", "r") > .5)
        if was and not self.armed and not self.away() and self.fault != "dud":
            self.left, self.thrown = self.time, self.thrown + 1

    def flight(self):
        read, lost, over = self.fault != "blind", self.fault == "lost", not self.away()
        return {"readable": read, "flights": self.thrown * read, "returns": (self.thrown - 1 + (over and not lost) if self.thrown else 0) * read,
                "given_up": int(lost and over and self.thrown > 0), "last_ms": 2500 if over and self.thrown else 0,
                "where": "hand" if not read or self.age() > self.FLIES + .15 and over else "away" if not over else "back"}

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "boomerang.hand"):
            self.on = words[2] == "1"
        if words == ("gun", "equipment"):
            answer = super().answer(*words, patience=patience)
            return {**answer, "models": [138] if self.gear_page else [80]} if self.gear_open else answer
        if words == ("gun",):
            holds = self.pressed.get(("grip", "r") if self.on else ("trigger", "l"), 0) > .5 and (not self.away() or self.fault == "aims")
            return {"gun": {"id": 138, "kind": "boomerang", "state": 4 if holds else 2} if self.catalog["selected"] else None}
        if words == ("arms", "grenade"):
            made = self.thrown * (2 if self.fault == "twice" else 1)
            return {"ok": True, "calls": made, "created": made, "boomerang": self.flight()}
        return super(GrenadePlayer, self).answer(*words, patience=patience) if words[0] != "gun" else super().answer(*words, patience=patience)
