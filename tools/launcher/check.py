"""The check of this card in the headset: the render scale goes there and back by itself while the player stands and looks around.

Nothing is measured here. The record of the session has the pairs and the card every two seconds; this only moves the scale, by the
same command as the VR panel, writes down when, and what size the game then drew, and puts it back as it was, whatever ends the
check. Two visits to each scale, in the order A B B A, so that a place that grows heavier meanwhile does not pass for the scale.
"""
import json
import time

import saves
from launcher import advice, fit

RESULT = "launcher-check.json"  # what the last whole check found, for the rule
MARKER = "launcher-check-open.json"  # the scale to put back, while a check goes on
KEY = "render_scale_percent"  # the name of the scale of the opening, whichever kind of frames it has
CALM = 30  # seconds in the world, with both eyes and no panel, before it begins: he puts the headset on, OFXR needs 25
VISIT, LOST = 30, 10  # seconds at each scale, and of them until the picture has settled
STEP = 2  # seconds between two looks
FEWEST = 6  # rows of a visit that count
FULL = 95  # percent of load from which the card's load is its work
SEEN = .41  # the most that more pixels ever cost (advice.py): a check is one easy place, and never makes the rule bolder than this


def other(scale):
    return 100 if scale < 95 else 80


def share(vr):
    value = vr.get(KEY)
    return round(value) if type(value) in (int, float) else None


def ready(vr):
    return bool(vr) and vr.get("ok") is True and vr.get("state") == "eyes" and vr.get("first_person") is not False and vr.get("panel") is False


class Check:
    """`ask(*words)` sends one command to the running game, `going()` says whether its open command lives."""

    def __init__(self, lab, run, ask, going, *, sleep=time.sleep, clock=time.time):
        self.lab, self.run, self.ask, self.going, self.sleep, self.clock = lab, run, ask, going, sleep, clock

    def hold(self, seconds, scale=None):
        """Whether both eyes stay in the world, at this scale, for so long."""
        until = self.clock() + seconds
        while self.going():
            vr = self.ask("vr", "status")
            if not ready(vr) or (scale is not None and share(vr) != scale):
                return False
            if self.clock() >= until:
                return True
            self.sleep(STEP)
        return False

    def drawn(self):
        """The width and height that the game draws, both eyes side by side, as its own cameras have them; None when it does not say."""
        try:
            left, top, right, bottom = self.ask("view", "pair")["pulse"]["viewport"]
            return [right - left, bottom - top]
        except (KeyError, TypeError, ValueError):
            return None

    def go(self):
        """The words of what came of it, for the page."""
        while not self.hold(CALM):
            if not self.going():
                return "The game closed before GPU measurement finished."
            self.sleep(STEP)
        vr = self.ask("vr", "status")
        first = share(vr)
        if first is None or vr.get("one_eye") is True:
            return "GPU measurement is unavailable for this type of session."
        second, visits = other(first), []
        saves.write_atomic(self.lab / MARKER, json.dumps({"key": "own_" + KEY if vr.get("own_frames") is True else KEY, "value": first, "tried": second}))
        try:
            for scale in (first, second, second, first):
                if self.ask("panel", "set", KEY, str(scale)).get("ok") is not True:
                    return "Measurement stopped. The game did not apply the render scale."
                self.sleep(STEP)
                began = self.clock()
                if not self.hold(VISIT, scale):
                    return "Measurement stopped. Try again on foot with menus closed and the render scale unchanged."
                visits.append([scale, began + LOST, self.clock(), self.drawn()])
        finally:
            now = share(self.ask("vr", "status")) if self.going() else None
            if now == second:  # any other is one that he picked himself meanwhile
                now = first if self.ask("panel", "set", KEY, str(first)).get("ok") is True else None
            if now is not None:  # else `put_back` does it after the session
                (self.lab / MARKER).unlink(missing_ok=True)
        saves.write_atomic(self.lab / RESULT, json.dumps({"run": self.run, "visits": visits}))
        return "Measurement complete. Close the game to see the results here."


def put_back(lab):
    """After the session has brought its settings home: the scale of a check that something cut short."""
    try:
        marker = json.loads((lab / MARKER).read_text(encoding="utf-8"))
        kept = json.loads((lab / "fit.json").read_text(encoding="utf-8"))
        if fit.values(kept).get(marker["key"]) == marker["tried"]:
            fit.change(lab / "fit.json", kept, marker["key"], marker["value"])
        (lab / MARKER).unlink(missing_ok=True)
    except (OSError, ValueError, KeyError, TypeError):
        pass


def visits(lab):
    """(run, [(scale, pixels drawn or None, rows of advice.rows)]) of the last whole check, or None."""
    try:
        said = json.loads((lab / RESULT).read_text(encoding="utf-8"))
        with (lab / "evidence" / "game" / said["run"] / "headset.jsonl").open(encoding="utf-8", errors="replace") as lines:
            found = [row for row in advice.rows(lines) if row.key and row.hz and row.pairs]
        out = []
        for scale, began, ended, drawn in said["visits"]:
            here = [row for row in found if began <= row.at <= ended and row.key[2] == scale]
            if len(here) < FEWEST:
                return None
            out.append((scale, drawn and drawn[0] * drawn[1], here))
        return (said["run"], out) if len(out) == 4 else None
    except (OSError, ValueError, KeyError, TypeError, IndexError):
        return None


def growth(found):
    """(least, most) share of the card's work that grew with the pixels drawn, from `visits`, or None when it cannot tell: the card had
    room to spare, the size did not change, the clock is not known, or the halves say too different things, for then the place changed too.
    With room to spare the load does not tell the work: on 24 December 2026 it rose by 3 % for 56 % more pixels, at the same clock."""
    spent = []
    for _, pixels, rows in found:
        if not pixels or not all(row.mhz for row in rows) or sum(row.busy for row in rows) < FULL * len(rows):
            return None
        spent.append((pixels, sum(row.busy * row.mhz / row.pairs for row in rows) / len(rows)))
    (small, a), (large, b), (large_too, c), (small_too, d) = spent
    more = large / small - 1
    if (small, large) != (small_too, large_too) or not more or min(a, d) <= 0:
        return None
    parts = sorted(((b / a - 1) / more, (c / d - 1) / more))
    return (max(parts[0], .05), min(max(parts[1], SEEN), 1.0)) if parts[0] > 0 and parts[1] - parts[0] <= .4 else None


def learned(lab):
    """What the last whole check says, for the page and for the rule: the pairs that both scales gave there, and `growth`; or None."""
    if not (known := visits(lab)):
        return None
    run, found = known
    first = found[0][2][0]
    mode, need = first.key[0], first.target
    if mode not in ("mod", "none") or any((row.key[0], row.hz, row.target) != (mode, first.hz, need)
                                          for _, _, rows in found for row in rows):
        return None
    mean = lambda *which: min(round(sum(row.pairs for n in which for row in found[n][2]) / sum(len(found[n][2]) for n in which)), round(need))
    return {"mode": mode, "day": run[:8], "first": found[0][0], "second": found[1][0], "at_first": mean(0, 3), "at_second": mean(1, 2), "target": round(need),
            "growth": growth(found)}
