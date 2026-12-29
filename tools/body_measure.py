"""Compare the native skeleton, solved arms, confirmed model write and the tracked eye over the same root."""
import math

import pair_arrivals


def context(arms):
    held = arms.get("held") or {}
    return held.get("action"), held.get("board")


def identity(value):
    # Slots use decimal strings. A reader that converted a 64-bit value to a double has already lost the evidence.
    return (isinstance(value, str) and 0 < len(value) <= 20 and value.isascii() and value.isdecimal()
            and str(int(value)) == value and int(value) < 2**64 - 1)


def point(stage, value, what):
    if isinstance(value, dict):
        value = [value.get(k) for k in "xyz"]
    if not isinstance(value, (list, tuple)) or len(value) != 3 or not all(
            type(v) in (int, float) and math.isfinite(v) for v in value):
        stage.unknown(f"no valid {what}")
    return list(value)


def minus(a, b):
    return [x - y for x, y in zip(a, b)]


def camera(stage, tick=None):
    """Pair the actual output with its own root. QPC milliseconds are not the arms clock."""
    data = stage.ask("path", "marks", "latest")
    frames, marks = data.get("frames") or [], data.get("marks") or []
    if not data.get("recording") or not frames or len(frames) != len(marks):
        stage.unknown("no synchronized camera path")
    if any(not isinstance(m,list) or len(m) not in (2,5) or type(m[0]) is not int or m[0] <= 0 for m in marks):
        stage.unknown("invalid camera time")
    frame, mark = min(zip(frames, marks), key=lambda row: abs(row[1][0] - tick)) if tick else (frames[-1], marks[-1])
    if len(frame) != 29 or len(mark) != 5 or type(mark[1]) is not int or mark[1] <= 0 or (tick and abs(mark[0] - tick) > 50):
        stage.unknown("no named camera over the body within 50 ms of this write")
    eye = minus(point(stage, mark[2:], "tracked camera"), point(stage, frame[20:23], "camera root"))
    return dict(frame=frame, head=mark[1], tick=mark[0], eye=eye, height=eye[2])


def rolling_pose(stage, samples, angle, grips):
    def read():
        arms = stage.ask("arms")
        current = (arms.get("retarget") or {}).get("current") or {}
        if not (current.get("left") and current.get("right")):
            stage.broken("not on foot: the game draws no arms")
        eyes = point(stage, (current.get("anchor") or {}).get("eyes"), "roll eye anchor")
        return current, eyes, arms.get("last")

    if not samples:
        # The neutral-height move precedes the first angle. Let the view finish its return before measuring rotation.
        stage.pause(.6)
        first, before, _ = read()
        settled = None
        for _ in range(12):
            stage.pause(.12)
            current, eyes, native = read()
            if current["input_tick"] > first["input_tick"] and math.dist(before, eyes) < .002:
                settled = current, eyes, native
                break
            first, before = current, eyes
        if settled is None:
            stage.broken("the neutral eye anchor did not settle before roll")
        current, _, native = settled
    else:
        current, eyes, native = read()
        first = samples[0]["solved"]
        stage.expect(math.dist(first["anchor"]["eyes"], eyes) <= .005, "keep the neutral eye anchor fixed during roll")
        stage.expect(current["input_tick"] > samples[-1]["solved"]["input_tick"], "each roll angle needs a fresh arm pose")
    samples.append({"degrees": angle, "input": grips, "native": native, "solved": current})
    return current


def observe_arms(stage, expected, after=0, carrying=False):
    """The native readback runs at 10 Hz. Wait for one evaluation with a confirmed write, not a matching stale timestamp."""
    for _ in range(32):
        arms = stage.ask("arms")
        stage.expect(context(arms) == expected, "stay on foot or on the same board as at the start")
        track = arms.get("retarget") or {}
        current = track.get("current") or {}
        tick = (arms.get("last") or {}).get("tick")
        if (arms.get("readback_current") and track.get("active") and tick and tick > after
                and (arms.get("written") or {}).get("tick") == tick and tick <= current.get("tick", 0) <= tick + 50
                and 0 <= current["tick"] - current.get("input_tick", 0) < 150
                and (not carrying or (arms.get("cargo") or {}).get("tick") == tick)):
            return arms, current
        stage.pause(.017)
    stage.unknown("no fresh native readback of the same solved pose")


def observe(stage, expected, after=0, carrying=False):
    arms, current = observe_arms(stage, expected, after, carrying)
    return arms, current, camera(stage, arms["last"]["tick"])


def wrist(stage, arms, current, side):
    solved = point(stage, (current.get(side) or {}).get("wrist"), f"{side} wrist")
    written = ((arms["written"].get("joints") or {}).get(side + "_wrist") or {}).get("model")
    model = point(stage, written, "written wrist")
    stage.expect(math.dist(solved, model) <= .01, "the written wrist agrees with its solution within 1 cm")
    return model


def body_mark(stage, expected, after):
    arms, current, view = observe(stage, expected, after)
    vr = stage.ask("vr", "status")
    stage.expect(vr.get("state") == "eyes" and vr.get("first_person") is True, "remain in first person, in stereo")
    source, written = arms["last"], arms["written"]
    frame = view["frame"]
    forward, up = frame[23:26], frame[26:29]
    right = [forward[j] * up[k] - forward[k] * up[j] for j, k in ((1, 2), (2, 0), (0, 1))]
    if not all(.98 < math.hypot(*axis) < 1.02 for axis in (right, forward, up)):
        stage.unknown("missing body basis")

    def relative(model):
        world = [sum(x * y for x, y in zip(model, row)) for row in zip(right, forward, up)]
        return minus(world, view["eye"])

    def measure(side):
        def arm(record):
            joints = record.get("joints") or {}
            return [point(stage, (joints.get(side + "_" + name) or {}).get("model"), side + " " + name)
                    for name in ("shoulder", "elbow", "wrist")]

        before, now = arm(source), arm(written)
        measured = wrist(stage, arms, current, side)
        upper, lower = math.dist(*now[:2]), math.dist(*now[1:])
        if not upper or not lower:
            stage.unknown("no measurable forearm and upper arm")
        stage.expect(abs(upper - math.dist(*before[:2])) <= .01 and abs(lower - math.dist(*before[1:])) <= .01,
                     f"the {side} upper arm and forearm retain their native lengths within 1 cm")
        vectors = minus(now[0], now[1]), minus(now[2], now[1])
        cosine = sum(a * b for a, b in zip(*vectors)) / (upper * lower)
        return dict(upper=upper, lower=lower, angle=math.degrees(math.acos(max(-1, min(1, cosine)))),
                    wrist_from_eye=relative(measured), native_shoulder_from_eye=relative(before[0]),
                    written_shoulder_from_eye=relative(now[0]))

    return dict(held=arms["held"], frame=frame, eye=view["eye"], head=view["head"], source=source, written=written,
                arm_pose=current, path_delta_ms=view["tick"] - source["tick"],
                distances={side: measure(side) for side in ("left", "right")})


class BoardRun:
    """Keep a counter baseline for the whole ride, regardless of the status polling cadence."""

    def __init__(self, stage):
        self.stage, self.rows = stage, []
        self.samples, self.sections, self.views = [], [], []

    def sample(self, pressure):
        stage = self.stage
        menu = stage.ask("menu")
        held = context(stage.ask("arms"))
        vr = stage.ask("vr", "status")
        ready = (menu.get("known") and menu.get("ready") and menu.get("pages") == [] and held == (14, True)
                 and vr.get("first_person") and vr.get("state") == "eyes" and not vr.get("panel") and vr.get("board_visit"))
        if not self.rows and not ready:
            stage.broken("start in first person on the local board, with no menu")
        keys = ("stereo_unique", "flat_or_fading", "invalid_projection", "heads_guessed", "xr_empty",
                "xr_failures", "board_submission_exit_tick", "board_visit")
        row = {key: vr.get(key) for key in keys}
        if not all(type(value) is int and value >= 0 for value in row.values()):
            stage.unknown("missing board projection counters")
        row.update(pressure=pressure, first=vr.get("first_person"), state=vr.get("state"), action=held)
        prior = self.rows[-1] if self.rows else None
        self.rows.append(row)
        self.samples.append((stage.clock(), vr, None))
        memory = vr.get("game_memory") or {}
        row.update(last_pair=(vr.get("pair_load") or {}).get("last_pair"), views_sent=vr.get("views_sent"),
                   **{key: memory.get(key) for key in ("used_mb", "budget_mb", "outside_mb", "demoted_mb", "paging_percent")})
        stage.expect(ready and row["board_visit"] == self.rows[0]["board_visit"], "same uninterrupted board camera, no menu")
        if prior:
            if any(row[key] < prior[key] for key in keys):
                stage.unknown("the board presentation counters reset")
            stage.expect(all(row[key] == prior[key] for key in keys[1:]), "no guessed, failed, flat or fading board frames")
        view = camera(stage)
        row.update(frame=view["frame"][0], time_ms=view["frame"][1], root=view["frame"][20:23],
                   eye=view["eye"], native=minus(view["frame"][2:5], view["frame"][20:23]))

    def throttle(self, pressure):
        """Keep diagnostics and captures outside the changes of speed."""
        start = len(self.rows) - 1
        self.stage.sim(f"trigger r {pressure}")
        for _ in range(30):
            self.stage.pause(.2)
            self.sample(pressure)
        self.section(start, pressure)

    def section(self, start, pressure):
        """Clock and position from the same observations that already guard the board camera."""
        path = self.rows[start:]
        distance = sum(math.dist(a["root"], b["root"]) for a, b in zip(path, path[1:]))
        data = pair_arrivals.portion(self.samples[start:])
        speed = round(distance / data["seconds"], 3) if data["seconds"] > 0 else None
        self.sections.append(dict(pressure=pressure, first_row=start, last_row=len(self.rows) - 1,
                                  distance_m=round(distance, 3), speed_m_s=speed, **data))
        self.stage.note(board_sections=self.sections)

    def stationary(self, where):
        """The same look down and back at both ends. A moving board cannot serve as a parked control."""
        pitch = 0
        self.sample(0)
        base = self.rows[-1]["root"]
        try:
            for label, pitch in (("level", 0), ("down", -25), ("back", 0)):
                name = f"{where}-{label}"
                self.stage.head(pitch=pitch)
                self.stage.pause(1)
                self.stage.look(name, full=True)
                start = len(self.samples)
                for _ in range(7):
                    self.stage.pause(1)
                    self.sample(0)
                drift = max(math.dist(base, row["root"]) for row in self.rows[start:])
                self.views.append(dict(part=name, drift_m=round(drift, 3), **pair_arrivals.portion(self.samples[start:])))
                self.stage.note(board_views=self.views)
                if drift > .25:
                    self.stage.unknown("the board moved more than 25 cm during the parked comparison")
        finally:
            if pitch:
                self.stage.head()

    def card(self, capture):
        first = self.sections[0]["first_row"]
        gpu, why = capture.read(self.samples[first:])
        why += pair_arrivals.portion(self.samples[first:])["interruptions"]
        for window in gpu.values():
            for row in window.get("slowest", []):
                number = row["source_pair"]
                matches = []
                for section in self.sections:
                    a = self.rows[section["first_row"]]["last_pair"]
                    b = self.rows[section["last_row"]]["last_pair"]
                    if number and a is not None and b is not None and a < number <= b:
                        matches.append(section["pressure"])
                row["pressure"] = matches[0] if len(matches) == 1 and not why else None
        self.stage.note(board_gpu=dict(gpu=gpu, interruptions=why))

    def finish(self):
        first, last = self.rows[1], self.rows[-1]
        if last["stereo_unique"] <= first["stereo_unique"] or last["frame"] <= first["frame"]:
            self.stage.unknown("no new stereo pairs and camera observations during the ride")
        distance = max(math.dist(r["root"], first["root"]) for r in self.rows[2:] if r["pressure"])
        self.stage.note(board_travel_m=distance, board_pairs=last["stereo_unique"] - first["stereo_unique"])
        if distance < .25:
            self.stage.unknown("the board did not travel 25 cm under throttle")


class BoardExit:
    """Follow the complete interval from a parked ride to walking with the same player."""

    def __init__(self, stage):
        self.stage, self.rows = stage, []
        self.board = stage.context.get("scene") == "open-ground"

    def read(self):
        held = self.stage.ask("arms").get("held") or {}
        vr = self.stage.ask("vr", "status")
        if self.board:
            keys = ("sample_tick_ms", "state", "first_person", "board_visit", "board_exit_camera_tick",
                    "board_return_camera_tick", "board_return_screen_tick", "board_return_stereo_tick",
                    "board_submission_exit_tick", "board_fast_returns", "stereo_unique", "flat_or_fading",
                    "invalid_projection", "heads_guessed", "pair")
            self.rows.append(dict(action=held.get("action"), riding=held.get("board"),
                                  **{key: vr.get(key) for key in keys}))
        return held, vr

    @staticmethod
    def view(held, vr):
        return held.get("action"), vr["state"], vr["first_person"]

    def settled(self):
        menu = self.stage.ask("menu")
        return menu.get("known") and menu.get("ready") and menu.get("pages") == [] and self.view(*self.read()) == (1, "eyes", True)

    def counters(self, vr):
        values = vr.get("flat_or_fading"), vr.get("stereo_unique")
        if not all(type(value) is int and value >= 0 for value in values):
            self.stage.unknown("the board exit requires both projection counters")
        return values

    def walk(self):
        stage = self.stage
        stage.ask("path", "start")
        try:
            stage.pause(.15)
            start = camera(stage)
            stage.stick(0, .85)
            for _ in range(8):
                stage.pause(.1)
                stage.expect(self.settled(), "walking remains in first person after the board exit")
            end = camera(stage)
            distance = math.dist(start["frame"][20:22], end["frame"][20:22])
            stage.note(walking_metres=distance)
            stage.expect(distance > .25 and end["frame"][0] > start["frame"][0],
                         "walking moves the body after leaving the board")
        finally:
            try:
                stage.stick(0, 0)
            finally:
                stage.ask("path", "stop")


class FloorPickup:
    """Observe one physical pickup. Keep the simulated wrist, native piece and tracked view separate."""

    def __init__(self, stage):
        self.stage = stage
        self.lift = []
        self.tick = 0

    def read(self, *commands):
        for command in commands:
            self.stage.sim(command)
            self.stage.pause(2)
        arms = self.stage.ask("arms")
        if not (arms.get("cargo") or {}).get("ready") or not arms.get("held"):
            self.stage.broken("no active cargo hands on foot")
        self.stage.expect(context(arms) == (1, False), "stay on foot throughout the pickup")
        self.hand = arms["cargo"]["right"]
        self.held = arms["held"]["cargo_right"]
        return self.hand

    def prepare(self):
        before = self.read("input clear")
        if before["nearest"] is None or before["nearest"] > 2:
            self.stage.ask("arms", "drop")
            before = self.read("grip r 1", "input clear")
        self.reach()
        self.take(before)
        self.floor_id = self.piece
        return self.place(before)

    def place(self, before):
        self.stage.hands(right=(.3, .5, -.45, 0, 0, 0))
        self.stage.pause(1)
        self.read()
        self.check_piece("held_id")
        return self.release(before)

    def take(self, before):
        self.stage.sim("grip r 1")
        self.stage.until("take one piece", lambda: self.read()["taken"] > before["taken"] and self.held, 5)
        self.stage.expect(self.hand["taken"] == before["taken"] + 1, "a closed hand takes exactly one piece")
        self.check_piece("taken_id")
        # The native holding update can publish the ID one frame after the take.
        # Only wait for a missing ID. A different piece at any point is a failure.
        for _ in range(10):
            if self.hand.get("held_id") is not None:
                break
            self.stage.pause(.05)
            self.read()
            self.stage.expect(self.held and self.hand["taken"] == before["taken"] + 1, "one uninterrupted take")
            self.check_piece("taken_id")
        self.check_piece("taken_id", "held_id")
        self.stage.pause(1)  # allow the attachment to finish after the native take
        self.baseline = before

    def release(self, before):
        after = self.read("input clear")
        self.stage.expect(not self.held and after["put_down"] == before["put_down"] + 1, "release one piece once")
        self.stage.expect(after["thrown"] == before["thrown"], "both still releases put down without throwing")
        self.check_piece("put_down_id")
        return after

    def reach(self):
        piece = self.hand.get("nearest_at")
        if not piece or self.held or self.hand["nearest"] is None or self.hand["nearest"] > 2:
            self.stage.broken("no free piece within a step of the empty hand")
        # Map model space (right, forward, up) to the controller (right, up, back).
        at = [piece["x"], piece["z"], -piece["y"]]
        for _ in range(2):
            self.stage.hands(right=(*at, 0, 0, 0))
            self.stage.pause(1)
            palm = self.read()["palm"]
            if not palm:
                self.stage.unknown("the palm was not tracked while reaching for the piece")
            self.start = at
            at = [at[0] + piece["x"] - palm["x"], at[1] + piece["z"] - palm["z"], at[2] - piece["y"] + palm["y"]]
        self.piece = self.hand.get("nearest_id")
        if not identity(self.piece):
            self.stage.unknown("no nearby piece identity at the grip")
        self.stage.expect(self.hand["nearest"] is not None and self.hand["nearest"] <= .30, "the palm reaches the piece")

    def check_piece(self, *fields):
        ids = [self.hand.get(field) for field in fields]
        if not all(map(identity, ids)):
            self.stage.unknown(f"missing piece identity for {fields}")
        self.stage.expect(all(value == self.piece for value in ids), f"the same piece {self.piece} throughout {fields}: {ids}")

    def sample(self, pace, step, standing, fraction):
        stage = self.stage
        arms, current, view = observe(stage, (1, False), self.tick, True)
        self.tick = arms["last"]["tick"]
        self.hand = hand = arms["cargo"]["right"]
        if self.lift and (view["head"] <= self.lift[-1]["head"] or view["frame"][0] <= self.lift[-1]["frame"]):
            stage.unknown("repeated camera pose during the lift")
        stage.expect(arms["held"].get("cargo_right") and not arms["held"].get("cargo_left"),
                     "the right hand stays closed on the floor piece")
        self.check_piece("held_id", "taken_id")
        stage.expect(all(hand[k] == self.baseline[k] + (k == "taken") for k in ("taken", "put_down", "stowed", "thrown")),
                     "exactly one take, with no intermediate release or stow")
        palm = point(stage, hand.get("palm"), "palm")
        model = wrist(stage, arms, current, "right")
        location = point(stage, hand.get("held_at"), "held position")
        if hand.get("held_tick") != self.tick:
            stage.unknown("no held position from the same write")
        gap = math.dist(model, palm)
        offset = minus(location, model)  # the native origin can be below the handle
        target = [self.grip[0], -self.grip[2], self.grip[1]]
        if step == 0 and (not self.lift or pace != self.lift[-1]["pace"]):
            self.offset = offset
            self.start_model = model
            self.start_target = target
            stage.expect(location[2] < .75, "the physical lift starts near the floor")
        error = math.dist(offset, self.offset)
        height = view["height"]
        self.lift.append(dict(pace=pace, step=step, tick=self.tick, camera_tick=view["tick"], head=view["head"],
                              frame=view["frame"][0], piece=self.piece, readback=arms["readback_current"],
                              height=round(height, 4), gap=round(gap, 4), piece_gap=round(error, 4),
                              root=view["frame"][20:23], eye=view["eye"], wrist=model, palm=palm, origin=location,
                              target=target, input_camera=view["frame"][2:5], input_forward=view["frame"][5:8],
                              neutral_camera=view["frame"][11:14], native_hand_state=arms.get("held")))
        stage.expect(gap <= .15, f"the wrist stays within 15 cm of the palm during the lift ({gap:.3f} m)")
        stage.expect(error <= .15, f"the piece follows the written wrist with a stable offset ({error:.3f} m)")
        if len(self.lift) > 1 and self.lift[-2]["pace"] == pace:
            last = self.lift[-2]
            motion = minus(target, last["target"])
            stage.expect(math.dist(minus(model, last["wrist"]), motion) <= .15 and
                         math.dist(minus(location, last["origin"]), motion) <= .15 and
                         math.dist(minus(model, self.start_model), minus(target, self.start_target)) <= .15,
                         "wrist and piece follow the commanded displacement without a joint jump")
        expected = standing["height"] - 1.1 * (1 - fraction)
        if step == 0:
            stage.expect(abs(expected - height) <= .1, "the eyes descend only once for a 1.1 m bend")
        else:
            stage.expect(abs(expected - height) <= .12, "the height follows the headset throughout the rise")
            stage.expect(height >= self.lift[-2]["height"] - .03, "the height does not jump back down on the rise")
        if fraction == 1:
            stage.expect(abs(height - standing["height"]) <= .01, "return to standing height within 1 cm")
            stage.expect(math.dist(view["eye"][:2], standing["eye"][:2]) <= .02, "the eyes do not recede over 2 cm")

    def lift_at(self, neutral, standing, pace, steps, delay, before):
        stage = self.stage
        stage.head(y=neutral - 1.1, z=-.55, pitch=-75)
        stage.pause(2)
        self.read()
        self.reach()
        stage.expect(self.piece == self.floor_id, "reach the same piece on the floor")
        self.take(before)
        self.grip = self.start
        self.sample(pace, 0, standing, 0)
        stage.pause(.4)
        self.sample(pace, 0, standing, 0)
        for step in range(1, steps + 1):
            t = step / steps
            stage.head(y=neutral - 1.1 * (1 - t), z=-.55 * (1 - t), pitch=-75 * (1 - t))
            self.grip = [a + (b - a) * t for a, b in zip(self.start, (.30, neutral - .45, -.40))]
            stage.hands(right=(*self.grip, 0, 0, 0))
            stage.pause(delay if step < steps else 1.5)
            self.sample(pace, step, standing, t)
        return self.place(before) if pace == "slow" else self.release(before)
