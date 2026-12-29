"""Read completed slope-2 clarity trials and compare their matched captured regions."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import sys

if __name__ == "__main__":
    for name in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        os.environ[name] = "1"
import numpy as np
from PIL import Image

from clarity_measure import INPUTS, SIZE
from clarity_runs import PQ_SWEEP, SCALE_SWEEP
from picture_pose import uncovered

ANCHOR_SWEEP = (60, 60, 65, 60, 70, 60)
EXPORT = (2064, 2208)
# Matched on the original slope-2 camera using the 003-clarity 60% controls only.
REGIONS = {
    "far_left_ridge": ((668, 1182, 96, 66), (305, 1182, 96, 66)),
    "far_right_ridge": ((1244, 1244, 96, 66), (881, 1244, 96, 66)),
    "nearer_ground": ((1564, 1974, 96, 66), (1173, 1974, 96, 66)),
}
CONTEXT = ("scene", "scene_sha256", "profile", "graphics_sha256", "host_commit", "views")
IDENTITY = re.compile(r"[a-f0-9]{64}")
METRICS = ("gradient_ratio", "mean_code", "matched_light_mae", "edge_halo_p95", "edge_width_median")


class Reject(ValueError):
    pass


def require(ok, reason):
    if not ok:
        raise Reject(reason)


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def shader_identity(hashes):
    require(len(hashes) == 3 and hashes[0] == hashes[2] and hashes[0] != hashes[1],
            "the shader bracket needs the same baseline DLL at both ends and a distinct middle DLL")


def compare(candidate, first, last, weight, controls):
    reference = first * (1 - weight) + last * weight
    span = max(controls) - min(controls)
    return dict(candidate=candidate, reference=reference, delta=candidate-reference,
                bracket_change=abs(first-last), control_span=span, outside_controls=abs(candidate-reference) > span)


def same_pose(reference, pose):
    return len(reference) == len(pose) == 3 and all(math.dist(a, b) <= limit
                                                  for a, b, limit in zip(reference, pose, (.01, .001, .001)))


def transfer(sample):
    return sample["transfer"], sample["format"], sample["detail"]


def identify(folder, expected_trial, order, reference=None):
    result = read(folder / "result.json")
    records = result["numbers"]["clarity"]
    context = result["context"]
    require(result["trial"] == expected_trial and result["outcome"] == "passed" and not result["cleanup"],
            f"{folder.name} is not a completed passing {expected_trial} run")
    require(context["scene"] == "slope-2" and all(context.get(key) is not None for key in CONTEXT),
            "missing slope-2 manifest or comparison context")
    require(all(IDENTITY.fullmatch(context[key]) for key in ("dll_sha256", "trial_sha256", "judge_sha256")),
            "missing build identity")
    require(tuple(row["scale"] for row in records) == order and len(result["looks"]) == len(order), "wrong capture sequence")
    for i, row in enumerate(records):
        stem = "filter" if expected_trial == "claritypq" else "scale"
        require(row["name"] == f"{stem}{row['scale']}_{i}" and result["looks"].get(row["name"]) == "passed",
                "missing or failed official judged look")
        require(tuple(row["input"]) == INPUTS[row["scale"]] and tuple(row["capture"]) == EXPORT,
                "unexpected drawn or recorded resolution")
        before, after = row["before"], row["after"]
        ref = reference or records[0]["before"]
        for item in (before, after):
            require(same_pose(ref["pose"], item["pose"]) and abs(item["ipd"] - ref["ipd"]) <= .01,
                    "the capture left the slope-2 target camera")
            require(transfer(item) == transfer(ref) and item["detail"] == 65, "changed transfer or sharpness")
            if expected_trial == "claritypq":
                require(transfer(item) == ("pq_2020", 24, 65), "expected effective R10 PQ")
        require(before["stamp"][0] == after["stamp"][0] and before["lease"] == after["lease"] and
                before["stamp"][1] < after["stamp"][1] and before["stamp"][2] < after["stamp"][2] and
                before["serial"] < after["serial"], "missing fresh stereo witness around a capture")
    return context, records


def gradients(a, step=1):
    return .5 * (abs(a[:-step, step:] - a[:-step, :-step]) + abs(a[step:, :-step] - a[:-step, :-step]))


def luma_frame(path):
    with Image.open(path) as picture:
        require(picture.mode == "RGBA" and picture.size == EXPORT and "srgb" in picture.info, "expected the simulator's sRGB export")
        return np.asarray(picture, dtype=np.float32)[:, :, :3] @ np.array([.2126, .7152, .0722], np.float32)


def crop(image, box):
    x, y, w, h = box
    require(0 <= x <= image.shape[1] - w and 0 <= y <= image.shape[0] - h, "target region outside capture")
    return image[y:y+h, x:x+w]


def locate(image, template, box, radius):
    """Recover the same patch after the small camera offset from the archived anchor."""
    x, y, w, h = box
    def find(options, stride):
        centered = template[::stride, ::stride].copy()
        centered -= np.mean(centered)
        reference_norm = np.linalg.norm(centered)
        require(reference_norm > 0, "flat target template")
        def match(dx, dy):
            other = crop(image, (x+dx, y+dy, w, h))[::stride, ::stride].copy()
            other -= np.mean(other)
            return float(np.sum(centered*other) / max(.0001, reference_norm*np.linalg.norm(other)))
        return max((match(dx, dy), dx, dy) for dx, dy in options)
    grid = range(-radius, radius+1, 3)
    _, dx, dy = find(((i, j) for i in grid for j in grid), 3)
    q, dx, dy = find(((i, j) for i in range(max(-radius, dx-3), min(radius, dx+3)+1)
                     for j in range(max(-radius, dy-3), min(radius, dy+3)+1)), 1)
    require(q >= .95, f"slope-2 landmark correlation {q:.4f} below .95")
    found = (x+dx, y+dy, w, h)
    return crop(image, found), found, q


def setup_targets(anchors, first, first_record):
    regions = []
    for eye, side in enumerate(("left", "right")):
        reference = luma_frame(anchors[eye])
        actual = luma_frame(first / f"{first_record['name']}_{side}.png")
        entries = {}
        for key, boxes in REGIONS.items():
            old = crop(reference, boxes[eye])
            try:
                template, box, score = locate(actual, old, boxes[eye], 33)
                entries[key] = dict(template=template.copy(), box=box, anchor_match=score, edges=edge_coordinates(template))
            except Reject as failure:
                entries[key] = dict(unavailable=str(failure))
        require(any("template" in item for item in entries.values()), f"none of the archived landmarks match the {side} eye")
        regions.append(entries)
    return regions


def aligned(anchor, current):
    # Fit a small translation using low-passed local luma, allowing independent gain and offset in the fit.
    def low(a):
        for axis in (0, 1):
            a = .25 * (np.roll(a, 1, axis) + 2*a + np.roll(a, -1, axis))
        return a
    a, b = low(anchor), low(current)
    dy, dx = np.gradient(a)
    trim = np.s_[5:-5, 5:-5]
    center = a[trim] - np.mean(a[trim])
    m = np.stack((dx[trim], dy[trim], center, np.ones_like(center)), axis=-1).reshape(-1, 4)
    z = (b[trim] - a[trim]).ravel()
    estimate = np.linalg.lstsq(m, z, rcond=None)[0]
    error = np.abs(z - m @ estimate)
    use = error <= np.quantile(error, .8)
    sx, sy, _, _ = np.linalg.lstsq(m[use], z[use], rcond=None)[0]
    require(max(abs(sx), abs(sy)) < .75, "a target patch moved by more than the analysis can align")
    yy, xx = np.indices(current.shape)
    # Sampling the shifted data in the opposite direction puts its target on the reference grid.
    px, py = xx-sx, yy-sy
    ix = np.floor(px).astype(int).clip(0, current.shape[1]-2)
    iy = np.floor(py).astype(int).clip(0, current.shape[0]-2)
    fx, fy = px-ix, py-iy
    result = ((1-fy)*((1-fx)*current[iy, ix]+fx*current[iy, ix+1]) +
              fy*((1-fx)*current[iy+1, ix]+fx*current[iy+1, ix+1]))
    return result, [float(sx), float(sy)]


def edge_coordinates(a):
    h, w = a.shape
    y, x = np.mgrid[9:h-9:3, 9:w-9:3].reshape(2, -1)
    sampled = []
    offsets = np.arange(-6, 7)
    for dx, dy in ((1, 0), (0, 1)):
        lines = a[y[:, None] + offsets*dy, x[:, None] + offsets*dx]
        left, right = np.mean(lines[:, :3], axis=1), np.mean(lines[:, -3:], axis=1)
        delta = abs(right-left)
        good = (delta >= 18) & (np.ptp(lines[:, :3], axis=1) < .3*delta) & (np.ptp(lines[:, -3:], axis=1) < .3*delta)
        # Center the support on a single dominant step, not a patch with repeated stripes.
        power = abs(np.diff(lines, axis=1))
        good &= (power.argmax(axis=1) >= 3) & (power.argmax(axis=1) <= 8) & (np.sum(power, axis=1) <= delta*1.65)
        sampled.extend(zip(x[good], y[good], np.full(good.sum(), dx), np.full(good.sum(), dy)))
    return np.asarray(sampled, dtype=int).reshape(-1, 4)


def edge_result(a, points):
    if not len(points):
        return None, None
    x, y, dx, dy = points.T
    offsets = np.arange(-6, 7)
    lines = a[y[:, None]+offsets*dy[:, None], x[:, None]+offsets*dx[:, None]]
    left, right = np.mean(lines[:, :3], axis=1), np.mean(lines[:, -3:], axis=1)
    amplitude = abs(right-left)
    lines = lines - left[:, None]
    lines *= np.where(right > left, 1, -1)[:, None]
    halo = np.maximum(0, np.maximum(-np.min(lines, axis=1), np.max(lines, axis=1)-amplitude))
    norm = lines / np.maximum(amplitude[:, None], 1)
    def crossing(level):
        first = np.argmax(norm >= level, axis=1).clip(1)
        row = np.arange(len(first))
        low, high = norm[row, first-1], norm[row, first]
        return first - 1 + (level-low) / np.maximum(high-low, .00001)
    width = crossing(.9) - crossing(.1)
    good = (amplitude > 12) & (width > 0) & (width < 10)
    if not good.any():
        return None, None
    return float(np.quantile(halo[good], .95)), float(np.median(width[good]))


def measure(raw, anchor, edges):
    moved, shift = aligned(anchor, raw)
    area = np.s_[8:-8, 8:-8]
    current = raw[area]
    halo, width = edge_result(moved, edges)
    return dict(shift_xy=shift, mean_code=float(np.mean(current)),
                matched_light_mae=float(np.mean(abs(moved[area] - anchor[area]))),
                gradient_ratio=float(np.mean(gradients(current)) / max(.0001, np.mean(gradients(current, 4)))),
                edge_count=len(edges), edge_halo_p95=halo, edge_width_median=width)


def capture_metrics(folder, records, targets, proof=None, size=SIZE):
    results = []
    for record in records:
        name = record["name"]
        frame = read(folder / f"{name}.json")
        views = frame["submittedProjectionViews"]
        require(frame["capturePoint"] == "post_compositor" and uncovered(frame) and len(views) == 2,
                "capture is outside the expected compositor projection")
        for eye, view in enumerate(views):
            require(view["eye"] == view["imageArrayIndex"] == eye and view["imageRect"] == [0, 0, *size] and
                    view["fovRadians"] == record["angles"][4*eye:4*eye+4], "capture projection changed")
        result = dict(name=name, time=frame["displayTimeNs"], frame=frame["frameIndex"])
        for eye, side in enumerate(("left", "right")):
            path = folder / f"{name}_{side}.png"
            if proof is not None:
                with path.open("rb") as stream:
                    require(hashlib.file_digest(stream, "sha256").hexdigest() == proof[name][side], "common-judge capture hash differs")
            image = luma_frame(path)
            areas = {}
            for key, target in targets[eye].items():
                if "unavailable" in target:
                    areas[key] = target.copy()
                    continue
                try:
                    tile, box, score = locate(image, target["template"], target["box"], 6)
                    areas[key] = measure(tile, target["template"], target["edges"])
                    areas[key].update(box=box, texture_match=score)
                except Reject as failure:
                    areas[key] = dict(unavailable=str(failure))
            result[side] = areas
        results.append(result)
    require(all(a["time"] < b["time"] and a["frame"] < b["frame"] for a, b in zip(results, results[1:])),
            "capture projection times or frame IDs did not advance")
    return results


def summarize(first, middle, last, controls, weight):
    result = {}
    for side in ("left", "right"):
        result[side] = {}
        for name in REGIONS:
            rows = {}
            for metric in METRICS:
                def values(samples):
                    return [r[side][name].get(metric) for r in samples]
                sets = [values(x) for x in (first, middle, last, controls)]
                if any(value is None for group in sets for value in group):
                    rows[metric] = None
                    continue
                before, change, after = [float(np.median(z)) for z in sets[:3]]
                rows[metric] = compare(change, before, after, weight, sets[3])
            result[side][name] = rows
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--anchor", required=True, type=Path, help="the original 003-clarity folder")
    p.add_argument("--output", required=True, type=Path)
    p.add_argument("--common-judge", type=Path, help="optional exact re-judgment proof with recorded PNG hashes")
    cases = p.add_subparsers(dest="mode", required=True)
    cases.add_parser("scale").add_argument("folders", type=Path, nargs=1)
    shader = cases.add_parser("pq")
    shader.add_argument("folders", type=Path, nargs=3, metavar="TRIAL", help="baseline, PQ candidate, then baseline")
    args = p.parse_args()
    for source in (args.anchor, *args.folders):
        require(not args.output.resolve().is_relative_to(source.resolve()), "keep numeric output outside the capture archives")
    baseline, reference = identify(args.anchor, "clarity", ANCHOR_SWEEP)
    anchor_paths = tuple(args.anchor / f"{reference[0]['name']}_{eye}.png" for eye in ("left", "right"))
    order = SCALE_SWEEP if args.mode == "scale" else PQ_SWEEP
    name = "clarity" + args.mode
    first = identify(args.folders[0], name, order)
    frame_reference = first[1][0]["before"]
    anchor_pose = reference[0]["before"]["pose"]
    require(all(math.dist(a, b) <= bound for a, b, bound in zip(anchor_pose, frame_reference["pose"], (.075, .018, .018))),
            "the slope-2 camera is too far from the archived landmarks")
    require(transfer(frame_reference) == transfer(reference[0]["before"]) and
            abs(frame_reference["ipd"] - reference[0]["before"]["ipd"]) <= .01, "source transfer or eye separation differs from the anchor")
    identity = [first] + [identify(path, name, order, frame_reference) for path in args.folders[1:]]
    for context, _ in identity:
        require(all(context[k] == baseline[k] for k in CONTEXT), "scene, graphics, host or profile changed from the anchor")
    dlls = [context["dll_sha256"] for context, _ in identity]
    judges = [context["judge_sha256"] for context, _ in identity]
    warnings = []
    common = read(args.common_judge) if args.common_judge else None
    if len(set(judges)) != 1 and common is None:
        warnings.append("The official looks passed with different judge executables. Interpret the numeric comparison as descriptive.")
    if args.mode == "pq":
        shader_identity(dlls)
        require(len({context["trial_sha256"] for context, _ in identity}) == 1, "shader trial source differs across the bracket")
        require(len({path.resolve() for path in args.folders}) == 3, "use three distinct completed trial folders")
    targets = setup_targets(anchor_paths, args.folders[0], first[1][0])
    anchored = [{key: {field: value for field, value in v.items() if field in ("box", "anchor_match", "unavailable")}
                 for key, v in eye.items()} for eye in targets]
    proofs = []
    for path, (context, records) in zip(args.folders, identity):
        proof = None
        if common is not None:
            require(IDENTITY.fullmatch(common["judge"]), "invalid common judge identity")
            trial_number = read(path / "result.json")["number"]
            claim = common["results"][str(trial_number)]
            require(claim["dll"] == context["dll_sha256"] and claim["original_judge"] == context["judge_sha256"],
                    "common-judge proof identifies a different trial")
            proof = claim["pairs"]
            require(all(proof[r["name"]]["same"] is True and proof[r["name"]]["result"]["verdict"] == "passed"
                        for r in records), "common judge did not exactly reproduce the original verdict")
        proofs.append(proof)
    runs = [capture_metrics(path, record, targets, proof)
            for path, (_, record), proof in zip(args.folders, identity, proofs)]
    comparisons = []
    if args.mode == "scale":
        shots = runs[0]
        controls = [shots[i] for i in range(0, len(shots), 2)]
        for i in range(1, len(shots), 2):
            a, b, c = shots[i-1:i+2]
            weight = (b["time"]-a["time"]) / (c["time"]-a["time"])
            comparisons.append(dict(name=b["name"], time_weight=weight, regions=summarize([a], [b], [c], controls, weight)))
    else:
        a, b, c = runs
        if a[-1]["time"] < b[0]["time"] and b[-1]["time"] < c[0]["time"]:
            center = [float(np.median([shot["time"] for shot in group])) for group in runs]
            weight = (center[1]-center[0]) / (center[2]-center[0])
        else:
            weight = .5
            warnings.append("Projection clocks cannot order the visits. Baseline medians receive equal weight.")
        comparisons.append(dict(name="PQ versus the two baseline DLL visits", time_weight=weight,
                                regions=summarize(a, b, c, a+c, weight)))
    args.output.write_text(json.dumps(dict(mode=args.mode, dll_sha256=dlls, judge_sha256=judges,
                                           common_judge_sha256=common["judge"] if common else None,
                                           warnings=warnings, roi=REGIONS, anchored_targets=anchored,
                                           runs=runs, comparisons=comparisons),
                                      indent=2, allow_nan=False), encoding="utf-8")
    print(f"{len(comparisons)} numeric comparisons from passed trials. See {args.output}")


if __name__ == "__main__":
    try:
        main()
    except (Reject, KeyError, TypeError, OSError) as error:
        print(f"Comparison unavailable: {error}", file=sys.stderr)
        sys.exit(1)
