"""Compare stationary pictures from one picturesharp trial, separately in each eye and each direction of the visit.

python tools/eye_detail.py TRIAL_FOLDER [BASE] [--why]   # BASE defaults to form4at80
python tools/eye_detail.py TRIAL_FOLDER form3at80 --floor LEFT RIGHT
Use --floor-horizon LEFT RIGHT for a separate selection checked against the measured horizon.
For the floor mark visible ground in each eye before comparing. LEFT and RIGHT are inclusive rectangles
of tile centres on the 16 by 16 grid, e.g. 3,8,6,11 or 3,8,6,11/10,8,13,11. Leave out hands and props.
Use DS2VR_TRIAL_PART=detail. Count only places whose low-frequency texture and light match in all three refreshes
of both visits. A rise in fine contrast alone cannot distinguish extra detail from shimmer. Look at the pictures too.
"""
import argparse
import json
import math
import re
import sys
from collections import Counter
from itertools import combinations
from pathlib import Path

import numpy as np
from PIL import Image
from picture_pose import degrees_between, drawn_pose, uncovered

MINIMUM, GAIN = 12, .03
TILE, BLOCK = 144, 8
REGIONS = ("all", "middle", "sides", "lower")
NAME = re.compile(r"(form.+)_(1|2)_f\d+_(left|right)\.png")


def describe(tile):
    """One-pixel changes relative to eight-pixel changes. The 8x8 means are also the template that must agree."""
    pixels = np.asarray(tile, dtype=np.float32)
    h, w = pixels.shape
    grey = pixels.reshape(h // BLOCK, BLOCK, w // BLOCK, BLOCK).mean(axis=(1, 3))
    brightness = float(grey.mean())
    texture = grey - brightness
    contrast = float(np.sqrt(np.mean(texture ** 2)))
    if contrast < 4 or not 16 < brightness < 239: return None
    def energy(values):
        return float(np.mean(np.diff(values, axis=0) ** 2) + np.mean(np.diff(values, axis=1) ** 2))
    fine, wide = energy(pixels), energy(grey)
    if min(fine, wide) < 1: return None
    return brightness, contrast, texture / contrast, .5 * math.log(fine / wide)


def rejected(a, b):
    if a is None or b is None: return "blank"
    if abs(a[0] - b[0]) > max(5, .12 * min(a[0], b[0])): return "light"
    if max(a[1], b[1]) > 1.25 * min(a[1], b[1]): return "contrast"
    return "match" if np.mean(a[2] * b[2]) >= .85 else "moved"


def alike(a, b):
    return rejected(a, b) == "match"


def offset(a, b):
    """Coarse displacement by phase correlation. A diagnostic only. A peak in a changed scene can be anywhere."""
    spectrum = np.fft.fft2(b) * np.conj(np.fft.fft2(a))
    peaks = np.fft.ifft2(spectrum / np.maximum(abs(spectrum), 1e-8)).real
    peak = np.unravel_index(peaks.argmax(), peaks.shape)
    return [int(x if x <= n // 2 else x - n) for x, n in zip(peak, peaks.shape)][::-1]


def geometry(path):
    record = json.loads(path.with_name(path.stem.rsplit("_", 1)[0] + ".json").read_text(encoding="utf-8"))
    return (record["head"], record["views"], drawn_pose(record), [v["fovRadians"] for v in record["submittedProjectionViews"]],
            record["capturePoint"], uncovered(record))


def diagnose(anchor, paths):
    """Keep the original guards. Count failures against the first picture of the same eye, then within each burst alone."""
    def reduced(path):
        with Image.open(path) as image: return np.asarray(image.convert("L").reduce(4), dtype=np.float32)
    before, ref, pose = reduced(anchor), sample(anchor), geometry(anchor)
    rows = {}
    for key, files in paths.items():
        first = reduced(files[0])
        maps = [sample(path) for path in files]
        verdict = Counter(rejected(value, maps[0][tile]) for tile, value in ref.items())
        def kept(source): return sum(all(alike(v, image[tile]) for image in maps) for tile, v in source.items())
        rows["_".join(key)] = dict(name=files[0].name, geometry=all(pose == geometry(path) for path in files),
                                   light=round(float(first.mean()), 1), against_first=dict(verdict),
                                   within=kept(maps[0]), across=kept(ref), shift_px=[4 * v for v in offset(before, first)],
                                   within_px=[[4 * v for v in offset(first, reduced(path))] for path in files[1:]])
    return rows


def compare(a, b):
    """Fractional change in normalized fine contrast in a test patch."""
    x, y = describe(a), describe(b)
    return math.expm1(y[3] - x[3]) if alike(x, y) else None


def report(rows):
    """A gain in both directions has to beat the difference between visits at a typical patch."""
    if len(rows) < MINIMUM: return dict(outcome="unknown", patches=len(rows))
    values = np.asarray(rows)
    first, second = np.median(values, axis=0)
    noise = float(np.median(abs(values[:, 0] - values[:, 1])))
    limit = max(GAIN, noise)
    status = "sharper" if min(first, second) > limit else "softer" if max(first, second) < -limit else "unclear"
    return dict(outcome=status, patches=len(rows), percent=[round(float(x) * 100, 2) for x in (first, second)], spread=round(100 * noise, 2))


def selected(text, first_row):
    tiles = set()
    for area in text.split("/"):
        x, y, right, bottom = map(int, area.split(","))
        if not (1 <= x <= right <= 15 and first_row <= y <= bottom <= 15):
            raise ValueError(f"floor tile centres require columns 1..15 and rows {first_row}..15")
        tiles.update((i, j) for i in range(x, right + 1) for j in range(y, bottom + 1))
    if len(tiles) < MINIMUM: raise ValueError("select at least 12 distinct tiles of visible ground in each eye")
    return tiles


def floor_tiles(text):
    """Original lower mask, independently of the lens model."""
    return selected(text, 7)


def horizon_tiles(text, pose, side):
    """The vertical world component is affine in the two pixel coordinates, so its maximum is at a corner.
    Use the displayed lens after composition and the actual headset quaternion. The ground itself must still
    have been identified by inspection, excluding hands, posts, vehicles and other objects below the horizon.
    """
    head, views, drawn, _, _, _ = pose
    eye = next((v for v in views if v.get("eye") == side), None)
    if not eye: raise ValueError(f"missing the {side} lens")
    bounds = [eye["fovDeg"][k] for k in ("l", "r", "u", "d")]
    if not (-90 < bounds[0] < 0 < bounds[1] < 90 and -90 < bounds[3] < 0 < bounds[2] < 90):
        raise ValueError("invalid floor lens")
    left, right, up, down = (math.tan(math.radians(v)) for v in bounds)
    q = head["quat"]
    norm = math.hypot(*q)
    if not .999 < norm < 1.001 or not .999 < math.hypot(*drawn[1]) < 1.001 or degrees_between(q, drawn[1]) > .01:
        raise ValueError("invalid or mismatched floor orientations")
    x, y, z, w = (v / norm for v in q)
    tiles = selected(text, 1)
    for i, j in tiles:
        for sx in (-1, 1):
            a = left + (right - left) * (i / 16 + sx * TILE / (2 * 2688))
            for sy in (-1, 1):
                b = up + (down - up) * (j / 16 + sy * TILE / (2 * 2880))
                # Rotate the ray (a, b, -1) from the lens into the room, Y up.
                vertical = 2 * (x*y + w*z) * a + (1 - 2 * (x*x + z*z)) * b - 2 * (y*z - w*x)
                if vertical >= 0: raise ValueError(f"tile {i},{j} reaches the horizon in the {side} eye")
    return tiles


def check_floor_geometry(poses, pitch):
    """Same head, submitted projection, lenses and capture point. An overlay can hide a floor tile."""
    if not poses or not -90 <= pitch < 0: raise ValueError("need a downward floor picture")
    head, views, drawn, lenses, capture, clear = poses[0]
    if capture != "post_compositor" or not clear or drawn is None or len(views) != 2 or len(lenses) != 2 or head.get("ypr") != [0, pitch, 0]:
        raise ValueError("the floor pose was missing, covered or not at the requested pitch")
    if any(pose != poses[0] for pose in poses[1:]): raise ValueError("the floor pose, lenses or covering layers changed")


def floor_result(gauges, base, form, tiles):
    """Require all twelve images to agree with one another, including the two extremes of a light change."""
    kept, lost, flicker, softer = [], Counter(), [], []
    for tile in sorted(tiles):
        bursts = [[image[tile] for image in gauges[kind, turn]] for turn in ("1", "2") for kind in (base, form)]
        if any(len(burst) != 3 for burst in bursts): raise ValueError("incomplete floor burst")
        reason = next((why for a, b in combinations([x for burst in bursts for x in burst], 2)
                       if (why := rejected(a, b)) != "match"), None)
        if reason:
            lost[reason] += 1
            continue
        contrast = [sorted(tile_data[3] for tile_data in burst) for burst in bursts]
        changes = [math.expm1(contrast[i+1][1] - contrast[i][1]) for i in (0, 2)]
        kept.append(changes)
        if max(changes) < -GAIN: softer.append(tile)
        # A high fine-contrast score in one refresh can come from shimmer. Report its range separately.
        flicker.append([max(math.expm1(contrast[i][2] - contrast[i][0]) for i in (k, k+2)) for k in (0, 1)])
    result = report(kept)
    if flicker:
        result["median_refresh_range_percent"] = {name: round(float(n) * 100, 2)
                                                   for name, n in zip((base, form), np.median(flicker, axis=0))}
    return result | dict(selected=len(tiles), rejected=dict(lost), softer_in_both=softer)


def sample(path):
    with Image.open(path) as image:
        width, height = image.size
        if (width, height) != (2688, 2880): raise ValueError("need the original 2688 x 2880 pictures")
        pixels = np.asarray(image.convert("L"))
    out = {}
    for ix in range(1, 16):
        for iy in range(1, 16):
            x, y = round(width * ix / 16) - TILE // 2, round(height * iy / 16) - TILE // 2
            out[ix, iy] = describe(pixels[y:y + TILE, x:x + TILE])
    return out


def inspect(folder, base=None, why=False, floor=None, floor_horizon=None):
    data = json.loads((folder / "result.json").read_text(encoding="utf-8"))
    if data.get("trial") != "picturesharp" or data.get("outcome") != "passed" or data.get("also"):
        raise ValueError("need a completed picturesharp trial with no other failure")
    visits = data["numbers"]["visits"]
    photo = data["numbers"].get("floor_photo")
    if floor and floor_horizon: raise ValueError("the two masks are independent comparisons")
    floor = floor or floor_horizon
    if base is None: base = next(iter(visits), "").rsplit("_", 1)[0] if photo else "form4at80"
    if photo and not floor and not why: raise ValueError("mark the same visible ground with --floor LEFT RIGHT")
    if floor and (not photo or photo.get("rate_judged") is not False): raise ValueError("need a floor photo visit")
    photos = {}
    for path in sorted(folder.glob("form*_f*_*.png")):
        if found := NAME.fullmatch(path.name):
            photos.setdefault(found.groups(), []).append(path)
    forms = sorted({key[0] for key in photos})
    if base not in forms or len(forms) < 2: raise ValueError("missing the baseline or a comparison")
    for form in forms:
        for turn in ("1", "2"):
            visit = visits.get(f"{form}_{turn}", {})
            if "card_mb" not in visit or not 0 < visit["card_mb"] < 15600: raise ValueError("missing the guarded visits")
            if any(len(photos.get((form, turn, side), ())) != 3 for side in ("left", "right")): raise ValueError("incomplete burst")
    if len({row.get("sharpness_percent") for row in visits.values()}) != 1: raise ValueError("the filter changed")
    if floor:
        if len(forms) != 2 or len(visits) != 4 or any(r.get("sharpness_percent") != 0 for r in visits.values()):
            raise ValueError("need two fixed floor settings with the filter off")
        poses = [geometry(f) for files in photos.values() for f in files]
        check_floor_geometry(poses, photo["pitch"])
        masks = {eye: horizon_tiles(text, poses[0], eye) if floor_horizon else floor_tiles(text)
                 for eye, text in zip(("left", "right"), floor)}
    results = {}
    for side in ("left", "right"):
        paths = {(form, turn): files for (form, turn, eye), files in photos.items() if eye == side}
        if why:
            results[side] = diagnose(paths[base, "1"][0], paths)
            continue
        gauges = {key: [sample(path) for path in files] for key, files in paths.items()}
        results[side] = {}
        anchor = gauges[base, "1"][0]
        for form in forms:
            if form == base: continue
            if floor:
                result = floor_result(gauges, base, form, masks[side])
                results[side][form] = dict(floor=result, reference=base, pitch=photo["pitch"], rate_judged=False,
                                           selected_tiles=sorted(masks[side]))
                if floor_horizon: results[side][form]["checked_horizon"] = True
                continue
            kept = {name: [] for name in REGIONS}
            for key, tile in anchor.items():
                if not all(alike(tile, image[key]) for kind in (base, form) for turn in ("1", "2") for image in gauges[kind, turn]): continue
                def middle(kind, turn): return sorted(image[key][3] for image in gauges[kind, turn])[1]
                pair = [math.expm1(middle(form, turn) - middle(base, turn)) for turn in ("1", "2")]
                kept["all"].append(pair)
                kept["middle" if 5 <= key[0] <= 11 else "sides"].append(pair)
                if key[1] >= 11: kept["lower"].append(pair)
            results[side][form] = {name: report(rows) for name, rows in kept.items()}
    return results


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("folder", type=Path)
    args.add_argument("base", nargs="?")
    args.add_argument("--why", action="store_true")
    args.add_argument("--floor", nargs=2, metavar=("LEFT", "RIGHT"))
    args.add_argument("--floor-horizon", nargs=2, metavar=("LEFT", "RIGHT"))
    try:
        print(json.dumps(inspect(**vars(args.parse_args())), indent=2))
    except (IndexError, KeyError, OSError, ValueError) as error:
        print(json.dumps(dict(outcome="unknown", why=str(error))))
        sys.exit(2)
