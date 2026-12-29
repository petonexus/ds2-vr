"""What a picture of the mod's scope must look like: one round picture in the middle, black around it, the same for both eyes.
And what the gun did meanwhile."""
import math

INSIDE, OUTSIDE = .30, .39  # tangents from the middle of the view: the circle ends at .36, and between the two nothing is judged


def light_of(path, lens, rise):
    """The brightness of an eye's picture, 0 to 255, and each pixel's tangents right and up."""
    import numpy as np
    from PIL import Image
    light = np.asarray(Image.open(path).convert("L"), dtype=float)
    (left, right), (up, down) = lens, rise
    high, wide = light.shape
    across = (np.arange(wide) + .5) / wide * (left + right) - left
    upward = up - (np.arange(high) + .5) / high * (up + down)
    return light, *np.meshgrid(across, upward)


def straight_edge(light, x, y):
    """The largest part of the circle's width that turns lighter, or darker, at once from one row to the next. Rock and snow reach
    half of it. A strip of another picture has a straight edge: the game's own sheet in the subtitles' strip gave .90 to 1.00."""
    import numpy as np
    rows, columns = np.abs(y[:, 0]) < .31, (np.abs(x[0]) > .03) & (np.abs(x[0]) < .17)  # beside the upright line of the cross
    step = np.diff(np.log(light[rows][:, columns] + 8), axis=0)[np.abs(y[rows][1:, 0]) > .02]  # and off its level line
    return float(np.maximum((step > .05).mean(1), (step < -.05).mean(1)).max())


def blocks(light, x, y, count=20):
    """The mean brightness of each square of a grid over the circle, without the lines of the cross. NaN where little of it lies."""
    import numpy as np
    keep = (np.hypot(x, y) < INSIDE) & (np.abs(x) > .012) & (np.abs(y) > .012)
    edges = np.linspace(-INSIDE, INSIDE, count + 1)
    total, pixels = (np.histogram2d(x[keep], y[keep], (edges, edges), weights=w)[0] for w in (light[keep], None))
    whole = (2 * INSIDE / count) ** 2 / ((x[0][1] - x[0][0]) * (y[0][0] - y[1][0]))
    return np.where(pixels > .6 * whole, total / np.maximum(pixels, 1), np.nan)


def measure(stage, name):
    """Takes a picture of each eye: what part of it is lit around the circle and inside it, where the lit part lies, and its edges."""
    import numpy as np
    from stage import lens_of, rise_of
    record, eyes = stage.picture(name), {}
    lens, rise, seen = lens_of(record), rise_of(record), []
    for side, half in (("left", lens[:2]), ("right", lens[2:])):
        light, x, y = light_of(stage.folder / f"{name}_{side}.png", half, rise)
        seen.append(blocks(light, x, y))
        away = np.hypot(x, y)
        lit = light > 8
        total = max(1, int(lit.sum()))
        eyes[side] = {"around": round(float((light[away > OUTSIDE] > 8).mean()), 4),
                      "inside": round(float((light[away < INSIDE] > 8).mean()), 4),
                      "edge": round(straight_edge(light, x, y), 2),
                      "middle": [round(float(axis[lit].sum()) / total, 3) for axis in (x, y)]}
    eyes["apart"] = round(math.dist(eyes["left"]["middle"], eyes["right"]["middle"]), 3)
    # What the two eyes see of the same thing. Each eye's own picture of a mountain differed by 21 to 23, one picture by 10 at most.
    eyes["differs"] = round(float(np.nanpercentile(np.abs(seen[0] - seen[1]), 98)), 1)
    return eyes


def is_scope(eyes):
    """Black around, one whole picture inside, the same one for both eyes, in the middle of the view."""
    return all(eyes[side]["around"] < .01 and eyes[side]["inside"] > .85 and eyes[side]["edge"] < .75 and math.hypot(*eyes[side]["middle"]) < .05
               for side in ("left", "right")) and eyes["apart"] < .02 and eyes["differs"] < 15


def seen(stage):
    """The frames that showed the scope so far, the shots that the mod counted, the rounds left and the pulses in the right hand. Since
    the last call: the strongest pulse, and how strong the vibration that the game asked for should feel."""
    gun, frames, hand = stage.ask("gun"), stage.ask("vr", "status").get("scope_frames", 0), stage.state().get("hapticR") or {}
    asked = stage.ask("rumble").get("right_felt")  # asking starts its strongest again
    stage.sim("haptics clear")
    return {"frames": frames, "felt": hand.get("applied"), "peak": hand.get("peak"), "asked": asked,
            "rounds": stage.ask("gun", "ammo").get("loaded"),
            **{key: gun.get(key) for key in ("gun", "muzzle_reads", "own", "shots", "last")}}


def games_own(mark, pulses):
    """Whether the hand felt no more than the game asked for. Its faint vibration goes on for some seconds of the aim: 13 to 21 pulses
    in three runs, with no shot counted. The mod's own pulse for a shot has .9."""
    return pulses < 5 or (mark["peak"] or 0) < (mark["asked"] or 0) + .06


def one_shot(marks):
    """In its scope the game asks for the bullet's line for each picture. That is no shot, and no hand may feel it."""
    before, aimed, moved, fired, left = (marks[name] for name in ("closed", "open", "aside", "shot", "left"))
    counted = [[mark[key] - before[key] for mark in (aimed, moved, fired, left)] for key in ("own", "shots")]
    return counted == [[0, 0, 1, 1]] * 2 and (before["rounds"] or 0) - (left["rounds"] or 0) == 1 and games_own(moved, moved["felt"] - aimed["felt"])


def reload(stage, marks):
    """Aim again, fire the last round and reload, with the grip closed all the while. Whether the circle went as soon as the rifle was
    empty, for the hands and the belt to be seen, and stayed away."""
    stage.sim("grip r 1")
    stage.pause(1)
    marks["up"] = seen(stage)
    stage.note(ammo_in_scope=stage.ask("gun", "ammo"))
    for _ in range(marks["left"]["rounds"] or 0):
        stage.sim("trigger r 1")
        stage.pause(.15)
        stage.sim("trigger r 0")
        stage.pause(1.6)
    marks["empty"] = seen(stage)
    stage.note(ammo_when_empty=stage.ask("gun", "ammo"))
    stage.look("empty")
    stage.sim("btn b press 150")
    stage.pause(3)
    marks["reloaded"] = seen(stage)
    place = stage.ask("gun", "magazine").get("place")
    stage.note(magazine=place)
    if place not in (None, "in"):
        stage.context["restore_private_scene"] = True  # it lies on the ground
    return marks["up"]["frames"] - marks["left"]["frames"] > 30 and marks["reloaded"]["frames"] == marks["empty"]["frames"]
