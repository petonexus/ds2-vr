import math

NECK = (0, 1.6, 0.08)  # the head turns about this point (x right, y up, z back): 10 cm under the eyes and 8 cm behind them
LOOKS = {"ahead": (0, 0), "left": (80, -30), "right": (-80, -30), "down": (0, -70)}  # degrees to the left, degrees up
cm = lambda v: [round(100 * x) for x in v]

def drawn(stage):
    """The eyes, the game's own view and both shoulders as drawn, along the body's right, ahead and up; each shoulder also from the eyes."""
    frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
    (x, y, z), (a, b, c), (d, e, f) = frame[20:23], frame[23:26], frame[26:29]
    axes = ([b * f - c * e, c * d - a * f, a * e - b * d], [a, b, c], [d, e, f])
    model = lambda v, origin=(x, y, z): [sum((p - o) * a for p, o, a in zip(v, origin, axis)) for axis in axes]
    record = stage.ask("view")["last"]["record"]
    right, up, ahead = (model(record["basis"][way], (0, 0, 0)) for way in ("right", "up", "forward"))
    eye = model(record["position"])
    joints = stage.until("the arms to be written", lambda: (stage.ask("arms").get("written") or {}).get("joints"), 5)
    for side in ("left", "right"):
        error = joints[f"{side}_wrist"]["difference"]
        stage.expect(error < 0.002, f"the {side} wrist is {1000 * error:.0f} mm from its local pose")
    shoulders = {side: joints[f"{side}_shoulder"]["model"] for side in ("left", "right")}
    return {"eye": eye, "view": model(frame[11:14]), **shoulders}, {side: [sum((p - q) * w for p, q, w in zip(at, eye, way)) for way in (right, up, ahead)] for side, at in shoulders.items()}

def trial(stage):
    """Looking aside and a little down, the near shoulder is in the lens; looking ahead, both are at the sides of the eyes, a little behind. Scene interior."""
    stage.ask("path", "start")
    stage.head()
    stage.pause(0.4)
    places, _ = drawn(stage)
    lift = places["eye"][2] - places["view"][2]  # the session took its neutral head lower than the stage's: the game's view is the neutral eyes
    seen = {}
    for name, (yaw, pitch) in LOOKS.items():
        a, b = math.radians(yaw), math.radians(pitch)
        back = 0.1 * math.sin(b) - 0.08 * math.cos(b)  # the eyes go along as the head turns about its neck
        stage.head(yaw, pitch, x=NECK[0] + back * math.sin(a), y=NECK[1] - lift + 0.1 * math.cos(b) + 0.08 * math.sin(b), z=NECK[2] + back * math.cos(a))
        stage.pause(0.4)
        look = stage.look(name)
        places, seen[name] = drawn(stage)
        stage.note(**{name: {"cm": {key: cm(at) for key, at in places.items()}, "from_eyes_cm": {side: cm(at) for side, at in seen[name].items()}}})
    stage.ask("path", "stop")
    for side, outer in ("left", look.lens[0]), ("right", look.lens[3]):
        right, up, ahead = seen[side][side]
        stage.expect(ahead > 0 and abs(right) < outer * ahead and -up < look.rise[1] * ahead,
                     f"looking {side} and down, the {side} shoulder is {cm(seen[side][side])} cm (right, up, ahead) from the eyes")
    stage.expect(all(abs(at[0]) > 0.12 and -0.14 <= at[2] <= 0.03 for at in seen["ahead"].values()), "looking ahead, both shoulders are at the sides of the eyes and at most 14 cm behind them")
