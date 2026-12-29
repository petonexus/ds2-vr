"""One eye knows where his arms are: which pose a picture shows, and how far the known move is off from the game's own motion, by the speed of the hand. Scene slope-2."""
import math

from human_motion import Person
from one_eye_share import starts
from picture_forms import FIRST, LENS

HELD, KEYS = (.16, 1.40, -.42, 8, 25, 0), ("arms", "body", "seen", "off_mm", "worst_mm", "uneven", "median_px", "p95_px", "points", "asked")
OFF = 3  # pixels: more than that in one point of twenty shows as a second edge


def circled(speed, radius=.12):  # one speed all the time, in metres a second: aside, and ahead and up
    x, y, z, *turn = HELD
    at = lambda t: speed / radius * t
    return lambda t: (x + radius * math.cos(at(t)), y + .4 * radius * math.sin(at(t)), z - .917 * radius * math.sin(at(t)), *turn)


def punched(t, rate=1.6, reach=.17):  # out and back with an open hand at up to 1.7 m/s, and the wrist bends
    x, y, z, yaw, pitch, roll = HELD
    return x, y, z - reach * math.sin(math.tau * rate * t), yaw, pitch + 45 * math.sin(math.tau * rate * t + .8), roll + 30 * math.sin(math.tau * rate * t)


def trial(stage):
    """The mod finds which pose of his arms a picture shows, and their known move is the game's own at .8 and 1.2 metres a second."""
    person, rows = Person(stage, 5), {}
    single = starts(stage, {"own.single"})["own.single"]
    status = lambda: stage.ask("vr", "status")
    plain = person.lines  # the stick with every pose: a batch without it may let go of it
    person.lines = lambda *now: [*plain(*now), "stick l {} {}".format(*person.thumb["l"])]
    stage.sim(*LENS)
    try:
        for key, value in (("picture.form", 2), ("own.single", 0)): stage.ask("set", key, str(value))
        stage.ask("vr", "share", "80"), stage.pause(8), stage.until("the pictures go through the maker", lambda: status().get("one_eye_made", 0) > 30, 40)
        for name, move, walk in (("walk", circled(.8), (0, .8)), ("0.8", circled(.8), (0, 0)), ("1.2", circled(1.2), (0, 0)), ("1.8", circled(1.8), (0, 0)), ("punch", punched, (0, 0))):
            person.act(.4, r=move(0), walk=walk), person.act(5, r=move, walk=walk)  # 256 points are some two seconds of it
            now = status()
            rows[name] = {key: now.get("one_eye_limbs", {}).get(key) for key in KEYS} | {key: now.get(key) for key in ("pairs_per_second", "eye_width", "eye_height")}
            stage.note(rows=rows), person.act(.5, walk=(0, 0))
    finally:
        for key, value in (("own.single", single), ("picture.form", FIRST)): stage.ask("set", key, str(value))
        stage.ask("vr", "share", "auto"), stage.sim("fov profile", "input clear"), stage.neutral()
    if rows["1.2"]["seen"] is None: stage.unknown("this build does not look for the pose")
    stage.expect(all(row["arms"] >= 0 for name, row in rows.items() if name != "walk"), f"the pose of a picture is known: {rows}")
    stage.expect(all(row["points"] > 50 and 0 <= row["p95_px"] <= OFF for name, row in rows.items() if name in ("0.8", "1.2")), f"the known move is the game's own: {rows}")
