"""Find a measured level walking corridor from a parked vehicle before the cargo trial takes a piece."""
import math

from cargo_flight import dot, triple

LANE_METRES = 4
MAX_RISE = .15
MAX_SIDE = .35
MIN_CLEARANCE = 1.5


def ground_pose(stage):
    data = stage.ask("path", "marks", "latest")
    rows = data.get("frames") or []
    if data.get("recording") is not True or not rows:
        stage.unknown("no current native body path for the cargo lane")
    row = rows[-1]
    if len(row) != 29 or type(row[0]) is not int or not triple(row[20:23]) or not triple(row[23:26]):
        stage.unknown("no current native body and forward direction for the cargo lane")
    return {"frame": row[0], "position": row[20:23], "forward": row[23:25]}


def walk_sample(stage, last, seconds):
    stage.pause(seconds)
    now = ground_pose(stage)
    if now["frame"] <= last["frame"]:
        stage.unknown("the native body path stopped during the lane search")
    current = (stage.ask("arms").get("held") or {}).get("action")
    if current != 1:
        stage.unknown("the cargo lane walk left the ordinary on-foot action")
    return now


def clearance(samples, parked):
    if parked is None:
        return None
    # Include the closest approach between samples, not only the two endpoints of the walk.
    distances = [math.dist(parked[:2], samples[0][:2])]
    for a, b in zip(samples, samples[1:]):
        step = [y - x for x, y in zip(a[:2], b[:2])]
        near = [y - x for x, y in zip(a[:2], parked[:2])]
        fraction = min(1, max(0, dot(step, near) / dot(step, step))) if any(step) else 0
        distances.append(math.hypot(*(d - fraction * v for d, v in zip(near, step))))
    return min(distances)


def level_corridor(samples, parked=None):
    if len(samples) < 8:
        return None
    start, finish = samples[0], samples[-1]
    horizontal = [y - x for x, y in zip(start[:2], finish[:2])]
    distance = math.hypot(*horizontal)
    height = max(p[2] for p in samples) - min(p[2] for p in samples)
    near = clearance(samples, parked)
    if distance < LANE_METRES or height > MAX_RISE or (near is not None and near < MIN_CLEARANCE):
        return None
    heading = [d / distance for d in horizontal]
    for point in samples:
        offset = [v - origin for v, origin in zip(point[:2], start[:2])]
        if abs(offset[0] * heading[1] - offset[1] * heading[0]) > MAX_SIDE:
            return None
    return {"heading": heading, "distance": distance, "height_range": height, "vehicle_clearance": near}


def qualified_tail(samples, parked):
    last = samples[-1]["position"]
    for i in range(len(samples) - 8, -1, -1):
        if math.dist(samples[i]["position"][:2], last[:2]) >= LANE_METRES:
            return samples[i], level_corridor([row["position"] for row in samples[i:]], parked)
    return None, None


def survey(stage, start, parked, attempt):
    last = start
    samples = [start]
    attempt["points"].append(start["position"])
    stage.stick(0, .68)
    try:
        for _ in range(22):
            last = walk_sample(stage, last, .19)
            samples.append(last)
            attempt["points"].append(last["position"])
            _, corridor = qualified_tail(samples, parked)
            if corridor or math.dist(samples[0]["position"][:2], last["position"][:2]) >= 7.5:
                break
    finally:
        stage.stick(0, 0)
    last = walk_sample(stage, last, .35)
    samples.append(last)
    attempt["points"].append(last["position"])
    candidate, corridor = qualified_tail(samples, parked)
    attempt["corridor"] = corridor
    return samples[-1], candidate, corridor


def face_corridor(stage, start, end, heading, parked):
    def projection(pose):
        return dot(heading, [x - a for x, a in zip(pose["position"][:2], start["position"][:2])])

    last = end
    stage.stick(0, -.44)
    try:
        for _ in range(28):
            if projection(last) <= .33:
                break
            last = walk_sample(stage, last, .14)
    finally:
        stage.stick(0, 0)
    last = walk_sample(stage, last, .40)
    # A backwards walk may turn the avatar. Move a short measured step forward before checking the launch direction.
    if dot(last["forward"], heading) < .94 or projection(last) < -.12:
        stage.stick(0, .40)
        try:
            last = walk_sample(stage, last, .14)
        finally:
            stage.stick(0, 0)
        last = walk_sample(stage, last, .35)
    position = last["position"]
    if (projection(last) < -.12 or math.dist(position[:2], start["position"][:2]) > .45
            or abs(position[2] - start["position"][2]) > MAX_RISE
            or dot(last["forward"], heading) < .94 or (parked and math.dist(position[:2], parked[:2]) < MIN_CLEARANCE)):
        stage.unknown("could not return facing the measured level lane with vehicle clearance")
    return last


def leave_vehicle_clearance(stage, vehicle, origin):
    attempts = []
    for yaw in (0, 90, -90):
        stage.head(yaw=yaw)
        stage.pause(.35)
        last = ground_pose(stage)
        points = [last["position"]]
        attempts.append({"yaw": yaw, "points": points})
        stage.note(cargo_egress=attempts)
        stage.stick(0, .60)
        try:
            for _ in range(10):
                if math.dist(origin[:2], last["position"][:2]) >= 1.7:
                    break
                last = walk_sample(stage, last, .18)
                points.append(last["position"])
        finally:
            stage.stick(0, 0)
        last = walk_sample(stage, last, .38)
        points.append(last["position"])
        distance = math.dist(origin[:2], last["position"][:2])
        attempts[-1]["clearance"] = distance
        if distance >= MIN_CLEARANCE:
            stage.note(**{vehicle + "_exit": origin, vehicle + "_clearance": distance})
            return yaw
    stage.broken(f"the route did not clear the parked {vehicle}; use a clear on-foot launch site")


def prepare_cargo_lane(stage):
    scene = stage.context.get("scene")
    if scene not in ("open-ground", "vehicle"):
        return
    stage.sim("input clear")
    stage.hands()
    stage.head()
    held = stage.ask("arms").get("held") or {}
    vehicle = None
    if held.get("action") == 14:
        if held.get("board") is not (scene == "open-ground"):
            stage.broken("the parked vehicle does not match the cargo trial scene")
        stage.press("x", 180)
        stage.until("regular first person after leaving the parked vehicle",
                    lambda: (stage.ask("arms").get("held") or {}).get("action") == 1
                    and stage.ask("vr", "status").get("first_person") is True, 12)
        stage.pause(1)
        vehicle = "board" if held["board"] else "vehicle"
    elif held.get("action") != 1:
        stage.broken("start on foot or in the parked vehicle for the cargo lane")
    attempts = []
    stage.ask("path", "start")
    try:
        stage.pause(.22)
        parked = ground_pose(stage)["position"] if vehicle else None
        base_yaw = leave_vehicle_clearance(stage, vehicle, parked) if vehicle else 0
        for angle in (0, 45, -45):
            yaw = base_yaw + angle
            stage.head(yaw=yaw)
            stage.pause(.45)
            attempt = {"yaw": yaw, "points": [], "corridor": None}
            attempts.append(attempt)
            stage.note(cargo_lanes=attempts)
            end, start, corridor = survey(stage, ground_pose(stage), parked, attempt)
            if corridor:
                last = face_corridor(stage, start, end, corridor["heading"], parked)
                stage.note(cargo_launch_lane={"from": last["position"], "forward": last["forward"], **corridor})
                return
        stage.unknown("no measured level cargo lane was found before taking a piece")
    finally:
        stage.stick(0, 0)
        stage.ask("path", "stop")
