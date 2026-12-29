import math


def camera(stage):
    """The game's camera with the head in it: where it is, its right, and its direction in degrees around and up."""
    record = (stage.ask("view").get("last") or {}).get("record")
    if not record:
        stage.unknown("the game gave no camera (view), so a turn cannot be measured")
    x, y, z = record["basis"]["forward"]
    return record["position"], record["basis"]["right"], math.degrees(math.atan2(y, x)), math.degrees(math.asin(z))


def turn(a, b):
    return (b - a + 180) % 360 - 180


def trial(stage):
    """Yaw, pitch and lean of the head move the camera by as much as the head moved, and it comes back."""
    stage.look("center")
    place, right, around, up = camera(stage)
    stage.head(yaw=35)
    stage.look("yaw", moved="center")
    yaw = turn(around, camera(stage)[2])
    stage.expect(abs(yaw - 35) < 1, f"35 degrees of yaw turned the camera by {yaw:.1f}")
    stage.head(pitch=-25)
    stage.look("pitch", moved="yaw")
    pitch = camera(stage)[3] - up
    stage.expect(abs(pitch + 25) < 1, f"25 degrees down turned the camera by {pitch:.1f}")
    stage.head(x=0.045)
    stage.look("lean", moved="pitch")
    lean = sum((b - a) * r for a, b, r in zip(place, camera(stage)[0], right))
    stage.expect(abs(lean - 0.045) < 0.02, f"45 mm to the right moved the camera by {lean * 1000:.0f} mm")
    stage.head()
    stage.look("back")
    _, _, now, height = camera(stage)
    off = math.hypot(turn(around, now), height - up)
    stage.expect(off < 0.5, f"the camera came back to {off:.2f} degrees of where it began")
    stage.note(yaw=round(yaw, 2), pitch=round(pitch, 2), lean_mm=round(lean * 1000), back_off_by=round(off, 2))
