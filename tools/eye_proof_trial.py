"""Run and preserve two private, finite eye-copy bursts without simulator screenshots."""
from pathlib import Path
import shutil

from clarity_measure import positive, projection_profile
from eye_proof_measure import bundle
from perf_measure import fit, live_version


def profile(stage):
    status = stage.ask("vr", "status")
    w, h = status.get("eye_width"), status.get("eye_height")
    if not all(map(positive, (w, h))):
        return None
    eye = max(((w+15)//16)*8, (w * 60 // 800)*8)
    lines = ((h * eye + w*8-1)//(w*8))*8
    signature = projection_profile(status, 60, ((w, h), (eye, lines)))
    if signature and signature["transfer"] == "pq_2020" and signature["format"] == 24:
        return signature, [w, h]
    return None


def complete(stage, start):
    now = stage.ask("vr", "eye-proof", "status")
    if not now.get("ok") or now.get("run") != start["run"]:
        stage.unknown(str(now.get("why") or "the active eye proof changed identity"))
    return now.get("ready") is True


def capture(stage, label, moving):
    signature, extent = stage.until("the two-eye PQ profile", lambda: profile(stage), 3)
    start = stage.ask("vr", "eye-proof", "arm")
    if start.get("ok") is not True or not positive(start.get("run")):
        stage.broken(str(start.get("why") or "the eye copy probe did not arm"))
    reply = {}
    try:
        stage.until("the finite eye-copy readbacks to retire", lambda: complete(stage, start), 5)
        reply = stage.ask("vr", "eye-proof", "save")
        if not reply.get("ok") or reply.get("run") != start["run"] or not reply.get("folder"):
            stage.unknown(str(reply.get("why") or "no matching private copy burst"))
    finally:
        if not reply.get("ok"):
            stage.ask("vr", "eye-proof", "cancel")
    source = Path(reply["folder"])
    try:
        doc, steps = bundle(source, stage.pid, start["run"], motion=moving)
    except (OSError, KeyError, TypeError, ValueError) as error:
        stage.unknown(str(error))
    after, output = stage.until("the unchanged two-eye PQ profile", lambda: profile(stage), 3)
    keys = ("lease", "epoch", "transfer", "ipd", "detail", "format")
    first, last = doc["frames"][0], doc["frames"][-1]
    if (extent != output or signature["stamp"][0] != after["stamp"][0] or
            not signature["stamp"][1] < first["publication"] <= last["publication"] <= after["stamp"][1] or
            not signature["serial"] < first["serial"] <= last["serial"] <= after["serial"] or
            any(signature[k] != after[k] for k in keys) or
            any(row["epoch"] != after["epoch"] or row["lease"] != after["lease"] or row["extent"] != extent
                for row in doc["frames"])):
        stage.unknown("projection, source geometry or lens profile changed across the burst")
    target = stage.folder / "eye-copy" / label
    target.mkdir(parents=True)
    for name in [row["file"] for row in doc["frames"]] + ["capture.json"]:
        shutil.copyfile(source / name, target / name)
    return dict(run=start["run"], extent=extent, angular_steps=steps, ids=[r["id"] for r in doc["frames"]])


def run(stage):
    if stage.context.get("scene") != "slope-2":
        stage.broken("use the slope-2 proof save on foot")
    initial = stage.ask("panel")["fit"]
    report = {}
    try:
        live_version(stage)
        stage.head()
        fit(stage, "render_scale_percent", 60)
        fit(stage, "sharpness_percent", 65)
        stage.pause(2)
        report["still"] = capture(stage, "still", False)
        stage.sim("head orbit 15 2800")
        stage.pause(.18)
        report["pan"] = capture(stage, "pan", True)
        live_version(stage)
    finally:
        stage.note(eye_copy=report)
        try:
            stage.head()
        finally:
            try:
                fit(stage, "render_scale_percent", initial["render_scale_percent"])
            finally:
                fit(stage, "sharpness_percent", initial["sharpness_percent"])
    stage.expect(len(report) == 2, "both finite eye-copy bursts retained with their exact picture and lens records")
