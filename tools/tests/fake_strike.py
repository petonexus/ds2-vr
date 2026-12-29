"""A blow that the mod lends to a fist, right B that strikes only where he wants it, and a thrown crate that the game takes for a blow, for the
trials lentpunch, stillpunch, strike, combopunch and boxthrow."""
import math

from fake_human import FlingPlayer, QuickPunchPlayer
from fake_player import Player


class ButtonPlayer(Player):
    """Right B strikes only with "Punch on B too". Faults: `always` whatever that says, `never` not even with it."""

    def __init__(self, fault=""):
        super().__init__()
        self.fault, self.panel.fit["punch_on_b"] = fault, 0.

    def tap_b(self, ms):
        if self.fault != "never" and (self.fault == "always" or self.panel.fit["punch_on_b"]):
            super().tap_b(ms)


class LentPunchPlayer(QuickPunchPlayer):
    """With punch.lend at 2 a fist has a blow that takes no hand from the player. Faults: `refuses` leaves each to the game, `both` has the
    game begin one as well, `stays` goes on lending after the switch, `late` lends none before the game's own first blow. `worn`: the game has begun blows before."""

    def __init__(self, fault=""):
        super().__init__(fault)
        self.lend, self.lent = 2, 0
        self.all["blows"] = 2 if fault == "worn" else 0

    def tap_b(self, milliseconds):
        if self.lend != 2 or self.fault == "refuses" or self.fault == "late" and not self.all["blows"]:
            return super().tap_b(milliseconds)
        self.lent += 1
        self.all["thrown"] += 1
        self.all["again"] += 1
        self.all["blows"] += 2 if self.fault == "both" else 1

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "punch.lend") and not (self.fault == "stays" and self.lend == 2):
            self.lend = int(words[2])
        said = super().answer(*words, patience=patience)
        if words == ("fists", "status"):
            said["all"]["lent"] = self.lent
        return said


class StillPlayer(LentPunchPlayer):
    """A lent blow leaves him where he is, one of the game's own takes him 30 cm ahead and turns him. Faults: `steps` and `turns` do so with a lent
    one too, `calm` with neither."""

    def __init__(self, fault=""):
        super().__init__(fault)
        self.body, self.lunged, self.faced = [], 0., 0.

    def tap_b(self, milliseconds):
        before = self.lent
        super().tap_b(milliseconds)
        own = self.lent == before and self.fault != "calm"
        self.lunged += .3 * (own or self.fault == "steps")
        self.faced += .2 * (own or self.fault == "turns")

    def wait(self, seconds):
        super().wait(seconds)
        at, ahead, up = [0, self.lunged], [-math.sin(self.faced), math.cos(self.faced), 0], [0, 0, 1]
        eyes = [*at, 1.7, *ahead, *up]
        self.body.append([len(self.body) + 1, 1000 * self.time, *eyes, *eyes, *at, 0, *ahead, *up])

    def answer(self, *words, patience=20):
        if words == ("path",):
            return {"ok": True, "count": len(self.body)}
        if words[0] == "path" and words[1].isdigit():
            return {"ok": True, "frames": self.body[int(words[1]):][:150]}
        return super().answer(*words, patience=patience)


class ComboPunchPlayer(QuickPunchPlayer):
    """With punch.combo at 2 the row goes on after the second punch, and the third is a kick. Faults: `deaf` has no such switch, `shy` asks for
    the kick and none comes on, `stays` goes on with it after the switch."""

    def __init__(self, fault=""):
        super().__init__(fault)
        self.combo, self.count, self.at, self.row = 0, 0, -9, dict(steps_asked=0, steps_came=0, kicks_asked=0, kicks_came=0)

    def tap_b(self, milliseconds):
        super().tap_b(milliseconds)
        self.count, self.at = self.count % 3 + 1 if self.time - self.at < 1.5 else 1, self.time
        if self.combo and self.count > 1:
            what = "steps" if self.count == 2 else "kicks"
            self.row[what + "_asked"] += 1
            self.row[what + "_came"] += what == "steps" or self.fault != "shy"

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "punch.combo") and self.fault != "deaf" and not (self.fault == "stays" and self.combo):
            self.combo = int(words[2])
        said = super().answer(*words, patience=patience)
        return {**said, **self.row} if words == ("fists", "status") else said


class StrikePlayer(FlingPlayer):
    """Tells each throw in a line. Faults: `mute` tells none, `mere` a game that takes no crate for a blow, `deaf` a mod without the
    switch, `phantom` a crate that strikes where nobody is."""

    def __init__(self, fault=""):
        super().__init__("weak" if fault == "down" else "")
        self.fault, self.on, self.told, self.last, self.counted = fault, True, 0, "", 0

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "cargo.strikes") and self.fault != "deaf":
            self.on = words[2] == "1"
        said = super().answer(*words, patience=patience)
        if self.did["right"]["thrown"] > self.counted and self.fault != "mute":
            self.counted, self.told = self.did["right"]["thrown"], self.told + 1
            how = ("came down, after 700 ms and 4.0 m; it could strike nobody, by the switch" if not self.on else
                   "came down, after 700 ms and 4.0 m; the game did not take it for a blow" if self.fault == "mere" else
                   "struck somebody, after 300 ms and 2.0 m" if self.fault == "phantom" else "struck nobody and came down, after 700 ms and 4.0 m")
            self.last = f"throw: the right hand threw a piece at 4.0 m/s: {how}"
        if words == ("arms",):
            said["cargo"]["throws"] = {"told": self.told, "last": self.last}
        return said
