"""What the eyes do while the game folds the body: in a jump, on landing, on the way onto an edge."""


def during(stage, acts, name, seconds, photo):
    """What happens in so many seconds, with `path` running, a picture on the way and one as the trunk comes back. In metres over the body's
    root: the lowest and the last place of the game's camera and of the view. And when the trunk and the shoulder sensor were hidden, with the
    sensor's height, and one bit for each piece that he wears and for each of them that is hidden."""
    frames, hidden, began, taken, before = [], [], stage.clock(), False, stage.ask("path")["count"]
    shots = []
    while (at := stage.clock() - began) < seconds:
        stage.pause(.05)
        frames += [row for row in stage.ask("path", str(frames[-1][0] if frames else before))["frames"] if len(row) > 28]
        gloves, sensor = stage.ask("vr", "status")["vehicle_fade"]["gloves"], stage.ask("odradek")
        worn = gloves.get("worn") or {}
        hidden.append((round(at, 2), bool(gloves.get("body_hidden")), bool(sensor.get("hidden")), round((sensor.get("arm") or {}).get("from_body", [0, 0, 0])[2]),
                       worn.get("on_him", 0), worn.get("hidden", 0)))
        if len(hidden) > 1 and hidden[-2][1] and not hidden[-1][1] and f"{name}_back" not in shots:
            stage.picture(f"{name}_back")
            shots.append(f"{name}_back")
        if at > photo and not taken:
            stage.picture(name)
            taken = True
    native, view = [row[4] - row[22] for row in frames], [row[13] - row[22] for row in frames]
    steps = [b[13] - a[13] for a, b in zip(frames, frames[1:])]
    acts[name] = dict(native=[round(min(native), 2), round(native[-1], 2)], view=[round(min(view), 2), round(view[-1], 2)], falls=round(min(steps), 3), hidden=hidden,
                      trace=[(row[1] - frames[0][1], round(n, 2), round(v, 2), round(row[22] - frames[0][22], 2)) for row, n, v in list(zip(frames, native, view))[::6]])
    return acts[name]


def only_hands(stage, name, act, standing):
    """In the act the eyes stay up, and the trunk, the sensor and every piece that he wears go. At its end all is as he stood."""
    stage.expect(act["view"][0] > standing["view"][1] - .25, f"the {name} leaves the eyes up: {act['view']}, with the game's camera at {act['native']}")
    stage.expect(any(trunk and sensor for _, trunk, sensor, *_ in act["hidden"]), f"the {name} hides trunk and sensor")
    stage.expect(any(trunk and worn and worn == gone for _, trunk, _, _, worn, gone in act["hidden"]), f"the {name} hides the pod and all that he wears")
    last, before = ((trunk, sensor, worn, gone) for _, trunk, sensor, _, worn, gone in (act["hidden"][-1], standing["hidden"][-1]))
    stage.expect(last == before, f"the {name} gives everything back: {last}, and standing {before}")
