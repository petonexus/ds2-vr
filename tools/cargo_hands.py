"""Bring either hand to a piece of cargo, on the ground, in the other hand or on a limb, and look at it (issues 70 and 133)."""
import math

from cargo_grips import let_go, right, triple
from stage import REST

FLOOR = .05  # of the controller over the player's own floor: his hand was 3 to 8 cm above it in each squeeze that took nothing
LOOK = {"left arm": (32, -60), "carrier": (-20, -65)}  # yaw and pitch of a head that looks at it; the trunk stays below 45 degrees


def cargo(stage):
    now = stage.ask("arms")
    if not (now.get("cargo") or {}).get("ready") or not now.get("held"):
        stage.broken("no active cargo hands on foot")
    return now


def bring(stage, hands, side, palm, height=None, turn=(0, 0, 0)):
    """Brings a palm to a point of the player's model, and the other hand stays: the stage sends a hand left out to its rest.
    `hands` is where both controllers are. With `height` this one stays that far over the real floor."""
    at = [palm[0], palm[2] if height is None else height, -palm[1]]
    for _ in range(3):
        hands[side] = (*at, *turn)
        stage.hands(**hands)
        stage.pause(.6)
        now = cargo(stage)["cargo"][side]["palm"] or stage.unknown(f"the {side} palm was not tracked")
        at[0] += palm[0] - now["x"]
        at[2] -= palm[1] - now["y"]
        if height is None:
            at[1] += palm[2] - now["z"]
    return at, now


def ends(stage, case, side="right"):
    """The two far ends of the piece that this hand holds, left first."""
    hold = cargo(stage)["cargo"]["holds"][side]
    case.move(hold["piece"] or stage.unknown("the mod did not see where the game placed the piece"))
    longest = max(range(3), key=lambda k: case.high[k] - case.low[k])
    own = [(low + high) / 2 for low, high in zip(case.low, case.high)]
    return sorted(case.point([end if k == longest else own[k] for k in range(3)]) for end in (case.low[longest], case.high[longest]))


def in_reach(stage, hands, case, reach=.58):
    """The end of the case in the right hand that the left arm reaches, 15 cm or more from that hand. When it reaches none, the right
    hand first turns the far end over to the left and then brings it to the chest, as a person would: a controller can go farther
    than the glove, and then nothing that the mod draws there means anything."""
    turn = (0, 0, 0)
    for step in range(4):
        now = cargo(stage)
        shoulder, palm = now["retarget"]["current"]["left"]["shoulder"], triple(now["cargo"]["right"]["palm"])
        both = ends(stage, case)
        spots = [end for end in both if math.dist(end, shoulder) < reach and math.dist(end, palm) > .15]
        if spots:
            return max(spots, key=lambda end: math.dist(end, palm))
        far = max(both, key=lambda end: math.dist(end, palm))
        to = (.15, .25, 1.15)
        if not step:
            turn = ((350 - math.degrees(math.atan2(far[1] - palm[1], far[0] - palm[0]))) % 360 - 180, 0, 0)
        else:  # the far end before the left shoulder, as far as the right arm bends
            goal = [s + d for s, d in zip(shoulder, (-.05, .36, -.30))]
            to = [max(low, min(high, p + g - e)) for p, g, e, low, high in zip(palm, goal, far, (-.05, .10, 1.0), (.40, .45, 1.45))]
        bring(stage, hands, "right", to, turn=turn)
        stage.pause(.5)
    stage.broken(f"the left arm reaches no end of the case ({both} from {shoulder})")


def drop(stage):
    """A piece from the back, let go close to the ground so that it does not roll away."""
    stage.ask("arms", "drop")
    stage.sim("grip r 1")
    stage.head(pitch=-50, y=1.1)
    hands = {"left": REST["l"], "right": (.2, .45, -.55, 0, 0, 0)}
    stage.hands(**hands)
    stage.pause(1.5)
    return let_go(stage, handle=False)[0], hands


def from_the_ground(stage):
    """The right hand takes a case that lies on the ground, bent as deep as he was, and lifts it. The case, and both hands."""
    case, hands = drop(stage)
    taken = right(stage)[0]["taken"]
    spot = case.edge() or stage.broken("no edge away from the handle")
    stage.head(pitch=-50, y=FLOOR + .62)
    controller, palm = bring(stage, hands, "right", spot, FLOOR if spot[2] < .2 else None)  # one that leans on another is higher
    stage.look("at-the-floor")
    stage.sim("grip r 1")
    stage.pause(1.6)
    hand, _, held = right(stage)
    stage.note(floor={"controller": controller, "palm": palm, "edge": spot, "refusal": hand["last_refusal"]})
    stage.expect(held and hand["taken"] == taken + 1, f"the first squeeze at the floor takes the case ({hand['last_refusal']})")
    stage.look("squeezed")
    stage.head(pitch=-48)  # both hands and the piece in the middle of the picture
    bring(stage, hands, "right", (.30, .45, 1.15))
    stage.pause(.5)
    return case, hands


def from_the_back(stage):
    stage.ask("arms", "drop")
    stage.sim("grip r 1")
    stage.pause(2)
    now = cargo(stage)
    if not now["held"]["cargo_right"]:
        stage.broken("nothing came from the back")
    return now["retarget"]["current"]["left"]


def against_arm(stage, away):
    """Takes a piece from the back and brings it to the left upper arm that is drawn, in steps, until the mod says something of it."""
    stage.hands(**away)
    arm, hands = from_the_back(stage), dict(away)
    goal = [(a + b) / 2 for a, b in zip(arm["shoulder"], arm["elbow"])]
    goal[0] -= .15
    for _ in range(8):
        held = cargo(stage)["cargo"]["right"]
        at, palm = triple(held["held_at"]), triple(held["palm"])
        bring(stage, hands, "right", [p + g - a for p, g, a in zip(palm, goal, at)])
        stage.pause(.5)
        found = cargo(stage)["cargo"]["right"]
        if found["against"]:
            stage.pause(.5)  # the hand has to rest there, and the game says whether it fits
            found = cargo(stage)["cargo"]["right"]
            break
        goal[0] += .02
    return {key: found[key] for key in ("held_id", "palm", "held_at", "against", "fits", "rests", "put_on", "off_body")}


def open_hand(stage):
    """Opens the right hand. How many seconds the game took to empty it, whether it still holds the piece after eight, and what the
    mod says of the hand on the way, once every half second."""
    stage.sim("grip r 0", "trigger r 0")
    began, path = stage.clock(), []
    while (now := cargo(stage))["held"]["cargo_right"] and stage.clock() < began + 8:
        if stage.clock() >= began + len(path) * .5:
            path.append({"action": now["held"].get("action"), **{key: now["cargo"]["right"].get(key) for key in ("put_down", "hastened", "put_on", "stays", "rests", "last_refusal")}})
        stage.pause(.1)
    took = round(stage.clock() - began, 2)
    if now["held"]["cargo_right"]:
        stage.look("still-in-the-open-hand")
    stage.pause(1)
    return {"emptied_s": took, "kept": now["held"]["cargo_right"], "on_the_way": path, "put_on_then": cargo(stage)["cargo"]["right"]["put_on"]}


def take_off(stage, away, found):
    """The empty right hand goes back to where it let the piece go on the other arm, closes there and carries off what it has."""
    hands = dict(away)
    bring(stage, hands, "right", triple(found["palm"]))
    stage.sim("grip r 1")
    stage.pause(1.6)
    stage.look("off-the-arm")
    stage.hands(**away)
    stage.pause(.8)
    stage.look("off-the-arm-and-away")
    now = cargo(stage)
    return now["cargo"]["right"], now["held"]["cargo_right"]


def hip_places(stage):
    """What each empty hand is at for the mod as it closes at its hip, under a head that looks ahead, and the right one again under a
    head that looks to the side."""
    found = []
    for side, spot, yaw in (("left", (-.17, 1.06, .13), 0), ("right", (.28, 1.0, 0), 0), ("right", (.28, 1.0, 0), 80)):
        stage.head(yaw=yaw)
        stage.hands(**{side: (*spot, 0, 0, 0)})
        stage.pause(.6)
        stage.sim(f"grip {side[0]} 1")
        stage.pause(.3)
        found.append(cargo(stage)["cargo"][side]["closed_at"])
        stage.sim(f"grip {side[0]} 0")
        stage.pause(.4)
    stage.head()
    return found


def show(stage, limb, name, longer=0):
    """A picture with the head turned to that limb, a second one after `longer` seconds of looking, and the head back as it was."""
    stage.head(*LOOK[limb])
    stage.pause(.8)
    stage.look(limb.replace(" ", "-") + name)
    if longer:
        stage.pause(longer)
        stage.look(limb.replace(" ", "-") + name + "-longer")
    stage.head()
    stage.pause(.8)


def off(stage, points, side):
    return min(math.dist(p, triple(cargo(stage)["cargo"][side]["palm"])) for p in points)
