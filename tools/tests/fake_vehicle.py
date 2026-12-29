"""A parked truck with a bed to load and unload by hand, and a floating board with a case beside it."""
import math

from fake_cargo_grips import CargoGripPlayer, point
from fake_player import Player


class BedPlayer(Player):
    """He sits in the cab and gets out before the front of the truck. The bed lies behind the cab, and nobody walks through the truck, as in
    S132. The faults: `no_types` finds no vehicle in memory,
    `absent` sees none beside him, `full` has no room for the box, `numb` feels nothing at the bed, `drops` lets the box fall to the
    ground, `loses` has it on no count at all, `stirs` sends another box from the truck to his back, `gets_in` takes the grip after it for
    the door, `own_list` shows what he carries, `cramped` gives a hand nothing that it can hold, `next_one` hands him the box after the lit one."""
    LOW, HIGH, OUT = (-.9, -4.4, .9), (.9, -1.6, .9), [.2, 2.4]
    BODY = (-1.2, 1.2), (-4.8, 1.5)

    def __init__(self, fault=""):
        super().__init__()
        self.stage.context["scene"] = "vehicle"
        self.driving, self.straps, self.piece = True, False, None
        self.fault, self.mode = fault, 0
        self.carried, self.bed, self.held_box = ["11", "12", "13"], ["21", "22", "23"], None
        self.back = len(self.carried)
        self.was_there = False
        self.rested, self.came_empty, self.listed, self.lit, self.moved = 0.0, False, False, 0, [0, 0]

    def presses(self, button, ms=250):
        sat = self.driving
        super().presses(button, ms)
        if sat and not self.driving:
            self.where = self.OUT[:]

    def look(self):
        return math.radians(self.yaw + self.turned[0])

    def wrist(self, hand, out):
        """In the axes of a body that has turned with the head."""
        x, y, z = super().wrist(hand, out)
        turn = math.radians(self.turned[0])
        return [x * math.cos(turn) + y * math.sin(turn), y * math.cos(turn) - x * math.sin(turn), z]

    def own(self, at):
        """A place of the world in the axes of his body."""
        x, y = at[0] - self.where[0], at[1] - self.where[1]
        turn = self.look()
        return [x * math.cos(turn) + y * math.sin(turn), y * math.cos(turn) - x * math.sin(turn), at[2]]

    def spot(self):
        x, y = (max(low, min(high, w)) for low, high, w in zip((self.LOW[0], self.LOW[1] + .3), (self.HIGH[0], self.HIGH[1] - .3), self.where))
        return [x, y, self.HIGH[2] + .3]

    def beside(self):
        return self.mode >= 1 and not self.driving and self.fault != "absent" and math.dist(self.spot()[:2], self.where) < 2.5

    def at_bed(self):
        """As core::AtBed, with the 10 cm that a hand which was there keeps."""
        x, y, z = self.wrist(self.hands[1], 1)
        turn, more = self.look(), .1 * self.was_there
        at = self.where[0] + x * math.cos(turn) - y * math.sin(turn), self.where[1] + x * math.sin(turn) + y * math.cos(turn), z
        self.was_there = self.beside() and all(low - under - more <= a <= high + over + more for a, low, high, under, over in zip(
            at, self.LOW, self.HIGH, (.35, .35, .35), (.35, .15, .9)))
        return self.was_there

    def wait(self, seconds):
        was = self.where[:]
        super().wait(seconds)
        if not self.driving and all(low < w < high for w, (low, high) in zip(self.where, self.BODY)):
            self.where = was
        there = self.at_bed()
        self.came_empty = not self.held_box and (self.came_empty or not there)
        self.rested = self.rested + seconds if there and self.came_empty and self.pressed.get(("grip", "r"), 0) < .4 else 0.0
        self.listed = there and self.mode >= 2 and (self.listed or self.rested >= .3)

    def stick(self, x, y, side="l"):
        if side == "r" and self.listed:
            self.lit += y < -.5
            return
        super().stick(x, y, side)

    def cargo(self):
        closed = self.pressed.get(("grip", "r"), 0) >= .7
        there = self.mode >= 2 and self.at_bed()
        if self.in_hand and self.closed_on and not closed:  # it opens
            box, self.held_box = self.held_box, None
            if there and self.fault not in ("full", "numb", "drops"):
                self.in_hand, self.piece, self.came_empty = False, None, False
                self.bed += [box] * (self.fault != "loses")
                self.moved[0] += 1
                if self.fault == "stirs":
                    self.carried.append(self.bed.pop(0))
        elif closed and not self.in_hand and self.listed:
            row = self.lit + (self.fault == "next_one")
            self.held_box, self.listed = self.bed.pop(row), False
            self.in_hand, self.holder, self.closed_on = True, 1, True
            self.moved[1] += 1
        elif closed and there and not self.in_hand and self.fault == "gets_in":
            self.driving = True
        report = super().cargo()
        room = bool(self.held_box) and self.fault != "full"
        spot = self.own(self.spot())
        hand = {"palm": None, "at": self.at_bed(), "box_at": self.at_bed(), "rested": self.rested >= .3, "keeps": self.at_bed(),
                "loads": there and room and self.fault != "numb"}
        beside = {"kind": "truck", "id": "77", "pieces": len(self.bed), "low": point(self.LOW), "high": point(self.HIGH), "spot": point(spot),
                  "fits_left": False, "fits_right": room} if self.beside() else None
        report["vehicle"] = {"acts": self.mode >= 2, "off": False, "known": self.fault != "no_types", "loaded": self.moved[0], "unloaded": self.moved[1],
                             "beside": beside, **({"left": hand, "right": hand} if beside else {})} if self.mode else None
        rows = [{"id": box, "fits": box != "21" and self.fault != "cramped", "facts": {}} for box in (self.carried if self.fault == "own_list" else self.bed)]
        report["list"] = {"open": self.listed, "vehicle": self.listed, "opened": 0, "taken": 0, "refused": 0, "rows": rows if self.listed else []}
        report["right"].update(put_on=0, last_refusal=None)
        return report

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "cargo.vehicle"):
            self.mode = float(words[2])
        if words == ("arms", "drop") and self.carried and not self.in_hand:
            self.held_box = self.carried.pop(0)
        if words == ("arms", "cargo"):
            return {"ok": True, "back": list(self.carried), "left": [], "right": [self.held_box] if self.held_box else [], "worn": [],
                    "vehicle": list(self.bed) if self.beside() else None}
        return super().answer(*words, patience=patience)


class RideCasePlayer(CargoGripPlayer):
    """He starts on the board. A case that he laid down lies to its right. The faults: `silent` is a game that offers it no more, `refused` one
    that offers it and does not take it, `closed` a mod that leaves the look up, `numb` one that lets the hand feel nothing, `left_side` lays
    it to the left, `deaf` is an A that takes nothing, `thrown_off` one that gets him off, `swallowed` one after which nobody has the case,
    `afoot` a board that he cannot get on again, and with `loses` and `doubles` another piece on his back goes or is there twice."""

    def __init__(self, fault=""):
        super().__init__()
        self.stage.context["scene"] = "open-ground"
        self.driving = self.riding_board = True
        self.back, self.fault, self.case, self.others, self.aside, self.told = 2, fault, "9007199254740993", ["12"], 3, {"told_left": 0, "told_right": 0}

    def facing(self):
        return not self.driving and self.fault != "afoot" and self.turned[:2] == (-89, -36)

    def presses(self, button, ms=250):
        if button == "x" and self.facing():
            self.driving = True
            if self.offered() and self.fault != "numb":
                self.told["told_left" if self.fault == "left_side" else "told_right"] += 1
            return
        if button == "a" and self.offered() and self.fault != "deaf":
            self.case, self.piece = None if self.fault == "swallowed" else "9007199254740993", None
            self.others *= {"loses": 0, "doubles": 2}.get(self.fault, 1)
            self.driving = self.fault != "thrown_off"
        super().presses(button, ms)

    def offered(self):
        return self.driving and self.piece is not None and not self.in_hand and self.fault != "silent"

    def answer(self, *words, patience=20):
        if words == ("arms", "inputs"):
            seen = self.offered()
            self.aside += bool(seen) and self.fault != "closed"
            piece = {"right": -.4 if self.fault == "left_side" else .4, "refused": self.fault == "refused"} if seen else None
            return {"ok": True, "action": 14 if self.driving else 1, "offers": [],
                    "ride": {"on": "board" if self.driving else None, "first_person": True, "slow": True, "board_on_back": False,
                             "piece": piece, "set_aside": self.aside, **self.told}}
        if words == ("arms", "cargo"):
            return {"ok": True, "back": self.others + [self.case] * bool(self.case), "left": [], "right": [], "worn": [], "vehicle": None}
        if words == ("arms", "drop"):
            self.case = None  # it is in his hand, and then on the ground
        row = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            row["ride_offer"] = "board" if self.facing() else "none"
        return row
