"""What the gestures and signs of 24 December 2026 cost while nobody uses them: with all that start on, without, without, with, in one opening.
With DS2VR_TRIAL_BASE=1 the same stretches four times on a build that has none of them, for what stays when all of them are off."""
import os
import re
import statistics
from pathlib import Path

from card_time import CardTime, spent
from one_eye_share import glance

ROW = re.compile(r'\{"(idea\.\w+)", (\d)(?:, kRow)?\}')
PACE, MORE = 29.5, .5             # pairs a second in all, and the milliseconds a pair may cost more. Set before the first run
JUDGED = "card", "camera"         # the card, and the game's thread that places the camera of a pair. The mod lists the twelve busiest threads,
                                  # and neither the one that shows a pair nor the headset's own was among them on 25 December 2026


def rows_of_ideas(root=Path(__file__).resolve().parents[1]):
    """{name: how it starts}, from the table that the mod is built from."""
    return dict(ROW.findall((root / "src/core/ideas.h").read_text(encoding="utf-8")))


def cost(stage):
    base = bool(os.environ.get("DS2VR_TRIAL_BASE"))
    ideas, meter, rows, game = {} if base else rows_of_ideas(), CardTime(), {}, stage.state().get("pid")
    buzz = stage.ask("panel").get("fit", {}).get("watch_buzz", 1)
    status, work = lambda: stage.ask("vr", "status"), lambda: stage.ask("threads").get("threads") or {}

    def turn_all(on):
        for name, starts in ideas.items():
            if not stage.ask("set", name, starts if on else "0").get("ok"): stage.unknown(f"this build has no {name}")
        if ideas: stage.ask("panel", "set", "watch_buzz", str(buzz) if on else "0")

    def part(name, seconds, moves=False):
        """One stretch, from half a second after it began. The processor's time is that of each busy thread of the game, by its number."""
        began, first = stage.clock(), None
        while (t := stage.clock() - began) < seconds + .5:
            if moves: stage.sim_sample(f"head pose 0 1.7 0 {glance(t):.2f} 0 0")
            if first is None and t >= .5: work(); first, a, since = status(), meter.read(), stage.clock()
            stage.pause(.01 if moves else .1)
        cores, b, took, last = work(), meter.read(), stage.clock() - since, status()
        pairs = max(1, last["pairs"] - first["pairs"])
        card = sum(ms for (pid, _, engine), ms in spent(a, b).items() if pid == game and engine in ("3D", "Compute")) if a[0] and b[0] else 0
        each = lambda share: round(10 * share * took / pairs, 2)  # a share of one core in percent, as milliseconds a pair
        threads = {f"{words} {number}": each(share) for number, words, share in cores.get("busiest", ())}
        marked = {word: sum(ms for words, ms in threads.items() if words.startswith(word + " ")) for word in ("camera", "present")}
        rows[name] = {"per_s": round(pairs / took, 1), "card": round(card / pairs, 2), "all threads": each(100 * cores.get("cores", 0)), **marked, "threads": threads}
        stage.note(rows=rows)

    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    stage.hands(), stage.ask("vr", "share", "80")
    try:
        for number, on in enumerate((True, False, False, True), 1):
            name = f"base{number}" if base else f"{'with' if on else 'none'}{number}"
            turn_all(on), stage.head(), stage.pause(1.5)
            part(f"{name} still", 5), part(f"{name} looks", 5, True)
            for way in (1, -1): stage.stick(0, way), part(f"{name} walk{way:+}", 3, True)
            stage.stick(0, 0)
    finally:
        stage.stick(0, 0), turn_all(True), stage.ask("vr", "share", "auto"), stage.neutral()
    mean = lambda first, key: statistics.fmean(row[key] for name, row in rows.items() if name.startswith(first))
    halves = [("base1", "base4"), ("base2", "base3")] if base else [("with1", "with4"), ("none2", "none3")]
    keys = (*JUDGED, "all threads")
    stage.note(visits={visit: {key: round(mean(visit, key), 2) for key in keys} for pair in halves for visit in pair}, on=[name for name, starts in ideas.items() if starts == "1"])
    if not all(row[key] for row in rows.values() for key in keys): stage.unknown("the card's clock or that of the game's threads was not read")
    more = {key: round((sum(mean(visit, key) for visit in halves[0]) - sum(mean(visit, key) for visit in halves[1])) / 2, 2) for key in keys}
    spread = {key: round(max(abs(mean(one, key) - mean(two, key)) for one, two in halves) / 2, 2) for key in keys}
    stage.note(more=more, spread=spread)
    stage.expect(all(row["per_s"] >= PACE for row in rows.values()), f"{PACE} pairs a second in all: " + ", ".join(f"{name} {row['per_s']}" for name, row in rows.items()))
    if any(spread[key] > MORE for key in JUDGED): stage.unknown(f"the visits differ among themselves by more than what is judged: {spread}")
    for key in JUDGED: stage.expect(more[key] <= MORE, f"{key}: {more[key]:+} ms a pair with them, at most {MORE:+} (spread {spread[key]}, all threads {more['all threads']:+} with {spread['all threads']})")
