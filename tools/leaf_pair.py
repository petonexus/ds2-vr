"""How alike the two eyes show grass and bushes, by distance: python tools/leaf_pair.py FOLDER LOOK [LOOK ...]

Takes full-size looks of a trial (LOOK_left.png, LOOK_right.png and LOOK.json). Each patch of plants of the left eye is looked
for in the right one, along the line where its distance would put it. That gives the distance, and then three numbers a band:
`detail`, how much more fine detail the left eye shows than the right (log2: 0 is alike, +0.15 is 11 % more), `most`, the same
for the tenth of the patches with the most, and `rise`, how many pixels one stands above the other, which no distance explains.

Known pairs of open-ground: `uneven` was .12 to .16 in four looks where each eye's plants had their own motion, and .39 to .48
in seven where the left eye wrote its plants over the right eye's (S103 trial 021, S087 trial 004)."""
import json
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image

BANDS = ((1.5, 3), (3, 7), (7, 14), (14, 40))  # about 2, 5, 10 and 30 m, in metres
PATCH, STEP, REACH, SURE = 12, 18, 3, .6  # half a patch, between patches, up and down, least likeness
ENOUGH = 30  # patches of a band
UNEVEN = .3  # from here on one eye's plants are smeared
LUMA = np.array([.2126, .7152, .0722])


def box(picture, half):
    """The mean around each pixel."""
    size = 2 * half + 1
    total = np.pad(np.pad(picture, half, mode="edge").cumsum(0).cumsum(1), ((1, 0), (1, 0)))
    return (total[size:, size:] - total[:-size, size:] - total[size:, :-size] + total[:-size, :-size]) / size ** 2


def lens(record):
    """The tangents to the left and right of each eye, and the distance between the eyes in metres."""
    sides = [[abs(math.tan(math.radians(view["fovDeg"][side]))) for side in "lr"] for view in record["views"][:2]]
    return sides, math.dist(*(view["pos"] for view in record["views"][:2]))


def plants(light):
    """Where the picture is greener than stone, sand and sky."""
    return light[..., 1] > 1.06 * (light[..., 0] + light[..., 2]) / 2


def patches(green, light, room):
    dense = box(green.astype(float), PATCH) > .6
    rough = box(light ** 2, PATCH) - box(light, PATCH) ** 2 > .02
    rows, columns = np.nonzero((dense & rough)[::STEP, ::STEP])
    for y, x in zip(rows * STEP, columns * STEP):
        if room <= y < green.shape[0] - room and PATCH <= x < green.shape[1] - PATCH:
            yield y, x


def match(left, right, y, x, near, far):
    """Where the patch at (y, x) of the left eye stands in the right one, between the columns `near` and `far`: how alike, across, up."""
    first, last = math.floor(near) - PATCH, math.ceil(far) + PATCH + 1
    if first < 0 or last > right.shape[1]:
        return None
    mine = left[y - PATCH:y + PATCH + 1, x - PATCH:x + PATCH + 1]
    mine = mine - mine.mean()
    field = right[y - PATCH - REACH:y + PATCH + REACH + 1, first:last]
    windows = np.lib.stride_tricks.sliding_window_view(field, mine.shape)
    spread = windows.var(axis=(2, 3)) * mine.size
    alike = np.einsum("ijkl,kl->ij", windows, mine) / np.sqrt((mine ** 2).sum() * spread + 1e-9)
    i, j = np.unravel_index(alike.argmax(), alike.shape)
    if not (0 < i < alike.shape[0] - 1 and 0 < j < alike.shape[1] - 1) or alike[i, j] < SURE:
        return None

    def between(before, best, after):
        return .5 * (before - after) / (before - 2 * best + after - 1e-12)
    return (alike[i, j], first + PATCH + j + between(alike[i, j - 1], alike[i, j], alike[i, j + 1]),
            i - REACH + between(alike[i - 1, j], alike[i, j], alike[i + 1, j]))


def measure(left, right, sides, between):
    """Per band: patches found, the middle and the highest tenth of `detail`, and the middle of `rise`."""
    linear = [(np.asarray(eye, dtype=float) / 255) ** 2.2 for eye in (left, right)]
    light = [np.log2(np.maximum(eye @ LUMA, 2e-3)) for eye in linear]
    fine = [np.sqrt(np.maximum(box(eye ** 2, 2) - box(eye, 2) ** 2, 0)) for eye in light]
    width = left.shape[1]
    scale = width / sum(sides[0])
    shift, step = (sides[0][0] - sides[1][0]) * scale, between * scale  # how far left the same thing stands: shift + step / metres
    found = []
    for y, x in patches(plants(linear[0]), light[0], PATCH + REACH):
        got = match(light[0], light[1], y, x, x - shift - step / BANDS[0][0] - 2, x - shift + 2)
        if got is None:
            continue
        _, column, rise = got
        metres = step / max(x - shift - column, 1e-3)
        here = [eye[y - PATCH:y + PATCH + 1, at - PATCH:at + PATCH + 1].mean() for eye, at in zip(fine, (x, round(column)))]
        found.append((metres, math.log2((here[0] + 1e-3) / (here[1] + 1e-3)), abs(rise)))
    found = np.array(found).reshape(-1, 3)
    out = {}
    for near, far in BANDS:
        band = found[(found[:, 0] >= near) & (found[:, 0] < far)]
        if len(band) >= ENOUGH:
            out[f"{near:g}-{far:g}"] = {"patches": len(band), "detail": round(float(np.median(band[:, 1])), 3),
                                        "most": round(float(np.percentile(band[:, 1], 90)), 3), "rise": round(float(np.median(band[:, 2])), 2)}
    return out


def uneven(rows):
    """One number for the plants up to 14 m, where the game bends them near the player. None when too few of them were found."""
    near = [rows[f"{low:g}-{high:g}"]["most"] for low, high in BANDS[:3] if f"{low:g}-{high:g}" in rows]
    return round(sum(near) / len(near), 3) if len(near) > 1 else None


def look(folder, name):
    """The numbers of a full-size look."""
    eyes = [np.asarray(Image.open(Path(folder) / f"{name}_{eye}.png").convert("RGB")) for eye in ("left", "right")]
    return measure(*eyes, *lens(json.loads((Path(folder) / f"{name}.json").read_text(encoding="utf-8"))))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    for one in sys.argv[2:]:
        bands = look(sys.argv[1], one)
        print(f"{one}: uneven {uneven(bands)}")
        for band, row in bands.items():
            print(f"  {band:>6} m: detail {row['detail']:+.3f} (highest tenth {row['most']:+.2f}), rise {row['rise']:.2f} px, {row['patches']} patches")
