"""Where the Odradek's sensor stands during a scan: from the drawn eyes, and beside the trunk that the mod draws."""
import math

EAR = (0.14, -0.04, 0.07, 0, 70, 0)  # the right grip beside the right ear, from the middle of the head: the mod taps the scanner


def place(stage):
    """The sensor now. `off`, `left` and `up` are degrees from the middle of the view, `trunk` metres to the trunk's right, ahead
    and up from the player's feet, or None while the mod draws no trunk."""
    now, seen = stage.ask("odradek"), stage.ask("view")["last"]["record"]
    now.get("ok") and now.get("sensor") or stage.unknown(f"no sensor to read: {now.get('why')}")
    away = [a - b for a, b in zip(now["sensor"]["world"], seen["position"])]
    right, up, ahead = (sum(a * b for a, b in zip(away, seen["basis"][way])) for way in ("right", "up", "forward"))
    off, left, high = (round(math.degrees(math.atan2(*pair))) for pair in (
        (math.hypot(right, up), ahead), (-right, ahead), (up, math.hypot(right, ahead))))
    return {"off": off, "left": left, "up": high, "metres": round(math.hypot(right, up, ahead), 2), "trunk": now["sensor"].get("from_trunk"),
            **{key: now.get(key) for key in ("at_camera", "body_drawn", "to_parent", "turned", "animation", "trunk_left", "view")}}


def edge(row, leaves=0.3):
    """Degrees from the middle of the view to the nearest of the sensor's leaves, which reach 30 cm around it."""
    return round(row["off"] - math.degrees(math.asin(min(1, leaves / max(row["metres"], 0.01)))))


def scan(stage, height, riding):
    """A scan, which opens the arm: the right hand at the right ear on foot, and a tap of the left grip on the board."""
    before = stage.ask("scanner").get("scans")
    for n in range(10):
        if riding:
            stage.sim(f"grip l {(n + 1) % 2}")
        else:
            stage.hands(**({} if n % 2 else {"right": (EAR[0], height + EAR[1], *EAR[2:])}))
        stage.pause(0.25 if riding and not n % 2 else 0.5)  # held longer, the grip is no tap
        if n % 2 and stage.ask("scanner").get("scans") != before:
            return
    stage.unknown("no scan starts in this scene")


def swing(rows, ahead):
    """The most metres that the sensor stands from every place beside the trunk it had with the head ahead. An arm that turns
    with the head moves by its own length, and one that goes with the trunk repeats the same way."""
    kept = [row["trunk"] for row in ahead if row["trunk"]]
    far = [min(math.dist(row["trunk"], other) for other in kept) for row in rows if row["trunk"] and kept]
    return round(max(far), 2) if far else None
