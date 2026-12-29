import math

# Metres a second on the screen, straight on from where the scene interior begins: a full push of the game's own pad, then
# with its click (run S005, 004). Measured inside this trial they were lost to the walls of a turn.
SCREEN = {"walk": 3.45, "run": 5.1}


def pace(stage, go, seconds=2.5):
    """The fastest the body went over half a second once under way, in metres a second, and what the game read of the pad."""
    stage.ask("path", "start")
    go()
    frames, end = [], stage.clock() + seconds
    while stage.clock() < end:
        stage.pause(0.5)
        frames += stage.ask("path", str(frames[-1][0] if frames else 0))["frames"]
    body = [(frame[1], frame[20:22]) for frame in frames if len(frame) > 22 and frame[1] - frames[0][1] >= 700]
    len(body) >= 10 or stage.unknown(f"only {len(body)} frames with the body in a walk")
    best = max((1000 * math.dist(place, later[1]) / (later[0] - at) for at, place in body
                for later in [next(((t, p) for t, p in body if t - at >= 500), None)] if later), default=0)
    return round(best, 2), stage.ask("pad", "status")


def trial(stage):
    """A push of 85 % of the left stick walks as fast with the headset as a full one on the screen, and its click runs as fast."""
    stage.look("standing")
    walk, pad = pace(stage, lambda: stage.stick(0, 0.85))
    stage.look("walking", moved="standing")
    stage.stick(0, 0)
    for push in (1, 0) * 4:  # half a turn, so the run goes back
        stage.stick(push, 0, side="r")
        stage.pause(0.3)
    run, running = pace(stage, lambda: stage.sim("click l down", "stick l 0 1"))
    stage.sim("click l up", "stick l 0 0")
    stage.head(yaw=60)  # standing again, the body turns with the camera, as it does in first person
    stage.pause(1)
    frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
    apart = round(abs(math.remainder(math.degrees(math.atan2(frame[5], frame[6]) - math.atan2(frame[23], frame[24])), 360)), 1)
    stage.ask("path", "stop")
    stage.note(walk_mps=walk, run_mps=run, pad_ly=pad["ly"], run_buttons=running["buttons"], body_off_camera=apart)
    walk > 0.5 or stage.broken(f"the player does not walk here: {walk} m/s")
    stage.expect(pad["ly"] >= 32000 and running["buttons"] & 0x40, f"a push of 85 % and the click reach the game: {pad} {running}")
    stage.expect(walk >= 0.9 * SCREEN["walk"], f"the headset walks at {walk} m/s, the screen at {SCREEN['walk']}")
    stage.expect(run >= 0.9 * SCREEN["run"], f"the headset runs at {run} m/s, the screen at {SCREEN['run']}")
    stage.expect(apart < 5, f"after the run the body faces where the camera looks again: {apart} degrees apart")
