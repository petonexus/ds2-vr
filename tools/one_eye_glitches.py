"""What lab/trials/oneeyeglitches.py does: single-eye artifacts observed in R40, made to happen before it
is mended. The numbers say where to look, and the pictures are read afterwards."""
import contextlib
import itertools
import json
import math
import os
import runpy

import numpy as np
from PIL import Image

import one_eye_pops
from human_ride import apart, heading
from one_eye_share import collect, order, starts, weighed, whys
from picture_forms import FIRST, HIS, LENS
from ride_case import get_off

WAYS = {"far": "step=1;step=2;single=0", "sway": "step=1;single=0", "rim": "single=1;single=0;single=1,field=1", "rain": "single=2,rain=0;single=2,rain=2", "glow": "glow=0;glow=1",
        "strokes": "single=1;single=0;single=1,field=0;single=0,form=0", "aside": "fill=0;fill=1;single=0", "minute": "single=1,room=1,empty=1;single=1,room=0,empty=0;single=0", "near": "single=1,near=1;single=1,near=0;single=0", "rest": "single=0;single=1,room=0,empty=0;single=1,room=1,empty=1",
        "full": "near=1,yield=1;near=1,yield=0;near=0", "moving": "single=0;single=2,rain=2;single=1,each=0;single=1,each=1"}  # own.* and the form of the picture, DS2VR_TRIAL_WAYS names others
YAWS = "0,45,90,135,180,225,270,315"  # where he looks, DS2VR_TRIAL_YAWS names others
TURN, FAST, ASKED = 60, 200, .2       # degrees before he looks there, degrees a second, and seconds until the pictures are asked for: the change comes four pairs after the turn
FRAMES, HALF = 32, 10                 # refreshes in a row at a fourth of his size, for the simulator refuses more, and at half of it: more took over 20 s to write beside builds
HAND = (.12, 1.38, -.42)              # before his chest, over the ground
DOWN = "hand l grip pose -0.3 0.8 0.1 0 0 0", "hand r grip pose 0.3 0.8 0.1 0 0 0"  # where nothing of an arm is seen
SWAY, PACE = 32, 5.3                  # degrees to each side and radians a second: 170 degrees a second at the fastest, as he swayed at 5:27
ASIDE, PASS = .2, .3                  # metres to each side and a second: slower than a walk, at which both eyes are drawn with an arm in view
BOTH = 150                            # degrees a second above which the mod draws both eyes, kFastTurn in ds2/one_eye.cpp
DARKER = 20                           # grey levels under what the same pixel shows in a quarter of the pictures: every other pair may have the dash
WHITE, SUN, KEPT = 228, 30, .8         # the darkest colour of a pixel of the sun, the fewest of them, and the share that has to be left of them in the other kind: 122 became 22 on 26 December
ROUND, GROWS = .1, 8                    # how much narrower or wider the sun may get for its height in the other kind: .20 on 26 December (S122/001). And seconds in which one eye finds its size
GLOWS = "glow_told", "glow_in_place", "glow_nowhere"  # what came of own.glow, in the answer to `post`
LOOK = 8                              # pictures of an arm that stay for the eye
SPEEDS = 60, 140                      # degrees a second as he turned at 9:54, and the fastest at which one eye is still drawn alone
ALONE = .85                            # of the pairs in that minute have to have one eye: 5 % had both for a head that jumped, as the simulator stalled, and 1 % for the lift
LIFTED = 40                            # pairs that the one lift of a hand in that minute may have both eyes for: 200 ms of it, 200 after, and four pairs. 324 with own.room 0
MINUTE, FULL = 60, 29.5                # seconds of slow looks, and the pairs in each that one eye has to give: three refreshes of 90 a second for one pair
CHANGE = 2                             # seconds after the lift that count for neither half of it: 200 ms of the hand, 200 after, four pairs, and the way of the size drawn
CROWDED, USUAL, KEEPS = ("vr", "share", "100"), 90, FULL / 30  # the eyes as large as a trial can hold them, and the share of the pairs that is still all of them
QUICKER = 104                          # refreshes a second of the simulator: a pair has 28.8 ms then instead of 33.3. Both eyes need 23.4 at 80 %, one 17.7 (run S027)
SUNNY = [(yaw, pitch) for pitch in (5, 35) for yaw in (0, 40, -40, 80, -80, 120, -120, 160)]  # where the sun is looked for: the game's clock goes on through the trials before
# How he moves with one eye asked for, for the simulator's own sweeps, which stand still for no answer: what is told, and the seconds until the next.
GUARD, HIT, AWAY = "0.17 1.42 -0.30 0 70 0", "0.05 1.45 -0.66 0 70 0", ("0.34 0.80 0.05 0 0 0", "0.34 0.80 -0.17 0 0 0")  # of a right hand: before him, a punch, and two places at his hip, out of view
OTHER = lambda pose: " ".join([f"{-float(pose.split()[0]):g}", *pose.split()[1:]])  # the same of the left one
LATE = (0, .225, .45, .675)  # seconds into the swing of his arms at which a burst of a walk begins
MOVES = {"walk": [(("stick l 0 1", "hand l to grip -0.17 1.47 -0.42 0 70 0 450", "hand r to grip 0.17 1.53 -0.42 0 70 0 450"), .45), (("stick l 0 1", "hand l to grip -0.17 1.53 -0.42 0 70 0 450", "hand r to grip 0.17 1.47 -0.42 0 70 0 450"), .45)],
         "punch": [((f"hand r to grip {HIT} 130",), .13), ((f"hand r to grip {GUARD} 200",), .32), ((f"hand l to grip {OTHER(HIT)} 130",), .13), ((f"hand l to grip {OTHER(GUARD)} 200",), .32)],
         "enter": [((f"hand r to grip {GUARD} 220",), .35), ((f"hand r to grip {AWAY[0]} 180",), .18), *[((f"hand r to grip {AWAY[i % 2]} 110",), .11) for i in range(1, 7)]]}
MEASURED = 4                          # seconds in which the card's time for a pair is read
HOURS, DUSK = "17.5,18,18.5,19,19.5", 150  # of the game, DS2VR_TRIAL_HOURS names others: the first whose sky has no more grey than his had is taken


def dark(pictures):
    """For each picture, how many pixels are darker than the same ones are elsewhere: the dashes beside an arm come and go with the pairs."""
    shapes = np.asarray([np.asarray(one, dtype=np.float32) for one in pictures])
    return [int(one.sum()) for one in np.quantile(shapes, .75, axis=0) - shapes > DARKER]


def spread(shape, size, op):
    """The least or the most of a square around each pixel."""
    pad = np.pad(shape, size // 2, mode="edge")
    return op(np.lib.stride_tricks.sliding_window_view(op(np.lib.stride_tricks.sliding_window_view(pad, size, 0), -1), size, 1), -1)


def crowds(mask, size):
    """How many of a square around each place are set."""
    pad = np.pad(np.pad(mask.astype(float), ((size // 2, size - 1 - size // 2),) * 2), ((1, 0), (1, 0))).cumsum(0).cumsum(1)
    return pad[size:, size:] - pad[:-size, size:] - pad[size:, :-size] + pad[:-size, :-size]


def sunlight(one):
    """The nearly white pixels of the fullest square of 24 above the middle of a picture: the sun with its glow. One where the white goes on around it, as in a cloud, does not count."""
    white = np.asarray(one.convert("RGB")).min(2)[:one.height * 7 // 12] > WHITE
    near, far = crowds(white, 24), crowds(white, 48)
    near = near * (far <= 1.2 * near)
    row, column = np.unravel_index(near.argmax(), near.shape)
    return np.pad(white, 12)[row:row + 24, column:column + 24] & bool(near.max())


def opened(paths):
    for path in paths:
        with Image.open(path) as image: yield image


def suns(pictures):
    """For each picture, how many pixels the sun has."""
    return [int(sunlight(one).sum()) for one in pictures]


def shapes(pictures):
    """For each picture, how wide the sun is for its height: 1 is round, 0 is no sun."""
    found = [np.nonzero(sunlight(one)) for one in pictures]
    return [round(float(x.std() / y.std()), 3) if len(y) and y.std() else 0 for y, x in found]


def strokes(pictures):
    """For each picture, how many pixels of its upper half are thin and dark in an even sky. Not a twig: its tree makes the place uneven, or full of them."""
    found = []
    for one in pictures:
        is_ = (whole := np.asarray(one, dtype=np.uint8))[:len(whole) // 2]
        wide, around = (11, 41) if whole.shape[1] > 2000 else (5, 21)
        sky = spread(spread(is_, wide, np.max), wide, np.min).astype(int)
        even = spread(sky, around, np.max) - spread(sky, around, np.min) < .3 * sky
        thin = (is_ < .6 * sky) & even & (sky > 28)
        crowd = np.pad(np.pad(thin.astype(float), around // 2, mode="reflect" if min(thin.shape) > around else "edge"), ((1, 0), (1, 0))).cumsum(0).cumsum(1)
        crowd = crowd[around:, around:] - crowd[:-around, around:] - crowd[around:, :-around] + crowd[:-around, :-around]
        found.append(int((thin & (crowd < .2 * around ** 2)).sum()))
    return found


@contextlib.contextmanager
def clock(stage):
    """What sets the hour of the game and gives it back at the end, from the file of the lab that DS2VR_TRIAL_CLOCK names: where the game keeps
    its clock has no place here. None without such a file. A trial that lasts some minutes goes through an evening of the game."""
    path = os.environ.get("DS2VR_TRIAL_CLOCK")
    with runpy.run_path(path)["clock"](stage) if path else contextlib.nullcontext() as put: yield put


def afoot(stage):
    """Off the parked board, where both eyes are drawn all the time: he saw the strokes on foot. Gives how far to the left what was ahead of him
    on it is now, for a yaw of the head goes by what is ahead."""
    held = stage.ask("arms").get("held") or {}
    if held.get("action") == 1: return 0
    if held.get("action") != 14 or not held.get("board"): stage.unknown(f"start on foot or on the parked board: {held.get('action')}")
    stage.ask("path", "start"), stage.pause(.5)
    ahead = lambda: heading(*stage.ask("path", "marks", "latest")["frames"][-1][14:16])
    before = ahead()
    get_off(stage), stage.pause(1)
    left = apart(ahead(), before)
    stage.ask("path", "stop"), stage.note(got_off=round(left, 1))
    return left


def standing(files):
    """Those of the pictures in which the head had come to rest."""
    looks = [json.loads(path.with_name(path.name.rsplit("_", 1)[0] + ".json").read_text(encoding="utf-8"))["head"]["ypr"] for path in files]
    return [path for path, look in zip(files, looks) if math.dist(look, looks[-1]) < .05]


def run(stage):
    sunlit, part, rows, status = {}, os.environ.get("DS2VR_TRIAL_PART", "far"), {}, lambda: stage.ask("vr", "status")
    if part not in WAYS: stage.unknown(f"no part {part}: " + ", ".join(WAYS))
    if not status().get("own_frames"): stage.unknown("this opening does not make its own frames")
    asked = one_eye_pops.ways(os.environ.get("DS2VR_TRIAL_WAYS", WAYS[part]))
    if part in ("far", "sway", "full"):  # the R42 changes of kind are the subject of these three
        asked = [(name, {"own.single": "1"} | settings) for name, settings in asked]
    stage.head(), stage.pause(1)
    foot = afoot(stage) if part == "strokes" else 0
    if part != "near":  # an arm in view asks for both eyes, and these look at what one eye makes of it
        asked = [(name, {"own.near": "0"} | settings) for name, settings in asked]
    usual = starts(stage, {key for _, settings in asked for key in settings} - {"own.form"} | {"own.single"})
    low, half = (HIS[0] // 4, HIS[1] // 4), (HIS[0] // 2, HIS[1] // 2)

    def read(name, judge, kept):
        """What `judge` says of each eye's pictures. Only those that `kept` names stay on the disk."""
        found, stay = {}, set()
        for side in ("left", "right"):
            files = standing(sorted(stage.folder.glob(f"{name}_f*_{side}.png")))
            found[side] = judge([Image.open(path).convert("L") for path in files])
            stay |= {files[i].name.rsplit("_", 1)[0] for i in kept(found[side]) if 0 <= i < len(files)}
        for path in stage.folder.glob(f"{name}_f*"):
            if path.stem.removesuffix("_left").removesuffix("_right") not in stay: path.unlink()
        return found

    def keep(name, before, **found):
        after = status()
        rows[name] = found | {key: after.get(key, 0) - before.get(key, 0) for key in ("one_eye_single", "one_eye_both", "one_eye_larger_anew", "pairs")} | {key: after.get(key) for key in ("one_eye_why", "one_eye_wide", "eye_percent")} | {"whys": whys(before, after)}
        if "one_eye_whys" in after: stage.expect(sum(rows[name]["whys"].values()) == rows[name]["one_eye_both"], "each pair with both eyes was counted for one reason")
        stage.note(rows=rows)

    def far(name):
        """A fast look to the side that ends at once. Both eyes are drawn in it, and one again a few pairs after: nothing may stand in one pair alone then."""
        for yaw in map(int, os.environ.get("DS2VR_TRIAL_YAWS", YAWS).split(",")):
            stage.sim(f"head pose 0 1.7 0 {yaw - TURN} 4 0"), stage.pause(2)
            before, began, tag = status(), stage.clock(), None
            while (t := stage.clock() - began) < TURN / FAST:
                stage.sim_sample(f"head pose 0 1.7 0 {yaw - TURN + FAST * t:.2f} 4 0"), stage.pause(.01)
                if tag is None and t >= ASKED: tag = order(stage, f"{name}_y{yaw}", FRAMES, low)
            stage.sim_sample(f"head pose 0 1.7 0 {yaw} 4 0"), collect(stage, f"{name}_y{yaw}", tag or order(stage, f"{name}_y{yaw}", FRAMES, low), FRAMES)
            found = read(f"{name}_y{yaw}", one_eye_pops.blinks, lambda rows: range((worst := rows.index(max(rows))) - 4, worst + 5))
            keep(f"{name}_y{yaw}", before, **{side: {"worst": max(one), "refreshes": sum(row[0] > one_eye_pops.FEW for row in one)} for side, one in found.items()})

    def sway(name):
        """His head goes to and fro as at 5:27 of the recording: both eyes at the fastest, one at each end. All pictures stay, for only an eye can judge them.
        On a vehicle both are drawn all the time: with single=2 the change of kind is made here, where the mod makes it on foot."""
        by_hand = name.startswith("single2")
        for yaw in os.environ.get("DS2VR_TRIAL_YAWS", YAWS).split(","):
            for turn in "ab":
                before, began, tag, kind, what = status(), stage.clock(), None, "2", f"{name}_y{yaw}{turn}"
                while (t := stage.clock() - began) < 1.9:
                    stage.sim_sample(f"head pose 0 1.7 0 {int(yaw) + SWAY * math.sin(PACE * t):.2f} 4 0"), stage.pause(.008)
                    wanted = "0" if abs(SWAY * PACE * math.cos(PACE * t)) > BOTH else "2"
                    if by_hand and wanted != kind: stage.ask("set", "own.single", kind := wanted)
                    if tag is None and t >= (1.1 if turn == "a" else 1.4): tag = order(stage, what, FRAMES, low)
                collect(stage, what, tag or order(stage, what, FRAMES, low), FRAMES), keep(what, before)

    def rim(name):
        """His arm still over the ground, straight ahead and to both sides."""
        x, y, z = HAND
        for yaw in (0, 120, 240):
            stage.sim(f"head pose 0 1.7 0 {yaw} -25 0"), stage.sim("hand r to grip " + " ".join(f"{one:.3f}" for one in turned(x, y, z, yaw)) + f" {yaw} 0 0 200"), stage.pause(2)
            before, _ = status(), stage.pause(.5)
            collect(stage, f"{name}_y{yaw}", order(stage, f"{name}_y{yaw}", HALF, half), HALF)
            keep(f"{name}_y{yaw}", before, **read(f"{name}_y{yaw}", dark, lambda _: range(LOOK)))

    def rain(name):
        """The strands as both eyes see them. Which effect they are was found on 26 December 2026 with each alone (docs/hooks, "Whether rain falls")."""
        before = status()
        stage.head(pitch=5), stage.pause(4), collect(stage, name, order(stage, name, HALF, half), HALF), keep(name, before)

    def glow(name):
        """The sun, his head at rest, while the kind changes by hand inside a third of a second: no cloud makes a light larger or smaller in that time."""
        yaw, pitch = sunny()
        stage.ask("set", "own.single", "2"), stage.pause(GROWS)
        for what, first, then in (f"{name}_one", "0", "2"), (f"{name}_both", "2", "0"):
            stage.ask("set", "own.single", first), stage.pause(3)
            before, blooms, tag = status(), stage.ask("post"), order(stage, what, FRAMES, low)
            stage.ask("set", "own.single", then), collect(stage, what, tag, FRAMES), stage.pause(.5), sized(what, before, blooms)
        # The game lays its glow over the last one without a look at the way of the head: with both eyes it may get as small in a turn, and then a jump at rest is all that is left.
        stage.ask("set", "own.single", "0"), stage.pause(1)
        before, blooms, began, tag = status(), stage.ask("post"), stage.clock(), None
        while (t := stage.clock() - began) < 3:
            stage.sim_sample(f"head pose 0 1.7 0 {yaw + 8 * math.sin(3 * t):.2f} {pitch} 0"), stage.pause(.008)
            if tag is None and t >= 1: tag = order(stage, f"{name}_turn", FRAMES, low)
        collect(stage, f"{name}_turn", tag or order(stage, f"{name}_turn", FRAMES, low), FRAMES), sized(f"{name}_turn", before, blooms)

    def sunny():
        """Looks to where both eyes see the sun well inside their pictures, and says where that is. Run S027 had it at the edge of one."""
        stage.ask("set", "own.single", "0")
        for yaw, pitch in [sunlit["at"]] if sunlit else SUNNY:
            stage.sim(f"head pose 0 1.7 0 {yaw} {pitch} 0"), stage.pause(3)
            what = f"sun_y{yaw}p{pitch}"
            collect(stage, what, order(stage, what, 2, low), 2)
            seen = [suns(opened(sorted(stage.folder.glob(f"{what}_f*_{side}.png"))[-1:]))[0] for side in ("left", "right")]
            if min(seen) >= SUN: return [stage.note(sun_at=(yaw, pitch)), sunlit.setdefault("at", (yaw, pitch))][1]
        stage.unknown(f"the sun was not in view: nowhere in {SUNNY}")

    def sized(what, before, blooms):
        now = stage.ask("post")
        sun, shape = ({side: judge(opened(sorted(stage.folder.glob(f"{what}_f*_{side}.png")))) for side in ("left", "right")} for judge in (suns, shapes))
        keep(what, before, sun=sun, shape=shape, blooms={key: now.get(key, 0) - blooms.get(key, 0) for key in GLOWS})

    def strokes_(name):
        """He turns under an open evening sky, as at 9:54 of his recording of 26 December, past light beams: every second pair had thin black strokes there.
        Seen in the simulator too, in the first pair after a look at the beams over the town (run S123, trial 4, `single0_y60b`), with both eyes drawn."""
        for yaw in map(int, os.environ.get("DS2VR_TRIAL_YAWS", YAWS).split(",")):
            for speed in SPEEDS:
                if hour: put(hour)
                stage.sim(f"head pose 0 1.7 0 {foot + yaw - speed:.2f} 12 0"), stage.pause(1.5)
                before, began, tag, what = status(), stage.clock(), None, f"{name}_y{yaw}v{speed}"
                while (t := stage.clock() - began) < 1.4:
                    stage.sim_sample(f"head pose 0 1.7 0 {foot + yaw - speed + speed * t:.2f} 12 0"), stage.pause(.008)
                    if tag is None and t >= 1: tag = order(stage, what, FRAMES, low)
                collect(stage, what, tag or order(stage, what, FRAMES, low), FRAMES), keep(what, before)
                for side in ("left", "right"): rows[what][side] = strokes([Image.open(path).convert("L") for path in sorted(stage.folder.glob(f"{what}_f*_{side}.png"))])
                stage.note(rows=rows)

    def minute(name):
        """Slow looks to both sides, his arms down in the first half and one at rest before him in the second: the pace, and what drew both eyes. His body turns under
        that hand, which until R41 counted as a quick one (own.room 0). No picture is taken, for that takes time. Each half counts by itself, without the lift between them:
        a whole minute can hold its pace while the half with the arm does not."""
        stage.sim("head pose 0 1.7 0 0 0 0"), stage.sim(*DOWN), stage.pause(3)
        before, began, halves = status(), stage.clock(), {}
        look = lambda _=0: [f"head pose 0 1.7 0 {(15 if part == 'full' else 50) * math.sin(1.2 * (stage.clock() - began)):.2f} 0 0"]
        for half in ("down", "up"):
            if half == "up":
                stage.sim("hand r to grip " + " ".join(f"{one:.3f}" for one in HAND) + " 0 0 0 200")
                while stage.clock() - began < MINUTE / 2 + CHANGE: stage.sim_sample(*look()), stage.pause(.01)
            seen, cost = weighed(stage, status, MINUTE / 2 - CHANGE * (half == "up"), look)
            halves[half] = cost | {key: seen[-1].get(key, 0) - seen[0].get(key, 0) for key in ("pairs", "one_eye_single", "one_eye_both")} | {
                "whys": whys(seen[0], seen[-1]), "percent": [round(one.get("eye_percent", 0), 1) for one in seen[::10]], "wide": seen[-1].get("one_eye_wide")}
        keep(name, before)
        rows[name] |= halves | {"yields": seen[-1].get("one_eye_yields", 0) - before.get("one_eye_yields", 0), "limit": 1e9 / 3 / seen[-1].get("display_period_ns", 1e9 / 90), "per_s": min(half["per_s"] for half in halves.values())}
        stage.note(rows=rows)

    def rest(name):
        """He looks around under a hand that rests before him: whether the glove leaves its place as his body turns, which asks for both eyes, or only its measured pace did.
        All pictures stay, for only an eye can judge them: the knuckles against the ground beside them, first with both eyes drawn."""
        stage.sim("hand r to grip " + " ".join(f"{one:.3f}" for one in HAND) + " 0 0 0 200"), stage.sim("head pose 0 1.7 0 0 -15 0"), stage.pause(2)
        before, began, tag = status(), stage.clock(), None
        while (t := stage.clock() - began) < 4:
            stage.sim_sample(f"head pose 0 1.7 0 {50 * math.sin(1.2 * t):.2f} -15 0"), stage.pause(.008)
            if tag is None and t >= 2.3: tag = order(stage, name, FRAMES, low)  # the fastest part of a look
        collect(stage, name, tag or order(stage, name, FRAMES, low), FRAMES), keep(name, before)

    def moving(name):
        """What asks for both eyes now, with one drawn: a walk with both arms in view, punches, and a quick hand that comes in from his hip beside an arm at rest. All pictures
        stay, for only an eye can judge them: a third of a second small, from when the first sweep of the move begins, and one pair as large as he sees it, in the middle of that sweep."""
        def once(steps):
            for lines, lasts in steps: stage.sim_sample(*lines), stage.pause(lasts)

        if "single2" in name: stage.pause(GROWS)
        wanted = [move for move in MOVES if move in os.environ.get("DS2VR_TRIAL_MOVES", " ".join(MOVES))]
        for move in wanted if "single1" not in name or "arms" in name else ("enter",):  # the last also as he gets it: one eye until the hand comes, and both from then on
            what, steps, turns, due = f"{name}_{move}", MOVES[move], itertools.cycle(MOVES[move]), [0]

            def told(t):
                if t < due[0]: return ()
                lines, lasts = next(turns)
                due[0] = t + lasts
                return lines

            stage.sim("head pose 0 1.7 0 0 -5 0", f"hand l to grip {OTHER(GUARD)} 200", f"hand r to grip {GUARD} 200"), stage.pause(.4), once(steps * 2)
            before = status()
            seen, cost = weighed(stage, status, MEASURED, told)
            moved = {key: seen[-1].get(key, 0) - before.get(key, 0) for key in ("pairs", "one_eye_single", "one_eye_both", "one_eye_skipped")} | {"whys": whys(before, seen[-1]), "wide": seen[-1].get("one_eye_wide"), "limbs": seen[-1].get("one_eye_limbs")} | cost
            once(steps[1:])
            before = status()
            for late in LATE if move == "walk" else (0,):
                # A burst sees a third of a second and a swing lasts almost one: each begins somewhere else in it.
                shot, ahead = f"{what}{LATE.index(late) or ''}", late
                for lines, lasts in steps:
                    stage.sim_sample(*lines)
                    if 0 <= ahead < lasts: stage.pause(ahead), (tag := order(stage, shot, FRAMES, low)), stage.pause(lasts - ahead)
                    else: stage.pause(lasts)
                    ahead -= lasts
                once(steps), stage.sim("stick l 0 0"), collect(stage, shot, tag, FRAMES), once(steps)
            stage.sim_sample(*steps[0][0])
            tag = order(stage, f"{what}_large", 3, HIS)
            stage.pause(steps[0][1]), stage.sim("stick l 0 0"), collect(stage, f"{what}_large", tag, 3), keep(what, before, moved=moved)

    def evening():
        """The first of the hours at which the sky is as dark as his was."""
        stage.sim(f"head pose 0 1.7 0 {foot + 120:.2f} 30 0")
        for one in os.environ.get("DS2VR_TRIAL_HOURS", HOURS).split(","):
            put(float(one)), stage.pause(4), collect(stage, f"hour{one}", order(stage, f"hour{one}", 2, low), 2)
            grey = float(np.median(np.asarray(Image.open(sorted(stage.folder.glob(f"hour{one}_f*_left.png"))[-1]).convert("L"))[:low[1] // 3]))
            stage.note(evening={"hour": float(one), "grey": grey})
            if grey <= DUSK: break
        return float(one)

    def aside(name):
        """His head goes aside past his arm and the edges behind it, the same way each time. Where no picture shows what the made eye sees beside an edge, that is painted,
        and it has to go along with what its colour came from: else it leaves its place in the made pictures and is back with the next pair."""
        for yaw in map(int, os.environ.get("DS2VR_TRIAL_YAWS", YAWS).split(",")):
            at = lambda x: "head pose " + " ".join(f"{one:.3f}" for one in turned(x, 1.7, 0, yaw)) + f" {yaw} -15 0"
            stage.sim(at(-ASIDE)), stage.sim("hand r to grip " + " ".join(f"{one:.3f}" for one in turned(*HAND, yaw)) + f" {yaw} 0 0 200"), stage.pause(2)
            before, began, tag, what = status(), stage.clock(), None, f"{name}_y{yaw}"
            while (t := stage.clock() - began) < 2 * ASIDE / PASS:
                stage.sim_sample(at(PASS * t - ASIDE)), stage.pause(.008)
                if tag is None and t >= .5: tag = order(stage, what, FRAMES, low)
            collect(stage, what, tag or order(stage, what, FRAMES, low), FRAMES)
            found = {side: one_eye_pops.blinks([Image.open(path).convert("L") for path in sorted(stage.folder.glob(f"{what}_f*_{side}.png"))]) for side in ("left", "right")}
            keep(what, before, **{side: {"worst": max(one), "refreshes": sum(row[0] > one_eye_pops.FEW for row in one)} for side, one in found.items()})

    stage.sim(*LENS), stage.head(), stage.pause(1)
    if part == "full": stage.sim(f"refresh {QUICKER}"), stage.ask(*CROWDED)
    if part in ("far", "sway", "strokes"): stage.sim(*DOWN)
    try:
        with clock(stage) as put:
            form, hour = None, evening() if put else None
            for name, settings in asked:
                if form != (form := settings.get("own.form", "2")):
                    if not stage.ask("set", "picture.form", form).get("ok"): stage.unknown("this build has no forms of the picture")
                    stage.pause(8)
                for key, value in (usual | {key: value for key, value in settings.items() if key != "own.form"}).items():
                    if not stage.ask("set", key, value).get("ok"): stage.unknown(f"this build has no {key}")
                stage.pause(2.5), {"far": far, "sway": sway, "rim": rim, "near": rim, "rain": rain, "glow": glow, "strokes": strokes_, "aside": aside, "minute": minute, "full": minute, "rest": rest, "moving": moving}[part](name)
    finally:
        for key, value in usual.items(): stage.ask("set", key, value)
        if part == "full": stage.sim(f"refresh {USUAL}"), stage.ask("vr", "share", "auto")
        stage.ask("set", "picture.form", FIRST), stage.sim("fov profile"), stage.neutral()
    if part == "strokes" and (never := [name for name, row in rows.items() if not name.startswith("single0") and not row["one_eye_single"]]):
        stage.unknown(f"both eyes were drawn all the time, which says nothing of one: {never}")
    if part == "near" and not any(row["one_eye_single"] for name, row in rows.items() if "near0" in name): stage.unknown("both eyes were drawn with own.near 0 too, which says nothing of it")
    stage.expect(any(row["one_eye_single"] for row in rows.values()), "one eye was drawn alone")
    if part == "glow":
        rest = {name: [(min(np.median(one[:6]), np.median(one[-6:])), max(np.median(one[:6]), np.median(one[-6:]))) for one in row["sun"].values()] for name, row in rows.items() if not name.endswith("_turn")}
        if not all(large >= SUN for row in rest.values() for _, large in row): stage.unknown(f"the sun was not in view: {rest}")
        if not all(row["blooms"]["glow_told"] for name, row in rows.items() if name.startswith("glow1") and name.endswith("_one")): stage.unknown(f"own.glow did not act, which says nothing of it: {[row['blooms'] for row in rows.values()]}")
        stage.expect(all(small >= KEPT * large for name, row in rest.items() if name.startswith("glow1") for small, large in row), "the sun stays as large when one eye takes over and when both do")
        # Only as one eye takes over: after it the glow of both needs longer than these pictures to be round again.
        turns = {name: [round(float(np.median(one[-6:]) / max(.01, np.median(one[:6]))), 2) for one in row["shape"].values()] for name, row in rows.items() if name.endswith("_one")}
        stage.note(narrower=turns)
        if wide := {name: turn for name, turn in turns.items() if "across1" in name}:
            if not all(rows[name]["one_eye_wide"] for name in wide): stage.unknown("the eye drawn alone did not get wider, which says nothing of own.across")
            if all(abs(one - 1) <= ROUND for turn in wide.values() for one in turn): stage.unknown(f"the sun stayed round with a wide eye too, which says nothing of own.across: {turns}")
        stage.expect(all(abs(one - 1) <= ROUND for name, turn in turns.items() if "across0" in name for one in turn), f"the sun stays as round when one eye takes over that is no wider: {turns}")
    if part == "near":
        stage.expect(all(row["whys"].get("an arm in view") and not row["one_eye_single"] for name, row in rows.items() if "near1" in name), "both eyes are drawn while an arm rests in view")
    if part == "minute":
        if not status().get("one_eye_whys"): stage.unknown("this build does not count what drew both eyes")
        stage.expect(all(row["whys"].get("a quick hand in view", 0) <= LIFTED for name, row in rows.items() if "room0" not in name), "a hand at rest is not taken for a quick one while he looks around")
        if stray := [name for name, row in rows.items() if "near1" in name and row["up"]["whys"].get("an arm in view", 0) < .3 * row["up"]["pairs"]]:
            stage.unknown(f"the arm was hardly in view, which says nothing of own.near: {[rows[name]['up'] for name in stray]}")
        stage.expect(all(row["one_eye_single"] >= ALONE * row["pairs"] for name, row in rows.items() if "room1" in name), "one eye was drawn alone for nearly the whole minute")
    if part == "moving":
        asked_one = {name: row["moved"] for name, row in rows.items() if name.startswith("single2")}
        if both := {name: row["whys"] for name, row in asked_one.items() if row["one_eye_single"] < .9 * row["pairs"]}: stage.unknown(f"both eyes were drawn though one was asked for: {both}")
        if lost := [name for name, row in rows.items() if ("arms1" in name or "arms2" in name) and (row["moved"]["limbs"] or {}).get("arms", -1) < 0]: stage.unknown(f"nobody knew where his arms are, which says nothing of own.arms: {lost}")
        for_each = {way: row["moved"]["one_eye_single"] / max(1, row["moved"]["pairs"]) for way, row in rows.items() if way.startswith("single1-each")}
        if len(for_each) == 2: stage.expect(for_each["single1-each1_enter"] > for_each["single1-each0_enter"] + .1, f"a quick hand out of view asks for nothing beside an arm at rest: {for_each}")
        return stage.expect(all(row["moved"]["pairs"] and not row["moved"]["one_eye_skipped"] for row in rows.values()), "no pair was left out while it was measured")
    if part == "full":
        pace = {name: row["up"]["per_s"] / row["limit"] for name, row in rows.items()}
        if any(one >= KEEPS for name, one in pace.items() if "yield0" in name): stage.unknown(f"the card has time for both eyes also so, which says nothing of own.yield: {pace}")
        if any(one < KEEPS for name, one in pace.items() if "near0" in name): stage.unknown(f"too much for one eye alone too: {pace}")
        stage.expect(all(one >= KEEPS for name, one in pace.items() if "yield1" in name), f"an arm at rest gives way where both eyes make the pairs late: {pace}")
        stage.expect(all(row["up"]["one_eye_single"] >= .8 * row["up"]["pairs"] for name, row in rows.items() if "yield1" in name), "and one eye is what is drawn from then on")
        return stage.expect(all(row["yields"] == 1 for name, row in rows.items() if "yield1" in name), f"once, and not to and fro: { {name: row['yields'] for name, row in rows.items()} }")
    stage.expect(all(row.get("per_s", FULL) >= FULL for name, row in rows.items() if not name.startswith("single0")), f"one eye gives {FULL} pairs a second for a whole minute, in each half of it: { {name: row['per_s'] for name, row in rows.items() if 'per_s' in row} }")


def turned(x, y, z, yaw):
    """A place before him once he looks `yaw` degrees to the left."""
    a = math.radians(yaw)
    return x * math.cos(a) + z * math.sin(a), y, z * math.cos(a) - x * math.sin(a)
