"""What picture the graphics card of this PC holds in the headset, from the sessions that it has drawn there, and which one to try.

The record of a session (headset.jsonl) has a row every two seconds: the pairs of the last second, how busy the card was, its memory.
How busy it was, over the pairs, is the card's time for one pair, and that tells what another size would cost. Only the headset's own
sessions count: sending the picture there costs the card too, and the simulator cannot see it. Nothing changes by itself: the page
shows one line and a button.
"""
import configparser
import json
import re
import threading
from collections import namedtuple
from pathlib import Path

import saves

RUN = re.compile(r"\d{8}-\d{6}")
KEPT = "launcher-sessions.json"  # what the finished sessions said, so that each record is read once
FORM = 3  # Each record now keeps the observed headset rate and the target at that rate.
SESSIONS = 6  # the newest ones that count: older ones were drawn by an older mod
SETTLES = 15  # seconds after the picture came or changed: loading, shaders, a new DLSS
LONGEST = 5  # seconds that one row may stand for
ENOUGH = 120  # seconds of one setting before anything is said about it

HEIGHT = {"light": 1440, "balanced": 1728, "detail": 2016, "standard": 2304}  # of an eye, as in calls.HEIGHTS
SIZE = {height: name for name, height in HEIGHT.items()}
LEAST = "detail", 80  # what a card with 16 GB is never talked out of: Marco's decision of 24 December 2026
MADE = tuple(("detail", scale) for scale in (80, 85, 90, 95, 100))
STEPS = {"mod": (("light", 80), ("balanced", 80), *MADE), "ofxr": (("light", 80), ("balanced", 80), ("detail", 60), ("detail", 70), *MADE),
         "none": (("light", 80), ("balanced", 80), ("detail", 60), ("detail", 70), *MADE, ("standard", 80), ("standard", 90), ("standard", 100))}

ROOM = .92  # of the time for a pair: what the card may work in the heaviest tenth before a larger picture is out of question
CLOSE = .95  # of the pairs it needs: as good as all
WEAK = .8  # of the pairs it needs, typically, at the least picture or below it: a weaker card, for which a smaller one is right
RESTS = 85  # percent: a card less busy than this did not hold the pairs back
SMALL_CARD_MB, SPARE_MB = 15000, 700  # memory of a card of less than 16 GB; what must stay free, as in card_memory
MORE_MB = {"scale": 400, "size": 1200}  # what a larger share and a larger size took: 80 to 100 % on 23 December, 2016 to 2304 lines before
# How much of the card's time grows with the pixels that the game draws. Seen between 60 and 100 %: .22 to .25 in the simulator, .15 to
# .41 in the headset. More pixels are taken to cost more than that, and fewer to give back only the least of it.
DEARER, CHEAPER = .6, .15
SIZE_DEARER, SIZE_CHEAPER = 1.0, .5  # with the size, DLSS and all that comes after it grow too: .77 seen, between two versions of the mod

WHY = {
    "unknown": "Play in VR for a few minutes to see measured performance and a suggested resolution here.",
    "one_eye": "No estimate for the last session. It used experimental One Eye rendering.",
    "rests": "GPU usage was {busy}%. A lower resolution is unlikely to improve performance.",
    "most": "The GPU met the target at the highest resolution available in this mode.",
    "holds": "The GPU met the target. A higher resolution may cause frame drops.",
    "memory": "The GPU met the target. There is little VRAM left for a higher resolution.",
    "short": "Performance dips under load. A lower resolution is unlikely to help here.",
    "up": "The GPU has room for more detail. Try {quality} at {scale}%.",
    "down": "Try {quality} at {scale}% to reduce GPU load.",
    "made": "The GPU missed the {target} real pairs/s target. Frame generation lowers that target to {less}.",
}


def part(values, share):
    values = sorted(values)
    return values[min(len(values) - 1, int(len(values) * share))]


def target(mode, hz, limit=None):
    """The pairs a second that this kind of frames needs at this refresh rate: core::RefreshesPerPair, three with OFXR, two without."""
    if mode == "mod" and hz == 72 and limit == 24:  # Economy is confirmed by the clock, never by a low FPS reading.
        return 24
    return hz / {"mod": max(2, round(hz / 30)), "ofxr": 3, "none": 2}[mode]


def setting(row):
    """(kind of frames, eye size, render scale) of a row that shows the game in both eyes, or None. Nor is there one while DLSS makes the
    whole of each eye larger: a form that he turns on in VR, and that costs the card more than what an opening starts with."""
    if row.get("state") != "eyes" or row.get("panel") or row.get("first_person") is False or "whole eye" in str(row.get("own_middle")):
        return None
    mode = "mod" if row.get("own_frames") is True else "ofxr" if row.get("frame_generation") is True else "none"
    quality, scale = SIZE.get(row.get("eye_height")), row.get("render_scale_percent")
    return (mode, quality, round(scale)) if quality and type(scale) in (int, float) else None


Row = namedtuple("Row", "at key one_eye hz pairs busy used total mhz target")


def rows(lines):
    """Each usable line: its time, setting or None, whether one eye was drawn at a time, refresh rate, pairs, and the card's load,
    memory used, memory and clock (None in the records before 24 December 2026)."""
    for line in lines:
        try:
            row = json.loads(line)
            at, card, period = float(row["at"]), row["card"], row.get("display_period_ns")
            said = float(row["pairs_per_second"]), int(card["busy_percent"]), int(card["used_mb"]), int(card["total_mb"])
        except (ValueError, KeyError, TypeError, RecursionError):
            continue
        # OFXR says 33 ms for its first seconds: that is its own pace and not the headset's.
        hz = round(1e9 / period) if type(period) is int and 6_600_000 <= period <= 14_300_000 else None
        mhz = card.get("mhz")
        key = setting(row)
        need = target(key[0], hz, row.get("pair_limit_hz")) if key and hz else None
        yield Row(at, key, row.get("one_eye") is True, hz, *said, mhz if type(mhz) is int and mhz > 0 else None, need)


def another_pace(run):
    """Whether OFXR had a profile of its own in this session that did not hold 3x: its pairs say nothing of the pace expected here."""
    for path in (run / "ofxr" / "Profiles").glob("*.ini"):
        said = configparser.ConfigParser(interpolation=None, strict=False)
        try:
            said.read(path, encoding="utf-8-sig")
            return said.getboolean("ofxr", "auto_multiplier", fallback=False) or said.getint("ofxr", "frame_multiplier", fallback=3) != 3
        except (OSError, ValueError, configparser.Error):
            return True
    return False


def read(lines):
    """What each setting of one session held: a list, the one that was shown longest first."""
    found, since, last, before = {}, None, None, None
    for at, key, one_eye, hz, pairs, busy, used, total, _, need in rows(lines):
        gap, last = 0 if last is None else at - last, at
        key = key and (*key, one_eye, hz, need)
        if key != before or not 0 <= gap <= 2 * LONGEST:
            before, since = key, at
        if not key or not hz or at - since < SETTLES:
            continue
        seen = found.setdefault(key, dict(seconds=0, pairs=[], busy=[], work=[], left_mb=total - used, total_mb=total))
        seen["seconds"] += min(max(gap, 0), LONGEST)
        seen["pairs"].append(pairs)
        seen["busy"].append(busy)
        seen["left_mb"] = min(seen["left_mb"], total - used)
        if pairs > need / 3:  # else the game stood still, and the card's work was not that of a pair
            seen["work"].append(10 * busy / pairs)
    out = []
    for (mode, quality, scale, one_eye, hz, need), seen in found.items():
        if seen["work"]:
            out.append({"mode": mode, "quality": quality, "scale": scale, "one_eye": one_eye, "seconds": round(seen["seconds"]),
                        "hz": hz, "target": round(need, 1), "typical": part(seen["pairs"], .5), "slowest": part(seen["pairs"], .1),
                        "busy": part(seen["busy"], .5), "work": round(part(seen["work"], .9), 1), "left_mb": seen["left_mb"],
                        "total_mb": seen["total_mb"]})
    return sorted(out, key=lambda one: -one["seconds"])


def drawn(quality, scale):
    return (HEIGHT[quality] * scale) ** 2


def work(seen, quality, scale, growth=None):
    """The card's time for a pair at another size and scale, in the heaviest tenth: rather too much than too little. `growth` is what
    a check on this card found, (least, most), in place of the standard for the scale."""
    cheaper, dearer = growth or (CHEAPER, DEARER)
    size = (HEIGHT[quality] / HEIGHT[seen["quality"]]) ** 2
    share = (scale / seen["scale"]) ** 2
    return (seen["work"] * (1 + (size - 1) * (SIZE_DEARER if size > 1 else SIZE_CHEAPER))
            * (1 + (share - 1) * (dearer if share > 1 else cheaper)))


def fits(seen, quality, scale, growth=None):
    """Whether the card should hold it, in time and in memory."""
    more = 0 if drawn(quality, scale) <= drawn(seen["quality"], seen["scale"]) else \
        MORE_MB["scale" if quality == seen["quality"] else "size"]
    return (work(seen, quality, scale, growth) <= ROOM * 1000 / seen["target"],
            seen["left_mb"] - more >= SPARE_MB)


def advise(seen, growth=None):
    """{"why", "args", "use"}: a line of WHY, what fills it, and the setting that the button gives, or None to stay."""
    def say(why, use=None, **args):
        quality, scale = use or (None, None)
        return {"why": WHY[why], "args": {**args, **({"quality": quality, "scale": scale} if use else {})},
                "use": {"mode": args.get("mode", seen["mode"]), "quality": quality, "scale": scale} if use else None}
    if not seen:
        return {"why": WHY["unknown"], "args": {}, "use": None}
    if seen["one_eye"]:
        return say("one_eye")
    here, steps = (seen["quality"], seen["scale"]), STEPS[seen["mode"]]
    rank = lambda step: (HEIGHT[step[0]], step[1])
    small = seen["total_mb"] < SMALL_CARD_MB
    busy, full = seen["busy"] >= RESTS, seen["slowest"] >= CLOSE * seen["target"]
    if not full and not busy:
        return say("rests", busy=seen["busy"])
    if fits(seen, *here)[0]:
        larger = [step for step in steps if rank(step) > rank(here)]
        asked = [fits(seen, *step, growth) for step in larger]
        good = [step for step, both in zip(larger, asked) if all(both)]
        if good:
            return say("up", good[-1])
        return say("most" if not larger else "memory" if any(time for time, _ in asked) else "holds")
    if full:
        return say("holds")
    needs = target("mod", 2 * seen["target"])
    if seen["mode"] == "none" and needs < seen["target"]:
        return say("made", ("balanced", 80) if small else LEAST, mode="mod", target=round(seen["target"]), less=round(needs))
    weak = small or (rank(here) <= rank(LEAST) and seen["typical"] < WEAK * seen["target"])
    lower = [step for step in steps if rank(step) < rank(here) and (weak or rank(step) >= rank(LEAST))]
    if not lower:
        return say("short")
    next_size = max(HEIGHT[step[0]] for step in lower if step[0] != here[0]) if lower[0][0] != here[0] else HEIGHT[here[0]]
    lower = [step for step in lower if HEIGHT[step[0]] >= next_size]  # one size at a time: the next session judges again
    good = [step for step in lower if fits(seen, *step, growth)[0]]
    return say("down", good[-1] if good else lower[0])


def held(sessions, mode, quality, scale, growth=None):
    """What this card gives with a setting, in the heaviest tenth: {"pairs", "hz", "target", "day", "how"}, or None when nothing tells it.
    "measured" is the newest session that had it, "calculated" comes from the newest session with the nearest one."""
    known = [(run, seen) for run, found in sorted(sessions.items(), reverse=True) for seen in found
             if seen["seconds"] >= ENOUGH and not seen["one_eye"]]
    for run, seen in known:
        if (seen["mode"], seen["quality"], seen["scale"]) == (mode, quality, scale):
            return {"pairs": min(round(seen["slowest"]), round(seen["target"])), "target": round(seen["target"]),
                    "hz": seen["hz"], "day": run[:8], "how": "measured"}
    # Without made pictures a pair costs the card less than with them, by how much no session has told. The other way it is not known.
    near = [one for one in known if one[1]["mode"] == mode] or [one for one in known if one[1]["mode"] != "none"]
    if not near:
        return None
    run, seen = near[0]
    hz = seen["hz"]
    need = seen["target"] if seen["mode"] == mode else target(mode, hz)
    return {"pairs": min(int(1000 / work(seen, quality, scale, growth)), round(need)), "target": round(need),
            "hz": hz, "day": run[:8], "how": "calculated"}


class Sessions:
    """The finished sessions of this PC, each record read once and by a thread of its own: an hour of play is 30 MB of it."""

    def __init__(self, lab, learned=lambda lab: None):
        """`learned(lab)` reads what a check in one of these sessions measured (check.learned)."""
        self.lab, self.measure, self.lock, self.thread = Path(lab), learned, threading.Lock(), None
        self.found, self.checked = {}, None
        try:
            kept = json.loads((self.lab / KEPT).read_text(encoding="utf-8"))
            if kept.get("form") == FORM:
                self.found, self.checked = kept["sessions"], kept["checked"]
        except (OSError, ValueError, KeyError, AttributeError, TypeError):
            pass
        self.tried = set()

    def look(self, playing):
        """Every session read so far, {run: what it held}. While a game goes on nothing is read: its record grows, and the PC is his."""
        with self.lock:
            if not playing and not (self.thread and self.thread.is_alive()):
                if new := self.unread():
                    self.thread = threading.Thread(target=self.learn, args=(new,), daemon=True)
                    self.thread.start()
            return dict(self.found)

    def unread(self):
        try:
            runs = sorted((path for path in (self.lab / "evidence" / "game").iterdir() if RUN.fullmatch(path.name)), reverse=True)
        except OSError:
            return []
        kept = [path for path in runs if (path / "headset.jsonl").is_file()][:SESSIONS]
        return [path for path in kept if path.name not in self.found and path.name not in self.tried]

    def learn(self, runs):
        for run in runs:
            self.tried.add(run.name)
            try:
                with (run / "headset.jsonl").open(encoding="utf-8", errors="replace") as lines:
                    said = [] if another_pace(run) else read(lines)
            except OSError:
                continue
            with self.lock:
                self.found = dict(sorted({**self.found, run.name: said}.items(), reverse=True)[:SESSIONS])
        checked = self.measure(self.lab)
        with self.lock:
            self.checked = checked or self.checked
            try:
                saves.write_atomic(self.lab / KEPT, json.dumps({"form": FORM, "sessions": self.found, "checked": self.checked}))
            except OSError:
                pass  # read again at the next launch


def shown(sessions, checked=None):
    """What the page gets: the newest session, the line about it, what each setting costs as far as anything tells it, and what the last
    check of the card found (check.learned)."""
    # Historical records also include OFXR. A loaded layer alone says nothing about a multiplier or its cost.
    native = ("mod", "none")
    sessions = {run: [row for row in found if row["mode"] in native] for run, found in sessions.items()}
    if checked and checked.get("mode") not in native:  # older cached checks do not identify the generator
        checked = None
    growth = checked and checked["growth"]
    run, seen = last(sessions)
    table = {mode: {quality: {scale: said for scale in range(50, 101, 5) if (said := held(sessions, mode, quality, scale, growth))}
                    for quality in HEIGHT} for mode in native}
    return {"seen": {**seen, "day": run[:8]} if seen else None, **advise(seen, growth), "held": table, "checked": checked}


def last(sessions):
    """(run, what its longest setting held) of the newest session that says enough, or (None, None)."""
    for run, found in sorted(sessions.items(), reverse=True):
        if found and found[0]["seconds"] >= ENOUGH:
            return run, found[0]
    return None, None
