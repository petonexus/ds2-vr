"""Read the native rope mode twice before requesting detachment from a slope."""

import math

from native_control_evidence import flat_pad_ready


def grounded(row):
    return (row.get("ok") and row.get("action") == 11 and row.get("rope") is True
            and row.get("rope_vertical") is False and len(row.get("body_position") or []) == 3)


def strides(trace):
    """Whether the game took him over an edge of the slope in one bound of its own. It did so at one place of the slope at 2.6 to
    3.6 m/s in every run that passed it, on the first pull or the second and with the stick up alike, and never climbs that fast else."""
    return any(b.get("rope_mode") == 0 and b["seconds"] > a["seconds"]
               and math.dist(a["body_position"], b["body_position"]) / (b["seconds"] - a["seconds"]) > 2 for a, b in zip(trace, trace[1:]))


def leave(stage):
    def sample():
        return stage.ask("gun", "construction", "climb")

    first = sample()
    stage.note(rope_before_release=first)
    if not grounded(first):
        stage.unknown("no confirmed grounded rope before release")
    stage.pause(.25)
    second = sample()
    if not grounded(second) or math.dist(first["body_position"], second["body_position"]) > .05:
        stage.unknown("the rope did not remain still on the ground")
    stage.note(release_offers=stage.ask("arms", "inputs"))
    if not grounded(sample()):
        stage.unknown("the rope left the ground before release")
    stage.press("x", 180)
    final = stage.until("return to exploration after one release", lambda: (s if (s := sample()).get("action") == 1 else None), 6)
    stage.note(rope_end=final)
    vr = stage.ask("vr", "status")
    stage.expect(final.get("rope") is False and vr.get("first_person") and vr.get("state") == "eyes", "walk free in stereo")
    stage.picture("rope-exit")


def walk_created_rope(stage, number):
    """Repeat the lateral ropewalk with the registered anchor number as an additional constraint."""
    trace = []
    stage.note(rope_lateral=trace)

    def sample():
        row = stage.ask("gun", "construction", "climb")
        pad = stage.ask("pad", "status")
        trace.append({"climb": row, "pad": pad})
        if not grounded(row) or not row.get("same_structure") or row.get("attached_number") != number:
            stage.unknown("the lateral walk requires a stable ground attachment to the new rope")
        return row["body_position"]

    stage.hands()
    stage.stick(0, 0)
    stage.pause(5)
    start = sample()
    try:
        stage.stick(.85, 0)
        for _ in range(9):
            stage.pause(.10)
            sample()
    finally:
        stage.stick(0, 0)
    stage.pause(.75)
    stopped = sample()
    stage.pause(.55)
    rested = sample()
    stage.note(lateral_travel_m=math.dist(start[:2], stopped[:2]), lateral_drift_m=math.dist(stopped, rested))
    stage.expect(any(p.get("xr") and p.get("fresh") and p.get("lx", 0) > 24000
                     for p in (r["pad"] for r in trace[1:-2])), "the lateral input reached the game in XR")
    stage.expect(all(p.get("xr") and p.get("fresh") and p.get("lx") == p.get("ly") == 0
                     for p in (r["pad"] for r in trace[-2:])), "the XR stick returned to neutral")
    stage.expect(math.dist(start[:2], stopped[:2]) > .08, "the attached body moves on the same anchor")
    stage.expect(math.dist(stopped, rested) < .05, "the neutral stick stops the body on the same anchor")
    stage.picture("rope-on-ground")
    leave(stage)


def flat_baseline(stage, start):
    """Compare an XR walk or long stop with a short native-pad walk on the same grounded rope in a private copy."""
    number = start.get("attached_number")
    if not stage.context.get("scene_sha256") or not grounded(start) or not number:
        return {}
    report = {"number": number, "trace": []}

    def sample():
        row = stage.ask("gun", "construction", "climb")
        if grounded(row) and row.get("attached_number") == number:
            return row
        report["interrupted"] = row
        return None

    stage.ask("vr", "off", patience=30)
    try:
        stage.until("original controller back", lambda: stage.ask("vr", "status").get("state") == "off"
                    and stage.ask("pad", "status").get("xr") is False, 10)
        stage.pause(1.5)
        flat_pad_ready(stage)
        for direction in (-32768, 32767):
            before = sample()
            if not before:
                return report
            if not stage.ask("pad", f"ly={direction}", "1200").get("ok"):
                return report
            try:
                for _ in range(10):
                    stage.pause(.11)
                    row = sample()
                    pad = stage.ask("pad", "status")
                    report["trace"].append({"requested": direction, "pad": pad, "climb": row})
                    if not row or pad.get("xr") is not False:
                        return report
                    distance = math.dist(before["body_position"], row["body_position"])
                    if distance >= .15:
                        break
            finally:
                stage.ask("pad", "cancel")
            report["distance_m"] = distance
            if distance >= .12:
                released = stage.clock()
                coast = report["coast"] = []
                for at in (.12, .35, .75, 1., 1.30):
                    stage.pause(max(0., at - (stage.clock() - released)))
                    point = sample()
                    pad = stage.ask("pad", "status")
                    if not point or pad.get("xr") is not False or pad.get("ly") != 0:
                        return report
                    coast.append({"elapsed": stage.clock() - released, "climb": point, "pad": pad})
                _, moved, stopped, paused, rested = (s["climb"]["body_position"] for s in coast)
                report["pause_drift_m"] = math.dist(moved, paused)
                report["rest_drift_m"] = math.dist(stopped, rested)
                break
            stage.pause(.45)
            flat_pad_ready(stage)
        return report
    finally:
        stage.ask("pad", "cancel")
        stage.pause(.65)
        stage.eyes()
        stage.neutral()
        stage.pause(.75)
        previous = stage.ask("pad", "status")

        def xr_idle():
            pad = stage.ask("pad", "status")
            if (pad.get("xr") and pad.get("polls") != previous.get("polls")
                    and all(pad.get(k) == 0 for k in ("buttons", "lx", "ly", "rx", "ry", "lt", "rt"))):
                return pad
            return None

        stage.pause(.1)
        pad = stage.until("a fresh neutral XR poll before release", xr_idle, 3)
        report["xr_return"] = {"pad": pad, "climb": sample()}
        stage.first = stage.snapshot()


def pull_created_wall(stage, number):
    """The same over an edge: walk out from the anchor in several directions until the rope hangs him against a wall."""
    pull_created_rope(stage, number, wall=True)


def look_back_on_created_wall(stage, number):
    """The same way to a wall, and then looks to all sides from there."""
    pull_created_rope(stage, number, wall=True, then=look_back)


def look_back(stage, report, sample):
    """With both hands up at the rope, a look over either shoulder leaves only the hands of him, and one along his body has him whole.
    The rope turns the body to the wall or the slope and not the view with it, so his front is looked for first.
    In three sessions on the rope he looked no steeper than 47 degrees with a hand near his eyes. At 60 the coat of a raised arm comes
    within the 5 cm before the eyes that are not drawn and falls to strips, so he looks at his feet with his hands at the chest."""
    rows = report["looks"] = {}
    stage.stick(0, 0)
    stage.pause(2)  # he swings

    def turned(yaw, pitch, lower=0):
        """He turns on the spot by `front`, with the hands at the rope before his body, and then only the head."""
        stage.head(yaw=front + yaw, pitch=pitch)
        sine, cosine = math.sin(math.radians(front)), math.cos(math.radians(front))
        poses = [f"hand {side} grip pose {x * cosine - .38 * sine:.3f} {y - lower:.2f} {-x * sine - .38 * cosine:.3f} {front} 0 0"
                 for side, x, y in (("l", -.16, 1.70), ("r", .16, 1.55))]
        stage.sim(*poses)
        stage.pause(1)
        fade = stage.ask("vr", "status").get("vehicle_fade") or {}
        return (fade.get("gloves") or {}) | {"pack": (fade.get("backpack") or {}).get("light"), "sensor_hidden": stage.ask("odradek").get("hidden"),
                                             "racks": [(row["arm"], row["left"]) for row in fade.get("pieces") or [] if row.get("arm")]}

    try:
        found = {}
        for front in (0, -60, -120, 180, 120, 60):
            found[front] = turned(0, 0).get("aside_deg", 180)
            if found[front] < 31:
                break
        front = min(found, key=found.get)
        report["front"] = found
        for name, yaw, pitch, lower in (("wall", 0, 0, 0), ("feet", 0, -60, .27), ("reach", 0, -45, 0), ("right", -100, -35, 0),
                                        ("wall_again", 0, 0, 0), ("left", 100, -25, 0), ("far_left", 115, -45, 0), ("end", 0, -20, 0)):
            gloves = turned(yaw, pitch, lower)
            rows[name] = dict(away=abs(yaw) > 60, rope=sample().get("rope_mode"), gloves=gloves)
            stage.look(f"rope-{name}")
    finally:
        stage.head()
        stage.hands()
    stage.expect(all(row["rope"] in (0, 1, 2) for row in rows.values()), f"he is on the rope all the while: {[row['rope'] for row in rows.values()]}")
    stage.expect(not any(row["gloves"].get("body_hidden") for row in rows.values() if not row["away"]), "with the wall before him his body is there")
    told = [row["gloves"].get("state") for row in rows.values() if row["away"]]
    stage.expect(all(row["gloves"].get("body_hidden") for row in rows.values() if row["away"]), f"over the shoulder only his hands are: {told}")
    pack = [row["gloves"].get("pack") for row in rows.values() if row["away"]]
    stage.expect(not any(pack), f"and the pack on his back goes with him: {pack}")
    rest = {name: (row["gloves"]["sensor_hidden"], row["gloves"].get("worn"), row["gloves"]["racks"]) for name, row in rows.items() if row["away"]}
    stage.expect(all(sensor for sensor, _, _ in rest.values()), f"and the shoulder sensor, on both sides: {rest}")
    stage.expect(all(worn and worn["on_him"] and worn["on_him"] == worn["hidden"] for _, worn, _ in rest.values()), f"and the pod and all that he wears: {rest}")
    stage.expect(not any(left for *_, racks in rest.values() for _, left in racks), f"and a rack on either arm, or what hangs at his waist: {rest}")


def pull_created_rope(stage, number, wall=False, then=None):
    """Go down the new rope with the stick, up it with the stick, then hand over hand, and measure each: how far, how fast and
    how long the game goes on after the input ends. Goes on to a wall when the way down reaches one. `then` takes its place at the wall."""
    report = {"number": number}
    stage.note(rope_pull=report)

    def sample():
        row = stage.ask("gun", "construction", "climb")
        row["pad"] = stage.ask("pad", "status")
        row["seconds"] = round(stage.clock(), 3)
        if not row.get("same_structure") or row.get("attached_number") != number or len(row.get("body_position") or []) != 3:
            report["left_the_rope"] = row
            stage.unknown("the player left the new rope before the measurement ended")
        return row

    def rest(trace, seconds=1.2):
        """Where he stops, and how far he went after the input was let go."""
        released = stage.clock()
        first = sample()
        while stage.clock() - released < seconds:
            stage.pause(.10)
            trace.append(sample())
        stopped = trace[-1]
        return stopped, math.dist(first["body_position"], stopped["body_position"])

    def with_stick(name, direction, seconds, done=lambda row: False):
        trace = []
        start = sample()
        stage.stick(0, direction)
        try:
            began = stage.clock()
            while stage.clock() - began < seconds:
                stage.pause(.10)
                trace.append(sample())
                if done(trace[-1]):
                    break
        finally:
            stage.stick(0, 0)
        moved = trace[-1]
        way = [b - a for a, b in zip(start["body_position"], moved["body_position"])]
        stopped, coast = rest(trace)
        took = moved["seconds"] - start["seconds"]
        travel = math.dist(start["body_position"], moved["body_position"])
        report[name] = {"trace": trace, "travel_m": travel, "rise_m": moved["body_position"][2] - start["body_position"][2],
                        "metres_per_second": travel / took if took else None, "coast_m": coast, "way": way, "mode": stopped.get("rope_mode")}
        return report[name]

    def find_wall():
        """Out over the ground with his face to the valley. The stick stays forward a little longer over the edge."""
        for yaw in (35, 75, 0, -40, 115, -80):
            over = []

            def hangs(row):
                if row.get("rope_vertical"):
                    over.append(row)
                return bool(over) and row["seconds"] - over[0]["seconds"] > 1.5

            stage.head(yaw=yaw, pitch=-20)
            stage.pause(.4)
            with_stick(f"out_{yaw}", .9, 8, hangs)
            stage.head()
            stage.pause(.4)
            if over:
                stage.picture("rope-edge")
                report["over_the_edge_m"] = over[-1]["body_position"][2] - over[0]["body_position"][2]
                return
            stage.head(yaw=yaw, pitch=-20)
            with_stick(f"back_{yaw}", -.9, 8)
        stage.head()
        stage.unknown("no wall within reach of this anchor")

    def pull(name, side, metres=.30, seconds=.5, grip=1, from_height=1.55):
        """One hand takes the rope, the other lets go, and the first comes down."""
        other = "l" if side == "r" else "r"
        x = .16 if side == "r" else -.16
        trace = []
        stage.sim(f"grip {side} 0", f"hand {side} grip pose {x} {from_height} -0.40 0 0 0")
        stage.pause(.15)
        stage.sim(f"grip {side} {grip}")
        stage.pause(.12)
        stage.sim(f"grip {other} 0")
        start = sample()
        for step in range(1, 11):
            stage.sim(f"hand {side} grip pose {x} {from_height - metres * step / 10:.3f} -0.40 0 0 0")
            stage.pause(seconds / 10)
            if step % 2 == 0:
                trace.append(sample())
        stopped, _ = rest(trace)
        moved = [b - a for a, b in zip(start["body_position"], stopped["body_position"])]
        rise = moved[2]
        way = report["stick_up"]["way"]
        # Against a wall the height is the climb. On a slope it is the way that the stick up went.
        climbed = rise if stopped.get("rope_mode") in (1, 2) else sum(a * b for a, b in zip(moved, way)) / (math.hypot(*way) or 1)
        report[name] = {"trace": trace, "pulled_m": metres, "travel_m": math.dist(start["body_position"], stopped["body_position"]),
                        "rise_m": rise, "climbed_m": climbed, "mode": stopped.get("rope_mode"), "stride": strides(trace),
                        # He looks at the pad five times a second and misses a short press. Whoever climbed has asked.
                        "asked": climbed > .1 or any(math.hypot(row["pad"].get("lx", 0), row["pad"].get("ly", 0)) > 5500 for row in trace)}
        return report[name]

    stage.hands()
    stage.sim("grip l 0", "grip r 0")
    stage.stick(0, 0)
    stage.pause(5)  # the assembly and the catch
    if wall:
        find_wall()
    if then:
        return then(stage, report, sample)
    top = sample()["body_position"]
    stage.ask("panel", "set", "immersive_climbing", "0")  # the way up by the stick, which the hands are measured against
    try:
        with_stick("stick_down", -.9, 8, lambda row: row.get("rope_vertical") and math.dist(row["body_position"], top) > 1.5)
        with_stick("stick_up", .9, 1.2)
        with_stick("stick_down_again", -.9, 2)
    finally:
        stage.ask("panel", "set", "immersive_climbing", "1")
    until = stage.clock() + 8
    while (moved := math.dist(sample()["body_position"], (stage.pause(.6), sample())[1]["body_position"])) > .02 and stage.clock() < until:
        pass  # he swings down for a while, and a pull in that time is taken for the wrong way
    report["still_before_pulls_m"] = moved
    pulls = [pull(f"pull_{i}_{side}", side, metres) for i, (side, metres) in enumerate(zip("rlrl", (.30, .12, .30, .12)))]
    stage.picture("rope-pull")
    stage.head(pitch=-60)
    stage.pause(.4)
    stage.picture("rope-feet")
    stage.head()
    quick = pull("quick_pull", "r", .45, .15)
    open_hand = pull("open_hand", "l", grip=0)
    stage.sim("grip l 0", "grip r 0")
    stage.pause(.3)
    hang = sample()
    stage.pause(1.5)
    drift = math.dist(hang["body_position"], sample()["body_position"])
    report["hang_drift_m"] = drift
    stage.head(pitch=-35)
    stage.pause(.4)
    down = pull("looking_down", "r")
    stage.head(pitch=30)
    stage.pause(.4)
    above = pull("looking_up", "l")
    stage.head()
    stage.sim("grip l 0", "grip r 0")
    stage.hands()
    stage.expect(report.get("over_the_edge_m", 0) < .05, "the stick that walked him over the edge did not take him back up")
    stage.expect(not wall or all(row["mode"] in (1, 2) for row in pulls), "the pulls were against a wall")
    stage.expect(all(row["asked"] for row in pulls), "each closed hand that came down asked the game to climb")
    even = [row for row in pulls if not row["stride"]]
    stage.expect(len(even) > 2 and all(.25 < row["climbed_m"] < .55 for row in even),
                 "a pull of 12 or of 30 cm moved him one step up the rope, but for one that the game's own bound may take")
    stage.expect(.2 < quick["climbed_m"] < .6, "a quick pull ends too")
    stage.expect(not open_hand["asked"] and open_hand["travel_m"] < .05, "an open hand moved nothing")
    stage.expect(drift < .05, "with both hands open he hangs where he is")
    stage.expect(all(row["climbed_m"] > .1 and row["asked"] for row in (down, above)), "looking up or down does not turn the climb around")
    if grounded(sample()):
        leave(stage)
