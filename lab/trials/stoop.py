import math


def flag(held, n):
    return int(held["flags"].split()[n // 32], 16) >> (n % 32) & 1  # bit n % 32 of word n // 32


def ground(stage):
    now = stage.ask("arms")
    if not ((now.get("cargo") or {}).get("ready") and now.get("held")):
        stage.broken("not on foot, or the game's hands are not as this build has them")
    return now["held"], 9 if (near := now["cargo"]["right"]["nearest"]) is None else near


def trial(stage):
    """A tap of A beside a free piece takes it onto the back while the view keeps its height and the hands their controllers.
    The game's own body bends meanwhile. On foot, with cargo."""
    held, near = ground(stage)
    for line in ("arms drop", "grip r 1", "input clear") if held["cargo_left"] or held["cargo_right"] or near > 2 else ():
        stage.ask(*line.split()) if line.startswith("arms") else stage.sim(line)
        stage.pause(2.5)
    if (held := ground(stage))[0]["cargo_left"] or held[0]["cargo_right"] or held[1] > 2:
        stage.broken(f"no free piece within a step of two empty hands, and none came off the back ({held})")
    stage.ask("path", "start")
    stage.pause(0.3)  # frames to begin from
    frames = [f for f in stage.ask("path", "0")["frames"] if len(f) >= 29]
    camera0, view0 = frames[-1][4] - frames[-1][22], frames[-1][13] - frames[-1][22]  # their heights over the body at the press
    stage.sim("btn a press 300")  # a tap: held on, the game would open the cargo menu instead
    samples, end = [], stage.clock() + 4
    while stage.clock() < end:
        stage.pause(0.1)
        frames += [f for f in stage.ask("path", str(frames[-1][0]))["frames"] if len(f) >= 29]
        samples.append(stage.ask("arms"))
    stage.ask("path", "stop")
    bend = camera0 - min(f[4] - f[22] for f in frames)
    drop, aside = view0 - min(f[13] - f[22] for f in frames), max(math.hypot(f[2] - f[20], f[3] - f[21]) for f in frames)
    stage.note(bend=round(bend, 2), drop=round(drop, 2), camera_aside=round(aside, 2), flags=[(flag(s["held"], 199), flag(s["held"], 200)) for s in samples])
    if bend < 0.2:
        stage.unknown(f"the game's body did not bend: {bend:.2f} m")
    stage.expect(ground(stage)[1] > 2, "the piece has left the floor")
    stage.expect(drop < 0.03, f"the view stays within 3 cm while the body bends {bend:.2f} m (the camera {aside:.2f} m aside)")
    off = [(i, s["retarget"]["current"] is None, flag(s["held"], 199)) for i, s in enumerate(samples) if not (
        (w := ((s["retarget"]["current"] or {}).get("right") or {}).get("wrist")) and math.dist(w, s["cargo"]["right"]["palm"].values()) <= 0.15)]
    stage.expect(not off, f"the right hand stays on its controller in all {len(samples)} samples: off at (sample, pose gone, 199) {off}")
