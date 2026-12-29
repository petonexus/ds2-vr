"""Games in which the hands go on to something else with a weapon out: an edge, a jump, the last grenade."""
from fake_edge import EDGE, EdgePlayer
from fake_grenade import GrenadePlayer
from fake_human import Followed, RunnerPlayer


class ArmedEdgePlayer(EdgePlayer, GrenadePlayer):
    """A hand that comes down from the edge puts away what is out, and a still right one aims. The hand with a gun has to lie on the edge.
    Faults: `dark` offers no edge then, `keeps` puts nothing away, `rushes` climbs at once, `short` keeps the left hand off as if it had
    the gun, `hasty` puts it away as the hand closes."""

    def __init__(self, fault=""):
        super().__init__(walks=0.0)
        self.fault, self.on = fault, {}

    def simulate(self, *lines):
        super().simulate(*lines)
        out = self.drawn or self.catalog["selected"]
        for index, side in enumerate("lr"):
            x, y, z = self.hands[index][:3]
            if f"grip {side} 0" in lines:
                self.on.pop(side, None)
            reach = .12 if out and (side == "r" or self.fault == "short") else .3
            if f"grip {side} 1" in lines and max(abs(y - 1.7 - EDGE[1]), abs(z - EDGE[2])) <= reach:
                self.on[side] = [y, self.time, False]
                self.climbs_until = self.time + 1.5 if self.fault == "rushes" else self.climbs_until
            if side in self.on:
                self.on[side][2] |= not out or self.fault == "hasty" or self.on[side][0] - y >= .04
        if any(pulled for *_, pulled in self.on.values()) and self.fault != "keeps":
            self.drawn, self.catalog["selected"] = False, 0

    def answer(self, *words, patience=20):
        row = super().answer(*words, patience=patience)
        out = self.drawn or self.catalog["selected"]
        if words == ("gun",) and self.drawn:
            return {"gun": {"id": 13, "kind": "gun", "state": 4 if "r" in self.on and self.time - self.on["r"][1] > .3 else 2}}
        if words == ("arms", "ledge"):
            row["holding"] = sum({"l": 1, "r": 2}[side] for side, (*_, pulled) in self.on.items() if pulled or side == "l")
            aims = self.drawn and "r" in self.on and not self.on["r"][2] and self.time - self.on["r"][1] > .3
            if (self.fault == "dark" and out) or aims:  # the game takes its offer back from one who aims
                row["offered"] = False
                row.pop("holding")
        return row


class LastGrenadePlayer(Followed, GrenadePlayer):
    """An opening fist throws, and after the last one nothing is in the hand. Faults: `late` throws 0.4 s after it, `forearm` starts it at the arm, `stays` holds the
    empty hand up, `gives` lets the wheel put a grenade of which none is left into the hand."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.closed = fault, False
        self.catalog["items"][-1].update(grenade_stock={"loaded": 1, "reserve": 2})
        self.native.update(states=[], opened_tick=0, early=0)

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)
        was, self.closed = self.closed, self.pressed.get(("grip", "r"), 0) > (.4 if self.closed else .6)
        stock = self.catalog["items"][-1]["grenade_stock"]
        if was and not self.closed and self.catalog["selected"] and stock["loaded"]:
            now, made = int(self.time * 1000), self.native["created"] + 1
            self.native = {**self.native, "calls": made, "created": made, "early": made, "opened_tick": now, "hand_places": made,
                           "hand_place": [1, 2, 3.4 if self.fault == "forearm" else 3],
                           "last": {"model": 78, "tick": now + (400 if self.fault == "late" else 40), "start": [1, 2, 3], "velocity": [1, 12, 4]}}
            stock.update(loaded=min(1, stock["reserve"]), reserve=max(0, stock["reserve"] - 1))
            if not stock["loaded"] and self.fault != "stays":
                self.catalog["selected"] = 0

    def presses(self, button, ms=250):
        if button == "y" and self.gear_open and not self.catalog["items"][-1]["grenade_stock"]["loaded"] and self.fault != "gives":
            return
        super().presses(button, ms)


class GunJumpPlayer(RunnerPlayer):
    """Arms thrown up jump with the gun out, also where he stands. Faults: `heavy` never jumps, `aimed` jumps with an aimed gun too."""

    def simulate(self, *lines):
        super().simulate(*lines)
        aimed = self.pressed.get(("grip", "r"), 0) > .5 and self.fault != "aimed"
        if not aimed and min(hand[1] for hand in self.hands) > 1.9 and self.time - self.low < .35 and self.fault != "heavy":
            self.leapt, self.low = self.time, 0
