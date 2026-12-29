import math


def turn(a, b):
    return (b - a + 180) % 360 - 180


def heard(stage):
    """From where the game listens, and where its sound engine was told that the listener is: place, degrees around, degrees up."""
    now = stage.ask("listener")
    if not now.get("game") or not now.get("engine"):
        stage.unknown(f"nobody moved the listener ({now})")
    out = []
    for place in (now["game"], now["engine"]):
        x, y, z = place["forward"]
        out.append((place["position"], math.degrees(math.atan2(y, x)), math.degrees(math.asin(max(-1, min(1, z))))))
    return out


def trial(stage):
    """The sound engine listens from the eyes: a turned head turns the listener, and with VR off the game has it back."""
    stage.ask("listener")  # from now on the engine is watched
    stage.pause(0.5)
    game, rest = heard(stage)
    for yaw, pitch in ((60, 0), (-60, 0), (0, 25)):
        stage.head(yaw=yaw, pitch=pitch)
        stage.until("the game to draw the turned head", stage.shown, 5)
        own, engine = heard(stage)
        around, up = turn(rest[1], engine[1]), engine[2] - rest[2]
        stage.expect(abs(turn(around, yaw)) < 2 and abs(up - pitch) < 2,
                     f"a head turned {yaw} around and {pitch} up turned the listener {around:.1f} around and {up:.1f} up")
        stage.note(**{f"own_{yaw}_{pitch}": [round(turn(game[1], own[1]), 1), round(own[2] - game[2], 1)]})  # the game's own, for comparison
        view = (stage.ask("view").get("last") or {}).get("record") or {}
        if view:
            stage.expect(math.dist(view["position"], engine[0]) < 0.1, "it listens from where the eyes are")
    stage.head(yaw=60)
    stage.pause(0.5)
    stage.ask("vr", "off", patience=30)
    stage.until("VR to be off", lambda: stage.ask("vr", "status")["state"] == "off", 5)
    stage.pause(0.5)
    own, engine = heard(stage)
    off = abs(turn(own[1], engine[1])) + math.dist(own[0], engine[0])
    stage.expect(off < 0.1, f"with VR off the engine listens from the game's own camera ({off:.3f})")
    stage.eyes()
