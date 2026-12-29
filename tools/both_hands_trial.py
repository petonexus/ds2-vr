"""Hands that hold a ladder's preview in the simulator: one that rolls or tips about its own aim, and both on one line."""
import math

from human_motion import cross, unit, ypr
from placement_commit import RIGHT_TRIGGER
from placement_trial import LADDER_MODELS
from stage import AIM_PITCH

HAND = .25, 1.35, -.3  # where stage.point holds the right one


def one_hand(at, roll=0, tip=0, hand=HAND):
    """The right grip whose aim points `at`, turned about that aim by `roll` degrees and tipped up by `tip`. The place stays."""
    x, y, z = (a - b for a, b in zip(at, hand))
    pitch, level = math.atan2(y, math.hypot(x, z)) + math.radians(tip), math.hypot(x, z)
    back = -math.cos(pitch) * x / level, -math.sin(pitch), -math.cos(pitch) * z / level
    right = unit(cross((0, 1, 0), back))
    up = cross(back, right)
    c, s = math.cos(math.radians(roll)), math.sin(math.radians(roll))
    right, up = [c * a - s * b for a, b in zip(right, up)], [s * a + c * b for a, b in zip(right, up)]
    c, s = math.cos(math.radians(-AIM_PITCH)), math.sin(math.radians(-AIM_PITCH))  # from the aim back to the grip
    return (*hand, *ypr(right, [c * a + s * b for a, b in zip(up, back)], [c * b - s * a for a, b in zip(up, back)]))


def both_hands(at, apart=.4, ahead=.39, height=1.35):
    """Both grips on one line from a middle before the chest to `at`: the left one near him, the right one far."""
    level = math.hypot(at[0], at[2])
    middle = at[0] / level * ahead, height, at[2] / level * ahead
    way = unit([a - m for a, m in zip(at, middle)])
    near, far = ([round(m + side * apart / 2 * w, 4) for m, w in zip(middle, way)] for side in (-1, 1))
    return {"left": (*near, 0, 70, 0), "right": (*far, 0, 70, 0)}


def turned(before, after):
    """How far the preview went, in metres, and by how many degrees its right, forward and up have turned."""
    angle = lambda a, b: round(math.degrees(math.acos(max(-1, min(1, sum(p * q for p, q in zip(a, b)))))), 1)
    return {"metres": round(math.dist(before["preview_position"], after["preview_position"]), 3),
            "degrees": [angle(a, b) for a, b in zip(before["preview_axes"], after["preview_axes"])]}


def look(stage, name):
    """The preview as it now is, with a picture."""
    stage.pause(.7)
    now = stage.ask("gun", "placement").get("placement") or {}
    stage.picture(f"ladder-{name}")
    return {key: now.get(key) for key in ("preview_position", "preview_axes", "restriction_mask", "checks_weapon_readiness")}


def hold_and_open(build, target):
    """Both hands close on the ladder, the left one opens with its trigger, and then the right one."""
    stage = build.stage
    build.quiet = build.controls()
    stage.hands(**both_hands(target))
    stage.sim("grip l 1", "grip r 1")
    stage.pause(.6)
    build.aimed = stage.until("the preview between both hands", build.preview, 3)
    if build.aimed.get("checks_weapon_readiness") is not True:
        stage.unknown("the game does not accept the spot that both hands point at")
    open_one_by_one(build)


def open_one_by_one(build):
    """The left hand opens, with its trigger, and the spot stays. The right one lays the ladder."""
    stage = build.stage
    stage.sim("grip l 0", "trigger l 0")
    stage.pause(.3)
    kept = build.preview()
    stage.note(one_open_hand=kept)
    stage.expect(kept and math.dist(kept["preview_position"], build.aimed["preview_position"]) <= .05,
                 "with one hand open the preview stays where it was")
    stage.expect(build.proof()["submitted"] == 0 and not build.uses_after(build.quiet), "and nothing is laid")
    stage.sim("grip r 0")
    stage.pause(.6)


def beside(target):
    """The spot, and others round the player and higher or lower. The long ladder needs more room than the short one that found it."""
    x, y, z = target
    for degrees, up in ((0, 0), (12, 0), (-12, 0), (24, 0), (-24, 0), (0, .3), (0, -.3), (36, 0), (-36, 0)):
        c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        yield c * x + s * z, y + up, c * z - s * x


def grips_alone(build, target):
    """No trigger at any time: closing both hands shows the ladder, their way apart changes its length, and letting go lays it."""
    stage = build.stage
    stage.sim("trigger l 0", "grip l 0", "grip r 0")
    stage.hands(**both_hands(target))
    stage.pause(.9)
    stage.expect(not build.preview(), "with both hands open and no trigger there is no preview")
    build.quiet = build.controls()
    stage.sim("grip l 1", "grip r 1")
    first = stage.until("the preview between two closed hands, with no trigger", build.preview, 3)
    build.lengths = [first.get("ladder_variant")]
    for tried, at in enumerate(beside(target), 1):
        stage.hands(**both_hands(at, apart=.2 if build.lengths[0] else .6))
        stage.pause(1)
        build.aimed = build.preview()
        stage.expect(build.aimed, "it stands while the hands go apart or together")
        if build.aimed.get("checks_weapon_readiness") is True:
            break
    build.lengths.append(build.aimed.get("ladder_variant"))
    stage.note(lengths=build.lengths, spots_tried=tried)
    if build.aimed.get("checks_weapon_readiness") is not True:
        stage.unknown("the game does not accept the spot that both hands point at")
    # The receipt is for one preview. The one that was watched went with the finger, and the ladder of S110 was laid unseen.
    if not build.proof("watch").get("watching"):
        stage.unknown("the native construction proof could not follow the preview between both hands")
    open_one_by_one(build)


def left_alone(build, target):
    """The right hand carries the ladder and points, open. The left one closes on it: that shows it, and letting go lays it."""
    stage = build.stage
    right = one_hand(target)
    stage.sim("trigger l 0", "grip l 0", "grip r 0")
    stage.hands(left=(right[0] - .22, right[1] - .1, right[2] + .02, 0, 70, 0), right=right)  # as low as his was: 45 cm under the eyes
    stage.pause(.9)
    stage.expect(not build.preview(), "with both hands open and no trigger there is no preview")
    build.quiet = build.controls()
    stage.sim("grip l 1")
    build.aimed = stage.until("the preview as the left hand closes on the ladder, with no trigger", build.preview, 3)
    look(stage, "left-hand-on-it")
    build.aimed = build.preview()
    stage.expect(build.aimed, "it stands while that hand stays on it")
    if build.aimed.get("checks_weapon_readiness") is not True:
        stage.unknown("the game does not accept the spot that the right hand points at")
    if not build.proof("watch").get("watching"):
        stage.unknown("the native construction proof could not follow the preview of the left hand")
    stage.expect(build.proof()["submitted"] == 0 and not build.uses_after(build.quiet), "and nothing is laid by then")
    stage.sim("grip l 0")
    stage.pause(.6)


def since_the_wheel(stage, wheel):
    """The right grip takes a ladder from the wheel and never opens. The left one closes on it at once, which shows it, and closes again after
    it opened. Nothing is laid by then, for the right hand holds on."""
    def preview():
        seen = stage.ask("gun", "placement").get("placement") or {}
        return seen.get("visible") and seen.get("preview_position")
    page = wheel.open((0, -1))
    index = next((i for i, model in enumerate(page["models"]) if model in LADDER_MODELS), None)
    wheel.leave()
    if index is None:
        stage.unknown(f"no ladder among the tools: {page['models']}")
    wheel.grips(index, (0, -1), keeps=True)
    ground = 0, 0, -2.5
    right = one_hand(ground)
    on_it, off_it = (right[0] - .22, right[1] - .1, right[2] + .02, 0, 70, 0), (right[0] - .5, right[1] - .5, right[2] + .2, 0, 70, 0)
    stage.hands(left=off_it, right=right)
    stage.pause(1)
    stage.expect(not preview(), "a hand that holds on since the wheel shows no preview")
    for go in ("first", "second"):
        stage.hands(left=on_it, right=right)
        stage.pause(.2)
        stage.sim("grip l 1")
        stage.until(f"the preview as the left hand closes for the {go} time, with the right one closed since the wheel", preview, 3)
        stage.picture(f"since-the-wheel-{go}")
        stage.sim("grip l 0")
        stage.hands(left=off_it, right=right)
        stage.until("no preview once the left hand has been open for a while", lambda: not preview(), 4)
    stage.expect(wheel.held() in LADDER_MODELS, "the ladder is still in his hand")


def laid_by_grips(stage, build):
    laid(stage, build)
    stage.expect(None not in build.lengths and build.lengths[0] != build.lengths[1], f"and it has the other length by their way ({build.lengths})")


def laid(stage, build):
    aimed, built = build.aimed["preview_position"], build.proof()["entity_position"]
    events = build.changes_after(build.quiet) or []
    stage.note(both_hands_error_m=math.dist(aimed, built))
    stage.expect(not any(event[1] & RIGHT_TRIGGER for event in events), "the right trigger was never pulled")
    stage.expect(math.dist(aimed, built) <= .08, "the ladder lies within 8 cm of the spot that both hands held")
