"""The heave trials compare the game's own transforms for the same cargo ID."""
import math


def right(stage):
    arms = stage.ask("arms")
    if not (arms.get("cargo") or {}).get("ready") or not arms.get("held"):
        stage.broken("no active cargo hands")
    return arms["cargo"]["right"], arms["held"]["cargo_right"]


def triple(value):
    return isinstance(value, (list, tuple)) and len(value) == 3 and all(
        type(x) in (int, float) and math.isfinite(x) for x in value)


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def angle(a, b):
    return math.acos(max(-1, min(1, (sum(dot(x, y) for x, y in zip(a, b)) - 1) / 2)))


def yaw(a, b):
    # The skew part of the relative rotation gives its signed axis. Project it onto world up.
    radians = angle(a, b)
    return 0 if radians < 1e-6 else radians * sum(x[0] * y[1] - x[1] * y[0] for x, y in zip(a, b)) / (2 * math.sin(radians))


def stable_tail(world):
    last = world[-1]
    tail = [row for row in world if last["tick"] - row["tick"] <= 325]
    if (len(tail) >= 4 and last["tick"] - tail[0]["tick"] >= 230
            and all(math.dist(last["position"], row["position"]) <= .015 and angle(last["axes"], row["axes"]) <= .052
                    for row in tail)):
        return tail
    return []


def valid_row(row, piece):
    return (row.get("piece_id") == piece and row.get("phase") in ("held", "world")
            and type(row.get("tick")) is int and triple(row.get("position"))
            and isinstance(row.get("axes"), list) and len(row["axes"]) == 3 and all(map(triple, row["axes"])))


def elapsed_ms(first, last):
    if "time_us" in first or "time_us" in last:
        if any(type(r.get("time_us")) is not int for r in (first, last)):
            return math.nan
        return (last["time_us"] - first["time_us"]) / 1000
    return last["tick"] - first["tick"]


def continuous(a, b):
    return 0 < b["tick"] - a["tick"] <= 90 and 0 < elapsed_ms(a, b) <= 90


def check_rows(stage, rows, piece):
    if any(not valid_row(row, piece) for row in rows):
        stage.unknown("the exact piece lost its native position or orientation")
    if any(not continuous(a, b) for a, b in zip(rows, rows[1:])):
        stage.unknown("the native trajectory has a gap or a repeated timestamp")


def early_projection(world, velocity):
    first = world[0]
    samples = [row for row in world if elapsed_ms(first, row) <= 150]
    horizontal = math.hypot(*velocity[:2])
    along = tuple(v / horizontal for v in velocity[:2])
    forward = [dot(along, [a - b for a, b in zip(row["position"], first["position"])]) for row in samples]
    return samples, forward


def advances(forward):
    return forward[-1] > .14 and all(b - a > .015 for a, b in zip(forward, forward[1:]))


def stationary_evidence(world):
    first = world[0]
    distances = [math.dist(first["position"][:2], row["position"][:2]) for row in world]
    result = {"max_horizontal": max(distances)}
    for i, distance in enumerate(distances):
        if distance > .0001:
            result.update(first_horizontal_ms=world[i]["tick"] - first["tick"],
                          drop_before_horizontal=first["position"][2] - world[i - 1]["position"][2])
            break
    return result


def stationary_linear_queue(native, tick):
    early = [sample for sample in native.get("samples", [])
             if type(sample.get("tick")) is int and -90 <= sample["tick"] - tick <= 150]
    ticks = [sample["tick"] for sample in early]
    if (len(ticks) >= 3 and ticks[0] <= tick + 90 and ticks[-1] - ticks[0] >= 50
            and all(0 < b - a <= 90 for a, b in zip(ticks, ticks[1:]))
            and all(frame and frame.get("gate") == 0 and frame.get("body") is True
                    and triple(frame.get("linear")) and not any(frame["linear"])
                    for sample in early for frame in (sample.get("before"), sample.get("after")))):
        return {"status": "stationary_linear_queue_zero", "ticks": ticks}
    return {"status": "unknown"}


def phase_evidence(trace, interrupted=False):
    piece, velocity, release = trace.get("piece_id"), trace.get("velocity"), trace.get("release_tick")
    proof = {"physics": {"status": "unknown"}, "flight": {"status": "unknown"},
             "rest": {"status": "unknown"}, "interrupted": interrupted}
    native = trace.get("native_physics") or {}
    if triple(velocity) and type(release) is int and math.hypot(*velocity[:2]) >= 1:
        for sample in native.get("samples", []):
            before, after = sample.get("before") or {}, sample.get("after") or {}
            tick, vector = sample.get("tick"), before.get("linear")
            if (type(tick) is int and 0 <= tick - release <= 150 and triple(vector)
                    and math.dist(vector, velocity) < .001 and before.get("queued") is True and before.get("gate") == 0
                    and before.get("body") is True and before.get("body_rejects_velocity") is False
                    and type(before.get("zero_velocity_seconds")) in (int, float) and before["zero_velocity_seconds"] <= 0
                    and triple(after.get("linear")) and not any(after["linear"])):
                proof["physics"] = {"status": "native_queue_consumed", "tick": tick}
                for key, frame in (("angular_before", before), ("angular_after", after)):
                    if triple(frame.get("angular")):
                        proof["physics"][key] = frame["angular"]
                break
    prefix = []
    for row in trace.get("samples", []):
        if not valid_row(row, piece) or (prefix and not continuous(prefix[-1], row)):
            proof["interrupted"] = True
            break
        prefix.append(row)
    transition = next((i for i, row in enumerate(prefix) if row["phase"] == "world"), len(prefix))
    world = []
    for row in prefix[transition:]:
        if row["phase"] != "world":
            proof["interrupted"] = True
            break
        world.append(row)
    if transition < 2 or not world:
        return proof
    first, last = world[0], world[-1]
    proof["rest"].update(free_ms=last["tick"] - first["tick"], travel=math.dist(first["position"], last["position"]))
    if stable_tail(world):
        proof["rest"].update(status="observed", complete=not proof["interrupted"], position=last["position"], axes=last["axes"])
    if release is None and velocity is None:
        proof["stationary"] = stationary_evidence(world)
        proof["physics"] = stationary_linear_queue(native, first["tick"])
    if (type(release) is int and prefix[transition - 1]["tick"] <= release <= first["tick"]
            and triple(velocity) and math.hypot(*velocity[:2]) >= 1):
        samples, forward = early_projection(world, velocity)
        if len(samples) >= 3 and elapsed_ms(first, samples[-1]) >= 50:
            proof["flight"] = {"status": "observed" if advances(forward) else "did_not_advance",
                               "forward": forward, "ticks": [row["tick"] for row in samples],
                               "vertical_drop": max(row["position"][2] for row in world) - last["position"][2]}
    return proof


def collect(stage, piece, capture, label):
    # Start with the original observation window. Extend it only while the current piece still moves.
    deadline = stage.clock() + 7.5
    rows = []
    trace = {"ok": True, "piece_id": piece, "capture": capture, "samples": rows}
    completed = False
    try:
        while True:
            previous = len(rows)
            page = stage.ask("arms", "cargo", "trace", piece, str(previous))
            if (not page.get("ok") or page.get("piece_id") != piece or page.get("capture") != capture
                    or page.get("offset") != len(rows)):
                stage.unknown("the exact piece's observation was interrupted or replaced")
            incoming = page.get("samples", [])
            rows.extend(incoming)
            total = page.get("total")
            if type(total) is not int or not len(rows) <= total <= 481 or (len(rows) < total and not incoming):
                stage.unknown("the cargo trace page did not advance")
            for key in ("release_tick", "velocity", "wrist_spin"):
                if key in trace and trace[key] != page.get(key):
                    stage.unknown("the release changed during the cargo observation")
                if key in page:
                    trace[key] = page[key]
            if "native_physics" in page:
                trace["native_physics"] = page["native_physics"]
            check_rows(stage, rows[max(0, previous - 1):], piece)
            if len(rows) < total:
                continue
            read_at = page.get("read_at")
            if not rows or type(read_at) is not int or not 0 <= read_at - rows[-1]["tick"] <= 90:
                stage.unknown("the cargo observation no longer has a current sample")
            world = [row for row in rows if row["phase"] == "world"]
            if (world and stable_tail(world)) or stage.clock() >= deadline:
                completed = True
                return trace
            stage.pause(.40)
    finally:
        trace["proof"] = phase_evidence(trace, interrupted=not completed)
        stage.note(**{f"{label}_cargo_trace": trace})
        stage.ask("arms", "cargo", "trace", piece, "stop", str(capture))


def clear_board(stage, vehicle="board"):
    def body():
        count = stage.ask("path").get("count", 0)
        frames = stage.ask("path", str(max(0, count - 1))).get("frames", [])
        if not frames or len(frames[-1]) < 23 or not triple(frames[-1][20:23]):
            stage.unknown(f"no current native body path after leaving the {vehicle}")
        return frames[-1][20:23]

    stage.ask("path", "start")
    try:
        stage.pause(.22)
        before = body()
        stage.stick(0, .70)
        stage.pause(1.35)
        stage.stick(0, 0)
        stage.pause(.45)
        after = body()
        clear = math.dist(before[:2], after[:2])
        stage.note(**{vehicle + "_exit": before, "release_site": after, vehicle + "_clearance": clear})
        if clear < 1.5:
            stage.broken(f"the route did not clear the parked {vehicle}; use a clear on-foot launch site")
        return before
    finally:
        stage.stick(0, 0)
        stage.ask("path", "stop")


def prepare(stage):
    if stage.context.get("scene") != "open-ground":
        return
    arms = stage.ask("arms")
    held = arms.get("held") or {}
    if held.get("action") == 14 and held.get("board") is True:
        stage.press("x", 180)
        stage.until("regular first person after leaving the parked board",
                    lambda: (stage.ask("arms").get("held") or {}).get("action") == 1
                    and stage.ask("vr", "status").get("first_person") is True, 12)
        stage.pause(1)
        clear_board(stage)
    elif held.get("action") != 1:
        stage.broken("start on foot or on the parked board")


def measure(stage, trace, piece, throwing):
    rows = trace.get("samples", [])
    if not trace.get("ok") or trace.get("piece_id") != piece or not rows:
        stage.unknown("the exact piece has no native trajectory")
    check_rows(stage, rows, piece)

    transition = next((i for i, row in enumerate(rows) if row["phase"] == "world"), len(rows))
    world = rows[transition:]
    if transition < 2 or not world or any(row["phase"] != "world" for row in world):
        stage.unknown("the trajectory does not join right-hand possession to free motion")
    first, last = world[0], world[-1]
    pos = last["position"]
    tail = stable_tail(world)
    if not tail:
        stage.note(free_ms=last["tick"] - first["tick"], free_distance=math.dist(pos, first["position"]))
        stage.unknown("the same released piece has no stable final pose")

    if not throwing:
        stage.expect(stationary_evidence(world)["max_horizontal"] <= .18,
                     "the stationary release does not launch the piece along the ground")
        return {"piece_id": piece, "settled_at": pos}

    release, velocity = trace.get("release_tick"), trace.get("velocity")
    if (type(release) is not int or not rows[transition - 1]["tick"] <= release <= first["tick"]
            or not triple(velocity) or math.hypot(*velocity[:2]) < 1):
        stage.unknown("no matching linear throw was recorded at the hand-to-world transition")
    early, forward = early_projection(world, velocity)
    ms = elapsed_ms(first, early[-1])
    if len(early) < 3 or ms < 50 or tail[0]["tick"] <= early[-1]["tick"]:
        stage.unknown("the release lacks separate samples of early flight and rest")
    stage.note(early_flight=[{"ms": row["tick"] - release, "flight_ms": elapsed_ms(first, row), "forward": distance,
                              "height_change": row["position"][2] - first["position"][2]}
                             for row, distance in zip(early, forward)])
    stage.expect(advances(forward),
                 "the same free piece advances along the launch in successive flight samples")
    stage.expect(max(row["position"][2] for row in world[:len(world) - len(tail)]) > pos[2] + .08,
                 "the same free piece descends before it settles")
    rotations = [(a["axes"], b["axes"]) for a, b in zip(early, early[1:])]
    if any(angle(a, b) >= math.pi / 2 for a, b in rotations):
        stage.unknown("the orientation changed too far between samples to count the turn")
    return {"piece_id": piece, "settled_at": pos, "travel": forward[-1], "launch_velocity": velocity,
            "observed_speed": 1000 * forward[-1] / ms, "wrist_spin": trace.get("wrist_spin"),
            "flight_yaw": sum(yaw(a, b) for a, b in rotations)}


def held_origin(stage, piece, hand, held, after=0):
    xyz = (hand.get("held_at") or {})
    position = [xyz.get(axis) for axis in "xyz"]
    tick = hand.get("held_tick")
    if not held or hand.get("held_id") != piece:
        stage.unknown("the exact piece was no longer held while lowering it")
    if not triple(position) or type(tick) is not int or tick <= after:
        stage.unknown("no fresh position of the exact held piece while lowering it")
    return tick, position


def prepare_stationary_release(stage, piece, hand):
    # Bend and turn the wrist inward to compensate for the native put-down animation.
    # The height is a control for the drop, not a measurement of the bottom of the box.
    tick, start = held_origin(stage, piece, hand, True)
    samples = [{"hand_y": 1.25, "tick": tick, "position": start}]
    stage.note(still_preparation=samples)
    # The straight arm can stop the piece well above the floor even at minimum hand height.
    for step in range(1, 6):
        t = step / 5
        stage.head(y=1.7 - .8 * t, z=-.32 * t, pitch=-55 * t)
        stage.hands(right=(.30, 1.25 - .75 * t, -.18 - .27 * t, 0, 60 - 38 * t, 47 * t))
        stage.pause(.16)
    height = .50
    for _ in range(6):
        stage.hands(right=(.30, height, -.45, 0, 22, 47))
        stage.pause(.65)
        tick, position = held_origin(stage, piece, *right(stage), after=tick)
        prior = samples[-1]
        samples.append({"hand_y": height, "tick": tick, "position": position})
        z = position[2]
        if .04 <= z <= .22 and start[2] - z >= .35:
            if prior["hand_y"] == height and math.dist(position, prior["position"]) <= .025:
                return
        else:
            # Re-read the native transform after each small correction. Never force the crate's pose.
            height = round(min(.75, max(.18, height + max(-.14, min(.14, .18 - z)))), 3)
    stage.unknown("could not confirm a stable low position before the stationary release")


def release(stage, degrees=0, *, throwing=True, competing=False):
    try:
        return release_piece(stage, degrees, throwing, competing)
    finally:
        if not throwing:
            stage.head()
            stage.pause(1)


def release_piece(stage, degrees, throwing, competing):
    stage.hands(right=(.27, 1.25, -.18, 0, 60, 0))
    stage.pause(1)
    if right(stage)[1]:
        stage.broken("start with an empty right hand")
    stage.ask("arms", "drop")
    stage.sim("grip r 1")
    stage.pause(2)
    before, held = right(stage)
    if not held:
        stage.broken("need a piece on the back")
    if not (piece := before.get("held_id")):
        stage.unknown("the held piece's identity was unavailable")
    if not throwing:
        prepare_stationary_release(stage, piece, before)
    started = stage.ask("arms", "cargo", "track", piece)
    capture = started.get("capture")
    if not started.get("ok") or started.get("piece_id") != piece or type(capture) is not int:
        stage.unknown(started.get("why", "the exact held piece could not be tracked"))
    stage.pause(.16)
    start = stage.clock()
    if throwing:
        timings = []
        stage.note(**{("left" if degrees < 0 else "right" if degrees > 0 else "straight") + "_stroke_ms": timings})
        # Fixed deadlines keep one slow command acknowledgement from delaying all later poses.
        for i in range(1, 7):
            remaining = start + (i - 1) * .0275 - stage.clock()
            if remaining > 0:
                stage.pause(remaining)
            timings.append(round(1000 * (stage.clock() - start), 2))
            send = stage.sim_sample if i < 6 else stage.sim
            send(f"hand r grip pose 0.27 {1.25 + .027 * i:.3f} {-0.18 - .067 * i:.3f} {degrees * i / 6:.3f} 60 0",
                 "grip r 1" if i < 6 else "grip r 0")
    else:
        stage.sim("grip r 0")
    elapsed = stage.clock() - start
    stage.pause(.45)
    middle, held_mid = right(stage)
    neighbor = middle.get("nearest_id")
    witnesses = []
    if competing:
        # Possession can outlast the animation's first 450 ms. Keep the observer independent of the nearby object.
        neighbor = None
        for step in range(8):
            if step:
                stage.pause(.10)
                middle, held_mid = right(stage)
            witnesses.append({"held": held_mid, "thrown_id": middle.get("thrown_id"),
                              "nearest_id": middle.get("nearest_id"), "time": stage.clock() - start})
            if (not held_mid and middle.get("thrown_id") == piece and middle.get("nearest_id")
                    and middle["nearest_id"] != piece):
                neighbor = middle["nearest_id"]
                break
    stage.pause(2)
    label = "still" if not throwing else "left" if degrees < 0 else "right" if degrees > 0 else "straight"
    trace = collect(stage, piece, capture, label)
    after, held = right(stage)
    throws = after["thrown"] - before["thrown"]
    stage.expect(not held and after["put_down"] == before["put_down"] + 1, "the hand opened and released one piece")
    if throwing and not throws and elapsed > .25:
        stage.unknown(f"the simulator took {elapsed:.2f} s to move 40 cm")
    stage.expect(throws == int(throwing), "one swing reached the game's release of the piece" if throwing else
                 "the stationary hand did not throw")
    stage.expect(after.get("put_down_id") == piece and (not throwing or after.get("thrown_id") == piece),
                 "the same piece left the hand and was thrown" if throwing else "the same piece left the hand")
    if competing:
        stage.note(**{f"{label}_neighbor": witnesses})
    if competing and (not neighbor or neighbor == piece):
        stage.unknown("a different loose piece must be nearest after the throw")
    result = measure(stage, trace, piece, throwing)
    result.update(nearest_after_release=neighbor, duration_ms=round(elapsed * 1000))
    return result


def check_straight(stage, straight):
    if not triple(straight["wrist_spin"]):
        stage.unknown("the straight wrist input was not recorded")
    stage.expect(abs(straight["wrist_spin"][2]) < .5 and abs(straight["flight_yaw"]) <= .18,
                 "the straight throw supplies an unrotated control")


def compare_turn(stage, straight, turn):
    base, velocity = straight["launch_velocity"], turn["launch_velocity"]
    nominal, speed = math.hypot(*base), math.hypot(*velocity)
    measured = straight["observed_speed"]
    stage.expect(abs(speed - nominal) <= .15 * nominal and dot(velocity, base) >= .98 * speed * nominal
                 and abs(turn["observed_speed"] - measured) <= .20 * measured,
                 "the straight and mirrored throws have comparable commanded and measured linear speeds")
    if not triple(turn["wrist_spin"]):
        stage.unknown("the wrist rotation input was not recorded")
    spin, actual = turn["wrist_spin"][2], turn["flight_yaw"]
    stage.expect(abs(spin) >= 1 and actual * spin > 0 and abs(actual) >= max(.22, abs(straight["flight_yaw"]) + .10),
                 "the pieces turn in the respective wrist directions during flight")
    return spin


def swing_series(stage, *, competing):
    straight = release(stage, competing=competing)
    stage.note(straight=straight)
    check_straight(stage, straight)
    left = release(stage, -50, competing=competing)
    stage.note(left=left)
    left_spin = compare_turn(stage, straight, left)
    right = release(stage, 50, competing=competing)
    stage.note(right=right)
    right_spin = compare_turn(stage, straight, right)
    stage.expect(left_spin * right_spin < 0, "the two measured wrist inputs turn in opposite directions")
