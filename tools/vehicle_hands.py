"""From the cab to the bed of the parked truck, a hand to it, and a count of every piece of cargo on the way (issues 145 and 156)."""
import math

from body_measure import camera
from cargo_grips import triple
from cargo_hands import cargo
from truck_measure import before, on_root

CLOSE = .75     # metres along the ground from him to the place over the bed: an arm still reaches it
BLOCKED = 1.15  # and this is near enough where the side of the truck stops him
ROUND = (-2.8, 1.8), (-2.8, -1.2), (-2.8, -3.2)  # metres to the right and ahead of the driver's seat, on the side that is open in the scene vehicle
NEAR = .6       # metres from such a place, where the next one begins


def seen(stage):
    """What the mod says of the vehicle beside him, of his hands at its bed, and of the boxes it moved."""
    said = cargo(stage)["cargo"].get("vehicle") or stage.broken("the mod does not look for a vehicle: cargo.vehicle is 0")
    if not said["known"]:
        stage.unknown("the types of the game's vehicles were not found in memory")
    return said


def get_out(stage):
    stage.sim("input clear")
    stage.hands()
    stage.head()
    held = lambda: stage.ask("arms").get("held") or {}
    if held().get("action") == 14:
        stage.press("x", 180)
        stage.until("on foot beside the truck, in first person",
                    lambda: held().get("action") == 1 and stage.ask("vr", "status").get("first_person") is True, 12)
        stage.pause(1)
    elif held().get("action") != 1:
        stage.broken("start in the parked truck, or on foot beside it")


def in_room(stage, at):
    """A place in the axes of his body, from the same feet in those of the room: right, ahead and up. There a yaw of the head is one."""
    frame = camera(stage)["frame"]
    return before(frame[20:23], frame, on_root(frame, triple(at)))


def seat(stage):
    """A frame of the driver's root, whose axes are those of the truck, before he gets out. None when he stands beside it already."""
    if (stage.ask("arms").get("held") or {}).get("action") != 14:
        return None
    stage.ask("path", "start")
    stage.pause(.4)
    return camera(stage)["frame"]


def way(stage, place):
    """The yaw of a head that looks at a place in the world, and how far it is along the ground."""
    frame = camera(stage)["frame"]
    right, ahead, _ = before(frame[20:23], frame, place)
    return round(math.degrees(math.atan2(-right, ahead))), math.hypot(right, ahead)


def to_the_bed(stage, cab):
    """He gets out before the front of the truck, and its bed is behind the cab: round the side, until the mod has a place over the bed
    and an arm reaches it. The yaw of a head that looks at it."""
    stage.ask("path", "start")
    round_it = [on_root(cab, (*at, 0)) for at in ROUND] if cab else []
    went, away, stuck, aside = [], math.inf, 0, 80
    stage.note(to_the_bed=went)
    while len(went) < 60:
        beside, last = seen(stage)["beside"], away
        if beside:
            place = "bed"
            right, ahead, _ = in_room(stage, beside["spot"])
            yaw, away = round(math.degrees(math.atan2(-right, ahead))), math.hypot(right, ahead)
        elif round_it:
            place = len(round_it)
            yaw, away = way(stage, round_it[0])
            if away < NEAR:
                round_it.pop(0)
                away, stuck = math.inf, 0
                continue
        else:
            break
        went.append((place, yaw, round(away, 2)))
        stage.head(yaw=yaw)
        if place == "bed" and (away < CLOSE or (away < BLOCKED and last - away < .05)):
            stage.pause(1)
            stage.note(vehicle=beside)
            return yaw
        stuck = stuck + 1 if last - away < .05 else 0
        if stuck > 2:  # something stands in the way
            stage.head(yaw=yaw + aside)
            aside, stuck, away = -aside, 0, math.inf
        stage.stick(0, .5)
        stage.pause(.6 if place != "bed" and away > 1.2 else .25)
        stage.stick(0, 0)
        stage.pause(.4)
    stage.unknown(f"no bed of a truck came within his reach: {went[-1:]}")


def before_him(stage, yaw, far=.3, up=1.35):
    """The right hand this far before his chest, as he stands turned by `yaw`. The bed begins 45 cm before the first place on it."""
    turn = math.radians(yaw)
    at = [.15 * math.cos(turn) - far * math.sin(turn), up, -.15 * math.sin(turn) - far * math.cos(turn)]
    stage.hands(right=(*at, yaw, 0, 0))
    stage.pause(.8)
    return at


def reach(stage, yaw):
    """The right palm to the place over the bed, in steps, for the glove does not stand where the controller does."""
    at = before_him(stage, yaw)
    for _ in range(6):
        now = cargo(stage)["cargo"]
        beside = (now.get("vehicle") or {}).get("beside") or stage.unknown("the truck is not beside him any more")
        palm = now["right"]["palm"] or stage.unknown("the right palm was not tracked")
        off = [goal - is_ for goal, is_ in zip(in_room(stage, beside["spot"]), in_room(stage, palm))]
        if math.hypot(*off) < .08:
            break
        at = [at[0] + off[0], at[1] + off[2], at[2] - off[1]]
        stage.hands(right=(*at, yaw, 0, 0))
        stage.pause(.6)
    if not seen(stage)["right"]["at"]:
        stage.unknown(f"the hand did not get to the bed: {math.hypot(*off):.2f} m away")


def count(stage):
    """Every piece that he carries and that the truck beside him holds, by where it is. Two looks have to agree."""
    def look():
        now = stage.ask("arms", "cargo")
        return now.get("ok") and now.get("vehicle") is not None and {place: sorted(now[place]) for place in ("back", "left", "right", "worn", "vehicle")}

    def still():
        first = look()
        stage.pause(.3)
        return first and first == look() and first

    return stage.until("the pieces on him and on the truck counted", still, 6)


def moved(first, then):
    """Where each piece went that is no longer where it was: {id: (from, to)}, with None for one that is on neither count."""
    a, b = ({piece: place for place, pieces in count.items() for piece in pieces} for count in (first, then))
    return {piece: (a.get(piece), b.get(piece)) for piece in a.keys() | b.keys() if a.get(piece) != b.get(piece)}


def first_that_fits(stage):
    """The list of the truck, once open: the right stick goes down to the first piece that the hand can hold. All its ids, and that one."""
    def rows():
        said = cargo(stage)["cargo"]["list"]
        return said["open"] and said["vehicle"] and said["rows"]

    listed = stage.until("the cargo of the truck in the list, for a hand that rests at its bed", rows, 4)
    down = next((i for i, row in enumerate(listed) if row["fits"]), None)
    if down is None:
        stage.unknown("the hand can hold no piece of this truck")
    for _ in range(down):
        stage.stick(0, -1, "r")
        stage.pause(.2)
        stage.stick(0, 0, "r")
        stage.pause(.3)
    stage.look("list-of-the-truck")
    return sorted(row["id"] for row in listed), listed[down]["id"]
