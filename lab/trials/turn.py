import math

PLACES = {"camera": 2, "view": 11, "body": 20}  # where each begins in a frame of `path`: position, forward, up


def now(stage):
    """The newest frame of `path`, and where the game's camera, the neutral view and the body face in it, in degrees to the left."""
    frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
    return frame, {what: math.degrees(math.atan2(-frame[i + 3], frame[i + 4])) for what, i in PLACES.items()}


def trial(stage):
    """The right stick turns the player by 45 degrees a push, and the body and the walk go where the head looks, also after a menu."""
    stage.ask("path", "start")
    stage.pause(0.5)
    def faces(what, since, **wanted):
        stage.pause(0.6)
        place, after = now(stage)
        turned = {key: round(math.remainder(after[key] - at[key], 360), 1) for key in PLACES}
        moved = math.dist(*([view - body for view, body in zip(frame[11:14], frame[20:23])] for frame in (since, place)))
        stage.note(**{what.replace(" ", "_"): turned | {"moved_mm": round(1000 * moved), "up_mm": round(1000 * (place[13] - place[22] - since[13] + since[22]))}})
        stage.expect(all(abs(turned[key] - wanted[key]) < 1 for key in wanted) and moved < 0.02,
                     f"{what}: turned {turned}, wanted {wanted}, and the view {1000 * moved:.0f} mm off its place over the body")
    start, at = now(stage)
    stage.stick(1, 0, side="r")
    faces("a push to the right", start, camera=-45, body=-45, view=-45)
    stage.stick(0, 0, side="r")
    for what, pitch in ("a look at the feet", -85), ("a look to the left", 0):
        stage.head(yaw=60, pitch=pitch)
        faces(what, start, camera=15, body=15, view=-45)
    stage.stick(0, 0.6)
    stage.pause(1)
    place, _ = now(stage)
    stage.stick(0, 0)
    went = math.dist(start[20:22], place[20:22])
    way = math.remainder(math.degrees(math.atan2(start[20] - place[20], place[21] - start[21])) - at["camera"] - 15, 360)
    stage.note(walked_m=round(went, 2), beside_the_look=round(way, 1))
    stage.expect(went > 0.3 and abs(way) < 5, f"the walk of {went:.2f} m goes where the head looks, {way:.1f} degrees beside it")
    for press, state in ("open", "screen"), ("closed", "eyes"):
        stage.game_menu() if press == "open" else stage.press("menu")
        stage.until(f"the menu to be {press}", lambda: stage.ask("vr", "status")["state"] == state, 15)
        stage.pause(2.2)
    faces("after a menu", now(stage)[0], camera=15, body=15, view=-45)
    stage.look("end")
