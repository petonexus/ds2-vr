"""A rifle in two hands that are never still: where the hands point it, where its dot stands and where its bullet goes."""
import math

from ammo_weapon import AmmoWeapon
from body_measure import camera, point
from human_motion import REST, Person, cross, unit

RIGHT = (.08, 1.34, -.20, 0, 90, 0)  # the firing grip; at this pitch the gun points ahead
FRONT = (.07, 1.35, -.50, 0, 90, 0)  # the fore-end, 30 cm down the barrel
MODEL = 158


def degrees(a, b):
    return math.degrees(math.acos(max(-1, min(1, sum(p * q for p, q in zip(unit(a), unit(b)))))))


def carried(v, a, b):
    """The direction v after the shortest turn that takes direction a to direction b."""
    a, b = unit(a), unit(b)
    axis, cosine = cross(a, b), sum(p * q for p, q in zip(a, b))
    w = cross(axis, v)
    return tuple(p + q + r / (1 + cosine) for p, q, r in zip(v, w, cross(axis, w)))


class Rifle:
    LIMIT, HANDS = 2, 6  # degrees between dot, barrel and bullet; and between the barrel and the line of two moving hands

    def __init__(self, stage, seed=14):
        self.stage, self.person, self.shots, self.holds = stage, Person(stage, seed), [], []
        self.selection = AmmoWeapon(stage)
        stage.note(shots=self.shots, holds=self.holds)

    def draw(self):
        stage = self.stage
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.hands(left=REST["l"], right=RIGHT)
        self.selection.find(MODEL, "long")
        ammo = stage.ask("gun", "ammo")
        if not ammo.get("available") or ammo.get("loaded", 0) < 20:
            stage.unknown(f"the rifle has too few rounds for this trial: {ammo.get('loaded')}")
        self.person.pose["r"], self.person.fist["r"] = RIGHT, (1, 0)
        self.person.act(.6)

    def supporting(self):
        return bool((self.stage.ask("arms").get("retarget") or {}).get("supporting"))

    def hold(self, name):
        """What the game says of the support after a moment."""
        self.person.act(.5)
        self.holds.append(dict(when=name, supporting=self.supporting()))

    def take(self):
        """The left hand comes up from the hip and closes as it arrives, a centimetre or two beside the mark."""
        self.person.act(.45, l=self.person.miss(FRONT), fist_l=(1, .6), late=.30, close=.12)

    def lose_left(self, seconds=.15):
        """The headset loses the left controller behind the gun for a moment. The hand never opens."""
        self.stage.sim("hand l valid off")
        self.person.act(seconds)
        self.stage.sim("hand l valid on")

    def shoot(self, name, **meanwhile):
        """One short pull, and the three directions of its bullet, all in the axes of the neutral view."""
        stage, poses = self.stage, {}

        def collect(_):
            now = (stage.ask("arms").get("retarget") or {}).get("current") or {}
            if now.get("gun_axis"):
                hands = (self.person.pose[side][:3] for side in "lr")
                poses[now["input_tick"]] = now["gun_axis"], [a - b for a, b in zip(*hands)]

        stage.ask("gun", "rays", "start")
        self.person.act(.5, watch=collect, **meanwhile)
        # A gun in one hand first has to come to aim, which takes the game a moment under the pulled trigger.
        self.person.act(.10 if self.supporting() else .45, fist_r=(1, 1), close=.04, watch=collect)
        self.person.act(.25, fist_r=(1, 0), close=.04, watch=collect)
        frame = camera(stage)["frame"]
        self.person.act(.35)
        records = stage.ask("gun", "rays").get("records") or []
        row = dict(shot=name, dot=bool(records and records[0].get("sight")), supported=bool(records and records[0].get("supported")))
        self.shots.append(row)
        if not records or not poses:
            if len(self.shots) == 1:
                stage.unknown("the one-hand baseline is missing its bullet or barrel sample")
            return
        shot, ahead, up = records[0], frame[14:17], frame[17:20]
        velocity = point(stage, shot.get("velocity_world"), "velocity of the bullet")
        bullet = unit([sum(a * b for a, b in zip(velocity, axis)) for axis in (cross(ahead, up), up, [-c for c in ahead])])
        tick = min(poses, key=lambda t: abs(t - shot["input"]))
        barrel, hands = poses[tick]
        row.update(bullet=[round(c, 4) for c in bullet], barrel=[round(c, 4) for c in barrel], late_ms=tick - shot["input"])
        if row["dot"]:
            sight = shot["sight"]
            row["dot_off"] = round(degrees([a - b for a, b in zip(sight["point"], sight["grip"]["p"])], bullet), 2)
        if len(self.shots) == 1:
            stage.expect(not row["supported"], "the baseline shot is taken without left-hand support")
            self.rest = barrel, bullet  # one hand: the way this model's bullets leave its grip
        row["barrel_off"] = round(degrees(carried(self.rest[1], self.rest[0], barrel), bullet), 2)
        if row["supported"]:
            # As the player holds them: the mod reports them in the axes of the body, which turns with the head.
            row["hands_off"] = round(degrees(hands, barrel), 2)

    def verdict(self):
        stage = self.stage
        for hold in self.holds:
            stage.expect(hold["supporting"], f"{hold['when']}: the left hand holds the rifle: {self.holds}")
        if silent := [row["shot"] for row in self.shots if "bullet" not in row]:
            stage.unknown(f"no bullet was recorded for {silent}")
        for index, row in enumerate(self.shots):
            stage.expect(row["dot"], f"{row['shot']}: the dot is there as the bullet leaves")
            stage.expect(row["dot_off"] <= self.LIMIT, f"{row['shot']}: the dot stands where the bullet goes, not {row['dot_off']} degrees off")
            stage.expect(row["barrel_off"] <= self.LIMIT, f"{row['shot']}: the bullet leaves along the barrel, not {row['barrel_off']} degrees off")
            if index:
                stage.expect(row["supported"], f"{row['shot']}: the shot records left-hand support")
                stage.expect(row["hands_off"] <= self.HANDS, f"{row['shot']}: the barrel follows both hands, not {row['hands_off']} degrees off")

    def away(self):
        try:
            self.stage.sim("input clear", "hand l valid on")
            self.stage.ask("gun", "rays", "stop")
            self.selection.restore()
        finally:
            self.stage.sim("input clear")
            self.stage.weapon(False)
