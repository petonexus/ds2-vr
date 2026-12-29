"""Follow the last few metres of the measured approach, stopping at the first water effort or a short distance limit."""
import math

from cargo_lane import ground_pose, walk_sample
from picture_pose import equal_lenses


def observe(stage, last):
    info = stage.ask("vitals")
    level = info.get("percent") or {}
    controls = stage.ask("vr", "status")
    state = stage.state()
    row = dict(position=last["position"], frame=last["frame"], condition=level.get("stamina_state"),
               stamina=level.get("stamina"), breath=level.get("breath"), cues=controls.get("water_cues"),
               stamina_gauge=info.get("stamina"), breath_gauge=info.get("breath"),
               controllers=[(state.get("haptic" + hand) or {}).get("applied") for hand in "LR"])
    if not info.get("ok") or controls.get("state") != "eyes" or type(row["stamina"]) is not int:
        stage.unknown("no current stereo stamina observation on the approach")
    if any(type(v) is not int for v in (row["cues"], *row["controllers"])):
        stage.unknown("missing hand or water feedback counters")
    return row


def walk_in(stage, wet_limit):
    rows = []
    stage.note(water_walk=rows)
    stage.sim("haptics clear")
    stage.ask("path", "start")
    clicked = attempted = False
    try:
        stage.pause(.5)
        last = ground_pose(stage)
        first = last["position"]
        rows.append(observe(stage, last))
        stage.stick(0, .72)
        wet = 0
        for _ in range(95):
            last = walk_sample(stage, last, .22)
            row = observe(stage, last)
            rows.append(row)
            wet = wet + 1 if row["condition"] == "water" else 0
            if (wet >= wet_limit or math.dist(first[:2], last["position"][:2]) >= 21 or row["stamina"] < 60
                    or (type(row["breath"]) is int and row["breath"] < 60)
                    or (len(rows) > 6 and math.dist(rows[-6]["position"], last["position"]) < .08)):
                break
            if clicked:
                stage.sim("click l up")
                clicked = False
            if wet_limit > 16 and wet == 8 and not attempted:
                stage.stick(0, 1)
                clicked = attempted = True
                stage.sim("click l down")
                stage.note(water_push_frame=last["frame"])
    finally:
        try:
            if clicked:
                stage.sim("click l up")
        finally:
            stage.stick(0, 0)
            stage.ask("path", "stop")
    return rows


def compare_views(stage):
    scale = stage.baseline["eyes.separation"]
    original = stage.ask("vr", "status").get("separation_mm")
    if not original or original < 1:
        stage.unknown("no nonzero stereo reference for this position")
    samples = {}
    stage.note(water_separation_mm=samples)

    def capture(name, expected):
        stage.pause(1.25)
        current = stage.ask("vr", "status")
        actual = current.get("separation_mm")
        if current.get("state") != "eyes" or actual is None or abs(actual - expected) > .5:
            stage.unknown(f"unconfirmed stereo baseline at {name}")
        samples[name] = actual
        if equal_lenses(stage.picture(name, full=True)) is not (name == "water-symmetric"):
            stage.unknown(f"{name} was not shown through the lenses it compares")

    stage.head(pitch=-6)
    capture("water-first", original)
    capture("water-repeat", original)
    try:
        stage.ask("set", "eyes.separation", "0")
        capture("water-zero", 0)
        stage.sim("fov 49 55 49")
        capture("water-symmetric", 0)
    finally:
        try:
            stage.sim("fov profile")
        finally:
            stage.ask("set", "eyes.separation", str(scale))
    capture("water-return", original)


def approach_water(stage, wet_limit=64):
    rows = walk_in(stage, wet_limit)
    stage.head(pitch=-30)
    stage.pause(.75)
    stage.picture("water-near", full=True)
    stage.head(pitch=-6)
    stage.pause(.6)
    stage.picture("water-far", full=True)
    water = []
    for item in rows:
        if item["condition"] != "water":
            water.clear()
            continue
        water.append(item)
    falling = [key for key in ("stamina", "breath") if any(
        type(a[key]) is int and type(b[key]) is int and a[key] > b[key] for a, b in zip(water, water[1:]))]
    if len(water) < 3 or not falling:
        stage.unknown("no measured stamina or breath decrease during continuous native water contact")
    stage.note(water_decline=falling)
    start, end = water[0], water[-1]
    stage.expect(end["cues"] > start["cues"], "a fresh cue accompanied declining effort reserves in water")
    stage.expect(all(b > a for a, b in zip(start["controllers"], end["controllers"])),
                 "the simulator received haptic requests for both hands during the water segment")


def back_to_shore(stage):
    stage.head()
    rows = []
    stage.note(water_exit=rows)
    stage.ask("path", "start")
    try:
        stage.pause(.7)
        last = ground_pose(stage)
        first = last["position"]
        entry = observe(stage, last)
        if entry["condition"] != "water":
            stage.unknown("the return route needs a confirmed start in water")
        rows.append(entry)
        stage.stick(0, -1)
        dry = 0
        for _ in range(110):
            last = walk_sample(stage, last, .22)
            row = observe(stage, last)
            rows.append(row)
            dry = dry + 1 if row["condition"] in ("none", "normal") else 0
            if dry >= 2:
                break
            if (math.dist(first[:2], last["position"][:2]) >= 22 or row["stamina"] < 60
                    or (type(row["breath"]) is int and row["breath"] < 50)
                    or (len(rows) > 6 and math.dist(rows[-6]["position"], last["position"]) < .08)):
                stage.unknown("return walk stopped before gaining dry ground")
        else:
            stage.unknown("no exit from the water on the measured return")
        stage.stick(0, 0)
        for _ in range(6):
            last = walk_sample(stage, last, .3)
            settled = observe(stage, last)
            rows.append(settled)
            if settled["condition"] not in ("none", "normal"):
                stage.unknown("the dry edge did not hold")
            stage.expect(settled["cues"] == row["cues"], "water pulses stopped on shore")
    finally:
        stage.stick(0, 0)
        stage.ask("path", "stop")
