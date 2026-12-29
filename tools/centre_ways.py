"""What lab/trials/centreways.py does: each way to a sharper middle (render/middle_ways.h) in one eye, today's picture in the other, at the same
moment. The two eyes then change places, twice in the other order. So neither the light, nor the wind, nor what each eye sees counts: a reader takes
half of the difference between the two places. `none` has today's picture in both eyes and says how far such a reading can be trusted."""
import os

from one_eye_share import burst
from picture_forms import FIRST, HIS, LENS, as_he_sees

SWITCHES = {"on": "middle.on", "strength": "middle.strength", "plants": "middle.plants", "trees": "middle.trees", "lean": "picture.lean"}
STILL = MOVING = "none;on=1"
START = {"picture.form": FIRST, "middle.plants": "1", "picture.lean": "1", "own.quads": "1"}  # what an opening starts with, the rest is 0
ROW = (1290, 1380)                  # of an eye in a row of pictures that keeps the headset's rhythm. Half as large as he sees them: detail that is
                                    # too fine for that flickers there and not before his eyes. DS2VR_TRIAL_FULL=1 has shorter rows as large as he sees
LOOKS = {"far": (30, 5), "near": (75, -20), "trees": (6, 20)}  # yaw and pitch: in open-ground shrubs and rock are in the middle, a slope of grass, and trees
SETTLES = 8                         # seconds
SPEED = 8                           # degrees a second of a slow look around


def ways(text):
    """[(name, {switch: value})] of `none;on=1`."""
    found = []
    for one in text.split(";"):
        asked = {} if one == "none" else dict(part.split("=") for part in one.split(","))
        if unknown := set(asked) - set(SWITCHES): raise ValueError(f"no such way to a sharper middle: {sorted(unknown)}")
        found.append((one.replace("=", "").replace(",", "-").replace(".", ""), {SWITCHES[key]: value for key, value in asked.items()}))
    return found


def put(stage, asked, eye, wide, now):
    """These ways in one eye, 0 the left one and 1 the right one. `wide`: the field of both, as wide as in his play. `now`: what is set already."""
    for key, value in ({key: asked.get(key, "0") for key in SWITCHES.values()} | {"own.wide": wide, "middle.eyes": str(eye + 1)}).items():
        if now.get(key, START.get(key, "0")) != value and not stage.ask("set", key, value).get("ok"): stage.unknown(f"this build has no {key}")
        now[key] = value


@as_he_sees
def run(stage):
    still, moving = ways(os.environ.get("DS2VR_TRIAL_STILL", STILL)), ways(os.environ.get("DS2VR_TRIAL_MOVING", MOVING))
    widths = os.environ.get("DS2VR_TRIAL_WIDTHS", ".09").split(",")
    turns = [int(one) for one in os.environ.get("DS2VR_TRIAL_TURNS", "3,3").split(",")]  # of the still head, and of the slow turn
    form = os.environ.get("DS2VR_TRIAL_FORM", "0")
    looks = {name: LOOKS[name] for name in os.environ.get("DS2VR_TRIAL_LOOKS", "far,near").split(",")}
    status = lambda: stage.ask("vr", "status")
    stage.picture_patience = 60  # five as large as he sees them take 14 to 21 s to be written
    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    rows, there, full = {}, {}, os.environ.get("DS2VR_TRIAL_FULL") == "1"

    def visit(name, asked, eye, wide, settle):
        """An eye whose middle has just changed its size is up to a sixth softer for some seconds, and calmer. Often that is only one of the two."""
        put(stage, asked, eye, wide, there), stage.pause(SETTLES), stage.pause(settle)
        now = status()
        rows[name] = {key: now.get(key) for key in ("own_middle", "pairs_per_second", "card_busy_percent", "turn_image", "eye_field")}
        stage.note(visits=rows)

    try:
        stage.sim(*LENS), stage.ask("vr", "share", "80"), stage.ask("set", "picture.form", form)
        stage.hands((-.3, .8, .1, 0, 0, 0), (.3, .8, .1, 0, 0, 0)), stage.head(), put(stage, {}, 0, widths[0], there), stage.pause(5)
        for turn in range(max(turns)):  # (both kinds in every turn, so that a trial cut short has some of each)
            eyes = (0, 1) if turn % 2 == 0 else (1, 0)
            for look, (yaw, pitch) in looks.items() if turn < turns[0] else ():
                stage.sim(f"head pose 0 1.7 0 {yaw} {pitch} 0"), stage.pause(1.5)
                for wide in widths:
                    for name, asked in still:
                        for eye in eyes:
                            label = f"{name}-w{wide.replace('.', '')}-e{eye}-t{turn}"
                            visit(f"still{look}-{label}", asked, eye, wide, 1.5), burst(stage, f"still{look}-{label}", 2, size=HIS)
            for name, asked in moving if turn < turns[1] else ():
                for eye in eyes:
                    label = f"{name}-e{eye}-t{turn}"
                    visit(label, asked, eye, widths[-1], 1.2)
                    for look, (yaw, pitch) in looks.items():
                        stage.sim(f"head pose 0 1.7 0 {yaw - SPEED} {pitch} 0"), stage.pause(.1)
                        stage.sim(f"head orbit {SPEED} 6000"), stage.pause(.8)
                        if full: burst(stage, f"slow{look}-{label}", 5, size=HIS)
                        else: burst(stage, f"slow{look}-{label}", 9, size=ROW)
        failed = status().get("xr_failures", 0)
    finally:
        for key in (*SWITCHES.values(), "own.wide", "middle.eyes", "picture.form"): stage.ask("set", key, START.get(key, "0"))
        stage.ask("vr", "share", "auto"), stage.sim("fov profile")
    stage.expect(not failed, "no frame of the headset failed")
    stage.expect(all(str(row["own_middle"]).startswith("made") for row in rows.values()), "every visit has its middles")
