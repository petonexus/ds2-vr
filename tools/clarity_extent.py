"""Measure the actual stereo extent after a launcher profile has opened its session."""
import hashlib
import json
import math
import os
import time
from pathlib import Path

from clarity_measure import ClaritySeries, positive, projection_profile
from perf_measure import SOURCES, capture_window, finite, fit, renderer_profile, score

SCALE, DETAIL = 60, 65
SCALE_KEY, DETAIL_KEY = "render_scale_percent", "sharpness_percent"
TARGETS = {
    "anchor_export": [2064, 2208],
    "ridge_left": [(668, 1182, 96, 66), (305, 1182, 96, 66)],
    "ridge_right": [(1244, 1244, 96, 66), (881, 1244, 96, 66)],
    "near_soil": [(1564, 1974, 96, 66), (1173, 1974, 96, 66)],
}


def geometry_for(size, scale):
    width, height = size
    full = 2 * width
    drawn = (full * scale // 1600) * 16
    drawn = max(((full + 31) // 32) * 16, drawn)  # DLSS requires at least half the atlas, aligned up.
    lines = ((height * drawn + full * 8 - 1) // (full * 8)) * 8
    return tuple(size), (drawn // 2, lines)


def measured_extent(status, pulse, post, scale=SCALE):
    size = status.get("eye_width"), status.get("eye_height")
    if not all(map(positive, size)) or size[0] < 8:
        return None
    geometry = geometry_for(size, scale)
    proof = projection_profile(status, scale, geometry)
    if proof is None or not renderer_profile(pulse, scale, geometry):
        return None
    part = pulse["renderer"]["scale"]
    game, extra, arena = post.get("mip_bias"), post.get("mip_extra"), pulse["output"].get("mip_bias")
    expected = max(math.log2(part) - .3, -1.5)
    if not all(map(finite, (game, extra, arena))) or max(abs(game - expected), abs(game - arena), abs(extra + .7)) > .015:
        return None
    return dict(output_per_eye=size, input_per_eye=geometry[1], atlas=(2 * size[0], size[1]), scale=scale,
                snapped_scale=part, detail=proof["detail"], separation_mm=proof["ipd"], transfer=proof["transfer"],
                view_format=proof["format"], mip_game=game, mip_extra=extra, mip_renderer=arena,
                mip_expected=expected, mip_total=game + extra)


def discovery(stage):
    diagnostics = {}

    def sample():
        status = stage.ask("vr", "status")
        pulse = stage.ask("view", "pair").get("pulse")
        post = stage.ask("post")
        diagnostics.update(status_eye=[status.get("eye_width"), status.get("eye_height")],
                           pair_path=(status.get("pair_path") or {}).get("latest"), renderer=pulse,
                           mip={k: post.get(k) for k in ("mip_bias", "mip_extra")})
        return measured_extent(status, pulse, post)

    try:
        return stage.until("a witnessed launcher extent with valid DLSS, copy and mip bias", sample, 10)
    finally:
        stage.note(extent_last_probe=diagnostics)


def run(stage, *, timing=False):
    if stage.context.get("scene") != "slope-2":
        stage.broken("use the slope-2 proof save on foot")
    if timing and time.get_clock_info("perf_counter").implementation != "QueryPerformanceCounter()":
        stage.broken("this timing trial requires Windows QPC")
    old = stage.ask("panel")["fit"]
    stage.note(extent_launch=dict(eye_height_env=os.environ.get("DS2VR_EYE_HEIGHT"),
                                  recommended_views=stage.context.get("views")), extent_targets=TARGETS)
    try:
        fit(stage, DETAIL_KEY, DETAIL)
        fit(stage, SCALE_KEY, SCALE)
        stage.head()
        result = discovery(stage)
        stage.note(clarity_extent=result)
        stage.pause(2)
        geometry = result["output_per_eye"], result["input_per_eye"]
        if timing:
            measure_timing(stage, result, geometry)
        else:
            measure_picture(stage, result, geometry)
    finally:
        try:
            fit(stage, SCALE_KEY, old[SCALE_KEY])
        finally:
            fit(stage, DETAIL_KEY, old[DETAIL_KEY])


def measure_picture(stage, expected, geometry):
    series = ClaritySeries(stage, geometry)
    stage.expect(stage.ask("path", "start").get("ok") is True, "the camera trace started")
    try:
        for i in range(4):
            series.capture(f"extent{SCALE}_{i}", SCALE)
            stage.note(clarity=series.records)
    finally:
        stage.ask("path", "stop")
    if discovery(stage) != expected:
        stage.unknown("the effective geometry, transfer, or mip bias changed around the captures")


def measure_timing(stage, expected, geometry):
    sources = {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
               for p in (Path(__file__).with_name(name) for name in (*SOURCES, Path(__file__).name))}
    artifact = dict(schema=1, pid=stage.pid, measurement_sources=sources, extent=expected, sections=[])
    issues = []
    try:
        for phase in ("still", "turn"):
            record = capture_window(stage, phase, SCALE, 0)
            artifact["sections"].append(record)
            try:
                result = score(record, geometry)
                record["score"] = result
                copy = result["copy_profile"]
                if ((copy["transfer"], copy["format"], copy["ipd"]) !=
                        (expected["transfer"], expected["view_format"], expected["separation_mm"])):
                    raise ValueError("the color path or separation changed from discovery")
                if any(abs(p["output"]["mip_bias"] - expected["mip_renderer"]) > .015 for p in record["pulse"]):
                    raise ValueError("the renderer mip bias changed during the timing window")
            except (KeyError, TypeError, ValueError) as exc:
                record["issue"] = str(exc)
                issues.append(f"{phase}: {exc}")
        if discovery(stage) != expected:
            issues.append("the effective geometry, transfer, or mip bias changed after the timing windows")
    finally:
        (stage.folder / "extent-performance.json").write_text(json.dumps(artifact, allow_nan=False), encoding="utf-8")
    stage.note(performance_sections=len(artifact["sections"]), timing_issues=issues)
    if issues:
        stage.unknown("; ".join(issues))
