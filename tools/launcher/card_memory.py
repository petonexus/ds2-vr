"""How long the last session in the headset was almost out of card memory, from the record that the session kept.

The game stutters when the card runs full, and in the headset nothing says why. The page says it afterwards, beside the choice of
the resolution. Nothing changes by itself: another size restarts the stereo.
"""
import functools
import json
import re

LOW_MB = 700  # less than this left is too little: the picture sent to the headset and the driver need some at once
SECONDS = 10  # a shorter time is a loading, not a session that suffered
RUN = re.compile(r"\d{8}-\d{6}")


@functools.lru_cache(maxsize=4)
def _low(path, size, changed):
    """`size` and `changed` belong to the key: the file is read again only when it grew."""
    seconds, least, last = 0.0, None, None
    with open(path, encoding="utf-8") as stream:
        for line in stream:
            try:
                record = json.loads(line)
                at, card = record["at"], record["card"]
                left = card["total_mb"] - card["used_mb"]
                gap = 0 if last is None else at - last
            except (ValueError, KeyError, TypeError, RecursionError):
                continue
            last = at
            if left < LOW_MB:
                seconds += min(max(gap, 0), 5)
                least = left if least is None else min(least, left)
    return {"seconds": round(seconds), "least_mb": least} if seconds >= SECONDS else None


def last_session(lab):
    """{"seconds", "least_mb"} of the newest session in the headset, or None when it had memory to spare."""
    try:
        runs = sorted((path for path in (lab / "evidence" / "game").iterdir() if RUN.fullmatch(path.name)), reverse=True)
        for run in runs:
            record = run / "headset.jsonl"
            if record.is_file():
                facts = record.stat()
                return _low(str(record), facts.st_size, facts.st_mtime_ns)
    except (OSError, ValueError):
        pass
    return None
