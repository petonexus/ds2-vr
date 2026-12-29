"""Record 45 Hz stereo cadence continuously. The one-minute trial is the short form."""
import hashlib
import json
from pathlib import Path
import time

from pair_rate import MEASUREMENT_HELPERS, assess_minutes, integrity, summary
from stage import Broken


def interruption(stage, index, status):
    detail = {"sample": index, "tick_ms": status.get("sample_tick_ms"), "state": status["state"],
              "first_person": status["first_person"], "pair": status.get("pair")}
    probes = {"last_reported_action": ("arms",), "camera": ("view", "build"),
              "viewpoint": ("viewpoint", "status"), "menu": ("menu",)}
    for key, words in probes.items():
        try:
            reply = stage.ask(*words, patience=.15)
        except Broken:
            continue  # A slow diagnostic must not end the timing trial.
        if key == "last_reported_action":
            reply = (reply.get("held") or {}).get("action")
        detail[key] = reply
    return detail


def collect(stage, minutes):
    def status():
        vr = stage.ask("vr", "status")
        sim = stage.state()
        runtime = {k: sim[k] for k in ("waitFrames", "beginFrames", "endFrames", "framesDiscarded", "layeredFrames") if k in sim}
        return dict(vr, sim_yaw=sim["head"]["ypr"][0], simulator=runtime)

    frames, offsets, interruptions = [], [0], []
    stage.ask("path", "start")
    try:
        states = [status()]
        start, epoch = stage.clock(), time.time()
        times = [epoch]
        for second in range(1, 60 * minutes + 1):
            if (second - 1) % 12 == 0:
                stage.sim("head orbit 60 12000")
            stage.pause(max(0, start + second - stage.clock()))
            now = status()
            states.append(now)
            times.append(epoch + (stage.clock() - start))
            prior = states[-2]
            if (minutes > 1 and prior["first_person"] and prior["state"] == "eyes"
                    and (not now["first_person"] or now["state"] != "eyes")):
                interruptions.append(interruption(stage, second, now))
            if second % 10 == 0:
                count = stage.ask("path")["count"]
                after = frames[-1][0] if frames else 0
                while after < count:
                    chunk = stage.ask("path", str(after))["frames"]
                    if not chunk or chunk[-1][0] <= after:
                        break
                    frames.extend(frame for frame in chunk if after < frame[0] <= count)
                    after = chunk[-1][0]
            if second % 60 == 0:
                offsets.append(len(frames))
    finally:
        stage.ask("path", "stop")
        stage.head()
    return dict(times=times, states=states, frames=frames, offsets=offsets, interruptions=interruptions)


def run(stage, minutes, collect_run=collect):
    # Hash the helpers before taking timestamps. The trial context already records the entry script.
    tools = Path(__file__).resolve().parent
    sources = {name: hashlib.sha256((tools / name).read_bytes()).hexdigest() for name in MEASUREMENT_HELPERS}
    stage.head()
    stage.pause(3)
    pulse = stage.ask("view", "pair")["pulse"]
    stage.expect(pulse.get("dlss"), "DLSS active")
    data = collect_run(stage, minutes)
    data["measurement_sources"] = sources
    data["pulse"] = pulse
    times, states, frames, offsets = (data[key] for key in ("times", "states", "frames", "offsets"))
    filename = "motion.json" if minutes == 1 else "continuous.json"
    try:
        data["exit_pulse"] = stage.ask("view", "pair")["pulse"]
    finally:
        (stage.folder / filename).write_text(json.dumps(data), encoding="utf-8")
    rows, boundaries = assess_minutes(times, states, frames, offsets)
    measure = [times[0], times[-1]]
    total = summary(rows, times[-1] - times[0])
    audit = integrity(times, states, rows, boundaries, total["issues"], pulse, data["exit_pulse"], expected_minutes=minutes)
    if minutes == 1:
        row = {key: value for key, value in rows[0].items() if key not in ("minute", "issues")}
        stage.note(measure=measure, delivery=audit, **row)
    else:
        stage.note(measure=measure, delivery=audit, observed_seconds=times[-1] - times[0], continuous_minutes=rows, boundaries=boundaries,
                   interruptions=data["interruptions"], total=total)
    stage.expect(data["exit_pulse"].get("dlss"), "DLSS still active")
    issues = [f"minute {row['minute']}: " + ", ".join(row["issues"]) for row in rows if row["issues"]]
    issues.extend(f"after minute {row['after_minute']}: " + ", ".join(row["issues"]) for row in boundaries if row["issues"])
    if minutes > 1 and total["issues"]:
        issues.append("whole run: " + ", ".join(total["issues"]))
    stage.expect(not issues, "steady 45 Hz" + (" failed on " + "; ".join(issues) if issues else ""))
