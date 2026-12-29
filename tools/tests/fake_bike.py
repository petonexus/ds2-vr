"""A motorcycle parked near the place where the scene starts, to walk to, get on and ride with both hands on its bar."""
import math

from fake_human import Followed
from fake_player import Player
from human_motion import watch
from menu_trial import HAND, on_the_watch

SEAT, POST, HANDLE = (0, 0, .55), (0, .55, .78), (.30, -.05, .04)  # in the rider's root: right, ahead, up


def turned(v, angle):
    """Turned to the right by that angle, about the way up."""
    return [v[0] * math.cos(angle) + v[1] * math.sin(angle), v[1] * math.cos(angle) - v[0] * math.sin(angle), v[2]]


class BikePlayer(Followed, Player):
    """Faults: `none` has no motorcycle near and `unoffered` one that nobody can take, `deaf` never gives the bar, `loose` drops it
    in a bend, `glued` keeps an open hand on it, `slow_glove` draws the hands where the bar was a frame before, `stiff` has a bar
    that ignores the hands, `idle_arms` a rider whose arms do not go with it, `wall` a motorcycle that cannot move, `gaps` leaves
    evaluations out. `loaded` has cargo on it, so that nobody takes it apart, and `pushes` too, but the game gets the button. `tap`
    opens the terminal at once when both sticks go down, `early` in his eyes once they come up too soon (without a fault it opens on its flat page), `kept` stays although they were held, `screen` plays flat meanwhile, `cut_in`
    shows the game's own scene on the way in. `upright` keeps the eyes upright over a root that leans, and `numb` has no menu on the watch. `board_on` has the board on his back until B lays it down, which is no fault. `wall_between` puts something in the way of the walk, which is no fault."""

    def __init__(self, fault="", scene="slope"):
        super().__init__()
        self.follow()
        self.stage.context["scene"] = scene
        self.flaw, self.driving, self.straps, self.piece = fault, scene == "vehicle", False, None
        self.truck, self.stick_was = self.driving, 0
        self.bike, self.course = [-4.0, 24.0], 80  # its place, and degrees that it points to the left
        self.sticks_down, self.flat, self.opened = None, 0, False
        self.on_bar, self.angle, self.pace, self.straight, self.rows = [False, False], 0, 0, None, []

    def simulate(self, *lines):
        self.head_line(lines)
        for line in lines:
            if line in ("hand l valid off", "hand l valid on"):
                self.lost = line.endswith("off")
        super().simulate(*lines)
        touches = math.dist(self.hands[1][:3], on_the_watch(watch(HAND), .02)[:3]) < .03 if all(self.hands) else False
        if self.driving and touches and not self.open and self.flaw != "numb":
            self.presses("menu", 1300)
        if "click l down" in lines and "click r down" in lines:
            self.sticks_down = self.time
        elif "click l up" in lines and self.sticks_down is not None:
            self.opened = self.flaw != "loaded" and self.time - self.sticks_down < 3
            if self.opened and self.flaw != "early":
                self.shown = "screen"
            if self.time - self.sticks_down > 3 and self.flaw not in ("kept", "loaded", "pushes"):
                self.flaw = "none"
            self.sticks_down = None

    def presses(self, button, ms=250):
        if button == "menu" and self.opened:
            self.opened, self.shown = False, "eyes"
        elif button == "x" and self.driving and self.truck:
            self.driving = self.truck = False
        elif button == "b" and self.flaw == "board_on":
            self.flaw = ""
        elif button == "x" and self.offered() and self.flaw not in ("refused", "board_on"):
            self.driving, self.where = True, list(self.bike)
            self.flat += 144 * (self.flaw == "cut_in")
        else:
            super().presses(button, ms)

    def offered(self):
        gap = [b - w for b, w in zip(self.bike, self.where)]
        look = math.degrees(math.atan2(-gap[0], gap[1])) - self.yaw - self.turned[0]
        return not self.driving and self.flaw not in ("unoffered", "none") and math.hypot(*gap) < 1.4 and abs((look + 180) % 360 - 180) < 30

    def closed(self, side):
        return self.pressed.get(("grip", "lr"[side]), 0) > .5

    def ride(self, seconds):
        places = [self.hands[side][:3] for side in (0, 1)]
        if self.flaw != "deaf":
            for side in (0, 1):
                near = math.dist(places[side], self.handle(side)) < .20
                self.on_bar[side] = (self.on_bar[side] and (self.flaw == "glued" or self.closed(side))) or (self.closed(side) and near)
        span = [r - l for l, r in zip(*places)]
        angle = math.atan2(span[2], span[0])
        if not all(self.on_bar):
            self.straight = None
        elif self.straight is None:
            self.straight = angle  # as the hands took it is straight on
        turn = 0 if self.straight is None else angle - self.straight
        turn = math.copysign(max(0, abs(turn) - .055), turn)  # and a hand that trembles stays straight on
        if self.flaw == "loose" and abs(turn) > math.radians(15):
            self.on_bar[1] = False
        steer = self.held[0][0] or max(-1, min(1, turn / .465))
        self.angle = 0 if self.flaw == "stiff" else steer * math.pi / 6
        gas, brake = (self.pressed.get(("trigger", side), 0) for side in "rl")
        self.pace = 0 if self.flaw == "wall" else max(0, min(15, self.pace + (8 * gas - 12 * brake - 1) * seconds))
        self.course -= 20 * steer * min(1, self.pace / 5) * seconds
        way = math.radians(self.course)
        self.where = [self.where[0] - math.sin(way) * self.pace * seconds, self.where[1] + math.cos(way) * self.pace * seconds]

    def handle(self, side):
        """Where the eyes have a handle: right, up and back, over the seat, for a view that keeps its own way."""
        at = turned([a - s for a, s in zip(self.palm(side, self.angle), SEAT)], math.radians(self.yaw - self.course))
        return [at[0], self.neutral + at[2] - .70, -at[1]]

    @staticmethod
    def palm(side, angle):
        return [p + h for p, h in zip(POST, turned([HANDLE[0] * (1 if side else -1), *HANDLE[1:]], angle))]

    def wait(self, seconds):
        if not self.driving or self.truck:
            here = list(self.where)
            super().wait(seconds)
            if self.flaw == "wall_between" and math.dist(self.where, (-2.6, 15)) < 1.2:
                self.where = here
            return
        self.time += seconds
        x, before = self.held[1][0], self.angle
        if x < -.5 <= self.stick_was:  # to the right is the base player's own
            self.yaw += 45
        self.stick_was = x
        self.ride(seconds)
        self.row(before)

    def row(self, before):
        way = math.radians(self.course)
        ahead, right = [-math.sin(way), math.cos(way), 0], [math.cos(way), math.sin(way), 0]
        bar = [*POST, *turned((1, 0, 0), self.angle), *turned((0, 1, 0), self.angle), 0, 0, 1]
        row = [len(self.rows) + 1, round(1000 * self.time), *self.where, 0, *ahead, 0, 0, 1, *bar, *self.palm(1, self.angle),
               0, 0, 0, 0, 1, 0, 0, 0, 1, self.angle, self.angle * 6 / math.pi, self.pace / 60]
        for side in (0, 1):
            palm = self.palm(side, 0 if self.flaw == "idle_arms" else self.angle)
            off = math.dist(self.palm(side, before), palm) if self.flaw == "slow_glove" else 0
            row += [*palm, 0, 0, 1, *palm, off, int(self.on_bar[side])]
        aside = math.radians(self.yaw - self.course)  # the view, to the left of the way of the motorcycle
        over = .2 * self.angle * (self.flaw == "upright") * 6 / math.pi
        self.rows.append([*row, over, SEAT[1], SEAT[2] + .70, math.sin(aside), -math.cos(aside), 0])

    def path(self, after):
        now = super().path(0)[0]
        self.frame += 1
        return [[self.frame, round(1000 * self.time), *now[2:]]]

    def answer(self, *words, patience=20):
        if words == ("path",):
            return {"count": self.frame + 1}
        if words[:2] == ("people", "bars"):
            after = int(words[2])
            kept = [row for row in self.rows if row[0] > after and not (self.flaw == "gaps" and row[0] % 90 == 0)]
            return {"ok": True, "count": len(self.rows), "frames": kept[:60]}
        row = super().answer(*words, patience=patience)
        if words == ("people",):
            way = math.radians(self.course)
            row["motorcycle"] = None if self.flaw == "none" else dict(
                m=math.dist(self.bike, self.where), place=[*self.bike, 0], right=[math.cos(way), math.sin(way), 0])
        if words == ("arms", "inputs") and self.offered():
            row = {"ok": True, "action": 1, "offers": [{"function": 158, "disabled": self.flaw in ("loaded", "pushes")}]}
        if words == ("pad", "status"):
            row["buttons"] = 0x10 * (self.sticks_down is not None and self.time - self.sticks_down > .2 and self.flaw != "loaded")
        if words == ("menu",) and (self.opened or self.flaw == "tap" and self.sticks_down is not None):
            row["pages"] = ["ring terminal"]
        if words == ("vr", "status"):
            offer = "none" if not self.offered() else "disabled" if self.flaw in ("refused", "board_on") else "motorcycle"
            row.update(first_person=self.flaw != "screen" or self.sticks_down is None, flat_or_fading=self.flat, ride_offer=offer, ride_disabled_reason=5 if offer == "disabled" else None,
                       handlebar=dict(left=self.on_bar[0], right=self.on_bar[1]),
                       vehicle_fade=dict(driver=dict(camera_set=0 if not self.driving else 182 if self.truck else 181)))
        if words == ("arms",):
            row["held"] = dict(row.get("held") or {}, action=14 if self.driving else 1)
        return row
