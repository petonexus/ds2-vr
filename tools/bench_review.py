"""Summaries of retained telemetry and captures only. The game's verdicts are never rewritten."""
from collections import Counter, defaultdict, deque
import colorsys
import json
import math
from pathlib import Path
import re
from statistics import median
import uuid

import bench_data as data
from launcher import image_status
import machine
from picture_pose import uncovered
import saves

TILE = 16
MAX_GAP_MS = 50
FLASH = 60
BASE_DRIFT = 15
SLOW = 10  # same investigation floor as lab/trials/speed.py


def stats(values):
    ordered = sorted(v for v in values if data.numeric(v))
    if not ordered:
        return None
    return {"n": len(ordered), "min": ordered[0], "median": round(median(ordered), 2), "max": ordered[-1],
            "p10": ordered[math.ceil(len(ordered) / 10) - 1]}


def fps_sample(row):
    """One headset interval. A frame can contribute to multiple rates."""
    original, generated, submitted = (row.get(name) for name in ("fps_original", "fps_generated", "fps_submitted"))
    if not all(type(value) is int and 0 <= value <= 9999 for value in (original, submitted)):
        return {}
    if generated is not None and not (type(generated) is int and 0 <= generated <= submitted):
        return {}
    result = dict(fps_original=original, fps_generated=generated, fps_submitted=submitted)
    peak = row.get("fps_pair_peak_ms")
    if type(peak) is int and 0 < peak <= 10000:
        result["fps_pair_peak_ms"] = peak
    return result


def performance(lab, runs, samples=False, start=0, end=None):
    if not data.numeric(start) or start < 0 or (end is not None and (not data.numeric(end) or end <= start)):
        raise ValueError("need a nonnegative start and a later end in seconds")
    if not runs:
        runs = sorted(p.parent.name for p in (lab / "evidence/game").glob("*/headset.jsonl") if data.RUN.fullmatch(p.parent.name))
    return dict(sessions=[session_stats(lab, run, samples, start, end) for run in runs], slow_below=SLOW,
                start_s=start, end_exclusive_s=end,
                scope="First-person eye samples outside the panel. FPS counters overlap. "
                      "Invalid lines count the entire session because they may lack a time. Compare routes under matched conditions.")


def session_stats(lab, run, include_samples, start=0, end=None):
    groups = {}
    marks = []
    source = None
    last_counts = {}
    excluded = invalid = 0
    previous = previous_group = None
    for item in data.telemetry(lab, run):
        if item is None:
            invalid += 1
            previous = previous_group = None
            continue
        t, row = item
        if source is None:
            source = data.telemetry_source(row)
        if t < start or (end is not None and t >= end):
            continue
        # A checklist change often arrives with the panel open. Keep the time, never score that row.
        if isinstance(row.get("incidents"), list):
            marks.extend(dict(t=t, id=key) for key in row["incidents"]
                         if isinstance(key, str) and re.fullmatch(r"[A-Za-z0-9_-]{1,64}", key))
        rate, layer = row.get("pairs_per_second"), row.get("frame_generation")
        width, height = row.get("eye_width"), row.get("eye_height")
        if (row.get("state") != "eyes" or row.get("first_person") is not True
                or row.get("panel", False) is not False or row.get("ok", True) is not True or not data.numeric(rate) or rate < 0
                or not isinstance(layer, bool) or not all(type(n) is int and n > 0 for n in (width, height))):
            excluded += 1
            previous = previous_group = None
            continue
        version = row.get("version") if type(row.get("version")) is int else None
        limit = image_status.pico_limit(row)
        key = (layer, width, height, version, limit)
        counts = {k: row[k] for k in data.COUNTERS if type(row.get(k)) is int and row[k] >= 0}
        if any(counts[k] < last_counts[k] for k in counts.keys() & last_counts.keys()):
            previous = previous_group = None
        last_counts = counts
        group = groups.setdefault(key, dict(frame_generation=layer, eye=[width, height], version=version,
                                            pico_limit_percent=limit, samples=[], slow=[]))
        card = row.get("card") if isinstance(row.get("card"), dict) else {}
        ofxr = row.get("ofxr") if layer and isinstance(row.get("ofxr"), dict) else {}
        sample = dict(t=t, pairs_s=rate, **fps_sample(row))
        if (scale := image_status.percent(row.get("eye_percent"), 50)) is not None:
            sample["eye_percent"] = scale
        if group["samples"] and (key != previous_group or not 0 < t - group["samples"][-1]["t"] <= 5):
            sample["break_before"] = True
        previous_group = key
        for name, value in (("memory_mb", card.get("used_mb")), ("busy_percent", card.get("busy_percent")),
                            ("latency_ms", ofxr.get("latency_ms")), ("output_fps", ofxr.get("output_fps"))):
            if data.numeric(value) and value >= 0:
                sample[name] = value
        if rate < SLOW:
            spans = group["slow"]
            if previous != key or not 0 < t - spans[-1]["end_s"] <= 5:
                spans.append(dict(start_s=t, end_s=t, n=0, minimum=rate))
            span = spans[-1]
            span.update(end_s=t, n=span["n"] + 1, minimum=min(rate, span["minimum"]))
        previous = key if rate < SLOW else None
        group["samples"].append(sample)
    for group in groups.values():
        points = group["samples"]
        for field in ("pairs_s", "memory_mb", "busy_percent", "latency_ms", "output_fps",
                      "fps_original", "fps_generated", "fps_submitted", "fps_pair_peak_ms", "eye_percent"):
            group[field] = stats(p.get(field) for p in points)
        if not include_samples:
            del group["samples"]
    return dict(run=run, groups=list(groups.values()), invalid_lines=invalid, excluded=excluded, marks=marks,
                **(source or data.telemetry_source({})))


def vector(value):
    return isinstance(value, list) and len(value) == 3 and all(data.numeric(x) for x in value)


def poses(lab, key):
    path = data.evidence(lab, key)
    result = data.record(path)
    if result["outcome"] == "broken":
        return dict(id=key, available=False, samples=[], why="the bench failed during this trial")
    frames = []
    for file in path.parent.glob("*.json"):
        if file == path:
            continue
        try:
            row = data.read(file)
            head = row["head"]
            if not (vector(head["pos"]) and vector(head["ypr"]) and type(row["displayTimeNs"]) is int):
                continue
            sample = dict(name=file.stem, frame=row["frameIndex"], time=row["displayTimeNs"], head=head["pos"], ypr=head["ypr"])
            for side, field in (("left", "handL"), ("right", "handR")):
                hand = row.get(field) or {}
                sample[side] = hand.get("grip") if hand.get("valid") is True and vector(hand.get("grip")) else None
            elbows = result.get("numbers", {}).get(file.stem)
            sample["elbow_cm"] = ({s: elbows[s] for s in ("left", "right") if vector(elbows.get(s))}
                                  if result["trial"] == "reach" and isinstance(elbows, dict) else None)
            sample["controls"] = {k: v for k, v in row.get("controls", {}).items() if v and v != [0, 0]}
            frames.append(sample)
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            continue
    frames.sort(key=lambda entry: entry["time"])
    if frames:
        start = frames[0]["time"]
        for entry in frames:
            entry["t_ms"] = round((entry.pop("time") - start) / 1e6, 2)
    return dict(id=key, samples=frames, available=bool(frames),
                scope="Captured poses in metres, angles in degrees. Elbows are relative to each shoulder. No interpolation.")


def pixels(path, row, colour=False):
    """Calculate 16 px block means on the CPU. Never write or open an image in a viewer."""
    try:
        from PIL import Image
    except ImportError:
        raise machine.Failed("reading saved pictures requires Pillow") from None
    with Image.open(path) as picture:
        if (picture.format != "PNG" or picture.size != (row["width"], row["height"])
                or picture.width * picture.height > 24_000_000 or min(picture.size) < TILE):
            raise ValueError("inconsistent or unsupported picture size")
        if colour:
            import numpy as np
            cols, rows = picture.width // TILE, picture.height // TILE
            rgb = np.asarray(picture.convert("RGB"))[:rows*TILE, :cols*TILE]
            return rgb.reshape(rows, TILE, cols, TILE, 3).mean(axis=(1, 3)).reshape(-1, 3)
        return picture.convert("L").reduce(TILE).tobytes()


def colour_map(folder, row):
    meta = data.read(folder / "eyes.json")
    views = meta.get("views", [])
    if (not isinstance(views, list) or len(views) != 2 or not all(isinstance(v, dict) for v in views)
            or not views[0].get("fovDeg") or views[0]["fovDeg"] != views[1].get("fovDeg")
            or not all(type(meta.get(key)) is int for key in ("width", "height"))):
        return dict(available=False, why="missing or different lens angles")
    left, right = (pixels(folder / f"eyes_{side}.png", meta, True) for side in ("left", "right"))
    cells = []
    for i, (a, b) in enumerate(zip(left, right)):
        if max(a) - min(a) <= 45:
            continue
        delta = abs(colorsys.rgb_to_hsv(*a)[0] - colorsys.rgb_to_hsv(*b)[0])
        turn = min(delta, 1 - delta) * 360
        if turn > 50:
            y, x = divmod(i, meta["width"] // TILE)
            cells.append(dict(x=x*TILE, y=y*TILE, hue=round(float(turn), 1)))
    return dict(available=True, width=meta["width"], height=meta["height"], tile=TILE, tiles=len(left),
                recorded_neon=row.get("numbers", {}).get("tiles_neon"), rechecked_neon=len(cells), cells=cells,
                scope="HSV recheck of the equal-lens eyecolour trial. Positions start at the top left. No new verdict.")


def frame(path):
    try:
        row = data.read(path)
        index = int(path.stem.rsplit("_f", 1)[1])
        if (row["frameIndex"] != index or not uncovered(row) or not vector(row["head"]["pos"])
                or row.get("sessionState", "FOCUSED") != "FOCUSED"
                or not 0 <= row["finiteBurstIndex"] < row["finiteBurstCount"]
                or not vector(row["head"]["ypr"]) or not all(type(row[key]) is int for key in
                    ("displayTimeNs", "finiteBurstId", "finiteBurstIndex", "finiteBurstCount", "width", "height"))):
            return None
        return row
    except (KeyError, OSError, ValueError, TypeError):
        return None


def unsuitable(rows):
    if not all(rows):
        return "missing"
    for row in rows:
        controls = row.get("controls", {})
        if not isinstance(controls, dict):
            return "missing"
        if any(controls.get(stick, [0, 0]) != [0, 0] for stick in ("stickL", "stickR")):
            return "motion"
    for a, b in zip(rows, rows[1:]):
        if (any(b[x] != a[x] for x in ("finiteBurstId", "finiteBurstCount", "width", "height"))
                or any(b[x] != a[x] + 1 for x in ("frameIndex", "finiteBurstIndex"))):
            return "sequence"
        if not 0 < b["displayTimeNs"] - a["displayTimeNs"] <= MAX_GAP_MS * 1_000_000:
            return "gap"
        if (math.dist(a["head"]["pos"], b["head"]["pos"]) > 0.002
                or math.dist(a["head"]["ypr"], b["head"]["ypr"]) > 0.1):
            return "motion"
    return None


def burst(files):
    skipped, events, checked, window = Counter(), [], 0, deque(maxlen=3)
    for file in files:
        window.append((file, frame(file), {}))
        if len(window) < 3:
            continue
        why = unsuitable([entry[1] for entry in window])
        if why:
            skipped[why] += 1
            continue
        try:
            for path, meta, values in window:
                for eye in ("left", "right"):
                    if eye not in values:
                        values[eye] = pixels(path.with_name(f"{path.stem}_{eye}.png"), meta)
        except (OSError, ValueError):
            skipped["picture"] += 1
            continue
        checked += 1
        mid = window[1][1]
        for eye in ("left", "right"):
            hits = defaultdict(list)
            for i, (a, b, c) in enumerate(zip(*(entry[2][eye] for entry in window))):
                if abs(a - c) <= BASE_DRIFT and min(abs(a - b), abs(c - b)) >= FLASH:
                    hits["dark" if b < a else "bright"].append((abs((a + c) / 2 - b), i, [a, b, c]))
            for kind, tiles in hits.items():
                delta, i, levels = max(tiles)
                y, x = divmod(i, math.ceil(mid["width"] / TILE))
                events.append(dict(frame=mid["frameIndex"], eye=eye, kind=kind, x=x*TILE, y=y*TILE,
                                   delta=delta, tiles=len(tiles), levels=levels))
    return dict(frames=len(files), checked=checked, skipped=skipped, events=events)


def visual(lab, key):
    path = data.evidence(lab, key)
    row = data.record(path)
    name = row["trial"]
    info = dict(id=key, trial=name, source_outcome=row["outcome"])
    if row["outcome"] == "broken":
        return dict(info, available=False, why="the bench failed during this trial")
    if name == "eyecolour":
        try:
            return info | colour_map(path.parent, row)
        except (OSError, ValueError):
            return dict(info, available=False, why="missing or invalid capture data")
    if name == "same":
        looks = []
        for label, verdict in row.get("verdicts", {}).items():
            if not isinstance(verdict, dict):
                continue
            metrics = verdict.get("metrics", {})
            if "tiles_over" in metrics:
                looks.append(dict(name=label, verdict=verdict.get("verdict")) |
                             {k: metrics.get(k) for k in ("width", "height", "tiles", "tiles_over", "limit", "worst_tiles")})
        return dict(info, looks=looks, available=bool(looks), scope="Top tiles recorded by the equal-eye judge only.")
    if name != "flicker" and not (name == "smoke" and row.get("context", {}).get("burst_frames")):
        raise machine.Failed(f"unsupported visual trial {name!r}, use flicker, same or eyecolour")
    groups = defaultdict(list)
    for file in sorted(path.parent.glob("*_f*.json")):
        match = re.fullmatch(r"(\w+)_f[0-9]+", file.stem)
        if match:
            groups[match[1]].append(file)
    bursts = {name: burst(files) for name, files in groups.items()}
    return dict(info, bursts=bursts, available=any(b["checked"] for b in bursts.values()),
                tile=TILE, minimum_jump=FLASH, maximum_drift=BASE_DRIFT, maximum_gap_ms=MAX_GAP_MS,
                scope="Single-frame luminance candidates in stationary triples only. An empty event list leaves other times and movement untested.")


def latest_day(lab):
    """Use the run date. An aborted start or a partial telemetry line alone should not hide yesterday."""
    folder = lab / "evidence/game"
    for run in sorted(folder.glob("*-*"), reverse=True):
        if not data.RUN.fullmatch(run.name) or not run.is_dir():
            continue
        if any(p.is_file() and data.ITEM.fullmatch(p.parent.name) for p in run.glob("trials/*/result.json")):
            return run.name[:8]
        if (run / "headset.jsonl").is_file() and any(data.telemetry(lab, run.name)):
            return run.name[:8]
    raise machine.Failed("no saved results in this lab")


def report(lab, day):
    """A portable snapshot. Only numbers and capture labels enter the report, never game pictures or paths."""
    if day == "latest":
        day = latest_day(lab)
    if not re.fullmatch("[0-9]{8}", day):
        raise machine.Failed("day must be YYYYMMDD or latest")
    folder = lab / "evidence/game"
    summary = data.history(lab, day=day, limit=0)
    audit = data.audit(lab, day=day, limit=None)
    for item in audit["items"]:
        item.pop("why")  # error messages can contain private paths or game text
    runs = sorted(p.parent.name for p in folder.glob(f"{day}-*/headset.jsonl") if data.RUN.fullmatch(p.parent.name))
    if not runs and not audit["total"]:
        raise machine.Failed("no saved results for that day")
    content = dict(day=day, history=summary, audit=audit, sessions=[session_stats(lab, run, True) for run in runs],
                   visual=[], poses=[], unavailable=[], slow_below=SLOW)
    for path in sorted(folder.glob(f"{day}-*/trials/*/result.json"), reverse=True):
        key = f"{path.parents[2].name}/{path.parent.name}"
        name = path.parent.name.partition("-")[2]
        if name == "smoke" and not any(path.parent.glob("rest_f*.json")):
            continue
        if name not in ("same", "eyecolour", "flicker", "reach", "hands", "smoke"):
            continue
        try:
            section, check = ("poses", poses) if name in ("reach", "hands") else ("visual", visual)
            item = check(lab, key)
            if item["available"]:
                content[section].append(item)
            else:
                content["unavailable"].append(key)
        except (OSError, KeyError, ValueError, TypeError, AttributeError, machine.Failed):
            content["unavailable"].append(key)
    template = Path(__file__).with_name("bench_report.html").read_text(encoding="utf-8")
    payload = json.dumps(content, allow_nan=False, separators=(",", ":")).replace("<", "\\u003c")
    target = lab / "bench/reports" / f"{day}-{uuid.uuid4().hex[:12]}.html"
    target.parent.mkdir(parents=True, exist_ok=True)
    saves.write_atomic(target, template.replace("__BENCH_DATA__", payload))
    return dict(day=day, path=str(target), trials=summary["count"], sessions=len(runs), unavailable=content["unavailable"])
