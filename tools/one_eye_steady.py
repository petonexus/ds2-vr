"""The same head turns, quick hands and looks down in both forms at 90 Hz. No pictures while timing.

The list of the worst 16 hitches is a sample, and tick_ms is an estimate. Instead subtract the cumulative display
histograms: a new pair five or more refreshes after the last one is late by at least two pulses. The histogram also
keeps the counts between reports when a busy game cannot answer. A scene change, menu or a reset invalidates a visit.
"""
import math
import os

import gpu_meter
import pair_arrivals
from one_eye_share import weighed, whys
from picture_forms import FIRST, LENS

FORMS = {"sharp": "4", "one_eye": "2"}
SECONDS = 15
COUNTS = ("pairs", "one_eye_single", "one_eye_both", "one_eye_made", "one_eye_skipped", "one_eye_larger_anew",
          "xr_failures", "own_made", "own_gaps", "frames_repeated", "interval_errors", "flat_or_fading")


def motion(t):
    """Every five seconds: a quick look to the side and back, hands across the view, then down at the ground with the hands up."""
    phase = t % 5
    yaw = 43 * math.sin(math.tau * phase) if phase < 1 else 0
    down = -25 * min(1, max(0, 4 * (phase - 2.5)), 4 * (5 - phase))
    hand = 0 if phase < 1 else .16 * math.sin(2 * math.tau * phase)
    return (f"head pose 0 1.7 0 {yaw:.3f} {down:.3f} 0",
            f"hand l grip pose {-.20 + hand:.4f} 1.42 -.42 0 0 0",
            f"hand r grip pose {.20 + hand:.4f} 1.33 -.48 0 0 0")


# On this copy a tree is about 19 m away (board_jump.py). A timed trigger cannot be left down by a stalled reader.
BOARD_HASH = "96e3dc06ef3dc4a1c2b9353379d404e9949443e3e95af76f65eb1c98d8eeb071"
PARKED = (-2500.8, -875.39, 132.82)  # root in S107/015, not the camera
PULSE_MS = 260


def copy_only(stage, ride):
    first = stage.first or {}
    scene, digest = stage.context.get("scene"), stage.context.get("scene_sha256")
    if (not callable(stage.reload) or not digest or first.get("runtime") != "xr-sim" or first.get("sim_pid") != stage.pid
            or stage.folder.parent != stage.sim_folder / "trials" or stage.context.get("burst_frames")
            or ride and (scene != "open-ground" or digest != BOARD_HASH)):
        stage.broken("motion needs the named simulator copy and its reload callback")
    stage.context["restore_private_scene"] = True


def position(stage, vr, points, ride=False):
    """Take the root of the tracked player's body and its current action. Camera sway is not travel."""
    from body_measure import camera
    frame = camera(stage)["frame"]
    held = stage.ask("arms").get("held") or {}
    scene, action, board = stage.context["scene"], held.get("action"), held.get("board")
    vehicle = ((vr.get("vehicle_fade") or {}).get("driver") or {}).get("camera_set")
    current = dict(frame=frame[0], ms=frame[1], root=frame[20:23], action=action, board=board,
                   camera_set=vehicle, board_visit=vr.get("board_visit"), exit_tick=vr.get("board_submission_exit_tick"))
    if ride: current["rt"] = stage.ask("pad", "status").get("rt")
    points.append(current)
    if (not vr.get("first_person") or vr.get("panel") or vr.get("state") != "eyes"
            or type(action) is not int or type(board) is not bool):
        stage.unknown("missing action or first-person stereo")
    if scene == "slope-2" and (action != 1 or board): stage.unknown("not freely on foot")
    if scene == "vehicle" and (action != 14 or board or vehicle != 182): stage.unknown("not the driver in the truck")
    if scene == "open-ground" and (not board or action != 14 or not current["board_visit"]
                                   or type(current["exit_tick"]) is not int):
        stage.unknown("not on the original board")
    same = ("action","board","board_visit","exit_tick") if board else ("action","board")
    if any(current[k] != points[0][k] for k in same): stage.unknown("changed ride or action")
    if len(points)>1:
        prev = points[-2]
        dt = (current["ms"]-prev["ms"])/1000
        step = math.dist(prev["root"], current["root"])
        if dt < 0 or dt > .85 or current["frame"] < prev["frame"] or step > .45 + 6*dt:
            stage.unknown("unsampled motion or a position jump")
    return current


def distance(points):
    return math.dist(points[0]["root"][:2], points[-1]["root"][:2])


def check_motion(stage, points, kind):
    if points[-1]["frame"] <= points[0]["frame"]: stage.unknown("stale body position")
    if kind == "still": return
    board = kind == "board"
    length = distance(points)
    deltas = [math.dist(a["root"][:2], b["root"][:2]) for a,b in zip(points,points[1:])]
    moving = sum(d >= (.025 if board else .1) for d in deltas)
    if length < (.25 if board else 1.0) or moving < (3 if board else 5):
        stage.unknown("insufficient horizontal motion of the body")


def playable(stage, vr, scale):
    whole = vr.get("picture_whole") or {}
    if (not vr.get("one_eye") or vr.get("picture_form") != "one_eye" or not vr.get("own_frames")
            or not whole.get("on") or whole.get("refused") is not False or vr.get("pair_limit_hz") != 30
            or vr.get("own_pace") != "the mod's" or vr.get("sharpness_percent") != 0
            or vr.get("eye_percent") != int(scale) or vr.get("own_middle") != "made: what each eye is shown, 2688 x 3024"
            or (vr.get("eye_width"),vr.get("eye_height")) != (1792,2016)
            or abs(vr.get("display_period_ns",0)-11_111_111) > 100_000):
        stage.unknown("motion requires verified One eye at 30/90, the requested scale and no filter")


def visit(stage, form, seconds, walk=False, scale=80):
    points = []
    if walk: stage.note(walk_motion=points)
    def status():
        vr = stage.ask("vr", "status")
        point = position(stage, vr, points)
        if walk:
            playable(stage,vr,scale)
            if math.dist(point["root"], points[0]["root"])>24: stage.unknown("left the short walking stretch")
            if points[0]["ms"]+5800 < point["ms"]: stage.unknown("walking interval ran long")
        return vr | {"time": stage.clock(), "card_mb": gpu_meter.held(stage)}

    seen, cost = weighed(stage, status, seconds, motion)
    row = measurements(stage, form, seen, cost)
    row.update(motion=points, travel_m=round(distance(points),3))
    check_motion(stage,points,"walk" if walk else "still")
    return row


def board_pulse(stage):
    """An independent, short board movement probe, never a sustained-rate pass."""
    import one_eye_share

    points, seen = [], []
    stage.note(board_motion=points, board_pulse_ms=PULSE_MS, rate_judged=False)
    def read():
        vr = stage.ask("vr", "status")
        sample = position(stage,vr,points,True)
        for key in ("pairs", "one_eye_single", "one_eye_both", "one_eye_made", "one_eye_skipped"):
            sample[key] = vr[key]
        playable(stage,vr,80)
        delta = math.dist(sample["root"],PARKED)
        if delta>3 or abs(sample["root"][2]-PARKED[2])>1: stage.unknown("board left the short test area")
        mb = gpu_meter.held(stage)
        if not mb: stage.unknown("missing board memory sample")
        if type(sample["rt"]) is not int: stage.unknown("missing right trigger")
        return vr | dict(time=stage.clock(),card_mb=mb)

    meter = one_eye_share.CardTime()
    read()
    stage.pause(.35)
    seen.append(read())
    if (any(math.dist(p["root"],PARKED)>.45 or p["rt"] != 0 for p in points) or distance(points)>.12
            or points[1]["frame"]<=points[0]["frame"]):
        stage.unknown("not at rest on the parked board")
    menu = stage.ask("menu")
    if not menu.get("known") or not menu.get("ready") or menu.get("pages") != []:
        stage.unknown("unclear menu before board travel")
    stage.note(parked=points.pop(0))
    a, start = meter.read(), stage.clock()
    try:
        stage.sim(f"trigger r pull {PULSE_MS}")
        while stage.clock()-start < 1.15:
            stage.pause(.065)
            seen.append(read())
            # The decision precedes the completed pair. One counter crossing the
            # boundary is over 5% in a 19-pair visit. Observe the whole first second.
            if stage.clock()-start >= 1 and distance(points) >= .25 and not points[-1]["rt"]: break
        b = meter.read()
    finally:
        stage.sim("input clear")
    if points[-1]["rt"] or not any(p["rt"]>30 for p in points[1:]): stage.unknown("no confirmed right-trigger pulse and release")
    count = seen[-1]["pairs"]-seen[0]["pairs"]
    ms = sum(v for (pid,_,engine),v in one_eye_share.spent(a,b).items() if pid==stage.pid and engine=="3D") if a and b else 0
    row = measurements(stage,"one_eye",seen,{"card_ms":round(ms/max(1,count),2)})
    row.update(motion=points, travel_m=round(distance(points),3), rate_judged=False)
    stage.note(ride=row)
    check_motion(stage,points,"board")
    if count<24 or any(len({s["picture_whole"].get(k) for s in seen})!=1 for k in ("begun","ended_full")):
        stage.unknown("too few pairs or an interrupted detail path during the impulse")
    return row


def events(seen, pairs):
    """Bound each pause or loss of history by two readings. The cause may precede the first one by the display latency."""
    out = []
    for a, b in zip(seen, seen[1:]):
        def change(key): return b.get(key, 0) - a.get(key, 0)
        def late(row): return sum(row["display_pulses"]["new_every"][5:])
        hitches, anew = late(b) - late(a), change("one_eye_larger_anew")
        if not (hitches or anew or change("own_gaps") or change("frames_repeated")): continue
        start, end = (row["pair_load"]["last_pair"] for row in (a, b))
        group = [p for p in pairs if start < p.number <= end]
        def worst(key): return round(max((getattr(p, key) or 0 for p in group), default=0) / 1000, 1)
        out.append(dict(seconds=[round(row["time"] - seen[0]["time"], 3) for row in (a, b)], hitches=hitches, anew=anew,
                        gaps=change("own_gaps"), repeated=change("frames_repeated"), since_ms=worst("since"),
                        present_ms=worst("present"), finished_ms=worst("finished"), shown_ms=worst("seen")))
    return out


def measurements(stage, form, seen, cost):
    first, last = seen[0], seen[-1]
    if any(abs(v.get("display_period_ns", 0) - 11_111_111) > 100_000 for v in seen): stage.unknown("the display must run at 90 Hz")
    if any(v.get("state") != "eyes" or not v.get("own_frames") or v.get("picture_form") != form for v in seen):
        stage.unknown(f"the measured picture was not always {form}")
    if form == "one_eye" and any(not v.get("one_eye") or not str(v.get("own_middle")).startswith("made: what each eye is shown") for v in seen):
        stage.unknown(f"the larger eye was unavailable: {last.get('picture_whole')}")
    if form == "whole" and any(not str(v.get("own_middle")).startswith("made: the whole eye") for v in seen):
        stage.unknown("the whole eye was unavailable")
    hist = [(v.get("display_pulses") or {}).get("new_every", []) for v in seen]
    if any(len(bins) != 8 for bins in hist): stage.unknown("no display histogram")
    if any(y < x for a, b in zip(hist, hist[1:]) for x, y in zip(a, b)): stage.unknown("the display histogram restarted")
    if any("last_pair" not in (v.get("pair_load") or {}) for v in seen): stage.unknown("missing pair numbers")
    pulses = [b - a for a, b in zip(hist[0], hist[-1])]
    counts = {key: last.get(key, 0) - first.get(key, 0) for key in COUNTS}
    if min(pulses) < 0 or counts["pairs"] < 1 or not .9 * counts["pairs"] <= sum(pulses) <= 1.1 * counts["pairs"]:
        stage.unknown(f"the display histogram is incomplete: {pulses}, {counts['pairs']} pairs")
    # Status includes pairs from before timing started. Remove them from both the rate and the tail.
    start = (first.get("pair_load") or {}).get("last_pair", 0)
    pairs = pair_arrivals.join(seen)
    waits = [p.since for p in pairs if p.number > start and p.since]
    if len(waits) < .95 * counts["pairs"]: stage.unknown("missing pair timings")
    elapsed = sum(waits) / 1e6
    return counts | dict(form=form, seconds=round(elapsed, 4), per_s=round(len(waits) / elapsed, 2),
                         card_ms=cost["card_ms"], card_mb=max(v["card_mb"] for v in seen), whys=whys(first, last),
                         new_every=pulses, hitches=sum(pulses[5:]), measured=len(waits), p95_ms=pair_arrivals.middle(waits, .95),
                         worst_ms=round(max(waits) / 1000, 1), percent=[min(v["eye_percent"] for v in seen), max(v["eye_percent"] for v in seen)],
                         pace=last.get("own_pace"), sharpness=last.get("sharpness_percent"), events=events(seen, pairs))


def summary(rows):
    seconds = sum(row["seconds"] for row in rows)
    total = lambda key: sum(row[key] for row in rows)
    return dict(seconds=round(seconds, 2), pairs=total("pairs"), per_s=round(total("measured") / seconds, 2),
                hitches=total("hitches"), per_minute=round(total("hitches") * 60 / seconds, 2),
                card_ms=round(sum(row["card_ms"] * row["pairs"] for row in rows) / total("pairs"), 2))


def run(stage):
    visits, rows = int(os.environ.get("DS2VR_TRIAL_VISITS", 2)), []
    if visits not in (2, 4, 8): stage.unknown("use 2, 4 or 8 visits per form")
    scale = os.environ.get("DS2VR_TRIAL_SCALE", "80")
    if not scale.isdecimal() or not 80 <= int(scale) <= 100: stage.unknown("use 80 to 100 percent")
    sizes = {"sharp": "80", "one_eye": scale}
    if not stage.ask("vr", "status").get("own_frames"): stage.unknown("start with the mod's own frames")
    scene = stage.context.get("scene")
    move = os.environ.get("DS2VR_TRIAL_MOVE","")
    if move not in ("","board") or (move and scale!="80"):
        stage.unknown("use MOVE=board at 80 percent or omit MOVE")
    if move or scene == "slope-2": copy_only(stage, bool(move))

    def choose(form):
        if not stage.ask("vr", "share", sizes[form]).get("ok"): stage.unknown("the render scale could not be held")
        if not stage.ask("set", "picture.form", FORMS[form]).get("ok"): stage.unknown("this build has no picture forms")
        stage.sim(*motion(0))
        for _ in range(12):
            gpu_meter.held(stage)
            stage.pause(.4)

    completed = False
    try:
        if not stage.ask("path","start").get("ok"): stage.unknown("no body path")
        stage.sim(*LENS)
        held = stage.ask("arms").get("held") or {}
        board = held.get("action") == 14 and held.get("board")
        stage.note(board=bool(board), scene_tested=scene, scales=sizes)
        if scene == "open-ground" and not board: stage.unknown("the parked board was not found")
        if move:
            choose("one_eye")
            rows = [board_pulse(stage)]
        else:
            for form in ("sharp", "one_eye", "one_eye", "sharp") * (visits // 2):
                choose(form)
                rows.append(visit(stage, form, SECONDS))
                stage.note(visits=rows)
            pace = {form: summary([row for row in rows if row["form"] == form]) for form in FORMS}
            stage.note(pace=pace)
            if scene == "slope-2":
                choose("one_eye")
                standing = stage.ask("vr","status")
                playable(stage,standing,scale)
                stage.note(before_walk=position(stage,standing,[]))
                menu = stage.ask("menu")
                if not menu.get("known") or not menu.get("ready") or menu.get("pages") != []:
                    stage.unknown("unclear menu before walking")
                try:
                    stage.stick(0, 1)
                    rows = rows + [visit(stage, "one_eye", 5, walk=True, scale=scale)]
                finally:
                    stage.stick(0, 0)
                stage.note(walk=rows[-1])
        completed = True
    finally:
        errors = []
        for name, reset in (("neutral",stage.neutral), ("path",lambda: stage.ask("path","stop")),
                            ("scale",lambda: stage.ask("vr","share","auto")),
                            ("form",lambda: stage.ask("set","picture.form",FIRST)),
                            ("lens",lambda: stage.sim("fov profile"))):
            try:
                reply = reset()
                if isinstance(reply,dict) and reply.get("ok") is False: errors.append(name)
            except Exception as error:
                errors.append(f"{name}: {error}")
        if errors:
            stage.note(cleanup_errors=errors)
            if completed: stage.broken("failed to restore: " + ", ".join(errors))
    for row in rows:
        if any(abs(value - int(sizes[row["form"]])) >= 1 for value in row["percent"]): stage.unknown("the requested scale was not held")
        if row["flat_or_fading"] or row["interval_errors"]: stage.unknown("a break in stereo timing")
        stage.expect(not row["xr_failures"] and row["own_made"] > row["pairs"], "the mod kept making frames")
        if row["form"] != "one_eye": continue
        stage.expect(not row["one_eye_both"] and not row["whys"], f"no pairs with both eyes: {row['whys']}")
        stage.expect(min(row["one_eye_single"], row["one_eye_made"]) > .95 * row["pairs"] and not row["one_eye_skipped"], "each pair came whole")
    if move: return
    a, b = pace["sharp"], pace["one_eye"]
    stage.expect(b["per_s"] >= 29.5, f"one eye held 30 pairs per second: {b['per_s']}")
    stage.expect(b["per_minute"] <= a["per_minute"] + 60 / b["seconds"] + .01,
                 f"at most one extra hitch over the measured time: {b['hitches']} hitches against {a['hitches']}")
