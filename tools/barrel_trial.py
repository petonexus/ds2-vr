"""A left hand that closes on the barrel of a long gun from several sides: what holds, what the aim does, and a picture of each."""
import math

from ammo_weapon import AmmoWeapon
from human_gun import degrees

RIGHT = (.08, 1.34, 0)  # close to the body: with the gun held out, the left arm ends short of the barrel
AWAY = (-.25, 1.10, -.10, 0, 60, 0)
FIRING = (*RIGHT, 0, 90, 0)
# The barrel of model 158 runs 6 cm over the firing grip and its own left hand is at 39 cm. Its sight, which ended 34 cm ahead, is
# hidden while the hands aim, so a hand from above may close where that was ("near"). For each case: where the left hand closes, off
# a point 6 cm over that grip; how it is turned; whether it takes the barrel, the game's own place (False) or nothing (None); and
# how it moves while closed.
SIDES = {"above": ((-.01, .06, -.42), (-130, 0, 90), True, (0, .06, 0)), "near": ((-.01, .06, -.30), (-130, 0, 90), True, (0, .04, 0)),
         "left": ((-.07, 0, -.34), (0, 115, 0), True, (-.06, 0, 0)),
         "below": ((-.02, -.04, -.36), (50, 0, -90), False, (0, .06, 0)), "far": ((-.30, .20, -.34), (0, 115, 0), None, (0, 0, 0))}


def both(stage, off, turn, yaw=0, right=RIGHT):
    """Both hands, turned together to the left by `yaw` degrees around the firing grip, as one turns the whole gun."""
    a, (x, y, z) = math.radians(yaw), off
    at = right[0] + x * math.cos(a) + z * math.sin(a), right[1] + .06 + y, right[2] - x * math.sin(a) + z * math.cos(a)
    stage.hands(left=(*(round(v, 3) for v in at), turn[0] + yaw, *turn[1:]), right=(*right, yaw, 90, 0))


def read(stage):
    held = stage.ask("arms").get("retarget") or {}
    now = held.get("current") or {}
    if not now.get("gun_axis"):
        stage.unknown("the arms draw no gun")
    return dict(supporting=held.get("supporting"), barrel=held.get("barrel_hold"), place=held.get("support_hold"), axis=now["gun_axis"],
                left=now.get("left"), left_grip=now.get("left_grip"), own=now.get("own"))


def draw(stage):
    """Model 158 in the right hand, aimed once with that hand alone: the game tells where the barrel is only while it aims."""
    selection = AmmoWeapon(stage)
    if not stage.weapon(True):
        stage.unknown("the game drew no weapon")
    stage.hands(left=AWAY, right=FIRING)
    selection.find(158, "long")
    stage.sim("trigger l 1")
    stage.pause(1)
    stage.sim("trigger l 0")
    stage.pause(.5)
    return selection


def hold(stage, name):
    """One side: the open hand, the first moments of the closed one, the closed one at rest, and the same after it has moved."""
    off, turn, _, move = SIDES[name]
    stage.head(0, -34)
    both(stage, off, turn)
    stage.pause(.5)
    row = dict(open=read(stage))
    stage.sim("grip l 1")
    row["closing"] = [read(stage) for _ in range(6)]
    stage.pause(.6)
    row["closed"] = read(stage)
    stage.look(name)
    both(stage, [a + b for a, b in zip(off, move)], turn)
    stage.pause(.6)
    row["moved"] = read(stage)
    if name != "far":  # the head stays over the body, which follows it: the gun shows its sides instead
        for side, yaw, right in (("left", 50, (.12, 1.36, -.14)), ("right", -50, (-.18, 1.36, -.02))):
            both(stage, off, turn, yaw, right)
            stage.head(yaw / 3, -34)
            stage.pause(.5)
            row[f"{side} side"] = read(stage)
            stage.look(f"{name}-{side}-side")
    stage.sim("grip l 0")
    stage.hands(left=AWAY, right=FIRING)
    stage.pause(.6)
    return row


def check(stage, name, row):
    on_barrel, before, closed = SIDES[name][2], row["open"]["axis"], row["closed"]
    row["jump"] = jump = round(max(degrees(before, one["axis"]) for one in (*row["closing"], closed)), 2)
    row["steer"] = steer = round(degrees(before, row["moved"]["axis"]), 2)
    stage.expect(closed["supporting"] is (on_barrel is not None), f"{name}: the hand holds the gun, and nothing in the air")
    stage.expect(bool(closed["barrel"]) is bool(on_barrel), f"{name}: by the barrel, or at the game's own place: {closed['barrel']}")
    if on_barrel:
        stage.expect(jump < .5, f"{name}: the gun does not turn when the hand closes: {jump} degrees")
        stage.expect(5 < steer < 14, f"{name}: 6 cm of the hand after that turn it: {steer} degrees")
