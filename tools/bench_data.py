"""Offline analysis of the lab. No game process, simulator, save access or script execution."""
from collections import Counter, defaultdict
import hashlib
from itertools import combinations
import json
import math
from pathlib import Path
import re
import statistics
import subprocess
import sys

import machine
import scenes
import trial

RUN = re.compile(r"[0-9]{8}-[0-9]{6}")
ITEM = re.compile(r"[0-9]{3,}-\w+")


def finite(value):
    parsed = float(value)
    if not math.isfinite(parsed):
        raise ValueError("non-finite measurement")
    return parsed


def read(path, raw=None):
    data = json.loads(path.read_bytes() if raw is None else raw, parse_constant=finite, parse_float=finite)
    if not isinstance(data, dict):
        raise ValueError(f"expected an object in {path.name}")
    return data


def digest(path):
    try:
        with Path(path).open("rb") as source:
            return hashlib.file_digest(source, "sha256").hexdigest()
    except OSError:
        return None


def git(root, *args):
    return subprocess.run(["git", "--no-optional-locks", *args], cwd=root, check=True, capture_output=True,
                          timeout=5, encoding="utf-8", errors="replace").stdout


def revision(root):
    """One Git status call captures HEAD, branch and changed paths, including untracked trial scripts."""
    head, branch, files = None, None, []
    try:
        status = git(root, "status", "--porcelain=v2", "--branch", "--no-renames", "--untracked-files=all", "-z")
        for line in status.split("\0"):
            if line.startswith("# branch.oid "):
                head = line.split(" ", 2)[2]
            elif line.startswith("# branch.head "):
                branch = line.split(" ", 2)[2]
            elif line.startswith(("1 ", "u ", "? ")):
                files.append(line.split(" ", {"1": 8, "u": 10, "?": 1}[line[0]])[-1])
    except (OSError, subprocess.SubprocessError):
        head, branch, files = None, None, None
    return dict(checkout=root.name, branch=branch, commit=head, dirty=bool(files) if files is not None else None,
                files=files)


def overlap(current, peers):
    """Check live paths of named worktrees only. A missing checkout is not evidence of a clean one."""
    if not peers:
        return {}
    try:
        rows = git(machine.ROOT, "worktree", "list", "--porcelain", "-z").split("\0")
    except (OSError, subprocess.SubprocessError) as problem:
        raise machine.Failed(f"cannot list worktrees: {problem}") from None
    roots = [Path(row[9:]) for row in rows if row.startswith("worktree ")]
    snapshots = [current]
    for name in dict.fromkeys(peers):
        matches = [root for root in roots if root.name == name]
        if len(matches) != 1 or name == current["checkout"]:
            raise machine.Failed(f"expected one other worktree named {name!r}")
        snapshots.append(revision(matches[0]))
    paths = defaultdict(set)
    committed = {}

    def changed(info, base):
        head = info["commit"]
        if (base, head) not in committed:
            files = git(machine.ROOT, "diff", "--no-ext-diff", "--name-only", "--no-renames", "-z", base, head, "--") if base != head else ""
            committed[base, head] = set(files.split("\0")) - {""}
        return committed[base, head].union(info["files"])

    for info in snapshots:
        if info["files"] is None or not info.get("commit"):
            raise machine.Failed(f"cannot read changes in {info['checkout']}")
    try:
        for a, b in combinations(snapshots, 2):
            base = a["commit"]
            if base != b["commit"]:
                base = git(machine.ROOT, "merge-base", base, b["commit"]).strip()
            for path in changed(a, base) & changed(b, base):
                paths[path].update([a["checkout"], b["checkout"]])
    except (OSError, subprocess.SubprocessError) as problem:
        raise machine.Failed(f"cannot establish shared changes: {problem}") from None
    return {path: [s["checkout"] for s in snapshots if s["checkout"] in paths[path]] for path in sorted(paths)}


def scene_info(lab, name):
    # scenes.load also renews a keep mark. Reading the catalog must leave the store untouched.
    if not name or not scenes.NAME.fullmatch(name):
        return None
    try:
        row = read(scenes.folder(lab) / name / "scene.json")
        hashes = [item["sha256"] for item in row["saves"]]
        if row["name"] != name or not hashes or not all(re.fullmatch("[0-9a-f]{64}", value) for value in hashes):
            return None
        return dict(name=name, note=str(row.get("note", "")),
                    scene_sha256=hashlib.sha256("".join(sorted(hashes)).encode()).hexdigest())
    except (OSError, TypeError, ValueError, KeyError):
        return None


def catalog(lab):
    return [scene_info(lab, name) or dict(name=name, error="invalid manifest") for name in scenes.names(lab)]


def plan(lab, jobs):
    """Group only the independent jobs a caller submitted together. No change to the cross-process queue."""
    valid = set(trial.names())
    available = {item["name"] for item in catalog(lab) if "error" not in item}
    by_scene = defaultdict(list)
    previous, changes = None, 0
    if not jobs:
        raise machine.Failed("expected trial@scene ...")
    for job in jobs:
        name, _, where = job.partition("@")
        if name not in valid or where not in available:
            raise machine.Failed(f"unknown trial or scene in {job!r}, see game trials and bench scenes")
        changes += previous is not None and previous != where
        previous = where
        by_scene[where].append(job)
    return dict(order=[job for group in by_scene.values() for job in group], changes_saved=changes - len(by_scene) + 1)


def evidence(lab, key):
    run, _, item = key.partition("/")
    if not RUN.fullmatch(run) or not ITEM.fullmatch(item):
        raise machine.Failed("expected a run and trial ID such as 20260101-000001/008-draw")
    return lab / "evidence/game" / run / "trials" / item / "result.json"


def record(path, raw=None):
    row = read(path, raw)
    if (not isinstance(row.get("outcome"), str)
            or row["outcome"] not in trial.EXIT or not isinstance(row.get("trial"), str)
            or not all(isinstance(row.get(key, {}), dict) for key in ("looks", "context", "numbers", "seconds", "verdicts"))
            or any(not isinstance(v, dict) or not isinstance(v.get("metrics", {}), dict)
                   for k, v in row.get("verdicts", {}).items() if k in row.get("looks", {}))):
        raise ValueError("invalid trial result")
    return row


def numeric(value):
    # JSON integers can be too large even for math.isfinite's conversion to double.
    return type(value) in (int, float) and abs(value) <= sys.float_info.max


def history(lab, day=None, name=None, scene=None, limit=8, checkout=None):
    if day and not re.fullmatch("[0-9]{8}", day):
        raise machine.Failed("day must be YYYYMMDD")
    outcomes, times, latest = Counter(), defaultdict(list), []
    broken, majority, no_looks, blocked = 0, 0, 0, 0
    for path in sorted((lab / "evidence/game").glob(f"{day or '*'}-*/trials/*/result.json"), reverse=True):
        try:
            row = record(path)
        except (OSError, ValueError, TypeError):
            broken += 1
            continue
        context = row.get("context", {})
        if ((name and row["trial"] != name) or (scene and context.get("scene") != scene)
                or (checkout and context.get("checkout") != checkout)):
            continue
        outcome = row["outcome"]
        outcomes[outcome] += 1
        blocked += outcome == "unknown" and "the view is blocked up close" in str(row.get("why"))
        no_looks += outcome == "passed" and not row.get("looks")
        seconds = row.get("seconds", {})
        wait, total = seconds.get("wait"), seconds.get("total")
        if numeric(wait) and numeric(total):
            times["total_wait"].append(wait)
            majority += wait > total / 2
        split = context.get("wait")
        if isinstance(split, dict):
            for phase, duration in split.items():
                if numeric(duration):
                    times[phase].append(duration)
        if len(latest) < limit:
            latest.append(dict(id=f"{path.parents[2].name}/{path.parent.name}", scene=context.get("scene"),
                               checkout=context.get("checkout"), commit=context.get("commit"), outcome=outcome,
                               why=str(row.get("why", ""))[:180], judged_looks=len(row.get("looks", {}))))
    return dict(count=sum(outcomes.values()), outcomes=outcomes, unreadable=broken, blocked=blocked,
                no_judged_looks=no_looks, wait_majority=majority, latest=latest,
                wait_seconds={k: dict(n=len(v), median=round(statistics.median(v), 2)) for k, v in times.items()})


def difference(before, after):
    return {key: after[key] - before[key] for key in sorted(before.keys() & after.keys())
            if key != "version" and numeric(before[key]) and numeric(after[key])}


def consistent(row, item):
    """Cross-check summary, individual verdicts and the folder. A missing look is not a passed one."""
    number, _, name = item.partition("-")
    if name != row["trial"] or row.get("number", int(number)) != int(number):
        return False
    looks, verdicts = row.get("looks", {}), row.get("verdicts", {})
    if set(looks) != {k for k, v in verdicts.items() if v is not None}:
        return False
    for key, outcome in looks.items():
        if outcome not in ("passed", "failed", "unknown") or verdicts[key].get("verdict") != outcome:
            return False
    checks = row.get("expectations", [])
    if not isinstance(checks, list) or any(not isinstance(c, dict) or type(c.get("ok")) is not bool for c in checks):
        return False
    if row["outcome"] == "passed":
        return all(c["ok"] for c in checks) and all(v == "passed" for v in looks.values())
    return True


def audit(lab, day=None, name=None, limit=12, status=None):
    """One primary reason per folder. A missing result may still be in progress."""
    if day is not None and not re.fullmatch("[0-9]{8}", day):
        raise machine.Failed("day must be YYYYMMDD")
    if limit is not None and limit < 0:
        raise machine.Failed("limit must be nonnegative")
    counts, items = Counter(), []
    for folder in sorted((lab / "evidence/game").glob(f"{day or '*'}-*/trials/*"), reverse=True):
        run = folder.parents[1].name
        if not RUN.fullmatch(run) or not ITEM.fullmatch(folder.name) or not folder.is_dir():
            continue
        trial_name = folder.name.partition("-")[2]
        if name and trial_name != name:
            continue
        original, detail = None, ""
        try:
            row = record(folder / "result.json")
            original = row["outcome"]
            detail = str(row.get("why", ""))
            if not consistent(row, folder.name):
                kind = "inconsistent"
            elif original != "passed":
                kind = original
            elif row.get("cleanup") or row.get("also"):
                kind = "cleanup"
                detail = str((row.get("cleanup") or row["also"])[0])
            elif not row.get("looks") and not row.get("expectations"):
                kind = "diagnostic"
            else:
                kind = "checked"
        except FileNotFoundError:
            kind = "unfinished"
        except (OSError, ValueError, KeyError, TypeError, IndexError):
            kind = "unreadable"
        counts[kind] += 1
        if (kind == status if status else kind != "checked") and (limit is None or len(items) < limit):
            items.append(dict(id=f"{run}/{folder.name}", status=kind, outcome=original, why=detail[:180]))
    return dict(total=sum(counts.values()), counts=counts, items=items)


def known_build(ctx):
    views = ctx.get("views")
    return (isinstance(ctx.get("commit"), str) and re.fullmatch("[0-9a-f]{7,64}", ctx["commit"])
            and all(isinstance(ctx.get(key), str) and re.fullmatch("[0-9a-f]{64}", ctx[key])
                    for key in ("dll_sha256", "trial_sha256", "scene_sha256", "graphics_sha256"))
            and type(ctx.get("full")) is bool and ctx.get("ready") in ("eyes", "screen")
            and isinstance(views, list) and len(views) == 2
            and all(isinstance(v, dict) and all(type(v.get(k)) is int and v[k] > 0 for k in ("width", "height")) for v in views))


def compare(lab, left, right):
    """A matched pair of trials supports inspection of metrics. It cannot establish causation or comfort."""
    a, b = (record(evidence(lab, key)) for key in (left, right))
    x, y = a.get("context", {}), b.get("context", {})
    reasons = []
    if left.partition("/")[0] != right.partition("/")[0]:
        reasons.append("different sessions")
    if a["trial"] != b["trial"]:
        reasons.append("different trials")
    if x.get("host_commit") != y.get("host_commit"):
        reasons.append("different host commits")
    if x.get("burst_frames") != y.get("burst_frames"):
        reasons.append("different capture modes")
    for key in ("scene", "scene_sha256", "trial_sha256", "graphics_sha256", "profile", "views", "ready", "full"):
        if x.get(key) in (None, "", []) or x.get(key) != y.get(key):
            reasons.append(f"missing or different {key}")
    if not x.get("dll_sha256") or not y.get("dll_sha256") or x["dll_sha256"] == y["dll_sha256"]:
        reasons.append("need two distinct DLLs")
    if set(a.get("looks", {})) != set(b.get("looks", {})):
        reasons.append("different judged looks")
    if a.get("looks") and (not re.fullmatch("[0-9a-f]{64}", str(x.get("judge_sha256"))) or x["judge_sha256"] != y.get("judge_sha256")):
        reasons.append("missing or different judge")
    for label, row, ctx, key in (("A", a, x, left), ("B", b, y, right)):
        if not known_build(ctx):
            reasons.append(f"{label} build identity uncertain")
        if not consistent(row, key.partition("/")[2]) or "unknown" in row.get("looks", {}).values():
            reasons.append(f"{label} missing or inconsistent checks")
        if row["outcome"] not in ("passed", "failed") or row.get("cleanup") or row.get("also"):
            reasons.append(f"{label} inconclusive or cleanup failed")
        if not row.get("looks") and not row.get("expectations"):
            reasons.append(f"{label} no checks recorded")
    result = dict(comparable=not reasons, reasons=reasons, trials=[
        dict(id=key, outcome=row["outcome"], why=row.get("why"), context=row.get("context"), looks=row.get("looks"))
        for key, row in ((left, a), (right, b))])
    if not reasons:
        result["delta"] = difference(a.get("numbers", {}), b.get("numbers", {}))
        result["judged_looks"] = len(a.get("looks", {}))
        result["look_delta"] = {key: difference(a.get("verdicts", {}).get(key, {}).get("metrics", {}),
                                                b.get("verdicts", {}).get(key, {}).get("metrics", {}))
                                for key in a.get("looks", {})}
    return result


def telemetry(lab, run):
    """Times are relative to the first telemetry sample, not game start or the start of OBS."""
    if not RUN.fullmatch(run):
        raise machine.Failed("expected a run ID")
    start = last = None
    with (lab / "evidence/game" / run / "headset.jsonl").open(encoding="utf-8", errors="replace") as source:
        for line in source:
            try:
                row = json.loads(line, parse_constant=finite, parse_float=finite)
                at = row["at"]
                if not numeric(at) or (last is not None and at < last):
                    raise ValueError
                elapsed = at - start if start is not None else 0
                if not numeric(elapsed):
                    raise ValueError
            except (KeyError, TypeError, ValueError):
                yield None
                continue
            if start is None:
                start = at
            last = at
            yield round(elapsed, 3), row


COUNTERS = ("pairs", "frames", "frames_repeated", "skipped", "gpu_retries", "screens_reused",
            "heads_named", "heads_guessed", "heads_stale", "heads_expired", "heads_no_camera",
            "heads_no_serial", "heads_not_found")


def telemetry_source(row):
    checkout = row.get("checkout")
    requested = row.get("requested_dll_sha256")
    return dict(checkout=checkout if isinstance(checkout, str) and re.fullmatch("[A-Za-z0-9_-]{1,64}", checkout) else None,
                requested_dll_sha256=requested if isinstance(requested, str) and re.fullmatch("[0-9a-f]{64}", requested) else None)


def incident(lab, run, offset=None, mark=None):
    if offset is not None and (not numeric(offset) or offset < 0):
        raise machine.Failed("expected nonnegative seconds since the first sample")
    samples, invalid, start, marks = [], 0, None, defaultdict(list)
    timed = False
    keys = ("state", "first_person", "pairs_per_second", "faults", "version",
            "frame_generation", "eye_width", "eye_height", "eyes_after_ms", "panel", "start_scene", "incidents",
            "ok", *COUNTERS)
    for item in telemetry(lab, run):
        if item is None:
            invalid += 1
            continue
        elapsed, row = item
        if start is None:
            start = row["at"]
            source = telemetry_source(row)
        if isinstance(row.get("incidents"), list):
            timed = True
            for key in row["incidents"]:
                if isinstance(key, str):
                    marks[key].append(elapsed)
        if mark or (offset is not None and offset - 15 <= elapsed <= offset + 5):
            sample = {key: row[key] for key in keys if key in row}
            for key, fields in (("card", ("used_mb", "total_mb", "busy_percent")),
                                ("ofxr", ("generating", "multiplier", "latency_ms", "app_fps", "output_fps"))):
                if isinstance(row.get(key), dict):
                    sample[key] = {k: row[key][k] for k in fields if k in row[key]}
            samples.append(dict(t=elapsed, **sample))
    if start is None:
        raise machine.Failed("no valid headset samples")
    summary = dict(run=run, first_sample_epoch=start, invalid_lines=invalid, marks=marks, duration_s=elapsed,
                   timed_marks=timed, **source)
    if offset is None and not mark:
        return summary
    if mark:
        if mark not in marks:
            raise machine.Failed(f"no timed mark for {mark!r}, use an offset in seconds for older sessions")
        offset = marks[mark][-1]
        samples = [s for s in samples if offset - 15 <= s["t"] <= offset + 5]
    if not samples or offset > elapsed:
        raise machine.Failed("no headset telemetry at this offset")
    return dict(summary, offset_s=offset, samples=samples,
                largest_gap_s=round(max((b["t"]-a["t"] for a, b in zip(samples, samples[1:])), default=0), 3),
                nearest_s=round(min(abs(s["t"]-offset) for s in samples), 3),
                scope="Sampled telemetry only. No video sync, movement replay or visual verdict.")
