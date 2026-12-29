import json
import math
from statistics import fmean

PLACES = {"camera": 2, "view": 11, "body": 20}  # where each begins in a frame of `path`: position, forward, up


def recorded(stage, name, seconds, stick):
    """Every frame while the stick is held for some seconds."""
    stage.ask("path", "start")
    stage.stick(0, stick)
    frames, end = [], stage.clock() + seconds
    while stage.clock() < end:
        stage.pause(0.5)
        frames += stage.ask("path", str(frames[-1][0] if frames else 0))["frames"]
    (stage.folder / f"{name}.path.json").write_text(json.dumps(frames), encoding="ascii")
    if len(frames) < 10 * seconds or any(len(frame) < 29 for frame in frames):
        stage.unknown(f"{name}: {len(frames)} frames in {seconds} s, and not all of them with the body")
    return frames


def swing(frames, value):
    """How far a value swings around its own path, which is its average over one second."""
    off = [0] + [value(at) - fmean(value(frame) for frame in frames if abs(frame[1] - at[1]) <= 500)
                 for at in frames if at[1] - frames[0][1] > 500 and frames[-1][1] - at[1] > 500]
    return max(off) - min(off)


def trial(stage):
    """Standing, walking, running and stopping move the view along the way of the player, without the bob of the walk."""
    for name, seconds, stick in ("stand", 3, 0), ("walk", 5, 0.5), ("stop", 3, 0), ("run", 5, 1), ("halt", 3, 0):
        frames, found = recorded(stage, name, seconds, stick), {}
        x, y = frames[0][5:7]  # where the game's camera looks
        for what, i in PLACES.items():
            found[what] = {"up_mm": round(1000 * swing(frames, lambda f: f[i + 2])),
                           "side_mm": round(1000 * swing(frames, lambda f: f[i] * y - f[i + 1] * x)),
                           "turn": round(swing(frames, lambda f: math.degrees(math.atan2(f[i + 3] * y - f[i + 4] * x, f[i + 3] * x + f[i + 4] * y))), 2),
                           "tilt": round(max(math.degrees(math.acos(min(1, f[i + 8]))) for f in frames), 2)}
        off = max(abs(f[13] - f[22] - 1.72) for f in frames)
        stage.note(**{name: found | {"view_off_mm": round(1000 * off)}})
        stage.expect(found["view"]["up_mm"] < found["body"]["up_mm"] + 15, f"{name}: the view swings up and down no more than the ground does")
        stage.expect(off < 0.21, f"{name}: the view stays within 21 cm of the height of standing")
        stage.expect(found["view"]["turn"] + found["view"]["tilt"] < 0.1, f"{name}: the view does not turn or tilt by itself")
    stage.ask("path", "stop")
