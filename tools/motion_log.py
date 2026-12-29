"""The motion log of a headset session (motion-N.bin in the folder of its run): a summary per gesture, and a stretch of it as
commands of the simulator, so that a trial can repeat what the player really did.

    python tools/motion_log.py <run folder or file>                      summary
    python tools/motion_log.py <run> --from 312 --to 318                 the same, for those seconds
    python tools/motion_log.py <run> --from 312 --to 318 --export a.jsonl

Seconds count from the first frame of the first file, unless --clock is given: then they are the time of day, as 18:52:07.5.
The layout is in src/xr/motion_log.h.
"""
import argparse
import collections
import datetime
import json
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import human_motion

MAGIC, VERSION = b"DS2MOVE", 1
HEADER = struct.Struct("<8s4I3qQ72x")
RECORD = struct.Struct("<2I2qQ7ff18f18f4I16B4I")
STATES = ("first_person", "exploring", "menu", "held", "armed", "aim_held", "riding", "driving", "zipline", "ladder", "rope",
          "near_left", "near_right", "cargo_held", "backpack", "grenade", "placing", "magazine_target", "spare_in_hand", "unstable",
          "crouched", "flat", "world_picture", "free_fists", "clung", "shakes", "pulls_left", "pulls_right", "open_arms")
GUNS = {1: "left_trigger", 2: "right_trigger", 4: "left_grip", 8: "right_grip", 16: "sight", 32: "aim_request", 64: "fire_request",
        128: "reload_request", 512: "head", 1024: "panel", 2048: "firearm"}
BUTTONS = ("primary", "secondary", "click", "menu", "thumb", "active", "trigger_lost", "grip_lost", "grip_valid", "grip_tracked",
           "aim_valid", "aim_tracked")  # of the left hand, then of the right
FOCUSED = 1 << 31
GESTURES = (None, "punch", "recall", "cargo_strike", "reload")
OUTCOMES = (None, "accepted", "refused", "confirmed")
REASONS = (None, "hands_not_free", "other_cargo", "other_weapon", "hand_busy")
NAMES = {"l": {"primary": "x", "secondary": "y", "menu": "menu"}, "r": {"primary": "a", "secondary": "b"}}
Hand = collections.namedtuple("Hand", "grip aim trigger squeeze x y flags")
Frame = collections.namedtuple("Frame", "at number display tick head turned left right focused state gun uses marks")


def name(names, index):
    return names[index] if index < len(names) else f"unknown_{index}"


def bits(value, names):
    return {word for bit, word in enumerate(names) if value >> bit & 1}


def load(path):
    """The frames of one file. `at` is the time of day in seconds since 1970, as `at` in headset.jsonl. A record cut short by a
    crash is left out, and a file that a full disk left without its header has none."""
    data = Path(path).read_bytes()
    if len(data) < HEADER.size:
        return
    magic, version, head, size, _, unix, qpc, hz, _ = HEADER.unpack_from(data)
    if magic.rstrip(b"\0") != MAGIC or version != VERSION or size != RECORD.size or head != HEADER.size:
        raise ValueError(f"{path} is not a motion log of version {VERSION}")
    for place in range(head, len(data) - size + 1, size):
        v = RECORD.unpack_from(data, place)
        buttons, state, gun, uses = v[49:53]
        hands = [Hand(v[i:i + 7], v[i + 7:i + 14], *v[i + 14:i + 18], bits(buttons >> shift & 0xfff, BUTTONS))
                 for i, shift in ((13, 0), (31, 12))]
        marks = [(name(GESTURES, m[0]), name(OUTCOMES, m[1]), name(REASONS, m[2])) for m in zip(*[iter(v[53:69])] * 4) if m[0]]
        yield Frame(unix / 1e9 + (v[3] - qpc) / hz, v[0], v[2], v[4], v[5:12], v[12], *hands, bool(buttons & FOCUSED),
                    bits(state, STATES), {word for bit, word in GUNS.items() if gun & bit}, (uses & 0xff, uses >> 8 & 0xff), marks)


def files(path):
    path = Path(path)
    if path.is_file():
        return [path]
    found = sorted(path.glob("motion-*.bin"), key=lambda p: int(p.stem.split("-")[1]))
    if not found:
        raise ValueError(f"no motion log in {path}")
    return found


def runs(frames, wanted, gap=.15):
    """Groups the frames in which wanted(frame) has a value into (first, last, values). A pulse of several frames is one event."""
    out = []
    for frame in frames:
        value = wanted(frame)
        if not value:
            continue
        if out and frame.at - out[-1][1].at <= gap:
            out[-1][1] = frame
            out[-1][2].append(value)
        else:
            out.append([frame, frame, [value]])
    return out


def strokes(frames):
    """Every gesture that the mod recognised: (frame, gesture, outcome, reason). An acceptance outweighs the refusals beside it."""
    out = []
    for gesture in GESTURES[1:]:
        for first, _, said in runs(frames, lambda f: [m for m in f.marks if m[0] == gesture]):
            said = [mark for marks in said for mark in marks]
            best = next((m for word in ("confirmed", "accepted", "refused") for m in said if m[1] == word), said[0])
            out.append((first, *best))
    return sorted(out, key=lambda row: row[0].at)


def summary(frames, zero):
    """Lines of text about these frames."""
    if not frames:
        return ["no frames there"]
    span = frames[-1].at - frames[0].at
    lost = sum(max(0, b.number - a.number - 1) for a, b in zip(frames, frames[1:]))
    yield f"{len(frames)} frames in {span:.1f} s, {lost} missing, from {datetime.datetime.fromtimestamp(frames[0].at):%H:%M:%S}"
    for side in ("left", "right"):
        seen = sum("grip_tracked" in getattr(f, side).flags for f in frames)
        yield f"{side} hand tracked {100 * seen / len(frames):.1f} %"
    share = collections.Counter(word for f in frames for word in f.state)
    yield "states: " + ", ".join(f"{word} {100 * share[word] / len(frames):.0f} %" for word in STATES if share[word])
    done = strokes(frames)
    counts = collections.Counter(row[1:] for row in done)
    for (gesture, outcome, reason), count in sorted(counts.items(), key=str):
        yield f"{gesture} {outcome}{f' ({reason})' if reason else ''}: {count}"
    for word in ("aim_request", "fire_request", "reload_request", "sight"):
        yield f"{word}: {len(runs(frames, lambda f: word in f.gun))}"
    for frame, gesture, outcome, reason in done:
        yield f"  {frame.at - zero:8.2f} s  {gesture} {outcome}{f' ({reason})' if reason else ''}"


def turn(q, v):
    x, y, z, w = q
    t = [2 * c for c in human_motion.cross((x, y, z), v)]
    return tuple(a + w * b + c for a, b, c in zip(v, t, human_motion.cross((x, y, z), t)))


class Room:
    """Moves the log's space to the simulator's: the first head stands over the origin at 1.7 m, looking along -Z."""

    def __init__(self, head, height=1.7):
        forward = turn(head[3:], (0, 0, -1))
        self.yaw = math.atan2(forward[0], -forward[2])
        self.origin, self.lift = head[:3], height - head[1]

    def level(self, v):
        c, s = math.cos(self.yaw), math.sin(self.yaw)
        return v[0] * c + v[2] * s, v[1], v[2] * c - v[0] * s

    def __call__(self, place):
        x, y, z = self.level((place[0] - self.origin[0], 0, place[2] - self.origin[2]))
        axes = (self.level(turn(place[3:], axis)) for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1)))
        return x, place[1] + self.lift, z, *human_motion.ypr(*axes)


def trim(hand):
    """The simulator makes the aim from the grip and these two angles, pitch and yaw. It has no roll and no distance between them."""
    x, y, z, w = hand.grip[3:]
    yaw, pitch, _ = human_motion.ypr(*(turn((-x, -y, -z, w), turn(hand.aim[3:], axis)) for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1))))
    return f"{pitch:.0f}", f"{yaw:.0f}"


def batches(frames):
    """(seconds, commands) per frame, for the simulator. A command is said again only when it changes. The seconds are those of the
    display, which the poses were predicted for; the frames themselves run in bursts."""
    said, room = {}, Room(frames[0].head)
    for frame in frames:
        now = {"head pose": room(frame.head)}
        for side, hand in (("l", frame.left), ("r", frame.right)):
            tracked = "grip_tracked" in hand.flags
            now[f"hand {side} valid"] = ("on" if tracked else "off",)
            if tracked:
                now[f"hand {side} grip pose"], now[f"hand {side} aimtrim"] = room(hand.grip), trim(hand)
            now[f"trigger {side}"], now[f"grip {side}"] = (hand.trigger,), (hand.squeeze,)
            now[f"stick {side}"] = hand.x, hand.y
            now[f"click {side}"] = ("down" if "click" in hand.flags else "up",)
            for flag, button in NAMES[side].items():
                now[f"btn {button}"] = ("down" if flag in hand.flags else "up",)
        lines = [" ".join([what, *(v if isinstance(v, str) else f"{v:.4f}" for v in value)]) for what, value in now.items()
                 if said.get(what) != value]
        said.update(now)
        yield round((frame.display - frames[0].display) / 1e9, 4), lines


def replay(stage, steps, *, began=None):
    """Sends exported batches at their own pace. A slow bench skips poses, never a button, and is not slowed down by them."""
    steps, waiting = list(steps), {}
    if began is None:
        began = stage.clock()
    for i, (at, lines) in enumerate(steps):
        for line in lines:
            words = line.split()
            waiting[tuple(words[:3 if words[0] == "hand" else 2])] = line
        pressed = any(line.startswith(("btn", "click", "trigger", "grip")) for line in lines)
        last = i + 1 == len(steps)
        if not last and not pressed and stage.clock() - began > steps[i + 1][0]:
            continue
        ahead = began + at - stage.clock()
        if ahead > 0:
            stage.pause(ahead)
        if waiting:
            (stage.sim if last else stage.sim_sample)(*waiting.values())
            waiting = {}


def exported(path):
    """What --export wrote, for replay()."""
    with open(path, encoding="utf-8") as source:
        return [(row["t"], row["lines"]) for row in map(json.loads, source)]


def main(argv=None):
    cmd = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    cmd.add_argument("log", help="the folder of a run, or one motion-N.bin")
    cmd.add_argument("--from", dest="start", default=None)
    cmd.add_argument("--to", dest="end", default=None)
    cmd.add_argument("--clock", action="store_true", help="--from and --to are times of day")
    cmd.add_argument("--export", type=Path, metavar="FILE", help="write the simulator's commands, one JSON line per frame")
    args = cmd.parse_args(argv)
    frames = [frame for path in files(args.log) for frame in load(path)]
    if not frames:
        raise SystemExit("the log has no frames")
    zero = frames[0].at
    day = datetime.datetime.fromtimestamp(zero)

    def moment(text, otherwise):
        if text is None:
            return otherwise
        if not args.clock:
            return zero + float(text)
        hours, minutes, seconds = text.split(":")
        at = day.replace(hour=int(hours), minute=int(minutes), second=0, microsecond=0).timestamp() + float(seconds)
        return at if at > zero - 43200 else at + 86400  # a session across midnight

    start, end = moment(args.start, zero), moment(args.end, frames[-1].at)
    frames = [frame for frame in frames if start <= frame.at <= end]
    for line in summary(frames, zero):
        print(line)
    if args.export and frames:
        with args.export.open("w", encoding="utf-8", newline="\n") as out:
            for at, lines in batches(frames):
                out.write(json.dumps({"t": at, "lines": lines}) + "\n")
        print(f"{args.export}: {len(frames)} batches")


if __name__ == "__main__":
    main()
