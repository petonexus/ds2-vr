"""A crate thrown with a person's arm, and what the game did with it."""
import math

from cargo_flight import right, triple

# From beside the ear to in front of the shoulder, 4 m/s at the fastest and opened just after that. His own throws reach 8, which this
# simulator cannot show: it takes a pose each 22 ms, and a hand that goes over 11 cm in a frame of 7 is lost tracking to the mod
# (core/throw_motion.cpp). Those speeds are tested with his recorded hands (tests/unit/core/throw_motion_tests.cpp).
THROWS = {"ahead": ((.30, 1.62, .12, 0, 60, 0), (.16, 1.36, -.72, 0, 10, 0)),
          "across": ((.42, 1.30, .02, 0, 40, 0), (-.30, 1.34, -.50, 40, 20, 0))}
SECONDS, OPENS = .40, .19
SKIPPED_CM, TRIES = 10, 3  # a crate that only fell after a longer step than this is followed by another


# What the hand did with its piece, by the mod's own counters: which way it left when it was not thrown.
KEPT = ("held_id", "from_back", "put_down", "hastened", "thrown", "stowed", "stow_requests", "stow_blocked", "release_ms", "release_speed")


def thrown(hand):
    """How fast a piece flies from a hand of this speed, in m/s: core::CargoFlight."""
    return min(hand * (1 + .8 * min(max((hand - 2) / 3, 0), 1)), 16)


def facts(stage, person, steps, what):
    now, held = right(stage)
    steps.append(dict(what=what, at_ms=round(1000 * person.t), in_hand=held, **{key: now.get(key) for key in KEPT}))
    return now, held


def throw(stage, person, name, rows, during=None):
    for _ in range(TRIES):
        stage.ask("arms", "drop")  # refused while the hand's last piece has not let go of the game's state
        person.act(1.5, r=THROWS[name][0], fist_r=(1, 0))
        once(stage, person, name, rows, during)
        stage.look(f"thrown-{len(rows)}")
        person.act(.6, fist_r=(0, 0))
        if rows[-1]["thrown"] or rows[-1]["step_cm"] <= SKIPPED_CM:
            return
        rows[-1]["skipped"] = True


def once(stage, person, name, rows, during=None):
    start, end = THROWS[name]
    steps = []
    stage.note(**{f"steps {len(rows) + 1}": steps})
    facts(stage, person, steps, "raised")
    person.act(.8, r=start, fist_r=(1, 0))
    before, held = facts(stage, person, steps, "ready")
    piece = before.get("held_id")
    if not held or not piece:
        stage.broken("need a piece from the back in the right hand")
    capture = stage.ask("arms", "cargo", "track", piece).get("capture")
    person.act(SECONDS, r=end, fist_r=(0, 0), late=OPENS, close=.04)
    gap, step = person.gap, person.step
    facts(stage, person, steps, "opened")
    if during:
        during(f"flies-{len(rows) + 1}")
    person.act(.8)
    after, held = facts(stage, person, steps, "after")
    trace = stage.ask("arms", "cargo", "trace", piece, "0")
    stage.ask("arms", "cargo", "trace", piece, "stop", str(capture))
    samples = trace.get("samples", [])
    steps.append(dict(what="trace", ok=trace.get("ok"), why=trace.get("why"), phases=[row.get("phase") for row in samples][::4]))
    world = [row for row in samples if row.get("phase") == "world"]
    flight = [math.dist(a["position"], b["position"]) * 1000 / (b["tick"] - a["tick"])
              for a, b in zip(world, world[1:]) if b["tick"] > a["tick"]][:4]
    given = trace.get("velocity")
    rows.append(dict(what=name, fastest=round(1.875 * math.dist(start[:3], end[:3]) / SECONDS, 1), gap_ms=round(1000 * gap),
                     step_cm=round(100 * step, 1), thrown=after["thrown"] - before["thrown"], left=not held,
                     release_ms=after.get("release_ms"), release_speed=after.get("release_speed"), given=given, flight=[round(v, 1) for v in flight],
                     same_piece=after.get("thrown_id") == piece))


def judge(stage, rows):
    for name in dict.fromkeys(row["what"] for row in rows):
        if all(row.get("skipped") for row in rows if row["what"] == name):
            stage.unknown(f"{name}: {TRIES} times the simulator moved the hand by over {SKIPPED_CM} cm at once")
    for row in rows:
        if row.get("skipped"):
            continue
        stage.expect(row["thrown"] == 1 and row["left"] and row["same_piece"], f"one piece, thrown and gone: {row}")
        # The simulator's steps of 23 ms, measured over 20 or more, look up to a quarter faster than the arm.
        low, high = (thrown(part * row["fastest"]) for part in (.8, 1.3))
        stage.expect(triple(row["given"]) and low < math.hypot(*row["given"]) < high, f"with the arm's speed and its factor: {row}")
        stage.expect(type(row["release_ms"]) is int and row["release_ms"] <= 60, f"as the hand opens: {row}")
