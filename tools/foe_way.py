"""The way to somebody who can be struck, and a crate thrown at him: no scene has anybody within reach of where it begins (issue 84)."""
import math

from figures_way import ROUND, STUCK, row, toward
from human_motion import REST
from human_ride import apart, heading
from human_throw import OPENS, SECONDS, THROWS

# Metres on the map. READ from two pictures of his map and from his way in S008 (recording, 12:38 to 16:34), which no run has
# gone yet: it may be 200 m off. Whoever is there comes up to the player by himself. The list of the game names people within 15 m.
CAMPS = {"open-ground": (-2800.0, -1400.0)}
ASIDE, NEAR = 80, 4        # metres: round the place, where the search goes on, and from a point that counts as reached
SEARCH, FIGHT = 360, 90    # seconds at most
STEP, NECK = .3, 25        # seconds of walking between two looks, and degrees that the neck turns: the thumb turns 45 at a time
THROWS_AT = 3              # metres from him: a crate of 6 m/s from the shoulder is on the ground after 3.5


def turned(pose, yaw):
    """A pose of the room for somebody who has turned that far to the left."""
    (x, y, z, turn, *lean), a = pose, math.radians(yaw)
    return x * math.cos(a) + z * math.sin(a), y, z * math.cos(a) - x * math.sin(a), turn + yaw, *lean


class Hunt:
    def __init__(self, stage, person):
        self.stage, self.person, self.lines, self.way = stage, person, [], []
        stage.note(way=self.way, lines=self.lines)

    def on_foot(self):
        stage = self.stage
        action = lambda: (stage.ask("arms").get("held") or {}).get("action")
        if action() == 14:
            stage.press("x", 180)
        stage.until("on foot in first person", lambda: action() == 1 and stage.ask("vr", "status").get("state") == stage.ready, 15)
        stage.ask("path", "start")
        stage.pause(.5)

    def somebody(self): return self.stage.ask("fists", "status").get("nearest")

    def said(self): return self.stage.ask("arms")["cargo"].get("throws") or {}

    def face(self, place, side=0):
        """Turns by the thumb until the neck can do the rest, and gives that rest in degrees."""
        for _ in range(9):
            now = row(self.stage)
            off = apart(heading(*now[14:16]), toward(now, place) + side)
            if abs(off) <= NECK:
                return off
            self.person.act(.2, turn=(-math.copysign(1, off), 0))
            self.person.act(.3, turn=(0, 0))
        return self.stage.unknown(f"the view did not come round to {place}")

    def look(self, yaw): return 0, *REST["head"][1:3], yaw, *REST["head"][4:]

    def go(self, place, ends):
        """Walks there and round what stands in the way, until the game names somebody. Gives where that one is."""
        stage, side, since, last = self.stage, 0, self.stage.clock(), row(self.stage)
        while not (him := self.somebody()) and stage.clock() < ends and math.dist((now := row(stage))[20:22], place) > NEAR:
            if stage.clock() - since > STUCK:
                side = 0 if math.dist(now[20:22], last[20:22]) > STUCK else -ROUND if side > 0 else ROUND
                last, since = now, stage.clock()
            self.person.act(STEP, head=self.look(self.face(place, side)), walk=(0, 1))
        self.person.act(.2, walk=(0, 0))
        self.way.append(dict(to=place, at=[round(v, 1) for v in row(stage)[20:23]], him=him))
        return him

    def search(self):
        """To the camp of this scene and round it. Another scene has its people where it begins."""
        ends = self.stage.clock() + SEARCH
        x, y = CAMPS.get(self.stage.context.get("scene"), row(self.stage)[20:22])
        for place in ((x, y), (x + ASIDE, y), (x, y + ASIDE), (x - ASIDE, y), (x, y - ASIDE)):
            if him := self.go(place, ends):
                return him
        return None

    def armed(self):
        """A crate from the back in the right hand."""
        holds = lambda: (self.stage.ask("arms").get("held") or {}).get("cargo_right")
        if not holds():
            self.stage.ask("arms", "drop")
            self.person.act(1.2, r=REST["r"], fist_r=(1, 0))
        return holds()

    def bare(self):
        """The game says that nothing is left on him. While a hit holds him the mod reads no cargo, which says nothing."""
        now = self.stage.ask("arms", "cargo")
        return now.get("ok") and not now["back"]

    def throw(self, him):
        yaw, told = self.face(him), self.said().get("told", 0)
        start, end = (turned(pose, yaw) for pose in THROWS["ahead"])
        self.person.act(.35, head=self.look(yaw), r=start, fist_r=(1, 0))
        self.person.act(SECONDS, r=end, fist_r=(0, 0), late=OPENS, close=.04)
        ends = self.stage.clock() + 3
        while self.said().get("told", 0) == told and self.stage.clock() < ends:
            self.person.act(.2)
        if self.said().get("told", 0) > told:
            self.lines.append(self.said()["last"])
            self.stage.look(f"thrown-{len(self.lines)}")

    def fight(self):
        """Goes up to the nearest and throws, until a crate has struck, none is left, or time is up."""
        stage, person = self.stage, self.person
        ends = stage.clock() + FIGHT
        while stage.clock() < ends and not any("struck somebody" in line for line in self.lines):
            if not self.armed():
                if self.bare():
                    break
                continue  # a hit holds his hands
            if not (him := self.somebody()):
                person.act(.5, walk=(0, 0))
            elif math.dist(row(stage)[20:22], him[:2]) > THROWS_AT:
                person.act(STEP, head=self.look(self.face(him)), walk=(0, 1))
            else:
                person.act(.05, walk=(0, 0))
                self.throw(him)
