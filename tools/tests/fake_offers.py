"""A truck's door, a terminal and something to collect, for hands that press the game's button (src/core/hand_reach.h and low_hand.h)."""
import math

from fake_player import Player
from fake_truck import TruckPlayer

X, Y = 0x4000, 0x8000


class Counts:
    """The mod's count of what the game offers. The flaw `uncounted` stops it, and `misses` finds the game's table half of the time."""

    def begin(self, flaw):
        self.flaw, self.looks, self.offered_for, self.x_since, self.x_until = flaw, 0.0, {}, None, -10.0

    def count(self, seconds, functions):
        if self.flaw != "uncounted":
            self.looks += 22 * seconds
            for function, kind in functions.items():
                row = self.offered_for.setdefault(function, {"tap": 0, "hold": 0})
                row[kind] += 1000 * seconds

    def count_report(self):
        rows = [[function, 116, 1, 1, round(row["tap"] + row["hold"]), round(row["tap"]), round(row["hold"]), 0] for function, row in self.offered_for.items()]
        return {"looks": int(self.looks), "missed": int(self.looks * (.5 if self.flaw == "misses" else .02)), "rows": rows}

    def until(self, what, test, seconds):
        end = self.time + seconds
        while not (value := test()) and self.time < end:
            self.wait(.05)
        return value or super().until(what, test, seconds)


class DoorPlayer(Counts, TruckPlayer):
    """The flaws: `sticks` X stays down with the hand, and the game uses nothing; `twice` the closed hand taps again and again, `deaf` it
    never does, `holds` the game calls this a hold, and `stays` he does not get in."""

    def __init__(self, flaw=""):
        super().__init__("hand_uses_nothing")
        self.begin(flaw)

    def at_door(self):
        return not self.driving and self.turned[:2] == (90, -22)

    def simulate(self, *lines):
        super().simulate(*lines)
        if "grip r 1" in lines and self.at_door() and self.hand_out() and self.flaw != "deaf":
            self.x_since = self.time
            if self.flaw not in ("sticks", "stays"):
                self.presses("x")
        elif "grip r 0" in lines or "input clear" in lines:
            self.x_since = None

    def wait(self, seconds):
        super().wait(seconds)
        self.count(seconds, {168: "hold" if self.flaw == "holds" else "tap"} if self.at_door() else {})

    def answer(self, *words, patience=20):
        said = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            said["input_offers"] = self.count_report()
        if words == ("pad", "status") and self.x_since is not None:
            down = self.time - self.x_since
            said["buttons"] |= X * (down < .15 or self.flaw == "sticks" or self.flaw == "twice" and down % .6 < .15)
        return said


class TerminalPlayer(Counts, Player):
    """A prompt that wants X for 1.5 s. The flaws: `taps` X comes up by itself, `keeps` it stays when the hand opens, `eager` the page
    opens at once, `flickers` X in two pieces, `tap` the prompt wants a tap, and `nothing` there is none.
    `pageless` is no flaw: the game leaves exploration and shows no page, and B does not bring it back."""

    def __init__(self, flaw=""):
        super().__init__()
        self.begin(flaw)

    def out(self):
        return self.hands[1] and self.hands[1][2] < -.35

    def x_down(self):
        since, ended = self.x_since, self.x_until
        if since is None:
            return self.time < ended
        down = self.time - since
        return down < .15 if self.flaw == "taps" else not (self.flaw == "flickers" and .1 < down < .2)

    def simulate(self, *lines):
        super().simulate(*lines)
        if "grip r 1" in lines and self.out() and not self.pages:
            self.x_since = self.time
        elif self.x_since is not None and ("grip r 0" in lines or "input clear" in lines):
            self.x_since, self.x_until = None, self.time + (1 if self.flaw == "keeps" else 0)

    def presses(self, button, ms=250):
        super().presses(button, ms)
        if button == "b" and self.pages == [4]:
            self.pages, self.shown = [], "eyes"

    def wait(self, seconds):
        super().wait(seconds)
        if self.shown == "screen":
            return
        self.count(seconds, {191: "hold"})
        if self.x_since is not None and self.x_down() and self.time - self.x_since >= (.1 if self.flaw == "eager" else 1.5):
            self.pages, self.shown, self.x_since = [4] * (self.flaw != "pageless"), "screen", None

    def answer(self, *words, patience=20):
        said = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            said.update(input_offers=self.count_report(), ride_offer={"tap": "terminal_tap", "nothing": "none"}.get(self.flaw, "terminal_hold"))
        if words == ("pad", "status"):
            said["buttons"] |= X * bool(self.x_down())
        return said


class GatherPlayer(Counts, Player):
    """Something to collect 4 m behind him. The flaws: `bare` nothing is there, `always` the walk alone takes it, `standing` he takes it
    without reaching, `deaf` the low hand presses nothing, `long` it keeps Y down, `both` hands feel it, `left` it is still offered after
    the tap, `far` it lies 14 m away, `cargo` a piece of cargo lies there too, `greedy` and the hand presses all the same, and `rides` he is on a ride."""
    PLACE = (0, -4)

    def __init__(self, flaw=""):
        super().__init__()
        self.begin(flaw)
        self.there, self.low_since, self.y_until = flaw != "bare", None, -10.0
        self.inside = self.crossed = False

    def offers(self):
        near = self.there and math.dist(self.where, (0, -14) if self.flaw == "far" else self.PLACE) < 1.8
        return ([179, 178] if self.flaw in ("cargo", "greedy") else [179]) if near else []

    def wait(self, seconds):
        for _ in range(max(1, round(seconds / .05))):
            super().wait(seconds / max(1, round(seconds / .05)))
            self.one_frame(seconds / max(1, round(seconds / .05)))

    def one_frame(self, seconds):
        self.count(seconds, dict.fromkeys(self.offers(), "tap"))
        x, y, z = self.hands[1][:3] if self.hands[1] else (0, 2, 0)
        out = math.hypot(x, z)
        low = out >= .4 and y <= self.head_y - .55 and self.pressed.get(("grip", "r"), 0) <= .35
        walking = abs(self.speed) > .3
        if walking or y > self.head_y - .55 or self.offers() != [179]:
            self.inside = self.crossed = False
        elif out <= .30:
            self.inside, self.crossed = True, False
        elif self.inside and out < .4:
            self.crossed = True
        reaching = self.crossed and self.flaw != "walk_only"
        held = low and (walking or reaching or self.flaw == "standing") or self.flaw == "always" and walking
        self.low_since = (self.time if self.low_since is None else self.low_since) if held else None
        alone = self.offers() == [179] or self.flaw == "greedy" and self.offers()
        if alone and self.low_since is not None and self.time - self.low_since >= .3 and self.time - self.y_until > .4 and self.flaw != "deaf":
            self.inside = self.crossed = False
            self.y_until = self.time + (.6 if self.flaw == "long" else .12)
            self.peaks = [.35 if self.flaw == "both" else 0.0, .35]
            self.there = self.flaw == "left"
            if self.flaw in ("long", "greedy"):
                self.there = True

    def arms(self):
        report = super().arms()
        report["held"]["action"] = 14 if self.flaw == "rides" else 1
        return report

    def answer(self, *words, patience=20):
        if words == ("arms", "inputs"):
            return {"ok": True, "action": 1, "offers": [{"function": one, "disabled": False} for one in (*self.offers(), 192)]}
        said = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            said["input_offers"] = self.count_report()
        if words == ("pad", "status"):
            said["buttons"] |= Y * (self.time < self.y_until)
        return said
