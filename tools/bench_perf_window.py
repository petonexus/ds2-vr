"""Replay no-capture timing and conditionally join a same-run calibrated pass trace."""
import math
import re
from statistics import median

import bench_data as data
from bench_series import pass_times
from perf_measure import SCALE_ORDER, SOURCES, score


def gpu_pass(folder, key, result, raw, row, phase, name):
    sidecar = folder / "passes.meta.json"
    trace = folder / "passes.csv"
    if not sidecar.is_file() or not trace.is_file():
        return dict(available=False, reason="no same-run calibrated pass trace")
    meta = data.read(sidecar)
    dll = result.get("context", {}).get("dll_sha256")
    hz = row["samples"][0]["vr"]["pair_path_qpc_hz"]
    expected = dict(id=key, pid=raw["pid"], module_version=row["version"], dll_sha256=dll,
                    measurement_sha256=data.digest(folder / "performance.json"),
                    trace_sha256=data.digest(trace), clock="host-qpc-ms", qpc_hz=hz)
    if (type(raw["pid"]) is not int or raw["pid"] <= 0 or not isinstance(dll, str) or
            not re.fullmatch("[0-9a-f]{64}", dll) or any(
                type(meta.get(k)) is not type(v) or meta.get(k) != v for k, v in expected.items())):
        return dict(available=False, reason="trace and timing identities do not match")
    try:
        values, outside = pass_times(trace, name, *phase["gpu_qpc_window_ms"])
    except ValueError as exc:
        return dict(available=False, reason=str(exc))
    return dict(available=True, name=name, samples=len(values), median_gpu_ms=median(values),
                outside_window_samples=len(outside), outside_window_ms=sum(outside))


def replay(lab, key, gpu=None):
    path = data.evidence(lab, key)
    result = data.record(path)
    trial = result["trial"]
    if trial not in ("perfscale", "perffire"):
        raise ValueError("expected perfscale or perffire timing")
    if gpu is not None and not re.fullmatch(r"[A-Za-z0-9_-]+", gpu):
        raise ValueError("invalid pass name")
    raw = data.read(path.with_name("performance.json"))
    if raw.get("schema") != 1:
        raise ValueError("unsupported timing data")
    fingerprints = raw.get("measurement_sources")
    if not isinstance(fingerprints, dict) or set(fingerprints) != set(SOURCES) or any(
            not isinstance(h, str) or not re.fullmatch("[0-9a-f]{64}", h) for h in fingerprints.values()):
        raise ValueError("missing timing source fingerprints")
    expected = ([(i, p, phase) for i, p in enumerate(SCALE_ORDER) for phase in ("still", "turn")]
                if trial == "perfscale" else [(0, 60, phase) for phase in ("aimed", "firing")])
    rows = raw["sections"]
    if [(r["block"], r["scale"], r["phase"]) for r in rows] != expected[:len(rows)]:
        raise ValueError("timing sections are missing or out of protocol order")
    eligible = (result.get("outcome") == "passed" and not result.get("cleanup") and len(rows) == len(expected)
                and len({r["version"] for r in rows}) == 1)
    reported = []
    for row in rows:
        item = {k: row[k] for k in ("phase", "scale", "block")}
        try:
            item["measurement"] = score(row)
            if item["measurement"]["issues"]:
                eligible = False
        except (ValueError, TypeError, KeyError, AttributeError) as exc:
            item["issue"] = str(exc)
            eligible = False
        if gpu and "measurement" in item:
            try:
                item["gpu"] = gpu_pass(path.parent, key, result, raw, row, item["measurement"], gpu)
            except (OSError, ValueError, TypeError, KeyError, AttributeError) as exc:
                item["gpu"] = dict(available=False, reason=str(exc))
        reported.append(item)
    known = [r["measurement"] for r in reported if "measurement" in r]
    conditions = {(r["pair_path"]["xr_session_generation"],
                   *(r["copy_profile"][k] for k in ("transfer", "format", "ipd", "detail", "qpc_hz"))) for r in known}
    still = [item["measurement"]["camera"] for item in reported if item["phase"] == "still" and "measurement" in item]
    pose_drift = bool(still and any(math.dist(still[0]["start"], camera["start"]) > .02 or
                                   math.dist(still[0]["forward"], camera["forward"]) > .001 for camera in still[1:]))
    block_issues = []
    if len(conditions) > 1:
        block_issues.append("XR generation, eye copy transfer or separation changed across phases")
    if pose_drift:
        block_issues.append("the still phases use different camera positions or headings")
    eligible = eligible and not block_issues
    return dict(id=key, outcome=result["outcome"], block_eligible=eligible, sections=reported,
                block_issues=block_issues,
                measurement_sources=raw.get("measurement_sources"),
                scope="Short CPU and delivery screen. Read the still-image trial and sustained gates separately.")
