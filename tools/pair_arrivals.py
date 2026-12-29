"""When each pair of a session came, and which threads of the game worked, from the statuses that a run keeps.

    python tools/pair_arrivals.py <run folder or headset.jsonl> [--from SECONDS] [--to SECONDS]

`pair_load.last_pairs` in `vr status` holds the last pairs one by one, in microseconds: [from the camera before to its own, from its
camera to the present, to the card being done with it, to the refresh that first showed it]. `last_pair` is the number of the last
one, so statuses that are less than three seconds apart join without a gap. Only the mod's own frames measure the third.
"""
import argparse
import collections
import json
import sys
from pathlib import Path

Pair = collections.namedtuple("Pair", "number since present finished seen")


def join(statuses):
    """All pairs in their order, each once, as the last status that knew it has it. `since` is None after a gap in the record."""
    known, first = {}, set()
    for status in statuses:
        load = status.get("pair_load") or {}
        rows, last = load.get("last_pairs") or [], load.get("last_pair") or 0
        if known and last < max(known):  # the mod began anew
            break
        for at, row in enumerate(rows):
            number = last - len(rows) + 1 + at
            if at == 0 and number not in known:
                first.add(number)  # its camera before is not in the record
            since = known[number].since if at == 0 and number in known else row[0]
            known[number] = Pair(number, since, *row[1:])
    return [pair._replace(since=None) if number in first else pair for number, pair in sorted(known.items())]


def refreshes(pairs, period_ms):
    """How many refreshes after the pair before each one was first shown, as a histogram."""
    found = collections.Counter()
    for a, b in zip(pairs, pairs[1:]):
        if a.seen and b.seen and b.since is not None and b.number == a.number + 1:
            found[round((b.since + b.seen - a.seen) / 1000 / period_ms)] += 1
    return dict(sorted(found.items()))


def lost(pairs):
    """Pairs that were presented and never taken, although a later one was: each breaks the frames that are made between pairs."""
    taken = max((p.number for p in pairs if p.seen), default=0)
    first = min((p.number for p in pairs if p.seen), default=0)
    return sum(not p.finished and not p.seen for p in pairs if first < p.number < taken)


def busiest(statuses):
    """Each thread's mean share of one core, in percent, the busiest first."""
    shares, times = collections.defaultdict(list), 0
    seen = None
    for status in statuses:
        threads = status.get("threads") or {}
        if not threads or threads == seen:  # it is read every two seconds, and may be asked for more often
            continue
        seen, times = threads, times + 1
        for number, name, percent in threads["busiest"]:
            shares[number, name].append(percent)
    return sorted(((round(sum(v) / times, 1), name) for (_, name), v in shares.items()), reverse=True) if times else []


def middle(values, part=.5):
    values = sorted(values)
    return round(values[min(len(values) - 1, int(len(values) * part))] / 1000, 1) if values else None


def summary(statuses):
    pairs = join(statuses)
    period = next((s["display_period_ns"] / 1e6 for s in reversed(statuses) if s.get("display_period_ns")), 1000 / 90)
    since = [p.since for p in pairs if p.since and p.since < 150_000]
    told = lambda values: {"p5": middle(values, .05), "middle": middle(values), "p95": middle(values, .95)}
    return dict(pairs=len(pairs), camera_to_camera_ms=told(since), camera_to_present_ms=told([p.present for p in pairs if p.present]),
                camera_to_finished_ms=told([p.finished for p in pairs if p.finished]), refreshes=refreshes(pairs, period), lost=lost(pairs), threads=busiest(statuses)[:8])


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("run", type=Path)
    parser.add_argument("--from", dest="start", type=float, default=0, help="seconds after the first status")
    parser.add_argument("--to", type=float, default=float("inf"))
    options = parser.parse_args(argv)
    path = options.run / "headset.jsonl" if options.run.is_dir() else options.run
    rows = [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]
    rows = [row for row in rows if row.get("on") and options.start <= row["at"] - rows[0]["at"] <= options.to]
    if not rows:
        sys.exit("no status of a session in that stretch")
    for key, value in summary(rows).items():
        print(f"{key}: {value}")


if __name__ == "__main__":
    main()
