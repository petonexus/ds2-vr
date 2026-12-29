"""An edge that the game offers to climb onto, and hands that take it. `arms ledge` counts from the neutral eyes."""
import math

from human_ride import apart, heading

# On the map: a place before an edge, and the edge. In five runs of 23 December `landing` found this one by chance, 9 m from where the scene
# starts, and on 24 December not at all.
PLACES = {"slope-2": ((752.0, -540.4), (753.96, -540.74))}


def go(stage, place, near, seconds=12):
    """Walks to a place on the map, with `path` running, until the game offers a climb. Whether it does. The head stays level and ahead."""
    end, turns = stage.clock() + seconds, 0
    while not (offered := bool(stage.ask("arms", "ledge").get("offered"))) and stage.clock() < end:
        rows = [row for row in stage.ask("path", str(max(0, stage.ask("path")["count"] - 4)))["frames"] if len(row) > 28]
        if not rows:
            stage.pause(.1)
            continue
        gap = [t - p for t, p in zip(place, rows[-1][20:22])]
        if math.hypot(*gap) < near:
            break
        left = apart(heading(*rows[-1][14:16]), heading(*gap))
        if abs(left) > 25 and turns < 12:
            turns += 1
            stage.stick(0, 0)
            for push in (1, 0):
                stage.stick(push, 0, side="r")
                stage.pause(.3)
            continue
        way = math.radians(left)
        stage.stick(round(-.6 * math.sin(way), 3), round(.6 * math.cos(way), 3))
        stage.pause(.1)
    stage.stick(0, 0)
    stage.pause(.6)
    return offered


def find(stage, places=()):
    """Goes to a known edge by its places, with `path` running. Without one, or if the game offers nothing there, walks a little each way until the game offers to
    climb onto something, and stands still there."""
    for place, near in zip(places, (.4, .3)):
        if go(stage, place, near):
            break
    if (edge := stage.ask("arms", "ledge")).get("offered"):
        return edge
    for _ in range(8):
        stage.stick(0, 0.5)
        end = stage.clock() + 2
        while stage.clock() < end and not stage.ask("arms", "ledge").get("offered"):
            stage.pause(0.2)
        stage.stick(0, 0)
        stage.pause(0.6)
        if (edge := stage.ask("arms", "ledge")).get("offered"):
            return edge
        for push in (1, 0):
            stage.stick(push, 0, side="r")
            stage.pause(0.3)
    stage.unknown("the game offers nothing to climb near the start of this scene")


class Edge:
    """Hands on the edge before the player, a shoulder's width apart, and a look at it."""

    def __init__(self, stage):
        self.stage, self.neutral, self.hands = stage, 1.7, {}

    def say(self):
        return self.stage.ask("arms", "ledge")

    def offered(self, seconds):
        return self.wait(lambda: self.say().get("offered"), seconds) is not None

    def holding(self):
        return self.say().get("holding")

    def climbing(self):
        return bool(self.say().get("climbing"))

    def wait(self, test, seconds):
        """The seconds until that is so, or nothing."""
        began = self.stage.clock()
        while not test():
            if self.stage.clock() - began > seconds:
                return None
            self.stage.pause(.05)
        return round(self.stage.clock() - began, 2)

    def put(self, side, down=0.0):
        """The thumb is up, as he reaches for it."""
        x, y, z = self.hands[side]
        self.stage.sim(f"hand {side} grip pose {x:.3f} {y - down:.3f} {z:.3f} 0 60 0", f"hand {side} valid on")

    def near(self, sides, short):
        """Open hands, so many metres short of the edge."""
        self.neutral = self.stage.neutral_height()  # every start of VR centres anew
        x, y, z = self.say()["grip"]
        for side in sides:
            self.hands[side] = x + (.17 if side == "r" else -.17), self.neutral + y, z + .03 + short
            self.stage.sim(f"grip {side} 0")
            self.put(side)
        return x, y, z

    def close(self, sides, short=0.0, rest=.4):
        """Open hands go to the edge, or so many metres short of it, and close there. The head looks at them. A gun's hand has to pull soon."""
        x, y, z = self.near(sides, short)
        self.stage.head(y=self.neutral, pitch=max(-60, min(40, math.degrees(math.atan2(y, math.hypot(x, z))))))
        self.stage.pause(.4)
        self.stage.sim(*(f"grip {side} 1" for side in sides))
        self.stage.pause(rest)

    def pull(self, sides, metres=.25, rest=.5):
        """What the mod and the game said on the way down: hands on the edge, the offer, the climb."""
        said = []
        for step in range(1, 11):
            for side in sides:
                self.put(side, metres * step / 10)
            self.stage.pause(.04)
            now = self.say()
            said.append((now.get("holding"), bool(now.get("offered")), bool(now.get("climbing"))))
        self.stage.pause(rest)
        return said

    def open(self):
        self.stage.sim("grip l 0", "grip r 0")
        self.stage.hands()
        self.hands = {}
