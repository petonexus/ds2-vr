"""Head and hands that move like a person's, for the trials that a robot passes and a player does not.

A person never stands still, misses by a centimetre or two, speeds up and slows down, closes the index finger with the fist and
walks meanwhile. Everything comes from a seed and the time since the start, so a failure can be repeated.
"""
import math
import random

STEP = .014  # seconds between two poses: the simulator takes a batch per frame of 11 ms
HAND = (.010, .020), (2, 4)  # metres and degrees that a hand strays at its worst
HEAD = (.006, .012), (1, 2)
REST = {"head": (0, 1.7, 0, 0, -4, 0), "l": (-.24, 1.0, -.16, 8, 25, 0), "r": (.24, 1.0, -.16, -8, 25, 0)}  # arms hanging


def smooth(u):
    """The part of a reach that is done at the part u of its time: slow, fast, slow (minimum jerk)."""
    u = max(0.0, min(1.0, u))
    return u * u * u * (10 - 15 * u + 6 * u * u)


def between(a, b, u):
    return tuple(p + (q - p) * smooth(u) for p, q in zip(a, b))


class Tremor:
    """A smooth wander of a pose: slow sines on every axis, whose worst in ten seconds is the size drawn from the seed."""

    def __init__(self, rng, size):
        self.waves = [[(rng.uniform(.25, 1.6), rng.uniform(0, math.tau), rng.uniform(.4, 1)) for _ in range(3)] for _ in range(6)]
        self.scale = 1, 1
        worst = [max(math.hypot(*self.at(n / 50)[part]) for n in range(500)) for part in (slice(3), slice(3, 6))]
        self.scale = tuple(rng.uniform(*limits) / most for limits, most in zip(size, worst))

    def at(self, t):
        raw = [sum(high * math.sin(math.tau * rate * t + phase) for rate, phase, high in waves) for waves in self.waves]
        return tuple(value * self.scale[i // 3] for i, value in enumerate(raw))


def ypr(right, up, back):
    """The simulator's yaw, pitch and roll of a pose whose own x, y and z axes point there (its quat_from_ypr: about +Y, then +X,
    then -Z)."""
    pitch = math.asin(max(-1, min(1, -back[1])))
    return math.degrees(math.atan2(back[0], back[2])), math.degrees(pitch), math.degrees(math.atan2(-right[1], up[1]))


def unit(v):
    size = math.hypot(*v)
    return tuple(c / size for c in v)


def cross(a, b):
    return tuple(a[j] * b[k] - a[k] * b[j] for j, k in ((1, 2), (2, 0), (0, 1)))


def watch(hand, eyes=(0, 1.7, 0), slant=0):
    """The left grip of somebody who reads a watch: the forearm lies across the chest with the fingers to the right, risen by slant
    degrees, and the back of the hand faces the eyes. A left grip has the palm toward +X, the thumb toward -Z, the fingers toward -Y."""
    back = unit([e - h for e, h in zip(eyes, hand)])
    level = math.cos(math.radians(slant)), math.sin(math.radians(slant)), 0
    along = sum(a * b for a, b in zip(level, back))
    fingers = unit([a - along * b for a, b in zip(level, back)])
    x, y = tuple(-c for c in back), tuple(-c for c in fingers)
    return (*hand, *ypr(x, y, cross(x, y)))


def walk_back(stage, most=6):
    """Backwards to where the trial began, looking the way he did. One that ends over half a metre away has the save loaded again, which
    takes half a minute and loses the scene about one time in seven."""
    def far():
        now = stage.place()
        return math.dist(stage.start[0], now[0]) if stage.start and now else 0
    stage.pause(.5)
    nearest = left = far()
    for _ in range(round(most / .2)):
        if left < .25 or left > nearest + .3:  # there, or this is not the way
            break
        stage.stick(0, -.6)
        stage.pause(.2)
        left = far()
        nearest = min(nearest, left)
    stage.stick(0, 0)
    stage.pause(.5)
    stage.note(walked_back_to_m=round(far(), 2))


class Person:
    """Head, two hands, their fists and the thumbs, driven through the stage's simulator."""

    def __init__(self, stage, seed=1, height=1.7):
        self.stage, self.rng = stage, random.Random(seed)
        self.noise = {part: Tremor(self.rng, HEAD if part == "head" else HAND) for part in ("head", "l", "r")}
        self.pose = dict(REST, head=(0, height, *REST["head"][2:]))
        self.fist = {"l": (0, 0), "r": (0, 0)}  # grip and trigger
        self.thumb = {"l": (0, 0), "r": (0, 0)}
        self.t, self.gap = 0.0, 0.0  # seconds of life so far, and the longest wait between two poses of the last act
        self.step = 0.0  # the farthest that a hand went between two poses of the last act, in metres

    def miss(self, pose):
        """Where a hand that reaches for this pose ends up: 1 to 2 cm and 2 to 4 degrees off."""
        way = unit([self.rng.gauss(0, 1) for _ in range(3)])
        lean = unit([self.rng.gauss(0, 1) for _ in range(3)])
        far, turned = self.rng.uniform(*HAND[0]), self.rng.uniform(*HAND[1])
        return tuple(p + w * s for p, w, s in zip(pose, (*way, *lean), (far,) * 3 + (turned,) * 3))

    def lines(self, pose, fist, t):
        """One batch for the simulator: this pose with the tremor of the moment, and the pressures."""
        said = []
        self.last_noise = {part: self.noise[part].at(t) for part in pose}
        for part, where in pose.items():
            x, y, z, *turn = (a + b for a, b in zip(where, self.last_noise[part]))
            numbers = f"{x:.4f} {y:.4f} {z:.4f} " + " ".join(f"{a:.2f}" for a in turn)
            said.append(f"head pose {numbers}" if part == "head" else f"hand {part} grip pose {numbers}")
        for side, (grip, trigger) in fist.items():
            said += [f"grip {side} {grip:.3f}", f"trigger {side} {trigger:.3f}"]
        return said

    def act(self, seconds, *, close=.12, late=0, watch=None, **to):
        """Moves for that long. head, l and r are the poses to arrive at; a pose may also be a function of the seconds gone by.
        fist_l and fist_r are (grip, trigger), closed together over `close` seconds after waiting `late`; walk and turn are the
        thumbs. watch(seconds) is called after every pose. A slow bench skips poses and never slows the arm down."""
        stage, start, fists = self.stage, dict(self.pose), dict(self.fist)
        poses = {part: to.pop(part) for part in ("head", "l", "r") if part in to}
        closing = {side: to.pop("fist_" + side) for side in "lr" if "fist_" + side in to}
        thumbs = {side: to.pop(name) for side, name in (("l", "walk"), ("r", "turn")) if name in to}
        if to:
            raise ValueError(f"act does not know {', '.join(to)}")
        pushed = [f"stick {side} {x} {y}" for side, (x, y) in thumbs.items() if self.thumb[side] != (x, y)]
        self.thumb.update(thumbs)
        began, last, self.gap, self.step = stage.clock(), 0.0, 0.0, 0.0
        while True:
            t = stage.clock() - began
            done = t >= seconds
            t = min(t, seconds)
            for part, where in poses.items():
                before = self.pose[part]
                self.pose[part] = tuple(where(t)) if callable(where) else between(start[part], where, t / seconds)
                if part != "head":
                    self.step = max(self.step, math.dist(before[:3], self.pose[part][:3]))
            for side, pressure in closing.items():
                self.fist[side] = between(fists[side], pressure, (t - late) / close)
            batch = [*self.lines(self.pose, self.fist, self.t + t), *pushed]
            (stage.sim if done else stage.sim_sample)(*batch)
            pushed = []
            self.gap, last = max(self.gap, t - last), t
            if watch:
                watch(t)
            if done:
                break
            wait = began + (math.floor(t / STEP + .01) + 1) * STEP - stage.clock()
            if wait > 0:
                stage.pause(wait)
        self.t += seconds

    def swing_arms(self, seconds, walk=(0, .8), rate=.9, reach=.20, fist=(.3, .1), lift=0, watch=None):
        """Walks with the arms swinging, each hand opposite to the other, and lifted that many metres when the elbows are bent."""
        def arm(side):
            x, y, z, *turn = REST[side]
            y, z = y + lift, z - lift / 2
            sign = 1 if side == "r" else -1
            return lambda t: (x, y + .04 * math.sin(math.tau * rate * t) ** 2, z + sign * reach * math.sin(math.tau * rate * t), *turn)
        self.act(.3, l=arm("l")(0), r=arm("r")(0), fist_l=fist, fist_r=fist, walk=walk)
        self.act(seconds, l=arm("l"), r=arm("r"), walk=walk, watch=watch)
