"""Where a hand has to be to take a loose piece of cargo by its handle, by an edge, or by the middle of a face (issue 133)."""
import math

from body_measure import observe_arms


def triple(point):
    return (point["x"], point["y"], point["z"])


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


class Case:
    """The box and the handle of the nearest loose piece, in the space of the palm: right, forward, up, in metres."""

    def __init__(self, hold):
        box = hold["box"]
        self.at, self.low, self.high = (triple(box[key]) for key in ("at", "low", "high"))
        self.axes = [triple(box[key]) for key in ("right", "forward", "up")]
        self.handle = triple(hold["handle_at"]) if hold["handle_at"] else (math.inf,) * 3  # not every piece has one

    def move(self, piece):
        self.at = triple(piece["at"])
        self.axes = [triple(piece[key]) for key in ("right", "forward", "up")]

    def point(self, own):
        return tuple(self.at[i] + sum(own[k] * self.axes[k][i] for k in range(3)) for i in range(3))

    def top(self):
        """The face that looks up most: its axis, which end of it, and the way out."""
        axis = max(range(3), key=lambda k: abs(self.axes[k][2]))
        end = self.high if self.axes[axis][2] > 0 else self.low
        return axis, end[axis], tuple(math.copysign(1, self.axes[axis][2]) * v for v in self.axes[axis])

    def spots(self, steps=24):
        """Points of the face that looks up, each with its way to the nearest edge along the face and to the handle."""
        axis, end, _ = self.top()
        a, b = (k for k in range(3) if k != axis)
        for i in range(steps + 1):
            for j in range(steps + 1):
                own = [0, 0, 0]
                own[axis] = end
                own[a] = self.low[a] + (self.high[a] - self.low[a]) * i / steps
                own[b] = self.low[b] + (self.high[b] - self.low[b]) * j / steps
                edge = min(own[a] - self.low[a], self.high[a] - own[a], own[b] - self.low[b], self.high[b] - own[b])
                place = self.point(own)
                yield place, edge, math.dist(place, self.handle), tuple(own)

    def out(self, place, metres):
        return tuple(p + metres * n for p, n in zip(place, self.top()[2]))

    def middle(self):
        """The spot farthest from both, or None on a face that is all edge."""
        place, edge, handle, _ = max(self.spots(), key=lambda s: min(s[1] - .06, s[2] - .26))
        return self.out(place, .02) if edge > .07 and handle > .26 else None  # 16 cm from the end of a bar of 9

    def edge(self):
        """The spot on an edge nearest to the player, away from the handle. The case remembers it."""
        spots = [s for s in self.spots() if s[1] < .001 and s[2] > .26]
        if not spots:
            return None
        place, _, _, self.taken = min(spots, key=lambda s: math.hypot(s[0][0] - .2, s[0][1]))
        return self.out(place, .02)

    def turned(self, piece):
        """Degrees between how it lay and how it is now, at the axis that turned most."""
        return max(math.degrees(math.acos(max(-1, min(1, dot(axis, triple(piece[key])))))) for axis, key in zip(self.axes, ("right", "forward", "up")))


def measured(stage, hold, key):
    """What the mod did not measure is unknown, and never zero."""
    return stage.unknown(f"the mod did not measure {key}") if hold.get(key) is None else hold[key]


def unit(v):
    return tuple(x / math.hypot(*v) for x in v)


def drawn_palm(stage, side="right"):
    """The middle of the grip of the glove that is drawn, from the bones read back after the mod's arm code (as GripOf in
    src/ds2/support_hold.cpp): 8 cm along the fingers from the wrist and 3 cm off the palm. The controller can be elsewhere."""
    arms, _ = observe_arms(stage, (1, False))
    bones = arms["written"]
    wrist, knuckle = bones["joints"][side + "_wrist"]["model"], bones["knuckles"][side]
    index, middle, little = (knuckle[k] for k in ("index", "middle", "little"))
    fingers = unit([m - w for m, w in zip(middle, wrist)])
    thumb = [i - k for i, k in zip(index, little)]
    thumb = unit([t - dot(thumb, fingers) * f for t, f in zip(thumb, fingers)])
    out = (fingers[1] * thumb[2] - fingers[2] * thumb[1], fingers[2] * thumb[0] - fingers[0] * thumb[2], fingers[0] * thumb[1] - fingers[1] * thumb[0])
    if side == "right":
        out = tuple(-x for x in out)
    return tuple(w + .08 * f + .03 * o for w, f, o in zip(wrist, fingers, out)), arms


def off_the_edge(stage, case, name):
    """Metres from the palm that is drawn to the edge that the hand took. The DLL's own `piece` says where the game drew the piece."""
    palm, arms = drawn_palm(stage)
    piece = measured(stage, arms["cargo"]["holds"]["right"], "piece")
    case.move(piece)
    grip = arms["retarget"]["current"]["right_grip"]
    off = math.dist(palm, case.point(case.taken))
    stage.note(**{name + "_palm": {"drawn": palm, "controller": grip, "arm_short_by": math.dist(palm, grip), "piece": piece, "off_the_edge": off}})
    return off


def carry(stage, palm, turn=(0, 0, 0)):
    """Brings the right palm to a point of the player's model, by what the controller missed. Returns the right hand's report."""
    at = [palm[0], palm[2], -palm[1]]  # the simulator: right, up, back
    for _ in range(3):
        stage.hands(right=(*at, *turn))
        stage.pause(.7)
        cargo = stage.ask("arms")["cargo"]
        now = cargo["right"]["palm"]
        if not now:
            stage.unknown("the palm was not tracked")
        at = [at[0] + palm[0] - now["x"], at[1] + palm[2] - now["z"], at[2] - palm[1] + now["y"]]
    return cargo["right"], cargo["holds"]["right"]


def right(stage):
    now = stage.ask("arms")
    if not (now.get("cargo") or {}).get("ready") or not now.get("held"):
        stage.broken("no active cargo hands on foot")
    return now["cargo"]["right"], now["cargo"]["holds"]["right"], now["held"]["cargo_right"]


def close(stage, name, palm):
    """Closes the open right hand there. What it did since, what it reports, and whether it holds something."""
    before = right(stage)[1]
    carry(stage, palm)
    stage.sim("grip r 1")
    stage.pause(1.6)
    hand, hold, held = right(stage)
    stage.look(name)
    did = {key: hold[key] - before[key] for key in ("by_edge", "by_handle", "refused")}
    stage.note(**{name: {"palm": palm, "did": did, "hold": hold, "held": held, "held_at": hand["held_at"], "refusal": hand["last_refusal"]}})
    return did, hold, held


def let_go(stage, handle=True):
    """Opens the hand. The case that then lies nearest to it, with a known handle if it has to be, and what the mod says of the hold."""
    stage.sim("grip r 0", "trigger r 0")
    stage.pause(1.8)
    hold = right(stage)[1]
    if not hold["box"] or (handle and not hold["handle_at"]):
        stage.broken(f"no free piece {'with a known handle ' if handle else ''}here ({hold})")
    return Case(hold), hold


def drop_with_handle(stage):
    """Lays pieces from the back on the ground, each in its own place, until one has a known handle: not every piece has one."""
    for place in (.2, -.3, .7):
        stage.hands()
        stage.pause(.5)
        stage.ask("arms", "drop")
        stage.sim("grip r 1")
        stage.head(pitch=-50, y=1.1)
        stage.hands(right=(place, .45, -.55, 0, 0, 0))
        stage.pause(1.5)
        case, hold = let_go(stage, handle=False)
        if hold["handle_at"]:
            return case
    stage.unknown("none of the first three pieces from this back has a known handle")


def swing(stage, name):
    """Swings the hand that holds a piece to and fro for two seconds. How far the piece strayed in it, against its place there at
    rest: as the game placed it, and as the mod had posed the arm for the next frame."""
    for i in range(41):
        a = i / 40 * 4 * math.pi
        stage.sim_sample(f"hand r grip pose {.25 + .15 * math.sin(a):.4f} {1.0 + .1 * math.sin(2 * a):.4f} -0.5 {30 * math.sin(a):.2f} 0 0")
        stage.pause(.05)
    hold = right(stage)[1]
    strayed = {key: measured(stage, hold, key) for key in ("strays_placed", "strays_posed")}
    stage.note(**{name + "_swing": strayed})
    return strayed
