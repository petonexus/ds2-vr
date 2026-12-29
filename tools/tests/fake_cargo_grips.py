"""A loose piece of cargo with a box and a handle, for the trial that takes it by each."""
import math

from fake_player import Player


def point(p):
    return dict(zip("xyz", p))


class CargoGripPlayer(Player):
    """The piece lies flat: 50 cm wide, 40 deep and 14 high, with the handle in the middle of its far side. The flaws: `faces` lets a
    face hold it, `floats` holds the edge that far from the drawn glove, `turns` turns it in the hand by these radians, `trembles` is
    how far it strays from a moving hand that holds an edge, `unmeasured` reports nothing at the release, and the
    first `plain` pieces from the back have no handle."""
    SIZE, HANDLE = (.5, .4, .14), (0, .2, .07)

    def __init__(self, faces=False, floats=0, turns=0, trembles=.002, unmeasured=False, plain=0):
        super().__init__()
        self.faces, self.floats, self.turns, self.trembles, self.unmeasured, self.plain = faces, floats, turns, trembles, unmeasured, plain
        self.hold = {"by_handle": 0, "by_edge": 0, "refused": 0, "edge_held": False, "let_go": None, "strays_placed": None, "strays_posed": None}
        self.edge = None  # of the piece, that the hand took

    def cargo(self):
        palm = self.wrist(self.hands[1], 1)
        held, by, taken = self.in_hand, None, self.did["right"]["taken"]
        if self.piece and not held:
            own = [p - q for p, q in zip(palm, self.piece)]
            gap = min(self.SIZE[0] / 2 - abs(own[0]), self.SIZE[1] / 2 - abs(own[1]))
            bar = (max(-.09, min(.09, own[0])), *self.HANDLE[1:])
            by = "by_handle" if math.dist(own, bar) <= .16 else "by_edge" if gap <= .06 or self.faces else None
        self.grabs = held or by is not None
        if self.piece and not held and by is None and self.pressed.get(("grip", "r"), 0) >= .7:
            self.hold["refused"] += 1
        report = super().cargo()
        if self.did["right"]["taken"] > taken and by:
            self.hold[by] += 1
            self.hold["edge_held"], self.edge = by == "by_edge", (*own[:2], self.SIZE[2])
            self.hold.update(strays_placed=0, strays_posed=self.trembles if by == "by_edge" else .002)
        if self.hold["edge_held"] and not self.in_hand:
            self.hold.update(edge_held=False, let_go=None if self.unmeasured else .004)
        loose, turn = self.piece and not self.in_hand, self.turns
        axes = {"right": point((1, 0, 0)), "forward": point((0, 1, 0)), "up": point((0, 0, 1))}
        box = {"at": point(self.piece), **axes, "low": point((-self.SIZE[0] / 2, -.2, 0)), "high": point((self.SIZE[0] / 2, .2, .14))} if loose else None
        piece = None
        if self.hold["edge_held"]:
            at = [p - e for p, e in zip(palm, self.edge)]
            piece = {"at": point((at[0] + self.floats, *at[1:])), "right": point((math.cos(turn), math.sin(turn), 0)),
                     "forward": point((-math.sin(turn), math.cos(turn), 0)), "up": axes["up"]}
        report["right"].update(last_refusal=None)
        handle = point([p + h for p, h in zip(self.piece, self.HANDLE)]) if loose and self.did["right"]["put_down"] > self.plain else None
        report["holds"] = {"ready": True, "right": {**self.hold, "box": box, "handle_at": handle, "piece": piece}}
        return report

    def arms(self):
        """The bones of the glove around the palm: fingers forward, the thumb to the left, the palm down."""
        report = super().arms()
        wrist = [p - o for p, o in zip(self.wrist(self.hands[1], 1), (0, .08, -.03))]
        ahead = lambda x: [wrist[0] + x, wrist[1] + .09, wrist[2]]
        report["written"]["joints"]["right_wrist"] = {"model": wrist, "difference": 0}
        report["written"]["knuckles"] = {"right": {"index": ahead(-.03), "middle": ahead(0), "little": ahead(.04)}}
        return report


class CargoBodyPlayer(CargoGripPlayer):
    """The other hand can close on a held piece too, and the left upper arm keeps a small one. The flaws: the ground lies `below` the player's
    floor, a `deaf` left hand holds nothing, a `stiff` piece does not turn with it, a `limp` one falls when the right hand opens,
    the first pieces from the back are `large`, from a `smooth` arm each slips, a `bare` piece has no handle, one that is
    `stuck` stays on the arm, a `wide` one has its ends out of the left arm's reach, and one that `hangs`
    does so that far before and under the hand. A `blind` mod does not know the hips, and a `reserved` piece is offered for a blow only with
    the trigger, as in R35."""

    def __init__(self, below=0, deaf=False, stiff=False, limp=False, large=0, smooth=False, bare=False, stuck=False, wide=.5, blind=False, hangs=0, reserved=False):
        super().__init__()
        self.SIZE = (wide, *self.SIZE[1:])
        self.below, self.deaf, self.stiff, self.limp, self.large, self.smooth, self.bare, self.stuck, self.blind = below, deaf, stiff, limp, large, smooth, bare, stuck, blind
        self.hangs, self.reserved = hangs, reserved
        self.also, self.handed_over, self.put_on, self.off_body, self.worn = None, 0, 0, 0, False

    def limb(self, palm):
        return "left arm" if self.in_hand and self.holder > 0 and palm[0] < -.2 and palm[2] > 1.1 else None

    def cargo(self):
        left, palm = self.wrist(self.hands[0], -1), self.wrist(self.hands[1], 1)
        closed = {side: self.pressed.get(("grip", side), 0) >= .7 for side in "lr"}
        on = self.limb(palm)
        if self.in_hand and self.holder > 0 and self.closed_on and not closed["r"]:
            if self.also and not self.limp:
                self.holder, self.handed_over = -1, self.handed_over + 1
            elif on and self.large:
                self.large -= 1
            elif on and not self.smooth:
                self.in_hand, self.piece, self.put_on, self.worn = False, None, self.put_on + 1, True
        elif self.worn and closed["r"] and not self.in_hand and palm[0] < 0 and palm[2] > 1.1 and not self.stuck:
            self.worn, self.in_hand, self.holder, self.closed_on, self.off_body = False, True, 1, True, self.off_body + 1
        self.also = closed["l"] and (self.also or left) if self.in_hand and self.holder > 0 and not self.deaf else None
        report = super().cargo()
        if self.piece and not self.in_hand:
            self.piece = [*self.piece[:2], -self.below]
        if self.bare:
            report["holds"]["right"]["handle_at"] = None
        lifted = math.atan2(left[2] - self.also[2], .5) if self.also and not self.stiff else 0
        if (piece := report["holds"]["right"]["piece"]) and self.in_hand:
            right, up = (math.cos(lifted), 0, -math.sin(lifted)), (math.sin(lifted), 0, math.cos(lifted))
            piece.update(right=point(right), up=point(up), at=point([p - self.edge[0] * r - self.edge[1] * f - self.edge[2] * u
                                                                     for p, r, f, u in zip((palm[0], palm[1] + self.hangs, palm[2] - self.hangs), right, (0, 1, 0), up)]))
        report["right"]["to_swing_id"] = report["right"]["held_id"] if not self.reserved or self.pressed.get(("trigger", "r"), 0) >= .7 else None
        on = self.limb(palm)
        report["left"].update(also=report["right"]["held_id"] if self.also else None, handed_over=0, put_on=0, rests=None)
        for side, hand, (x, y, z), place in (("left", self.hands[0], (-.17, 1.06, .13), "canteen"), ("right", self.hands[1], (.28, 1.0, 0), "holster")):
            there = not self.blind and abs(self.turned[0]) < 45 and math.dist(hand[:3], (x, y, z)) < .1
            report[side]["closed_at"] = (place if there else "elsewhere") if closed[side[0]] else None
        report["right"].update(also=None, handed_over=self.handed_over, put_on=self.put_on, off_body=self.off_body, against=on, fits=bool(on and not self.large), rests=None if self.large else on)
        return report


class CargoListPlayer(Player):
    """He stands beside the carrier, where a held Y opens the cargo list, page 5, with a piece in the hand or without. The flaws: beside
    a loose piece alone nothing is `offered`, and a stick that `walks` in the list moves nothing with the hand down, as in R28."""

    def __init__(self, offered=True, walks=False):
        super().__init__()
        self.offered, self.walks = offered, walks

    def tap_y(self, ms):
        if ms >= 1600 and self.offered:
            self.pages = [5]

    def presses(self, button, ms=250):
        if button == "b" and self.pages == [5]:
            self.pages = []
        super().presses(button, ms)

    def sense(self):
        super().sense()
        x, y = self.held[0]
        if self.pages == [5] and not self.walks and abs(y) > .6 and abs(y) > abs(x):
            self.dpad = 1 if y > 0 else 2

    def answer(self, *words, patience=20):
        said = super().answer(*words, patience=patience)
        return {**said, "depth": len(self.pages)} if words == ("menu",) else said
