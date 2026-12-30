"""The load of fake_pack with what came after the test of 25 December 2026: the list from the right side, the label at arm's length, what
is read at the wrist until it goes down, and the slap that draws a gun."""
import math

from fake_pack import PackPlayer
from stage import REST


class SignsPlayer(PackPlayer):
    """Pieces 12 and 13 are equipment, and 13 is a gun. The flaws: `narrow` opens only in the middle, `hangs` for a hand that hangs beside
    him too, `always` whatever the switch says, `mute` writes nothing about the load, `near` keeps the label to 45 cm, `far` shows it at any
    distance, `glance` closes the wrist at a look aside, `sticks` leaves it up as it goes down, `numb` feels no slap, `any` draws whatever
    is slapped, `leaves` only puts the gun on his back, `stuck` never puts it away again, and `unknown` does not know the gun while it is in
    the hand. As in the game, a free hand that jumps past a held gun has slapped it, with a gun out nobody reads his cargo, and a press while
    it is still being drawn is lost. `long` is no flaw: the
    piece reaches 40 cm toward the eyes until the hand is turned by a quarter, and `endless` does whatever the turn. 11 and 14 belong
    to orders. Of the line that says where to: `freight` has no such piece, `lost` finds no function for it, `nameless` and `nowhere` read one
    half of it, `always` shows it whatever the switch says and `stale` keeps that of the piece before. No flaw: with `alike`
    both go to one place."""
    GUN, TOOLS, ORDERS = "13", ("12", "13"), {"11": (9, 340), "14": (17, 1200)}

    def __init__(self, flaw="", large=()):
        self.ideas = {"idea.side": 1, "idea.slap": 1, "idea.raised": 1}
        self.crossed = False
        self.reading, self.read_frames, self.slaps = False, 0.0, {"count": 0, "guns": 0, "drawn": 0}
        self.path, self.steps_out, self.tells, self.kept, self.had, self.ready_at = [], 0, False, None, (None, 0), 0
        super().__init__(flaw, large)

    def place(self, left=REST["l"], right=REST["r"]):
        there = self.hands  # the left hand is told first, so it comes to where the right one still is
        nearer = math.dist(there[0][:3], there[1][:3]) - math.dist(left[:3], there[1][:3]) if left and all(there) else 0
        super().place(left, right)
        if self.mine == self.GUN and self.ideas["idea.slap"] and nearer > .3 and self.time - self.had[1] > .4:
            self.slapped()

    def frame_of_the_mod(self, seconds):
        if self.mine != self.had[0]:
            self.had = self.mine, self.time
        x, y, z, _, pitch, _ = (*self.hands[1], 0, 0, 0)[:6]
        aside = .14 < x <= .40 and z >= .20 and -.80 <= y - self.head_y <= -.33
        reaches = pitch <= -17 or self.flaw == "hangs"
        if z < .05 or not reaches:
            self.crossed = False
        elif z < .16:
            self.crossed = True
        if .14 < x <= .40 and .16 <= z < .20 and self.flaw != "deep_only":
            aside = self.crossed or self.flaw == "position_only"
        real = self.hands
        if aside and self.flaw != "narrow" and reaches and (self.ideas["idea.side"] or self.flaw == "always"):
            self.hands = real[0], (0, y, max(z, .2), 0, 0, 0)  # as good as the middle of the back
        labels = self.label_frames
        super().frame_of_the_mod(seconds)
        self.hands = real
        away = self.away()  # the older label waited for a box at rest, this one only for a near one
        self.label_frames = labels + self.SHOWN * seconds * bool(away and self.looked_at() and away <= {"near": .45, "far": 9}.get(self.flaw, .70))
        height = self.hands[0][1] - self.head_y
        looks = self.turned[1] < -30
        self.reading = height > -.5 and (looks or self.reading and self.ideas["idea.raised"] and self.flaw != "glance") or self.reading and self.flaw == "sticks"
        self.read_frames += self.SHOWN * seconds * self.reading

    def looked_at(self):
        x, ahead, up = (self.beside_palm()[k] - eye for k, eye in zip("xyz", self.EYES))
        return ahead > .7 * math.hypot(x, ahead, up)

    def away(self):
        if not self.mine:
            return None
        held = self.beside_palm()
        across = len(self.hands[1]) > 3 and abs(self.hands[1][3]) == 90
        reach = .4 if self.flaw == "endless" or self.flaw == "long" and not across else .1
        return max(0, math.dist([held[k] for k in "xyz"], self.EYES) - reach)

    def simulate(self, *lines):
        super().simulate(*lines)
        for line in lines:
            if line.startswith("hand l grip pose") and self.mine:
                self.path = [*self.path, float(line.split()[4])][-8:]
                if len(self.path) == 8 and self.path[-1] - self.path[0] > .35 and self.hands[1][0] - self.path[-1] < .05:
                    self.path = []
                    self.slapped()

    def slapped(self):
        if self.flaw == "numb":
            return
        self.slaps["count"] += 1
        if self.mine != self.GUN and self.flaw != "any" or self.flaw == "unknown":
            return
        self.slaps["guns"] += 1
        self.packed.append(self.mine)
        self.mine, self.closed = None, False
        if self.flaw != "leaves":
            self.slaps["drawn"] += 1
            self.drawn, self.chosen, self.ready_at = True, 43, self.time + 2.5

    def presses(self, button, ms=250):
        if button == "y":
            self.tap_y(ms)
        super().presses(button, ms)

    def dpad_right(self):
        if self.time >= self.ready_at and not (self.drawn and self.flaw == "stuck"):
            super().dpad_right()

    def goal(self):
        words, metres = self.ORDERS.get(self.mine if self.flaw != "alike" or self.mine != "14" else "11", (0, None))
        if metres is None or self.flaw in ("freight", "lost"):
            return self.kept if self.flaw == "stale" else None
        self.kept = {"name_bytes": 0 if self.flaw == "nameless" else words, "metres": None if self.flaw == "nowhere" else metres}
        return self.kept

    def rows(self):
        rows = super().rows()
        for row in rows:
            row["facts"] = {**row["facts"], "care": 5 if row["id"] in self.TOOLS else 0}
        return rows

    def cargo(self):
        report = super().cargo()
        report["slap"] = {"on": bool(self.ideas["idea.slap"]), "waits": False, "speed": 2.0, "last": None, **self.slaps}
        if report["label"]:
            tells = self.tells or self.flaw == "always"
            report["label"]["facts"] = {**(report["label"]["facts"] or {}), "care": 5 if self.mine in self.TOOLS else 0}
            report["label"].update(away=self.away(), goal_on=tells and self.flaw != "lost", goal=self.goal() if tells else None)
        return report

    def answer(self, *words, patience=20):
        if words == ("arms", "cargo") and self.drawn:
            return {"ok": False, "why": "no stable current cargo inventory"}
        if words[:2] == ("set", "label.goal"):
            self.tells = words[2] == "1"
            return {"ok": True}
        if words[0] == "set" and words[1] in self.ideas:
            self.ideas[words[1]] = int(words[2])
            return {"ok": True}
        said = super().answer(*words, patience=patience)
        if words == ("gun",) and said["gun"] and self.time < self.ready_at:
            said["gun"]["state"] = 1
        if words == ("vr", "status"):
            said.update(wrist_upper_frames=int(self.read_frames))
        return said
