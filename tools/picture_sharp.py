"""What lab/trials/picturesharp.py does. The pictures are compared afterwards: this says only that each was made in time, and what it took."""
import math
import os
import re

import gpu_meter
from one_eye_share import burst, collect, order, starts, switches, weighed
import picture_forms
from stage import REST
from picture_forms import FIRST, HIS, LENS

USUAL, VISITS = "4@80,4@100", 2
KEYS = picture_forms.KEYS + ("picture_whole", "one_eye_card_us", "one_eye_wide")
COUNTS = picture_forms.COUNTS + ("one_eye_larger_anew",)


def asked(text):
    """[(name, form, percent, settings)] of `4@80,2@100+own.steps=0,2@auto`: what is set for that picture alone, and `auto` for the size that the mod finds."""
    found = [re.fullmatch(r"(\d+)@(\d+|auto)((?:\+[a-z.]+=[\d.]+)*)", one) for one in text.split(",")]
    if not all(found): raise ValueError(f"DS2VR_TRIAL_FORMS is form@percent, with commas between, not {text!r}")
    each = [(form, percent, dict(one.split("=") for one in more.split("+")[1:])) for form, percent, more in (one.groups() for one in found)]
    return [(f"form{form}at{percent}" + "".join(f"-{key.split('.')[-1]}{value}" for key, value in more.items()), form, percent, more) for form, percent, more in each]


HANDS, WEIGHED = 1.9, 6  # radians a second of the hands' way to and fro, and the seconds in which the card's work is read


def swaying(t):
    return [f"head pose {.01 * math.sin(1.7 * t):.5f} {1.7 + .004 * math.sin(2.3 * t):.5f} 0 {math.sin(1.3 * t):.4f} {.6 * math.sin(1.1 * t):.4f} 0",
            *(f"hand {side} grip pose {pose[0] + .01 * math.sin(HANDS * t):.5f} {' '.join(map(str, pose[1:]))}" for side, pose in REST.items())]


def alive(stage, since, seconds, name=None, turning=False):
    """A head and a hand that never rest, as those of a player who stands: 1 cm and 1 degree to each side, 2 cm a second at most. With a name, three refreshes of it,
    from when the hands go fastest, or are `turning`: a glove that goes slower is sharper by itself, so each form has to be taken at the same place of its way."""
    began, tag, until = stage.clock(), None, seconds
    place = lambda t: math.floor(HANDS * t / math.pi - .5 * turning)
    last = None
    while (now := stage.clock()) - began < until or (name and tag is None):
        t = now - since
        stage.sim_sample(*swaying(t))
        if name and tag is None and now - began > .5 and last not in (None, place(t)): tag, until = order(stage, name, 3, HIS), max(seconds, now - began + .5)
        last = place(t)
        stage.pause(.01)
    if name: collect(stage, name, tag, 3)


def run(stage):
    lives = os.environ.get("DS2VR_TRIAL_ALIVE") == "1"
    floor = os.environ.get("DS2VR_TRIAL_PART") == "floor"
    detail = floor or os.environ.get("DS2VR_TRIAL_PART") == "detail"
    angle = os.environ.get("DS2VR_TRIAL_PITCH") or ("-25" if floor else "0")
    if not re.fullmatch(r"-?\d{1,2}", angle) or not -90 <= int(angle) <= 90:
        stage.unknown("use a fixed pitch in degrees from -90 to 90")
    pitch = int(angle)
    if lives and (floor or pitch): stage.unknown("a fixed look is incompatible with ALIVE")
    since = stage.clock()
    rest = (lambda seconds: alive(stage, since, seconds)) if lives else stage.pause
    status, rows = lambda: stage.ask("vr", "status"), {}
    pictures = asked(os.environ.get("DS2VR_TRIAL_FORMS", "3@80,2@80" if floor else USUAL))
    if floor:
        if pitch >= 0 or len(pictures) != 2 or len({p[0] for p in pictures}) != 2 or any(p[2] == "auto" or p[3] for p in pictures):
            stage.unknown("the floor needs a downward view and two distinct form@percent settings with fixed sizes")
        stage.note(floor_photo={"pitch": pitch, "rate_judged": False})
    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    if detail and any(form not in ("2", "3", "4") or (share != "auto" and not 80 <= int(share) <= 100) for _, form, share, _ in pictures):
        stage.unknown("use form 2, 3 or 4 at 80 to 100 percent, or auto")

    def sample():
        if detail: memory.append(gpu_meter.held(stage))
        return status()

    stage.sim(*LENS)
    if pitch: stage.head(0, pitch)
    else: stage.head()
    stage.pause(3)
    faults = {key: status().get(key, 0) for key in ("xr_failures", "one_eye_skipped")}
    changed = switches(stage)
    usual = starts(stage, {key for *_, more in pictures for key in more})
    try:
        for turn in range(1, VISITS + 1):
            for name, form, percent, more in (reversed(pictures) if detail and turn % 2 == 0 else pictures):
                memory = []
                if detail: memory.append(gpu_meter.held(stage))
                for key, value in (usual | more).items():
                    if not stage.ask("set", key, value).get("ok"): stage.unknown(f"this build has no {key}")
                if not (stage.ask("set", "picture.form", form).get("ok") and stage.ask("vr", "share", percent).get("ok")): stage.unknown("this build has no forms of the picture")
                if detail:
                    for _ in range(15):
                        rest(.4)
                        memory.append(gpu_meter.held(stage))
                else: rest(6)  # DLSS starts anew, and the made eye needs a picture of both
                seen, cost = weighed(stage, sample, WEIGHED, (lambda _: swaying(stage.clock() - since)) if lives else None)
                before, after = seen[0], seen[-1]
                rows[f"{name}_{turn}"] = {key: after.get(key) for key in KEYS} | {key: after.get(key, 0) - before.get(key, 0) for key in COUNTS} | {
                    "asked": form, "mip_extra": stage.ask("post").get("mip_extra"), "failed_so_far": {key: after.get(key, 0) - was for key, was in faults.items()}} | cost
                if detail:
                    row = rows[f"{name}_{turn}"]
                    row.update(card_mb=max(memory), sharpness_percent=after.get("sharpness_percent"), own_pace=after.get("own_pace"))
                    stage.note(visits=rows)
                    if floor and (row["pairs"] <= 0 or any(s.get("sharpness_percent") != 0 or
                            s.get("eye_percent") != int(percent) for s in seen)):
                        stage.unknown("the floor requires fresh pairs at the fixed scale with the filter off")
                    if form == "2" and (row["one_eye_both"] or row["one_eye_single"] < .95 * row["pairs"] or
                                        any(not s.get("one_eye") or not str(s.get("own_middle")).startswith("made: what each eye is shown") for s in seen)):
                        stage.unknown(f"One eye fell back during {name}: {after.get('picture_whole')}")
                    if form == "3" and any(not str(s.get("own_middle")).startswith("made: the whole eye") for s in seen):
                        stage.unknown(f"the larger eyes fell back during {name}")
                    if any(v.get("picture_form") != {"2": "one_eye", "3": "whole", "4": "sharp"}[form] or not v.get("own_frames") for v in seen):
                        stage.unknown(f"the requested form was not active throughout {name}")
                else: stage.note(visits=rows)
                stage.expect(percent == "auto" or abs(after["eye_percent"] - int(percent)) < 1, f"{name} is drawn at {percent} %: {after['eye_percent']}")
                alive(stage, since, 1.2, f"{name}_{turn}", turn % 2 == 0) if lives else burst(stage, f"{name}_{turn}", 3, size=HIS)
                if detail: gpu_meter.held(stage)
    finally:
        for key, value in usual.items(): stage.ask("set", key, value)
        stage.ask("set", "picture.form", FIRST), stage.ask("vr", "share", "auto"), stage.sim("fov profile"), stage.neutral()
    if float(changed.get("own.across", 0)):
        stage.expect(any(row["one_eye_wide"] for row in rows.values()), f"the eye drawn alone is wider than its tile: { {name: row['one_eye_wide'] for name, row in rows.items()} }")
    # A size that a trial holds, a card without time or a DLSS that refused leaves the eye as wide as its tile, and then two equal pictures are compared.
    if tiles := [name for name, row in rows.items() if "-across1" in name and not row["one_eye_wide"]]: stage.unknown(f"the eye drawn alone did not get wider, which says nothing of own.across: {tiles}")
    failed = {key: status().get(key, 0) - was for key, was in faults.items()}
    # The pictures at full size hold the card up, and a pair or two can be skipped while they are kept. None may be while a visit is measured.
    skipped = {name: row["one_eye_skipped"] for name, row in rows.items() if row["one_eye_skipped"]}
    stage.expect(not failed["xr_failures"] and not skipped, f"nothing failed: {failed}, skipped while measured: {skipped}")
    begun = {name: row["one_eye_larger_anew"] for name, row in rows.items() if row["one_eye_larger_anew"]}
    stage.expect(not begun, f"the larger DLSS goes on from pair to pair, for one that begins anew leaves grain that counts as fine detail: {begun}")
    if not floor:
        stage.expect(all(row["per_s"] >= 29 for row in rows.values()), "30 pairs a second in all: " + ", ".join(f"{name} {row['per_s']}" for name, row in rows.items()))
