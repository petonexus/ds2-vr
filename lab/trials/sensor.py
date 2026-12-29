from sensor_measure import edge, place, scan, swing

# The head to the left and its height, the left stick ahead, the right one aside, the right trigger.
ON_FOOT = {"standing": (0, 1.7, 0, 0, 0), "left": (75, 1.7, 0, 0, 0), "crouched": (0, 1.25, 0, 0, 0), "crouched-left": (45, 1.25, 0, 0, 0),
           "running": (0, 1.7, 1, 0, 0), "turning": (0, 1.7, 0, 1, 0)}
ON_BOARD = {"parked": (0, 1.7, 0, 0, 0), "parked-left": (75, 1.7, 0, 0, 0), "riding": (0, 1.7, 0, 0, 0.5), "riding-turning": (0, 1.7, 0, 1, 0.5)}
AHEAD = {"left": "standing", "crouched-left": "crouched", "parked-left": "parked"}  # the same pose with the head ahead
CLEAR, LENS = 35, 50  # degrees off the middle of the view that the sensor leaves free, and those where the lens still shows something
NEARER = 10  # degrees that a look to the left brings it nearer at least; seen: 20 to 60. An arm that turns with the head stays as far off
SWING = 0.35  # metres beside the trunk that a turn of the head may move it; seen: 0.25 and 0.29


def trial(stage):
    """During a scan the Odradek stays at the left shoulder, on foot (scene slope) and on the board (open-ground).

    It is out of the way ahead, and a look to the left, which does not move it beside the trunk, shows its leaves. Its middle can
    not come into that view: it stands behind the shoulder, and the trunk follows a head that turns more than 60 degrees."""
    riding, seen = stage.context.get("scene") == "open-ground", {}
    stage.ask("path", "start")
    for name, (yaw, height, ahead, aside, throttle) in (ON_BOARD if riding else ON_FOOT).items():
        stage.head(y=height)
        stage.pause(1.5)
        scan(stage, height, riding)
        stage.head(yaw=yaw, y=height)
        stage.sim(f"stick l 0 {ahead}", f"stick r {aside} 0", f"trigger r {throttle}")
        seen[name] = [stage.pause(0.1) or place(stage) for n in range(36) if n != 8 or stage.look(name)]
        stage.sim("stick l 0 0", "stick r 0 0", "trigger r 0", "grip l 0", "head pose 0 1.7 0 0 0 0")
        stage.pause(2)
    stage.note(sensor=seen)
    for name, rows in seen.items():
        off = [row["off"] for row in rows]
        stage.expect(not any(row["at_camera"] for row in rows), f"{name}: the arm does not hang from the camera")
        if name in AHEAD:
            moved = swing(rows, seen[AHEAD[name]])
            moved is None and stage.unknown(f"{name}: the mod draws no trunk to measure from")
            stage.expect(moved < SWING, f"{name}: the head moves the sensor by {moved} m beside the trunk")
            before = min(row["off"] for row in seen[AHEAD[name]])
            stage.expect(min(off) < before - NEARER, f"{name}: the look to the left brings the sensor from {before} to {min(off)} degrees off")
            nearest = min(map(edge, rows))
            stage.expect(nearest < LENS, f"{name}: the leaves of the sensor begin {nearest} degrees off the middle of the view")
        else:
            stage.expect(min(off) > CLEAR, f"{name}: the sensor is {min(off)} to {max(off)} degrees off the middle of the view")
