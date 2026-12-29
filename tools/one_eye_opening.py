"""What lab/trials/oneeyestart.py does: an opening whose picture is one eye from the start. What it leaves of the card, second by second, over loads
in the middle of it, on a card that others keep busy, and after a visit to every other form, whose DLSS memory never comes back."""
import os

import gpu_meter
from one_eye_share import switches
from picture_forms import FIRST
from scene_trip import trip

CARD, LEAST, PACE = 15600, 600, 29  # MB of the whole card at most, MB free at least (kRoomToStay of src/ds2/picture_form.h), pairs a second
PLACES = "field-04,slope-2"         # DS2VR_TRIAL_WAY names others
KEYS = ("one_eye", "one_eye_single", "one_eye_both", "pairs", "pairs_per_second", "eye_percent", "picture_form", "card_busy_percent", "one_eye_wide")


def run(stage):
    rows, status = [], lambda: stage.ask("vr", "status")

    def now(step):
        vr = status()
        whole, memory, store = (vr.get(key) or {} for key in ("picture_whole", "game_memory", "texture_store"))
        rows.append({"step": step, "t": round(stage.clock(), 1), "card_mb": (gpu_meter.meter.read() or {}).get("used_mb", 0), **{key: vr.get(key) for key in KEYS},
                     **{key: whole.get(key) for key in ("free_mb", "needs_mb", "why")}, **{key: store.get(key) for key in ("most_mb", "kept_mb", "reserve")},
                     **{key: memory.get(key) for key in ("used_mb", "budget_mb", "over_budget", "crowded", "others_draw_percent", "paging_percent")}})
        stage.note(seconds=rows)
        return rows[-1]

    def watch(step, seconds):
        """A row a second. The pace is that of the last six."""
        for _ in range(seconds): stage.pause(1), now(step)
        first, last = rows[-min(7, len(rows))], rows[-1]
        return round((last["pairs"] - first["pairs"]) / max(.1, last["t"] - first["t"]), 1)

    def choose(form): stage.ask("set", "picture.form", str(form)).get("ok") or stage.unknown("this build has no forms of the picture")

    def alone(step, seconds=40):
        """One eye is there again, by itself."""
        was = status().get("one_eye_single", 0)
        stage.pause(.5)
        stage.expect(stage.until(f"one eye is drawn, {step}", lambda: now(step)["one_eye"] and rows[-1]["one_eye_single"] > was + 5, seconds), f"one eye is drawn, {step}: {rows[-1]}")

    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    pace, over = {}, status().get("game_memory", {}).get("over_budget", 0)
    stage.head(), now("before")
    switches(stage)
    try:
        choose(2), alone("at the start"), watch("start", 14)
        for place in os.environ.get("DS2VR_TRIAL_WAY", PLACES).split(","):
            trip(stage, place), alone(f"after the load of {place}")
            pace[place] = watch(place, 12)
        if not stage.ask("set", "card.others", "70").get("ok"): stage.unknown("this build cannot be told that the card is busy")
        stage.expect(stage.until("today's picture on a card that others keep busy", lambda: not now("crowded")["one_eye"], 12), "a crowded card takes the picture back to today's")
        watch("crowded", 3), stage.ask("set", "card.others", "0"), alone("once the card is free again", 60)
        for form in (4, 3, 0): choose(form), watch(f"form {form}", 12)
        choose(2), alone("after every other form"), watch("last", 12)
        trip(stage, "slope-2"), alone("after a load behind every other form")
        pace["last"] = watch("last load", 12)
    finally:
        stage.ask("set", "card.others", "0"), stage.ask("set", "picture.form", FIRST), stage.neutral()
    mine = [row for row in rows if row["one_eye"] and row["free_mb"]]
    least, most = min(row["free_mb"] for row in mine), max(row["card_mb"] for row in rows)
    stage.note(least_free_mb=least, most_card_mb=most, pace=pace)
    stage.expect(most <= CARD, f"the whole card holds {most} MB at most, {CARD} are allowed")
    stage.expect(least >= LEAST, f"with one eye {least} MB stay free at least, {LEAST} are asked for")
    stage.expect(status().get("game_memory", {}).get("over_budget", 0) == over, "the game was never over what Windows grants it")
    stage.expect(all(one >= PACE for one in pace.values()), f"{PACE} pairs a second after each load: {pace}")
