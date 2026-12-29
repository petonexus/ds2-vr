"""What happened around a jump of a glove that a player saw: the late pairs, the changes between both eyes and one, and the steps of what the arms hang on.

    python tools/arms_log.py <run folder or headset.jsonl> --from SECONDS --to SECONDS [--all]

Seconds count from the first status, as in tools/pair_arrivals.py; tools/motion_log.py tells for the same time what the hand did. `arms_log` in
`vr status` holds the last poses of the arms (src/ds2/arms_log.h). A base that steps moves both gloves in the picture though both hands are
still. If no line stands at the jump, and the gloves of --all did not step either, the arms were put where they belong, and the game drew them elsewhere.
"""
import argparse
import collections
import json
import math
import sys
from pathlib import Path

import pair_arrivals

LATE, STEP = 45, 5  # milliseconds from pair to pair, and millimetres from pose to pose
Pose = collections.namedtuple("Pose", "at pair single base left right")


def poses(statuses):
    """All poses in their order, each once, by the time of day in seconds."""
    known = {}
    for status in statuses:
        log = status.get("arms_log") or {}
        if known and log.get("poses") and log["last"] < max(known):  # the game began anew
            break
        for back, pairs, single, *places in log.get("poses", ()):
            tick = log["last"] - back
            known.setdefault(tick, Pose(status["at"] + (tick - status["sample_tick_ms"]) / 1000, log["pair"] - pairs, bool(single), *places))
    return [pose for _, pose in sorted(known.items())]


def events(statuses):
    """[(time of day, what)] in their order. A pair is told at the first pose after it."""
    since = {pair.number: pair.since for pair in pair_arrivals.join(statuses)}
    found, told = [], poses(statuses)
    for a, b in zip(told, told[1:]):
        for number in range(a.pair + 1, b.pair + 1):
            if (since.get(number) or 0) > LATE * 1000: found.append((b.at, f"pair {number} came {since[number] / 1000:.0f} ms after the one before"))
        if a.single != b.single: found.append((b.at, "one eye again" if b.single else "both eyes"))
        if b.at - a.at < .2 and (gone := math.dist(a.base, b.base)) > STEP: found.append((b.at, f"the base went {gone:.0f} mm: {[y - x for x, y in zip(a.base, b.base)]}"))
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("run", type=Path)
    parser.add_argument("--from", dest="start", type=float, default=0, help="seconds after the first status")
    parser.add_argument("--to", type=float, default=float("inf"))
    parser.add_argument("--all", action="store_true", help="every pose too: the base, the left and the right glove, in millimetres in the model")
    options = parser.parse_args(argv)
    path = options.run / "headset.jsonl" if options.run.is_dir() else options.run
    rows = [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]
    first = rows[0]["at"] if rows else 0
    if not any(row.get("arms_log") for row in rows): sys.exit("this session was played before the log had the arms")
    lines = events(rows) + [(pose.at, f"  pair {pose.pair} base {pose.base} left {pose.left} right {pose.right}") for pose in poses(rows) if options.all]
    for at, what in sorted(lines):
        if options.start <= at - first <= options.to: print(f"{at - first:9.3f}  {what}")


if __name__ == "__main__":
    main()
