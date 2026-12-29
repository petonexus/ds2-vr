"""What a picture shows of the world, by another picture that was taken the same way: how much the circle enlarges and what its middle
is the middle of, how its content goes along with a turning head, and whether a photo lies where the eye saw it.
All places are tangents from the way the head looks, right and up."""
import math

import numpy as np

STEP = .025  # half the way over which a change of light counts as an edge
REACH = .28  # of the circle that is compared: its rim is at .36
ZOOMS, ASIDE = np.geomspace(2, 8, 41), np.linspace(-.05, .05, 21)  # what is tried: how much larger, and how far from the middle
SAME_ZOOM, SAME_PLACE = .12, .012  # nearer than this to an answer is that answer still


class Picture:
    """An eye's picture that is read at tangents. `at`: the point that counts as its middle."""

    def __init__(self, light, x, y, at=(0, 0)):
        self.light, self.at = light, at
        self.start, self.step = (x[0][0], y[0][0]), (x[0][1] - x[0][0], y[1][0] - y[0][0])

    def read(self, x, y):
        """Between the four nearest pixels."""
        high, wide = self.light.shape
        column = np.clip((x + self.at[0] - self.start[0]) / self.step[0], 0, wide - 1.001)
        row = np.clip((y + self.at[1] - self.start[1]) / self.step[1], 0, high - 1.001)
        i, j = row.astype(int), column.astype(int)
        down, right = row - i, column - j
        top = self.light[i, j] * (1 - right) + self.light[i, j + 1] * right
        return top * (1 - down) + (self.light[i + 1, j] * (1 - right) + self.light[i + 1, j + 1] * right) * down


def disc(count):
    line = np.linspace(-REACH, REACH, count)
    x, y = np.meshgrid(line, line)
    keep = np.hypot(x, y) <= REACH
    return x[keep], y[keep]


def alike(a, b):
    """1 for the same picture in another light, 0 for nothing in common."""
    a, b = a - a.mean(-1, keepdims=True), b - b.mean(-1, keepdims=True)
    return (a * b).sum(-1) / np.maximum(np.sqrt((a * a).sum(-1) * (b * b).sum(-1)), 1e-6)


def softly(picture, x, y, width):
    """The circle has finer detail than the plain picture can show. It is read as softly as that one."""
    return sum(picture.read(x + dx * width, y + dy * width) for dx in (-.33, 0, .33) for dy in (-.33, 0, .33)) / 9


def edges(read, x, y):
    """The steps from left to right and from below to above at each place, without the slow turn from light to dark of a sky."""
    return np.concatenate([read(x + STEP, y) - read(x - STEP, y), read(x, y + STEP) - read(x, y - STEP)], axis=-1)


def scores(shown, plain, x, y, zooms=ZOOMS, right=ASIDE, up=ASIDE):
    """How alike their edges are for each enlargement and place."""
    found = np.empty((len(zooms), len(up), len(right)))
    for i, zoom in enumerate(zooms):
        for j, dy in enumerate(up):
            found[i, j] = alike(shown, edges(lambda a, b: plain.read(a / zoom + right[:, None], b / zoom + dy), x, y))
    return found


def rival(plain, zoom):
    """The most that the plain picture's middle, enlarged, looks like another place or size of the same picture, near 1 for a sky, and how strong its edges are, of 255."""
    x, y = disc(21)
    middle = edges(lambda a, b: plain.read(a / zoom, b / zoom), x, y)
    found = scores(middle, plain, x, y)
    place = np.hypot(*np.meshgrid(ASIDE, ASIDE))
    other = (np.abs(np.log(ZOOMS / zoom))[:, None, None] > 2 * SAME_ZOOM) | (place > 2 * SAME_PLACE)[None]
    return float(found[other].max()), float(np.sqrt((middle ** 2).mean()))


def match(circle, plain, zoom=4):
    """`rival` and `edges` say whether the plain picture has enough in its middle to tell. The rest is what fits best."""
    other, strength = rival(plain, zoom)
    result = {"rival": round(other, 3), "edges": round(strength, 1)}
    pixel = abs(plain.step[0])
    x, y = disc(21)
    shown = edges(lambda a, b: softly(circle, a, b, zoom * pixel), x, y)
    found = scores(shown, plain, x, y)
    i, j, k = np.unravel_index(found.argmax(), found.shape)
    x, y = disc(51)
    shown = edges(lambda a, b: softly(circle, a, b, zoom * pixel), x, y)
    zooms, right, up = ZOOMS[i] * np.linspace(.96, 1.04, 17), ASIDE[k] + np.linspace(-.005, .005, 11), ASIDE[j] + np.linspace(-.005, .005, 11)
    fine = scores(shown, plain, x, y, zooms, right, up)
    i, j, k = np.unravel_index(fine.argmax(), fine.shape)
    return result | {"alike": round(float(fine.max()), 3), "zoom": round(float(zooms[i]), 2), "middle": [round(float(right[k]), 4), round(float(up[j]), 4)]}


def verdict(found, zoom=4):
    """None when the picture cannot tell, else what is wrong, or an empty text."""
    if found["rival"] > .9 or found["edges"] < 5:
        return None
    if found["alike"] < .6:
        return "the circle shows something else than the middle of the view"
    if abs(math.log(found["zoom"] / zoom)) > .05:
        return f"it enlarges {found['zoom']} times, not {zoom}"
    if math.hypot(*found["middle"]) > .01:
        return f"its middle is not the middle of the view, but {found['middle']} from it"
    return ""


def round_one(picture):
    """The circle of one eye in one frame: how much is lit around it and inside, its middle and its radius."""
    high, wide = picture.light.shape
    x, y = (picture.start[i] + picture.step[i] * np.arange(count) for i, count in ((0, wide), (1, high)))
    x, y = np.meshgrid(x, y)
    lit, away = picture.light > 8, np.hypot(x, y)
    ours = lit & (away < .45)  # a word stands below it
    size = max(1, int(ours.sum()))
    return {"around": round(float(lit[(away > .39) & (away < .47)].mean()), 4), "inside": round(float(lit[away < .30].mean()), 4),
            "middle": [round(float(axis[ours].sum()) / size, 4) for axis in (x, y)],
            "radius": round(math.sqrt(size * abs(picture.step[0] * picture.step[1]) / math.pi), 4)}


def goes_along(circles, plain, zoom=4, reach=.17):
    """Where the middle of each of these circles lies in the plain picture, to the right, and how well it fits there."""
    x, y = disc(21)
    right, up, found = np.arange(-reach, reach, .004), np.linspace(-.02, .02, 11), []
    for circle in circles:
        shown = edges(lambda a, b: softly(circle, a, b, zoom * abs(plain.step[0])), x, y)
        rough = scores(shown, plain, x, y, [zoom], right, up)[0]
        j, k = np.unravel_index(rough.argmax(), rough.shape)
        near = right[k] + np.linspace(-.005, .005, 21)
        fine = scores(shown, plain, x, y, [zoom], near, up[j] + np.linspace(-.004, .004, 5))[0]
        found.append((round(float(near[fine.max(0).argmax()]), 4), round(float(fine.max()), 3)))
    return found


def stretches(ways, numbers, least=6):
    """The parts of a row of frames in which the head turned evenly. The simulator's head can skip ahead while it saves pictures, and its
    compositor then shows the older circle for two frames more: those do not count. `numbers`: of the frames, where a gap splits as well."""
    steps = np.abs(np.diff(ways))
    even = float(np.median(steps)) if len(steps) else 0
    if even < 1e-4:
        return []
    starts, ends = [0], []
    for i, step in enumerate(steps, 1):
        if step > 3 * even or numbers[i] - numbers[i - 1] != 1:
            ends.append(i)
            starts.append(i + 2)
    return [range(start, end) for start, end in zip(starts, [*ends, len(ways)]) if end - start >= least]


def turn_verdict(rounds, along, ways, numbers):
    """What is wrong with the circle in frames of a head that turns evenly, an empty text, or None when too few of them stand in a row.
    `rounds`: round_one of each eye of each frame, `along`: goes_along of the left eye, `ways`: where the head looked in each frame, to
    the right, `numbers`: of the frames."""
    parts = stretches(ways, numbers)
    wrong = (stretch_verdict(rounds[2 * part.start:2 * part.stop], along[part.start:part.stop], ways[part.start:part.stop]) for part in parts)
    return next(filter(None, wrong), "") if parts else None


def stretch_verdict(rounds, along, ways):
    """The same for one of those parts."""
    if any(one["around"] > .02 or one["inside"] < .85 for one in rounds):
        return "a frame without the circle, or with something around it"
    for side in (0, 1):
        for key in ("radius", "middle"):
            values = np.array([one[key] for one in rounds[side::2]]).reshape(len(along), -1)
            if np.ptp(values, axis=0).max() > .006:
                return f"the circle's {key} changes"
    if min(fit for _, fit in along) < .5:
        return "a frame shows something else than the land the head turned over"
    way = 1 if ways[-1] > ways[0] else -1
    steps = way * np.diff([at for at, _ in along])
    if steps.min() < -.0015:  # a third of a degree in the circle
        return f"the land jumps back by {-steps.min():.4f}"
    if steps.max() > .012:
        return f"the land leaps by {steps.max():.4f}"
    went = way * (along[-1][0] - along[0][0]) / abs(ways[-1] - ways[0])
    return "" if .6 < went < 1.5 else f"the land goes {went:.2f} times as far as the head"


def photo_fits(light, lens, rise, plain):
    """How alike a photo is to the eye's picture where it says it was cut out: four by three, about the way that the eye looks, as wide
    as the eye sees to both sides alike. The photo of 24 December that held a fifth of black gave .73 in its true place, .30 in the wrong one."""
    half = min(*lens, *(side * 4 / 3 for side in rise))
    high, wide = light.shape
    x, y = ((np.arange(count) + .5) / count * 2 - 1 for count in (wide, high))
    photo = Picture(light, (x * half)[None], (-y * half * .75)[:, None])
    x, y = np.meshgrid(np.linspace(-.85, .85, 90) * half, np.linspace(-.85, .85, 68) * half * .75)
    return round(float(alike(edges(photo.read, x.ravel(), y.ravel()), edges(plain.read, x.ravel(), y.ravel()))), 3)


def black_edges(light):
    """How many columns and rows at the edges hold nothing but black."""
    columns, rows = (light > 8).any(0), (light > 8).any(1)
    return [int(side.argmax()) if side.any() else len(side) for side in (columns, columns[::-1], rows, rows[::-1])]
