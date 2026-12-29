"""What lab/trials/picturewhole.py does: the form that makes the whole of each eye larger (ds2/picture_form.h) beside the crisper middle. The pictures are
compared afterwards; this says that each was made in time, also in fast looks around, and what it took of the card and gave back."""
import os
import subprocess

import gpu_meter
from one_eye_share import burst, glance
from picture_forms import COUNTS, FIRST, FORMS, HIS, KEYS, as_he_sees

# MB more than with the crisper middle at the first visit, MB more at any later one, pairs a second. What stays behind is DLSS's own, which never comes
# back while the game runs: it is written down. Set on 24 December after the first runs had shown the price.
PRICE, AGAIN, PACE = 700, 100, 29.5
SHARP = FORMS["sharp"]
STEP, FULL = 128, 15560             # MB of card memory that another program takes at a time, and what the whole card may hold with it, of 16,376
RESTS = 22                          # seconds in a form before its memory is read: what the other one held goes back after ten


@as_he_sees
def run(stage):
    status, rows, memory = lambda: stage.ask("vr", "status"), {}, {}

    def used(name, since):
        """The middle one of nine readings, a second apart: it swings while the scene comes in."""
        stage.pause(max(0, RESTS - (stage.clock() - since)))
        seen = []
        for _ in range(9): seen.append((status().get("game_memory") or {}).get("used_mb") or 0), stage.pause(1)
        memory[name] = sorted(seen)[4]
        stage.note(visits=rows, memory=memory)

    def measured(name, seconds, looks=False):
        before, began = status(), stage.clock()
        while (t := stage.clock() - began) < seconds:
            if looks: stage.sim_sample(f"head pose 0 1.7 0 {glance(t):.2f} 0 0")
            stage.pause(.01 if looks else .1)
        after, took = status(), stage.clock() - began
        rows[name] = {key: after.get(key) for key in KEYS} | {key: after.get(key, 0) - before.get(key, 0) for key in COUNTS} | {"per_s": round((after["pairs"] - before["pairs"]) / took, 1)}
        stage.note(visits=rows)

    def visit(form, number, turn):
        """Every visit takes the same pictures: the last ones say how much the capture itself holds of the card."""
        began = stage.clock()
        if not stage.ask("set", "picture.form", str(number)).get("ok"): stage.unknown("this build has no forms of the picture")
        stage.pause(6), measured(f"{form}_{turn}", 4), burst(stage, f"{form}_{turn}", 3, size=HIS)
        measured(f"{form}_{turn}_looks", 8, True), stage.head(), burst(stage, f"{form}_{turn}_after", 3, part=2)
        return began

    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    stage.head(), stage.pause(3)
    faults = {key: status().get(key, 0) for key in ("xr_failures", "one_eye_skipped")}
    stage.ask("vr", "share", "80")
    try:
        used("start", visit("sharp", SHARP, 1))
        used("whole", visit("whole", 3, 1))
        used("back", visit("sharp", SHARP, 2))
        used("again", visit("whole", 3, 2))
    finally:
        stage.ask("set", "picture.form", FIRST), stage.ask("vr", "share", "auto"), stage.neutral()
    price, left, more = memory["whole"] - memory["start"], memory["back"] - memory["start"], memory["again"] - memory["whole"]
    larger = {name: str(row["own_middle"]).startswith("made: the whole eye") for name, row in rows.items()}
    stage.expect(all(seen == name.startswith("whole") for name, seen in larger.items()), f"the whole of each eye is larger in its form alone: {larger}")
    stage.expect(all(status().get(key, 0) == was for key, was in faults.items()) and not any(row["one_eye_single"] for row in rows.values()), "nothing failed, and both eyes were drawn")
    stage.expect(all(row["per_s"] >= PACE for row in rows.values()), f"{PACE} pairs a second in all: " + ", ".join(f"{name} {row['per_s']}" for name, row in rows.items()))
    stage.expect(price <= PRICE, f"it takes {price} MB more of the card, at most {PRICE}")
    stage.note(visits=rows, memory=memory | {"price": price, "stays": left})
    stage.expect(more <= AGAIN, f"the second visit takes {more} MB more than the first, at most {AGAIN}")


def returns(stage, back=(1500, 1120), full=(880, 620), refused=(1080, 620)):
    """The larger eyes come back while the card is fuller than a first visit would allow. When it fills up under them they go, and the picture is
    that of the crisper middle: its middles, its pace, and no more memory than when that is chosen. A card too full is refused with its reason,
    and they come by themselves once there is room (issue 180). `back`, `full` and `refused`: MB that the game still has then, less than the first
    and at least the second. The rule asks for 1700 at the first visit, 1100 at a later one, and lets go under 900 (ds2/picture_form.h)."""
    if not (program := os.environ.get("DS2VR_TRIAL_FILL")): stage.broken("DS2VR_TRIAL_FILL names no program that takes card memory")
    fillers, seen = [], []

    def now(name=""):
        vr = stage.ask("vr", "status")
        said = vr.get("picture_whole") or stage.unknown("this build does not tell how the larger eyes stand")
        row = {"step": name, **said, "middle": vr.get("own_middle"), "card_mb": (gpu_meter.meter.read() or {}).get("used_mb", 0), "game_mb": (vr.get("game_memory") or {}).get("used_mb") or 0, "pairs": vr["pairs"], "t": round(stage.clock(), 1)}
        if name: seen.append(row), stage.note(steps=seen)
        return row

    def choose(number, seconds):
        stage.ask("set", "picture.form", str(number)), stage.pause(seconds)

    def fill(under, over):
        """Until the game has between `over` and `under` MB left. What it may still take falls faster than the card fills, by about 240 MB for
        one bite of 128 on 25 December 2026, so a bite too large is taken back and halved."""
        bite = STEP
        while not over <= (row := now())["free_mb"] < under:
            if row["free_mb"] < over:
                if not fillers or bite < 16: stage.unknown(f"the game has only {row['free_mb']} MB left, {over} were wanted")
                fillers.pop().kill(), stage.pause(2.4)
                bite //= 2
                continue
            if row["card_mb"] + bite > FULL: stage.unknown(f"the card holds {row['card_mb']} MB and the game still has {row['free_mb']} left")
            fillers.append(subprocess.Popen([program, str(bite), "400"], stdout=subprocess.DEVNULL)), stage.pause(1.2)

    larger = lambda row: row["on"] and str(row["middle"]).startswith("made: the whole eye")

    def pace(name):
        """Pairs a second over eight seconds, and a picture of them."""
        first = now()
        stage.pause(8)
        last = now(name)
        burst(stage, name, 3, size=HIS)
        stage.expect((is_ := (last["pairs"] - first["pairs"]) / (last["t"] - first["t"])) >= PACE, f"{PACE} pairs a second in {name}: {is_:.1f}")
        return last

    def crowd():
        """Until they went. The game gives textures back meanwhile, so it takes more than one turn."""
        for _ in range(12):
            fill(*full)
            for _ in range(5):
                stage.pause(1)
                if not larger(now()): return
        stage.unknown("the game made room each time, and the larger eyes stayed")

    try:
        stage.head(), choose(SHARP, 3), choose(3, 8)
        stage.expect(larger(row := now("first")), f"the first visit has the larger eyes: {row}")
        choose(SHARP, 14), now("away")
        fill(*back)
        choose(3, 6)
        stage.expect(larger(row := now("back")) and row["held_by_dlss"], f"they come back on a card too full for a first visit: {row}")
        stage.expect(larger(row := pace("stays")), f"and they stay: {row}")
        crowd(), stage.pause(12)
        row = pace("ended")
        stage.expect(row["asked"] and row["refused"] and row["why"] and row["middle"] == "made", f"under a card that is full they go, with the reason, and the middles are there: {row}")
        choose(SHARP, 14)
        chosen = pace("sharp")
        stage.expect(chosen["middle"] == "made" and abs(more := row["game_mb"] - chosen["game_mb"]) <= AGAIN, f"the crisper middle that he chooses is the same: {more} MB apart, at most {AGAIN}")
        fill(*refused), choose(3, 5)
        row = now("refused")
        stage.expect(row["asked"] and row["refused"] and not larger(row) and row["why"] and row["free_mb"] < row["needs_mb"], f"a card too full is refused, with the reason: {row}")
        for one in fillers[-4:]: one.kill()
        stage.until("they come by themselves once there is room", lambda: larger(now()), 20)
        now("alone")
    finally:
        for one in fillers: one.kill()
        stage.ask("set", "picture.form", FIRST), stage.neutral()
