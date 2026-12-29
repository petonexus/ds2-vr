"""Descend and climb with tracked hands after the game offers the newly placed ladder."""
import math

EYES = 1.6  # the neutral eyes, which `arms ladder` counts from. The simulated head stands 10 cm higher unless it is put here


class View:
    """Where the view and the body point, frame by frame, while something else happens."""

    def __init__(self, stage):
        self.stage, self.rows, self.cursor = stage, [], 0
        stage.ask("path", "start")

    def read(self):
        while True:  # the game keeps ten seconds, and answers 64 frames at a time
            batch = self.stage.ask("path", "marks", str(self.cursor))
            frames = batch.get("frames") or ()
            for f, mark in zip(frames, batch.get("marks") or ()):
                body = math.degrees(math.atan2(-f[23], f[24])) if len(f) > 24 else None
                self.rows.append((f[1], math.degrees(math.atan2(-f[14], f[15])), body, *f[11:14], *f[20:23], bool(mark[1])))
                self.cursor = f[0]
            if len(frames) < 64:
                return

    def watch(self, seconds):
        end = self.stage.clock() + seconds
        while self.stage.clock() < end:
            self.stage.pause(.05)
            self.read()

    def turn(self):
        """Degrees that the view turned before his eyes with the fastest tenth of a second of that, and what turned while the game
        had its own camera. A headset shows the flat screen then."""
        rows, seen, hidden, away, fastest, far = self.rows, 0., 0., 0., 0., 0
        turned = [0.]
        for a, b in zip(rows, rows[1:]):
            step = math.remainder(b[1] - a[1], 360)
            if a[-1] and b[-1]:
                seen += step
            else:
                hidden += step
                away += b[0] - a[0]
            turned.append(seen)
        for near in range(len(rows)):
            while rows[near][0] - rows[far][0] > 100:
                far += 1
            if rows[near][0] - rows[far][0] > 50:
                fastest = max(fastest, abs(turned[near] - turned[far]) * 1000 / (rows[near][0] - rows[far][0]))
        return {"seen_deg": round(seen, 1), "fastest_seen_dps": round(fastest, 1), "hidden_deg": round(hidden, 1),
                "hidden_s": round(away / 1000, 2), "frames": len(rows)}

    def slides(self):
        """Metres that the view moved beside the body, each time that the game gave it back, within a second and a half of that."""
        rows, found = self.rows, []
        beside = [[view - body for view, body in zip(row[3:6], row[6:9])] for row in rows]
        for i in range(1, len(rows)):
            if rows[i][-1] and not rows[i - 1][-1]:
                until = next((j for j in range(i, len(rows)) if not rows[j][-1] or rows[j][0] - rows[i][0] > 1500), len(rows))
                found.append(round(max(math.dist(beside[i], at) for at in beside[i:until]), 3))
        return found

    def jump(self):
        """The farthest that the view moved beside the body from one frame to the next that he saw, in metres."""
        rows = self.rows
        beside = [[view - body for view, body in zip(row[3:6], row[6:9])] for row in rows]
        return round(max((math.dist(beside[i - 1], beside[i]) for i in range(1, len(rows)) if rows[i][-1] and rows[i - 1][-1]), default=0), 3)


def spot(stage):
    row = stage.ask("arms", "ladder")
    at = row.get("ladder_spot")
    if not at:
        return None
    return {"foot": at[0:3], "across": at[3:6], "up": at[6:9], "width": at[9], "first": at[10], "top": at[11], "body": at[12], "row": row}


def on(place, along, aside):
    return [place["foot"][i] + place["up"][i] * along + place["across"][i] * aside for i in range(3)]


def rung_near(place, height):
    """The rung that is nearest to this height in the room."""
    count = round((height - EYES - place["foot"][1]) / max(.3, place["up"][1]) / .25)
    return min((place["first"] + .25 * n for n in range(max(0, count - 2), count + 3)),
               key=lambda along: abs(on(place, along, 0)[1] + EYES - height))


def grip(side, at, rail=False, down=0.):
    """A fist with its thumb inward along a rung, or up along a rail. The wrist is on the player's side: xr-sim rolls to the right."""
    out = 1 if side == "r" else -1
    turn = (0, 90, 0) if rail else (90 * out, 0, -90 * out)
    return f"hand {side} grip pose {at[0]:.3f} {at[1] + EYES - down:.3f} {at[2]:.3f} {turn[0]} {turn[1]} {turn[2]}"


def take(stage, side, height, rail=False, off=(0., 0.)):
    place = stage.until("the mod to say where the ladder is", lambda: spot(stage), 5)
    out = 1 if side == "r" else -1
    right = 1 if place["across"][0] >= 0 else -1
    aside = out * right * (place["width"] / 2 if rail else .05)
    at = on(place, rung_near(place, height), aside)
    at = [at[0] + off[0], at[1], at[2] + off[1]]
    stage.sim(f"grip {side} 0", grip(side, at, rail))
    stage.pause(.2)
    stage.sim(f"grip {side} 1")
    stage.pause(.25)
    return at


def move(stage, side, at, down, seconds, rail=False):
    for i in range(1, 11):
        stage.sim_sample(grip(side, at, rail, down * i / 10))
        stage.pause(seconds / 10)


def flat_pictures(stage):
    return stage.ask("vr", "status").get("flat_or_fading") or 0


def kept_eyes(stage, measured):
    """Once he hangs on it: the way on had no picture on the flat screen, although the game has a scene of its own for it."""
    way = measured["way_on"]
    way.update(flat=flat_pictures(stage) - way["before"], last_clip=(stage.ask("vr", "status").get("board_return") or {}).get("last_clip"))
    stage.expect(way["flat"] == 0, f"both eyes stay on the way onto the ladder: {way}")


def catch_ladder(stage, trial, measured, watch=lambda seconds: None):
    """Turns to the new ladder until the game offers it, gets on, and returns what says that he is on it."""
    stage.hands()
    stage.sim("grip l 0", "grip r 0")
    stage.pause(2.0)
    measured["offers"] = []
    for yaw in (0, 90, 180, -90):
        stage.head(yaw=yaw, pitch=-23)
        stage.pause(.55)
        row = stage.ask("arms", "inputs")
        measured["offers"].append({"yaw": yaw, "row": row})
        if (row.get("ok") and row.get("action") == 1 and
                any(v.get("function") == 192 and v.get("key") == 74 and v.get("disabled") is False
                    for v in row.get("offers", []))):
            break
    else:
        stage.picture("ladder-no-offer")
        stage.unknown("no native ladder action at the confirmed new structure")
    measured["way_on"] = dict(before=flat_pictures(stage))
    stage.press("x", 180)

    def attached():
        sample = trial.proof("climb")
        return sample if sample.get("action") == 24 and sample.get("ladder") and sample.get("body_position") else None

    watch(.5)
    current = stage.until("the player to catch the offered ladder", attached, 4)
    measured["attached"] = current
    stage.expect(current.get("same_structure"), "the held ladder must be the one just built")
    return attached


def ladder_step(stage, trial):
    measured = {"pull": []}
    stage.note(ladder_use=measured)
    attached = catch_ladder(stage, trial, measured)
    stage.head()
    stage.pause(1.25)
    kept_eyes(stage, measured)
    frame = trial.proof().get("queue_payload") or {}
    axis = frame.get("axis")
    if not axis or abs(axis[2]) < math.cos(math.radians(50)):
        stage.unknown("missing a steep ladder axis on this exact submission")
    sign = 1 if axis[2] > 0 else -1

    def step(log, side, direction, x, height):
        log["hand"] = side
        start = log["before"] = attached()
        if not start or not start.get("same_structure"):
            stage.unknown("the player did not settle on the same ladder")
        stage.sim(f"hand {side} grip pose {x} {height} -0.36 0 0 0")
        stage.pause(.25)
        stage.sim(f"grip {side} 1")
        try:
            # Finish the stroke and keep the grip closed through the full native step request.
            for i in range(12):
                y = height - direction * min(i, 8) * .04
                stage.sim(f"hand {side} grip pose {x} {y:.3f} -0.36 0 0 0")
                stage.pause(.046)
                pad = stage.ask("pad", "status")
                point = attached()
                log["pull"].append({"pad": pad, "climb": point})
                if not point or not point.get("same_structure"):
                    stage.unknown("the active ladder changed during the pull")
        finally:
            stage.sim(f"grip {side} 0")
        stage.pause(1.5)
        end = log["after"] = attached()
        name = "up" if direction == 1 else "down"
        stage.expect(any(pad.get("fresh") and pad.get("xr") and pad.get("ly", 0) * direction > 30000
                         for pad in (t["pad"] for t in log["pull"])), f"one tracked pull requested a step {name}")
        if not end or not end.get("same_structure"):
            log["exit"] = trial.proof("climb")
            stage.unknown("the ladder ended before a step could be measured")
        delta = [b - a for a, b in zip(start["body_position"], end["body_position"])]
        along = sum(d*v*sign for d, v in zip(delta, axis))
        log.update(travel_m=math.hypot(*delta), rise_m=delta[2], advance_m=along)
        stage.expect(along * direction >= .12 and delta[2] * direction > 0,
                     f"the tracked pull advanced {name} the same ladder")
        stage.pause(.6)
        still = log["stopped"] = attached()
        pad = log["neutral"] = stage.ask("pad", "status")
        stage.expect(still and still.get("same_structure") and pad.get("fresh") and pad.get("xr")
                     and pad.get("ly") == 0 and math.dist(still["body_position"], end["body_position"]) < .08,
                     "release stopped the step")

    # This approach catches the top of the ladder. Make room below it before the upward pull.
    measured["descent"] = {"pull": []}
    step(measured["descent"], "l", -1, -.19, 1.37)
    measured["further"] = []
    for side, x in (("r", .19), ("l", -.19)):
        measured["further"].append({"pull": []})
        step(measured["further"][-1], side, -1, x, 1.37)
    step(measured, "r", 1, .19, 1.79)
    stage.picture("ladder-step")
    stage.expect(trial.exit_climb().get("action") == 1, "return to exploration after the rung")


UNDER = 2.75  # metres: from here to the end every pull is one at the last bar (core/ladder_top.h)


def jump_at_the_top(stage, trial):
    """The same way up to the last bar, where both hands pulled down jump (his 23:02 to 23:26 in S010). No rock stands before
    this ladder, so `ladder.top 2` has the way straight ahead refused as it is before rock."""
    try:
        over_the_top(stage, trial, pulls=True)
    finally:
        stage.ask("set", "ladder.top", "1")


def jump_off(stage, where, found, view):
    high, flat, began = where()["body_position"], flat_pictures(stage), stage.clock()
    stage.sim("haptics clear")
    at = {side: take(stage, side, EYES - .25) for side in "lr"}
    stage.expect(where().get("action") != 1, "two closed hands that only hold the last bar stay there")
    for i in range(1, 11):
        stage.sim_sample(*(grip(side, at[side], down=.3 * i / 10) for side in "lr"))
        stage.pause(.04)
    while where().get("action") != 1 and stage.clock() - began < 6:
        view.watch(.1)
    left = where().get("action") == 1
    found["felt"], found["end"] = stage.state()["hapticR"]["peak"], stage.ask("arms", "ladder").get("end")
    view.watch(3)  # up there, or back on the ladder
    stage.sim("grip l 0", "grip r 0")
    found.update(rose_m=round(view.rows[-1][8] - high[2], 2), action=where().get("action"), flat=flat_pictures(stage) - flat)
    stage.picture("after-the-jump", full=True)
    stage.expect(left, f"both hands pulled down jump off the last bar: {found['end']}")
    stage.expect(found["rose_m"] > -.3, f"and he does not come down: {found['rose_m']} m")
    stage.expect(found["flat"] == 0, f"both eyes stay in the jump: {found['flat']} flat pictures")


def over_the_top(stage, trial, pulls=False):
    """Hand over hand down until the end is out of reach, where the stick does nothing, and up again to where it goes on by itself."""
    found = {"hands": []}
    stage.note(ladder_top=found)
    view = View(stage)
    catch_ladder(stage, trial, found, watch=view.watch)
    view.watch(2)
    kept_eyes(stage, found)
    stage.head(y=EYES)
    stage.pause(.6)
    last = None

    def under():
        at = stage.until("the mod to say where the ladder is", lambda: spot(stage), 5)
        return round(at["top"] - at["body"], 2)

    def hands(way, enough, most):
        nonlocal last
        for side in ("lr" * most)[:most]:
            if enough(under()):
                return True
            at = take(stage, side, EYES + (-.25 if way > 0 else -.55))
            move(stage, side, at, way * .28, .5)
            last and stage.sim(f"grip {last} 0")
            last = side
            stage.pause(1)
            found["hands"].append(under())
        return enough(under())

    def let_go():
        stage.sim("grip l 0", "grip r 0")
        stage.pause(.5)

    # Not to the foot of it, and with room for a step that a pull takes too many. About every third pull moves nothing: in
    # S118 twelve of them ended at 4.13 m, on the ladder that others had climbed down to 4.41.
    if not hands(-1, lambda left: left > 4.2, 18):
        stage.unknown(f"the ladder is too short to hang far enough under its end: {found['hands']}")
    let_go()
    low = under()
    stage.stick(0, .9)
    stage.pause(1.5)
    stage.stick(0, 0)
    stage.pause(.8)
    found["stick_low"] = [low, under()]
    stage.expect(abs(low - under()) < .05, f"farther down only the hands climb: {found['stick_low']}")
    if not hands(1, lambda left: left < 3.3, 8):
        stage.expect(False, f"the hands climb up to the last steps: {found['hands']}")
    where = lambda: trial.proof("climb")  # noqa: E731
    if pulls:
        stage.ask("set", "ladder.top", "2")
        if not hands(1, lambda left: left < UNDER, 6):
            stage.expect(False, f"the hands climb up to the last bar: {found['hands']}")
        let_go()
        view.read()
        return jump_off(stage, where, found, view)
    let_go()
    high, flat, began = where()["body_position"], flat_pictures(stage), stage.clock()
    found["stick_from"] = under()
    view.read()
    seen = len(view.rows)
    stage.stick(0, .9)
    while where().get("action") != 1 and stage.clock() - began < 8:
        view.watch(.2)
    stage.stick(0, 0)
    found["over_s"], found["end"] = round(stage.clock() - began, 1), stage.ask("arms", "ladder").get("end")
    stage.expect(where().get("action") == 1, f"the stick takes him over the top: {under() if spot(stage) else 0} m are left after {found['over_s']} s")
    view.watch(1.5)
    rows = view.rows[seen:]
    found["view_turned_deg"] = round(math.remainder(rows[-1][1] - rows[0][1], 360), 1)
    found["body_off_view_deg"] = [round(math.remainder(row[2] - row[1], 360)) for row in rows[::max(1, len(rows) // 12)] if row[2] is not None]
    found["rose_m"] = round(view.rows[-1][8] - high[2], 2)
    found["flat"] = flat_pictures(stage) - flat
    for name, pitch in (("over-the-top", 0), ("over-the-top-down", -50)):
        stage.head(pitch=pitch), stage.pause(.4)
        stage.picture(name, full=True)
    stage.expect(found["rose_m"] > 1, f"he stands above the ladder: {found['rose_m']} m higher")
    stage.expect(abs(found["view_turned_deg"]) < 15, f"the view goes over the top as it was: {found['view_turned_deg']} degrees")
    stage.expect(found["flat"] == 0, f"both eyes stay on the way over the top: {found['flat']} flat pictures")
