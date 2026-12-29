"""Compare preserved launcher-extent trials on the same compositor grid and scene."""
import argparse
import json
import math
import os
from pathlib import Path
from statistics import median
import sys

if __name__ == "__main__":
    for variable in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS", "NUMEXPR_NUM_THREADS"):
        os.environ[variable] = "1"

from clarity_compare import (ANCHOR_SWEEP, CONTEXT, EXPORT, IDENTITY, METRICS, REGIONS, Reject, capture_metrics, identify,
                             read, require, same_pose, setup_targets, transfer)
from clarity_extent import SCALE, geometry_for
from picture_pose import uncovered


def verify_capture_geometry(folder, rows, size, reference=None):
    for row in rows:
        frame = read(folder / f"{row['name']}.json")
        views = frame["submittedProjectionViews"]
        require(frame["capturePoint"] == "post_compositor" and uncovered(frame) and
                [frame["width"], frame["height"]] == list(EXPORT) and len(views) == 2,
                "the compositor samples are not on the common export grid")
        optics = [eye["fovDeg"] for eye in frame["views"]]
        if reference is None:
            reference = optics, views
        require(optics == reference[0], "compositor optics changed")
        for i, (view, anchor) in enumerate(zip(views, reference[1])):
            require(view["eye"] == view["imageArrayIndex"] == i and view["layer"] == frame["layerCount"] - 1 and
                    view["imageRect"] == [0, 0, *size] and view["fovRadians"] == row["angles"][4*i:4*i+4],
                    "the saved projection lacks the independently witnessed eye rectangle")
            orientations = view["orientation"], anchor["orientation"]
            require(math.dist(view["position"], anchor["position"]) <= .01 and
                    min(math.dist(*orientations), math.dist(orientations[0], [-v for v in orientations[1]])) <= .0005 and
                    max(abs(a-b) for a, b in zip(view["fovRadians"], anchor["fovRadians"])) <= .001,
                    "the saved compositor pose or submitted FOV changed")
    return reference


def load(folder, frame_reference):
    result = read(folder / "result.json")
    require(result["trial"] == "clarityextent" and result["outcome"] == "passed" and not result["cleanup"],
            "the extent trial did not produce four passing full-size looks")
    context = result["context"]
    require(context["scene"] == "slope-2" and all(context.get(key) is not None for key in CONTEXT) and all(
        IDENTITY.fullmatch(context[key]) for key in ("dll_sha256", "trial_sha256", "judge_sha256")), "incomplete identities")
    facts = result["numbers"]
    witness = facts["clarity_extent"]
    size, expected = geometry_for(witness["output_per_eye"], SCALE)
    require(list(expected) == witness["input_per_eye"] and witness["scale"] == SCALE and witness["detail"] == 65,
            "the extent witness disagrees with the expected snapped input")
    rows = facts["clarity"]
    require(len(rows) == len(result["looks"]) == 4, "expected four distinct fixed looks")
    frame_reference = frame_reference or rows[0]["before"]
    for i, row in enumerate(rows):
        require(row["name"] == f"extent{SCALE}_{i}" and result["looks"][row["name"]] == "passed" and
                row["scale"] == SCALE and row["input"] == list(expected) and row["capture"] == list(EXPORT),
                "a look, grid, or snapped input is unverified")
        before, after = row["before"], row["after"]
        for item in (before, after):
            require(same_pose(frame_reference["pose"], item["pose"]) and abs(item["ipd"] - frame_reference["ipd"]) <= .01 and
                    transfer(item) == transfer(frame_reference) == (witness["transfer"], witness["view_format"], 65),
                    "changed camera, eye separation, transfer, or sharpness")
        require(before["stamp"][0] == after["stamp"][0] and before["lease"] == after["lease"] and
                before["stamp"][1] < after["stamp"][1] and before["stamp"][2] < after["stamp"][2] and
                before["serial"] < after["serial"], "missing fresh stereo after the capture")
    return context, rows, witness, facts["extent_launch"]


def compare_repeats(groups):
    out = {}
    for eye in ("left", "right"):
        out[eye] = {}
        for region in REGIONS:
            measures = {}
            for metric in METRICS:
                samples = [[shot[eye][region].get(metric) for shot in group] for group in groups]
                if any(None in sample for sample in samples):
                    measures[metric] = None
                    continue
                bands = [(min(sample), max(sample)) for sample in samples]
                delta = median(samples[1]) - median(samples[0])
                measures[metric] = dict(delta=delta, ranges=bands, medians=[median(sample) for sample in samples],
                                        outside_repeat_spans=abs(delta) > max(hi-lo for lo, hi in bands),
                                        disjoint=bands[0][1] < bands[1][0] or bands[1][1] < bands[0][0])
            out[eye][region] = measures
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--anchor", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("folders", type=Path, metavar="TRIAL", nargs=3)
    args = parser.parse_args()
    require(len({p.resolve() for p in args.folders}) == 3 and all(
        not args.output.resolve().is_relative_to(p.resolve()) for p in (args.anchor, *args.folders)),
        "keep the output outside three distinct preserved visits")
    anchor_context, anchor_rows = identify(args.anchor, "clarity", ANCHOR_SWEEP)
    anchor_paths = tuple(args.anchor / f"{anchor_rows[0]['name']}_{eye}.png" for eye in ("left", "right"))
    identity = []
    for folder in args.folders:
        identity.append(load(folder, identity[0][1][0]["before"] if identity else None))
    base = identity[0][0]
    for context, _, _, _ in identity:
        require(all(context[k] == base[k] for k in (*CONTEXT, "dll_sha256", "trial_sha256", "judge_sha256")),
                "the three visits require the same scene, host, graphics, DLL, judge, and trial")
    require(base["scene_sha256"] == anchor_context["scene_sha256"], "the landmark anchor came from another scene save")
    targets = setup_targets(anchor_paths, args.folders[0], identity[0][1][0])
    metadata = None
    runs = []
    for folder, (_, rows, witness, launch) in zip(args.folders, identity):
        size = witness["output_per_eye"]
        metadata = verify_capture_geometry(folder, rows, size, metadata)
        images = capture_metrics(folder, rows, targets, size=size)
        runs.append(dict(trial=folder.name, launcher=launch, extent=witness, looks=images))
    summary = []
    for run in runs[1:]:
        duplicate = run["extent"]["output_per_eye"] == runs[0]["extent"]["output_per_eye"]
        summary.append(dict(trial=run["trial"], duplicate_extent=duplicate,
                            regions=compare_repeats([runs[0]["looks"], run["looks"]])))
    args.output.write_text(json.dumps(dict(context=base, regions=REGIONS, runs=runs, vs_first=summary),
                                      allow_nan=False, indent=2), encoding="utf-8")


if __name__ == "__main__":
    try:
        main()
    except (KeyError, OSError, TypeError, Reject) as error:
        print(f"Extent comparison unavailable: {error}", file=sys.stderr)
        sys.exit(1)
