"""What lab/trials/oneeyefaults.py does and writes down. The pictures are read afterwards."""
import json
import os
import re
import shutil

from one_eye_share import single_view, starts

KEYS = ("one_eye_single", "one_eye_both", "one_eye_why", "pairs", "own_made", "eye_width", "eye_height", "state", "own_card_us", "own_steps_us", "one_eye_card_us")
HELD = (.17, 1.42, -.42, 0, 70, 0)


def surfaces(stage, part):
    """Two eyes of the same moving body at the opening settings. Inspect afterwards. Never time a capture."""
    import math
    import gpu_meter
    from contextlib import ExitStack
    from one_eye_share import collect, order
    from one_eye_steady import PARKED, copy_only, position, playable
    from picture_forms import LENS
    from terminal_trial import APPROACH, interior_approach

    scene = stage.context.get("scene")
    board = scene == "open-ground"
    form, scale = os.environ.get("DS2VR_TRIAL_FORM", "2"), os.environ.get("DS2VR_TRIAL_SCALE", "80")
    if form not in ("2", "4") or scale not in ("80", "100"):
        stage.unknown("open in Performance or Balanced at the requested scale")
    single = form == "2"
    calibrated = part == "calibrated"
    if calibrated and form != "2":
        stage.unknown("arm history requires an active single view")
    if not board and (scene not in ("field-07", "interior") or part != "surfaces"):
        stage.unknown("start on the parked board or facing a terminal")
    copy_only(stage, board)
    rows = {}

    def known(vr):
        hands = vr.get("one_eye_limbs") or {}
        return hands.get("arms", -1) >= 0 and hands.get("body", -1) >= 0 and hands.get("seen", 0) >= 24

    def room():
        mb = gpu_meter.held(stage)
        if not 0 < mb < gpu_meter.MOST:
            stage.unknown("no current whole-card reading")
        return mb

    def sample(approach=False):
        vr = stage.ask("vr", "status")
        if vr.get("state") != "eyes" or not vr.get("first_person") or vr.get("panel"):
            stage.unknown("need first-person stereo with no panel")
        if single:
            playable(stage, vr, scale)
            if vr.get("views_sent", 1) != 1:
                stage.unknown("Performance needs a single view")
        elif (vr.get("picture_form") != "sharp" or vr.get("one_eye") or not vr.get("own_frames")
              or vr.get("views_sent") != 2 or "two_view_pairs" not in vr or vr.get("pair_limit_hz") != 30
              or vr.get("own_pace") != "the mod's" or vr.get("sharpness_percent") != 0
              or vr.get("eye_percent") != int(scale) or vr.get("own_middle") != "made"
              or (vr.get("eye_width"), vr.get("eye_height")) != (1792, 2016)
              or abs(vr.get("display_period_ns", 0) - 11_111_111) > 100_000):
            stage.unknown("Balanced needs two views and the same size, filter and cadence")
        if not board and not approach and vr.get("ride_offer") not in ("terminal_tap", "terminal_hold"):
            stage.unknown("no terminal offered at this spot")
        return vr

    def record(name, lean=False, ride=False, yaw=0):
        mb = room()
        before = sample()
        if calibrated and not known(before):
            stage.unknown("the recorded wrists did not identify the arm and body updates")
        if lean:
            stage.sim(f"head to .16 1.7 0 {yaw} 0 0 480")
            stage.pause(.18)
        if ride:
            stage.sim("trigger r pull 770")  # timed even if the pictures take seconds to write
            stage.pause(.47)
            if position(stage, sample(), [], True)["rt"] != 255:
                stage.unknown("the board did not receive the timed trigger")
        found = order(stage, name, 10, (1792, 2016))  # 304 MiB with the extra frame, under the simulator's 384 MiB
        stage.pause(.15)
        after = sample()
        collect(stage, name, found, 10)
        row = {key: after[key] - before[key] for key in ("pairs", "one_eye_single", "one_eye_both", "one_eye_made", "one_eye_skipped", "xr_failures")}
        for key in ("two_view_pairs", "own_middles"):
            if key in before and key in after:
                row[key] = after[key] - before[key]
        rows[name] = row | {key: after.get(key) for key in ("picture_form", "views_sent", "eye_percent", "own_middle", "ride_offer", "picture_whole")}
        rows[name]["card_mb"] = [mb, room()]
        rows[name]["limbs"] = [s.get("one_eye_limbs") for s in (before, after)]
        stage.note(surfaces=rows)
        if calibrated and not known(after):
            stage.unknown("lost the correspondence with the arm pose")
        made = (min(row["one_eye_single"], row["one_eye_made"]) > 0 and not (row["one_eye_both"] or row.get("two_view_pairs"))
                if single else min(row["two_view_pairs"], row["own_middles"]) > 0 and not row["one_eye_single"])
        stage.expect(row["pairs"] > 0 and made and not (row["one_eye_skipped"] or row["xr_failures"]),
                     f"{name} kept drawing {'one eye and making the other' if single else 'both eyes'}")

    with ExitStack() as cleanup:
        cleanup.callback(stage.sim, "fov profile")
        cleanup.callback(stage.neutral)
        stage.neutral()
        stage.sim(*LENS)
        stage.head()
        stage.pause(5)
        room()
        if not board:
            yaw = 0
            if scene == "interior":
                if stage.context["scene_sha256"] != "ccbfebe0feedd64d7fe0d123022ad546de5242dcd02acd2b4ef6c38652e78176":
                    stage.broken("the measured approach needs the reviewed interior")
                sample(approach=True)
                menu = stage.ask("menu")
                if not menu.get("known") or not menu.get("ready") or menu.get("pages") != []:
                    stage.unknown("cannot approach through a menu")
                stage.hands()
                interior_approach(stage)
                yaw = APPROACH[-1][0]
            record("terminal")
            stage.head(x=-.16, yaw=yaw)
            stage.pause(1)
            return record("lean", lean=True, yaw=yaw)
        if not stage.ask("path", "start").get("ok"):
            stage.unknown("no path of the board")
        cleanup.callback(stage.ask, "path", "stop")
        stage.pause(.4)
        parked = position(stage, sample(), [], True)
        if math.dist(parked["root"], PARKED) > .45 or parked["rt"] != 0:
            stage.unknown("not on the parked board at the reviewed start")
        if calibrated:
            # The mod learns which arm pose a picture shows from depth at the wrists, 16 pairs later.
            # With both hands at rest the candidates overlap. Move only the tracked hands, then return them.
            stage.head(pitch=-28)
            stage.pause(.5)
            for _ in range(2):
                for x, y, z in ((.26, 1.26, -.32), (.17, 1.5, -.42)):
                    stage.sim(f"hand l to grip -{x} {y} {z} 0 70 0 360",
                              f"hand r to grip {x} {y} {z} 0 70 0 360")
                    stage.pause(.42)
            stage.hands()
            stage.pause(1)
            stage.note(arm_history=sample().get("one_eye_limbs"))
        if part == "surfaces":
            record("post")
            stage.head(x=-.16)
            stage.pause(1)
            record("trees", lean=True)
        yaw, pitch = {"shadow": (-66, -40), "overlap": (18, -52)}.get(part, (-18, -52))
        stage.head(yaw=yaw, pitch=pitch)
        stage.pause(1)
        record("parked")
        menu = stage.ask("menu")
        start = position(stage, sample(), [], True)
        if (not menu.get("known") or not menu.get("ready") or menu.get("pages") != [] or
                start["rt"] != 0 or math.dist(parked["root"], start["root"]) > .12):
            stage.unknown("not free and at rest before the board pulse")
        cleanup.callback(stage.sim, "trigger r 0")
        record("ride", ride=True)
        stage.pause(1.5)
        end = position(stage, sample(), [], True)
        travel = math.dist(start["root"][:2], end["root"][:2])
        stage.note(board_start=start, board_end=end, board_travel_m=travel)
        if end["rt"] or end["board_visit"] != start["board_visit"] or not .25 < travel <= 5:
            stage.unknown("no confirmed short ride and release")


def run(stage):
    """Light: rock in the shade with one eye, with both in the common field and with both in their own, all around. Board: his body on a ride,
    looking down. Gun: held still, then swung. Shade: his own shadow, which goes over the ground on a ride."""
    part = os.environ.get("DS2VR_TRIAL_PART", "light")
    if part in ("surfaces", "shadow", "overlap", "sleeve", "calibrated"):
        return surfaces(stage, part)
    bursts, status = {}, lambda: stage.ask("vr", "status")

    def burst(name, count, then=None):
        """Every frame the headset gets, in a row, at half its size, with the field of each in its record."""
        view, capture = stage.state()["recommendedViews"][0], stage.sim_folder / "capture"
        tag, failures, before = f"{stage.folder.name}-{name}", stage.state()["captureFailures"], status()
        stage.sim(f"capture size {view['width'] // 2} {view['height'] // 2}", f"capture tag {tag}", f"capture next {count}")
        if then: then()
        for stem in stage.arrived(capture, tag, failures, count)[0]:
            number = re.search(r"_f([0-9]+)$", stem)[1]
            for end in ("_left.png", "_right.png", ".json"): shutil.move(capture / (stem + end), stage.folder / f"{name}_f{number}{end}")
            (capture / (stem + "_sbs.png")).unlink(missing_ok=True)
        now = status()
        bursts[name] = {key: now.get(key) for key in KEYS} | {key: now.get(key, 0) - before.get(key, 0) for key in ("one_eye_single", "one_eye_both", "pairs")}
        stage.note(bursts=bursts)

    def way(single):
        if option: stage.ask("set", "own.single", str(single))

    def light():
        """On the board 2 is one eye, 1 both eyes with the common field for three seconds and with their own after it."""
        for yaw in range(0, 360, 45):
            stage.head(yaw=yaw, pitch=-8), way(2), stage.pause(1.8), burst(f"y{yaw:03}_one", 4)
            way(1), stage.pause(1.3), burst(f"y{yaw:03}_common", 4), stage.pause(3), burst(f"y{yaw:03}_own", 7)
        way(2), stage.head(pitch=-8), stage.pause(2), burst("y000_again", 4)

    def board():
        for name, single, pitch in (("both", 1, -60), ("both_low", 1, -35), ("one", 2, -60))[:3 if option else 2]:
            way(single), stage.head(pitch=pitch), stage.sim("trigger r .8"), stage.pause(1.6), burst(f"ride_{name}", 24), stage.sim("trigger r 0"), stage.pause(1.5)

    def gun():
        stage.weapon(True) or stage.unknown("the game drew no weapon")
        for single in (1, 0):
            name = "one" if single else "both"
            way(single), stage.hands(right=HELD), stage.pause(2.5), burst(f"held_{name}", 8)
            burst(f"swing_{name}", 32, then=lambda: (stage.sim("hand r to grip -.15 1.55 -.4 40 60 30 180"), stage.pause(.2), stage.sim("hand r to grip .25 1.35 -.4 -30 80 -20 180")))
        stage.weapon(False)

    def shade():
        for name, single in (("both", 1), ("one", 2))[:2 if option else 1]:
            way(single), stage.head(yaw=-30, pitch=-45), stage.pause(1.5), burst(f"stands_{name}", 5)
            stage.sim("trigger r .6"), stage.pause(.9), burst(f"shade_{name}", 24), stage.sim("trigger r 0"), stage.pause(2)

    option = single_view(stage)
    if not option and part not in ("board", "shade"): stage.unknown("this opening draws both eyes")
    initial = starts(stage, {"own.single"})["own.single"] if option else "0"
    stage.head()
    for _ in range(30 if option else 5):  # its programs come first
        stage.pause(1)
        if status().get("one_eye_made", 0) > 30: break
    try:
        {"light": light, "board": board, "gun": gun, "shade": shade}[part]()
    finally:
        way(initial), stage.sim("trigger r 0"), stage.neutral()
    stage.expect(status().get("state") == "eyes", "the view stayed up")
