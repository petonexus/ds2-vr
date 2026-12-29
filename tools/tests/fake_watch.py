"""Games with View on a finger at the watch, an arrow to the goal, and a mark on the trigger, for the trials of watch_trial."""
import math

import stage as stages
from fake_actions import ActionPlayer
from fake_gates import GatePlayer
from fake_menu import MenuPlayer
from fake_player import rotate, turned
from watch_trial import EAR, LOOK, ORDERS, VIEW, X


def gap(left, right):
    """Metres from the finger of the right grip to the watch of the left one, as core::WristTouch measures them."""
    ways = [rotate(turned(*pose[3:]), way) for pose, way in ((left, (-.05, .03, 0)), (right, (0, -.10, -.03)))]
    return math.dist(*([p + w for p, w in zip(pose, way)] for pose, way in zip((left, right), ways)))


class TouchPlayer(MenuPlayer):
    """Its menu takes a finger on the watch for View. `fault`: "carried" also counts the touch that opened the menu, "again" presses on
    and on, "start" shuts the menu, "deaf" does nothing, "eager" presses with a trigger down too, "sticks" never lets go, "bare" has no
    label."""

    def __init__(self, fault=None):
        super().__init__()
        self.fault, self.on, self.away, self.busy, self.since, self.grip, self.pressed = fault, False, False, False, 0.0, None, []
        self.stage.context = {}
        self.stage.sim_sample.side_effect = self.stage.sim.side_effect = self.moves
        self.stage.picture.side_effect = lambda name, full=False: self.record()

    def moves(self, *lines):
        self.wait(.011)
        for words in (line.split() for line in lines):
            if words[:4] == ["hand", "l", "grip", "pose"]:
                self.grip = [float(word) for word in words[4:]]
            elif words[:2] == ["trigger", "l"]:
                self.busy = float(words[2]) > .1
            elif words[:4] == ["hand", "r", "grip", "pose"]:
                on = bool(self.grip) and gap(self.grip, [float(word) for word in words[4:]]) < .07
                self.since, self.on, self.away = self.since if on == self.on else self.time, on, self.away or not on or self.fault == "carried"
        if self.busy and self.fault != "eager":
            self.away = False  # the finger has to come anew
        if not self.open:
            self.away = False
            MenuPlayer.sim(self, *lines)
        elif self.on and self.away and self.time - self.since > .1 and self.fault != "deaf":
            self.pressed.append(self.time)
            self.away, self.since = self.fault == "again", self.time + .4

    def record(self):
        x, y, z = self.grip[:3]
        label = [] if self.fault == "bare" else [{"type": "quad", "sizeM": [.0667, .0222], "pose": [x, y + .05, z + .03, 0, 0, 0, 1]}]
        return {"handL": {"grip": self.grip}, "layers": [{"type": "quad", "sizeM": [3, 1.7], "pose": [0, 1.5, -2.5]}, *label]}

    def ask(self, *words):
        said = super().ask(*words)
        if words[0] == "pad" and self.pressed and (self.time - self.pressed[-1] < .12 or self.fault == "sticks"):
            return {"buttons": said["buttons"] | (0x10 if self.fault == "start" else VIEW)}
        return said


class ArrowPlayer(GatePlayer):
    """A goal 300 m to the north-east on a hill, on the watch of a player whose room looks to the west. `fault`: "head" an arrow that forgets the
    room, "room" one that stays while he turns, "mirror" turned the wrong way, "far" metres of another place, "shy" no arrow, "keen" one
    for a goal without a place, "wander" the mark of a later task, "inside" a goal around him, "shut" no panel. "bare" is GatePlayer's."""

    ROOM = 40  # degrees clockwise from the game's north to the room's front

    def __init__(self, fault=None):
        super().__init__("bare" if fault == "keen" else fault)
        self.wrong, self.yaw, self.left = fault, 0, stages.REST["l"]
        self.stage.head.side_effect = lambda yaw=0, pitch=0, **_: setattr(self, "yaw", yaw)
        place = [2, 3, 1.7] if fault == "inside" else [212, 212, 40]
        self.rows = [] if self.fault == "bare" else [{"kind": 3, "category": 1, "task": -1, "place": place, "radius": 20 if fault == "inside" else 0},
                                                     {"kind": 3, "category": 1, "task": 1, "place": [-5, 9, 0], "radius": 0},
                                                     {"kind": 1, "category": 1, "task": -1, "place": [1, 5, 0], "radius": 0}]

    def hands(self, left=stages.REST["l"], right=stages.REST["r"]):
        self.left = left

    def panel(self):
        """Clockwise from the room's front."""
        return math.radians(-self.yaw)

    def picture(self, name, count=1, full=False):
        open_ = self.left != stages.REST["l"] and self.wrong != "shut"
        pose = [1.2 * math.sin(self.panel()) * .7, .85, -1.2 * math.cos(self.panel()) * .7, 0, 0, 0, 1]
        return {"head": {"pos": [0, 1.7, 0]}, "layers": [{"type": "quad", "sizeM": [ORDERS, .17], "pose": pose}] if open_ else []}

    def arrow(self):
        if self.wrong == "shy" or not self.rows and self.wrong != "keen":
            return {"shown": False, "here": False, "step": None, "metres": 0}
        if self.wrong == "inside":
            return {"shown": True, "here": True, "step": None, "metres": 0}
        x, y, _ = self.rows[self.wrong == "wander"]["place"] if self.rows else (9, 9, 9)
        turn = math.degrees(math.atan2(x, y)) - (self.ROOM if self.wrong != "head" else 0) - (math.degrees(self.panel()) if self.wrong != "room" else -LOOK[0])
        step = round((-turn if self.wrong == "mirror" else turn) / 5) % 72
        return {"shown": True, "here": False, "step": step, "metres": 640 if self.wrong == "far" else round(math.hypot(x, y, 38), -1)}

    def ask(self, *words, patience=20):
        if words == ("markers",):
            return {"ok": True, "mission": True, "used": 9, "mine": len(self.rows), "marks": [dict(row) for row in self.rows]} if self.fault != "idle" else super().ask(*words)
        if words[0] == "path":
            front = [math.sin(math.radians(self.ROOM)), math.cos(math.radians(self.ROOM)), 0]
            return {"ok": True, "count": 1, "frames": [[1, 0.0, *([0, 0, 1.7, *front, 0, 0, 1] * 2), 0, 0, 0, 0, 1, 0, 0, 0, 1]]}
        said = super().ask(*words, patience=patience)
        return {**said, "goal_arrow": self.arrow()} if words == ("vr", "status") else said


class PullPlayer(ActionPlayer):
    """A circle in which the trigger marks. `fault`: "shuts" the circle at a pull, "deaf" presses nothing, "twice" presses twice, "body" marks
    ahead of the body and not of the head, "lost" X without a mark, "taken" X that has another use, "level" a ray that no hook turns, "off"
    the mod's switch, "sky" nothing in the middle, "hidden" marks that stay hidden after the circle, "stays" ones that never go, "blind" ones that
    no frame draws, "bare" a circle without its marks, "one" a circle that one push opens, "always" one that opens with the switch off, "blunt" one that
    no push opens, "sticks" is ActionPlayer's."""

    def __init__(self, fault=None):
        super().__init__({"shuts": None, "sky": None}.get(fault, fault))
        self.wrong, self.marks, self.pulls, self.kept, self.stage.context = fault, 0, [], [], {}
        self.near, self.pushes, self.by_hand = 0, 0, False
        self.stage.sim_sample.side_effect = lambda *lines: self.sim(*lines)
        self.shut_at, self.ear, self.grip, self.drawn_marks = None, False, False, 0

    def place(self):
        yaw = 0 if self.wrong == "body" else self.looks[0]
        return [-200 * math.sin(math.radians(yaw)), 200 * math.cos(math.radians(yaw)), 5.0]

    def pause(self, seconds):
        super().pause(seconds)
        self.shut_at = None if self.far else self.shut_at if self.shut_at is not None or not self.kept else self.time

    def hands(self, left=None, right=None):
        super().hands(left, right)
        self.near = self.pushes = 0
        self.ear = left == EAR

    def shown_marks(self):
        after = self.shut_at is not None and (self.time - self.shut_at < 5 or self.wrong == "stays") and self.wrong != "hidden"
        return self.ear and self.grip or after

    def goes(self, lines):
        """The left hand's way ahead, of which every 20 cm out count as one push."""
        for line in lines:
            if line.startswith("hand l grip pose"):
                ahead = -float(line.split()[6])
                self.near = min(self.near or ahead, ahead)
                if ahead - self.near >= .2:
                    self.near, self.pushes = ahead, self.pushes + 1
                    allowed = self.by_hand or self.wrong == "always"
                    self.far |= allowed and self.wrong != "blunt" and self.pushes >= (1 if self.wrong == "one" else 2)

    def sim(self, *lines):
        super().sim(*lines)
        self.goes(lines)
        self.grip = "grip l 1" in lines or self.grip and "grip l 0" not in lines
        if "trigger r 1" in lines and self.far and self.wrong != "deaf":
            self.pulls = [self.time, self.time + .3] if self.wrong == "twice" else [self.time]
            self.marks += 1
            self.kept += [] if self.wrong == "lost" else [self.place()]
            self.far = self.wrong != "shuts"

    def ask(self, *words):
        if words[:2] == ("set", "idea.farhands"):
            self.by_hand = words[2] == "1"
            return {"ok": True}
        if words == ("farmark",):
            sky = self.wrong == "sky" or self.looks[0] and self.looks[1] > -14  # the ridge falls away to the side
            offer = "none" if self.wrong == "taken" or not self.far else "refused" if sky else "ready"
            return {"ok": True, "on": self.wrong != "off", "open": self.far, "offer": offer, "words": 44, "other": 198 if self.wrong == "taken" else 0,
                    "listed": True, "offered": 9, "turned": 9 * (self.wrong != "level"), "pressed": self.marks, "in_circle": len(self.kept) * (self.far and self.wrong != "bare"), "found": not sky,
                    "place": self.place(), "marks": 3 + 2 * len(self.kept), "mark": min([[9, 9, 9], *self.kept], key=lambda mark: math.dist(mark, self.place()))}
        if words[0] == "path":
            return {"ok": True, "count": 1, "frames": [[1, 0.0, *([0, 0, 1.7, 0, 1, 0, 0, 0, 1] * 3)]]}
        if words == ("vr", "status"):
            self.drawn_marks += self.shown_marks() and self.wrong != "blind"
            return {**super().ask(*words), "native_marks": self.shown_marks(), "ear_frames": self.drawn_marks}
        if words == ("pad", "status"):
            return {"buttons": X if any(0 <= self.time - at < .15 for at in self.pulls) else 0}
        return super().ask(*words)
