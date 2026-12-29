"""Three pieces on his back and one on his arm, the list of them behind his back, and the label on the one before his eyes."""
from fake_player import Player
from stage import REST


def point(p):
    return dict(zip("xyz", p))


class PackPlayer(Player):
    """The right hand has the list and the label as src/core/cargo_list.h and cargo_label.h have them. The flaws of the list: a `deaf`
    one never opens, `stick` lets the stick turn him under it, `first` takes the first row whichever is lit, `double` leaves the taken
    piece on the back too, `lingers` keeps the list after a take, `loses` drops another one, `unlisted` leaves out one of the back, `bare` finds nothing on him, `falls` puts
    a piece down that he stows, `gives` hands out one that does not fit and `shuts` closes at a refusal. Those of its order: `limp` feels no
    shove, `mute` writes nothing about it, `rash` arranges for a hand that rests, `twice` does it twice, `lineless` has no last line, `busy` never gets to it and `misplaces`
    drops a piece on the way. Those of the label: `blind`
    has none, `late` keeps it for a while when the box goes, `clings` keeps it in a hand that opens, `eager` shows it beside the thigh, `unread`
    knows no weight, `caseless` a parcel whose case it cannot read, `tool` is equipment, which has none, and `strange` reads one of 9 tonnes."""
    SHOWN, EYES = 90, (0, 0, 1.795)  # frames a second of the headset; the eyes over the body, as fake_body has them

    def __init__(self, flaw="", large=()):
        super().__init__()
        self.flaw, self.large, self.piece = flaw, set(large), None
        self.packed, self.arm, self.mine, self.closed = ["11", "12", "13"], ["14"], None, False
        self.listing, self.came, self.rested, self.steps, self.row = False, False, None, 0, 0
        self.tally, self.stowed, self.asked = {"opened": 0, "taken": 0, "refused": 0}, None, 0
        self.list_frames = self.label_frames = 0.0
        self.near_since, self.labelled, self.steady, self.due_at = None, False, None, -10.0
        self.stage.sim_forget.side_effect = self.simulate
        self.arranges, self.low, self.order, self.told = False, None, {"done": 0, "in_order": 0, "refused": 0}, "none"

    # --- what the mod does in each frame -------------------------------------------------------------------------------

    def wait(self, seconds):
        for _ in range(max(1, round(seconds / .05))):
            super().wait(seconds / max(1, round(seconds / .05)))
            self.frame_of_the_mod(seconds / max(1, round(seconds / .05)))

    def frame_of_the_mod(self, seconds):
        x, y, z = self.hands[1][:3]
        behind, front = z >= .15 and -.30 <= x <= .14 and -.80 <= y - self.head_y <= -.33, z < .05
        open_hand = self.pressed.get(("grip", "r"), 0) <= .35
        self.came = self.mine is None and (self.came or front)
        self.rested = (self.time if self.rested is None else self.rested) if behind and open_hand and self.came else None
        if self.listing and front:
            self.listing = False
        elif not self.listing and self.rested is not None and self.time - self.rested >= .3 and self.flaw != "deaf":
            self.listing, self.row, self.told = True, 0, "none"
            self.tally["opened"] += 1
        self.list_frames += self.SHOWN * seconds * self.listing
        rest = self.low if self.listing else None
        if self.listing and (rest is None or y - rest[0] <= .04):  # as in src/core/load_shove.h: 10 cm over the rest, 220 ms after its end
            rest = (y if rest is None else min(rest[0], y)), self.time
        self.low = rest
        if self.arranges and rest and (y - rest[0] >= .10 and self.time - rest[1] <= .22 and self.flaw != "limp" or self.flaw == "rash"):
            self.low = None
            self.arrange()
        near = self.mine is not None and z < -.2 and y > 1.3
        if self.flaw == "eager":
            near = self.mine is not None
        self.near_since = (self.time if self.near_since is None else self.near_since) if near and self.steady == self.hands[1] else None
        self.steady = self.hands[1]
        due = self.near_since is not None and self.time - self.near_since >= .5 and self.flaw != "blind"
        self.due_at = self.time if due else self.due_at
        kept = self.flaw == "late" and self.time - self.due_at < .9 or self.flaw == "clings" and self.labelled and near_enough(self.hands[1])
        self.labelled = due or kept
        self.label_frames += self.SHOWN * seconds * self.labelled

    def arrange(self):
        for _ in range(1 + (self.flaw == "twice")):
            end = "refused" if self.flaw == "busy" else "in_order" if self.packed == sorted(self.packed) else "done"
            self.order[end] += 1
            self.told = "none" if self.flaw == "mute" else {"refused": "not_settled", "done": "settled"}.get(end, end)
        self.packed = sorted(self.packed)[self.flaw == "misplaces":]

    def rows(self):
        worn = [] if self.flaw == "bare" else self.packed[self.flaw == "unlisted":] + self.arm
        last = [{"id": "0", "fits": True, "settles": True, "facts": {}}] if self.arranges and self.flaw != "lineless" else []
        return [{"id": one, "fits": one not in self.large, "settles": False, "facts": self.facts()} for one in worn] + last

    def facts(self):
        return {"kilos": None if self.flaw == "unread" else 9000. if self.flaw == "strange" else 12.5, "cased": self.flaw != "tool",
                "case": None if self.flaw in ("tool", "caseless") else 88, "contents": 91 if self.flaw == "tool" else None, "care": 0, "name_bytes": 9}

    def close_on_list(self):
        rows = self.rows()
        lit = rows[0 if self.flaw == "first" else self.row]
        if lit["settles"]:
            return self.arrange()
        if not lit["fits"] and self.flaw != "gives":
            self.tally["refused"] += 1
            self.peaks[1] = .5
            self.listing = self.flaw != "shuts"
            return
        self.mine, self.closed, self.listing, self.came = lit["id"], True, self.flaw == "lingers", False
        self.tally["taken"] += 1
        for place in (self.packed, self.arm):
            if lit["id"] in place and self.flaw != "double":
                place.remove(lit["id"])
        if self.flaw == "loses":
            self.packed.pop()

    # --- what the trial does and reads ---------------------------------------------------------------------------------

    def sense(self):
        x, y = self.held[1]
        if self.listing and self.flaw != "stick":
            if abs(y) >= .65 and not self.steps:
                self.row = max(0, min(len(self.rows()) - 1, self.row + (1 if y < 0 else -1)))
            self.steps = abs(y) >= .65
            self.held[1] = (0, 0)
        super().sense()

    def place(self, left=REST["l"], right=REST["r"]):
        super().place(left, right)
        self.wait(.07)  # the simulator's answer

    def simulate(self, *lines):
        was = self.pressed.get(("grip", "r"), 0) >= .7
        super().simulate(*lines)
        now = self.pressed.get(("grip", "r"), 0) >= .7
        if now and not was and self.listing:
            self.close_on_list()
        elif now and self.mine:
            self.closed = True
        elif was and not now and self.mine and self.closed:
            if self.is_behind(self.wrist(self.hands[1], 1), 1) and self.flaw != "falls":
                self.packed.append(self.mine)
                self.stowed = self.mine
            self.mine, self.closed = None, False

    def until(self, what, test, seconds):
        end = self.time + seconds
        while not (value := test()) and self.time < end:
            self.wait(.05)
        return value or super().until(what, test, seconds)

    def cargo(self):
        report = super().cargo()
        report["right"].update(held_id=self.mine, stowed_id=self.stowed, held_at=self.beside_palm() if self.mine else None)
        report["list"] = {**self.tally, "open": self.listing, "rows": self.rows() if self.listing else []}
        report["settle"] = {"on": self.arranges, "spoiled": False, "last": None, **self.order}
        report["label"] = {"id": self.mine, "calm": True, "facts": self.facts()} if self.mine else None
        return report

    def beside_palm(self):
        x, y, z = self.wrist(self.hands[1], 1)
        return point((x, y + .1, z - .08))

    def arms(self):
        report = super().arms()
        report["held"]["cargo_right"] = self.mine is not None
        return report

    def answer(self, *words, patience=20):
        if words == ("arms", "cargo"):
            self.asked += 1
            if not self.asked % 5:
                return {"ok": False, "why": "no stable current cargo inventory"}
            return {"ok": True, "back": list(self.packed), "left": [], "right": [self.mine] if self.mine else []}
        if words[:2] == ("set", "cargo.settle"):
            self.arranges = words[2] == "1"
            return {"ok": True}
        if words == ("arms", "drop"):
            self.mine, self.closed = self.packed.pop(0), False
            return {"ok": True}
        said = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            said.update(cargo_list_frames=int(self.list_frames), cargo_label_frames=int(self.label_frames), cargo_list_row=self.row, cargo_list_note=self.told)
        return said


def near_enough(hand):
    return hand[1] > 1.3 and hand[2] < -.2
