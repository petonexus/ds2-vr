"""Use the opt-in picture recorder without opening a capture or measuring the GPU."""
import json

import perf_measure as measure
import pair_measure as cadence
from stage import AimedShots


def read_stream(stage, name, meta):
    rows = []
    while len(rows) < meta[name]:
        length = len(rows)
        part = stage.ask("vr", "trace", name, str(length))
        chunk = part.get("rows")
        if (part.get("ok") is not True or part.get("run") != meta["run"] or part.get("after") != length
                or not isinstance(chunk, list) or not chunk or part.get("next") != length + len(chunk)
                or part["next"] > meta[name]):
            stage.broken(f"the {name} trace lost its page or capture identity")
        rows.extend(chunk)
    return rows


def measured_profile(stage, *, launcher=False):
    status = stage.ask("vr", "status")
    geometry = None
    if launcher:
        from clarity_extent import geometry_for
        size = status.get("eye_width"), status.get("eye_height")
        if size not in ((1536, 1728), (1792, 2016), (2048, 2304)):
            return None
        geometry = geometry_for(size, 60)
    signature = measure.projection_profile(status, 60, geometry)
    period = status.get("display_period_ns")
    if (signature is None or status.get("pair_limit_hz") != 45 or
            type(period) is not int or abs(period - 11111111) > 600):
        return None
    return dict(generation=signature["stamp"][0], epoch=signature["epoch"], lease=signature["lease"],
                transfer=signature["transfer"], format=signature["format"], separation_mm=signature["ipd"],
                native_scale=60, detail=signature["detail"], eye_size=[status["eye_width"], status["eye_height"]],
                pair_limit_hz=45, display_hz=90, qpc_hz=status.get("pair_path_qpc_hz"))


def capture(stage, windows, name, work, minute=False):
    signature = stage.until("the tracked 45/90 stereo profile", lambda: measured_profile(stage, launcher=minute), 3)
    command = ("start", "minute") if minute else ("start",)
    start = stage.ask("vr", "trace", *command)
    if start.get("ok") is not True:
        stage.broken(str(start.get("why") or "could not arm the pair trace"))
    window = dict(name=name, markers={}, profile_start=signature)
    windows.append(window)  # retain covered time even when an action gate fails
    try:
        work(window["markers"])
    finally:
        meta = stage.ask("vr", "trace", "stop")
        if (meta.get("ok") is not True or meta.get("run") != start.get("run") or
                meta.get("qpc_hz") != start.get("qpc_hz")):
            stage.broken("the pair trace stopped in a different capture")
        window["meta"] = meta
        window["profile_end"] = measured_profile(stage, launcher=minute)
        for name in ("publications", "frames"):
            window[name] = read_stream(stage, name, meta)
    if any(meta.get(flag) for flag in ("invalidated", "lost", "overflow")) or not meta.get("frames") or not meta.get("publications"):
        stage.unknown("the pair trace was clipped, interrupted or empty")
    if signature != window["profile_end"] or meta["qpc_hz"] != signature["qpc_hz"]:
        stage.unknown("the stereo profile or host clock changed across the pair trace")


def measure_cadence(stage, windows):
    def collect(bench, minutes):
        def work(markers):
            markers["collect_start_ms"] = measure.qpc_ms()
            measured.update(cadence.collect(bench, minutes))
            markers["collect_end_ms"] = measure.qpc_ms()

        measured = {}
        capture(bench, windows, "cadence", work, minute=True)
        return measured

    cadence.run(stage, 1, collect_run=collect)


def measure_reload(stage, windows):
    gun = AimedShots(stage, right=(0.1, 1.4, -0.4, 0, 90, 0))
    shots = gun.fire()
    measure.profile(stage, 60)
    capture(stage, windows, "aimed", lambda _: stage.pause(4))

    def action(markers):
        stage.pause(1)
        markers["press_start_ms"] = measure.qpc_ms()
        stage.sim("btn b press 150")
        markers["press_applied_ms"] = measure.qpc_ms()
        gun.wait(8, "reloading the same weapon", 3, shots)
        markers["reloading_seen_ms"] = measure.qpc_ms()
        stage.pause(.7)
        gun.wait(4, "back on aim with no extra shot", 6, shots)
        markers["aim_returned_ms"] = measure.qpc_ms()
        stage.pause(1)

    capture(stage, windows, "reload", action)
    gun.fire(shots)


def measure_turn(stage, windows):
    measure.profile(stage, 60)
    stage.pause(2)
    capture(stage, windows, "still", lambda _: stage.pause(6))
    stage.sim("head orbit 60 12000")
    start = stage.clock()
    try:
        stage.pause(1)
        capture(stage, windows, "turn", lambda _: stage.pause(10))
    finally:
        stage.pause(max(0, 13 - (stage.clock() - start)))
        stage.head()


def run(stage, workload=measure_turn, stow=False):
    if stage.context.get("scene") != "slope-2":
        stage.broken("use the slope-2 proof save on foot")
    import time
    if time.get_clock_info("perf_counter").implementation != "QueryPerformanceCounter()":
        stage.broken("the flow trial requires Windows QPC")
    initial = stage.ask("panel")["fit"]
    version = measure.live_version(stage)
    windows = []
    try:
        stage.head()
        measure.fit(stage, "render_scale_percent", 60)
        measure.fit(stage, "sharpness_percent", 65)
        workload(stage, windows)
        measure.live_version(stage)
    finally:
        try:
            record = dict(schema=1, pid=stage.pid, version=version, windows=windows)
            (stage.folder / "pair-flow.json").write_text(json.dumps(record, allow_nan=False), encoding="utf-8")
        finally:
            try:
                if stow:
                    try:
                        stage.sim("input clear")
                    finally:
                        stage.weapon(False)
            finally:
                try:
                    measure.fit(stage, "render_scale_percent", initial["render_scale_percent"])
                finally:
                    measure.fit(stage, "sharpness_percent", initial["sharpness_percent"])
    stage.note(pair_flow_windows=[w["name"] for w in windows])
    stage.expect(len(windows) == (1 if workload is measure_cadence else 2), "complete no-capture picture traces")
