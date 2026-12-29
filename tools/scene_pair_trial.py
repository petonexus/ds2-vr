"""Both eyes from the game's own camera while it holds the big screen, tried on a visit to a terminal (issue 147).

The first half asks only what every build answers: the camera's lens and pace, from `view`, and its cuts where the build counts them.
The second half needs the development command `scene` (src/ds2/scene_pair.h), and ends as unknown without it:

`scene`          {"ok": true, "states": [the game's raised states], "camera": {"marked": whether the top camera of the view is a
                 scene's, "focus_m": [near, far] or null}, "pair": "off", "warming", "drawing", "restoring" or "ended: why"}
`scene pair MS`  both eyes from the camera the game has now, without the head, for MS milliseconds: a narrow separation, each
                 eye on its own copy of the big screen; `scene pair off` ends it early
`scene pair MS around`  the same, but the player stands at the camera's place and looks around by their own head. `scene` then has
                 "shown": "around" and "stand": {"at": the place, "faces" and "looks": degrees to the left of the world's +Y}
"""
import math

import numpy
from PIL import Image

import scenes
from stage import Failed, lens_of
from terminal_trial import APPROACH, interior_approach

PAIR_MS, AROUND_MS = 15000, 40000
TURN = 30  # degrees that the head turns to the left while the scene stands around it
SPEED, SWAY = 60, 1  # degrees a second of a turn, and the degrees that the world may lie aside meanwhile: 4 in his test of 25 December 2026
WARM = 6  # seconds for the renderer's warm frames
SETTLE = 1  # seconds from the first picture for each eye to the one that is measured
WORKS = 20  # pairs a second: below it the pair does not work at all
PLAYED = 30  # what Marco accepts in play: written down apart, for a pair may work and still be too slow for a scene
RELIEF = 2  # pixels between near and far, and from the glass to the world behind it, that the flat screen does not have
BLOCK, REACH, ENOUGH = 32, 48, 12  # pixels of a matched block and of the search to each side, and blocks to say anything by


def seen(stage):
    """The game's camera as the renderer last took it, or None before the first picture."""
    now = stage.ask("view")
    last = now.get("last") or {}
    record = last.get("record") or {}
    if not now.get("ok") or "frustum" not in record:
        return None
    lens = record["frustum"]
    wide = 2 * math.degrees(math.atan((lens["right"] - lens["left"]) / 2 / lens["near"]))
    return {"t": stage.clock(), "calls": now["calls"], "lens": round(wide, 2), "at": record["position"]}


def cuts(stage):
    """Pictures for which the game asked for a cut, or None from a build that does not count them."""
    return stage.ask("vr", "status").get("hidden_frames", {}).get("cut_frames")


def summed(samples):
    """What a row of samples says."""
    first, last = samples[0], samples[-1]
    steps = [math.dist(a["at"], b["at"]) for a, b in zip(samples, samples[1:])]
    return {"samples": len(samples), "pictures_per_second": round((last["calls"] - first["calls"]) / max(last["t"] - first["t"], .001), 1),
            "lens_degrees": [min(s["lens"] for s in samples), max(s["lens"] for s in samples)],
            "largest_step_m": round(max(steps, default=0), 3)}


def submitted(stage):
    """Pairs that the renderer took in this run. `view` tells only of the game's own single view, which is there all the while."""
    return stage.ask("view", "pair")["pulse"]["submitted_pairs"]


def watched(stage, seconds):
    samples, end = [], stage.clock() + seconds
    while stage.clock() < end:
        if now := seen(stage):
            samples.append(now)
        stage.pause(.05)
    if len(samples) < 2:
        stage.unknown("the game's camera was not seen: `view` says nothing")
    return samples


def for_each_eye(record):
    """Whether the big screen had a picture for each eye: two layers, each seen by one eye alone. While the renderer changes over, it still
    has the flat one, and that shows nothing but one plain colour for a moment (S128)."""
    return {(1, 0), (0, 1)} <= {(layer.get("pixelsCoveredL"), layer.get("pixelsCoveredR")) for layer in record.get("layers") or []
                                if layer.get("type") == "quad"}


def plain(path):
    """Whether a picture has nothing in it but one colour on black."""
    grey = numpy.asarray(Image.open(path).convert("L"), dtype=numpy.float32)
    lit = grey[grey > 8]
    return not lit.size or float(numpy.percentile(lit, 95) - numpy.percentile(lit, 5)) < 3


def relief(left, right, lens):
    """How far apart, in pixels, the near and the far parts of two pictures lie: the big screen alone has one distance. With it the number
    of places it was measured at, and how far left the middle one of them lies for the right eye: less is farther away. `lens` is lens_of()
    of their record: each eye sees farther to its own side, so one direction lies hundreds of pixels apart in the two."""
    left, right = (numpy.asarray(Image.open(path).convert("L"), dtype=numpy.float32) for path in (left, right))
    aside = round((lens[0] / (lens[0] + lens[1]) - lens[2] / (lens[2] + lens[3])) * left.shape[1])
    lit = left > 0  # the big screen's own edge stays at the glass, whatever is seen through it: only what is inside counts
    inside = [(int(line[0]), int(line[-1]) + 1) for line in (numpy.flatnonzero(lit.any(axis)) for axis in (1, 0)) if line.size]
    found = matched(left, numpy.roll(right, aside, 1), aside, inside) if inside else []
    if len(found) < ENOUGH:
        return len(found), None, None
    return len(found), float(numpy.percentile(found, 90) - numpy.percentile(found, 10)), float(numpy.median(found))


def depth_of(stage, name, record):
    lens = lens_of(record)
    if not lens:
        stage.unknown("the simulator gave no lenses, so the two pictures cannot be laid over each other")
    return relief(stage.folder / f"{name}_left.png", stage.folder / f"{name}_right.png", lens)


def matched(left, right, aside=0, inside=None):
    """How many pixels farther left each block of the one picture lies in the other, where there is something upright to tell by.
    `inside`: from which row to which, and from which column to which."""
    (top, bottom), (start, end) = inside or ((0, left.shape[0]), (0, left.shape[1]))
    found = []
    for y in range(top, bottom - BLOCK + 1, BLOCK):
        for x in range(REACH + max(aside, 0, start), min(left.shape[1] + min(aside, 0), end) - BLOCK - REACH + 1, BLOCK):
            block = left[y:y + BLOCK, x:x + BLOCK]
            if block.std(axis=1).mean() < 6:  # nothing upright to match by
                continue
            strip = right[y:y + BLOCK, x - REACH:x + BLOCK + REACH]
            costs = numpy.array([numpy.abs(strip[:, i:i + BLOCK] - block).mean() for i in range(2 * REACH + 1)])
            best = int(costs.argmin())
            others = numpy.delete(costs, range(max(0, best - 3), min(len(costs), best + 4)))
            if costs[best] < .6 * others.min():
                found.append(REACH - best)
    return found


def exploring(stage):
    info = stage.ask("vr", "status")
    return info if info["state"] == "eyes" and scenes.steady(stage.ask("menu")) == () else None


def on_the_page(stage):
    return stage.ask("vr", "status")["state"] == "screen" and scenes.steady(stage.ask("menu")) in (*scenes.INTERACTION, scenes.TERMINAL)


def drawn_from_it(stage, before):
    """The game's camera drawn for both eyes: that it comes, keeps the pace, and that the single picture returns. Returns the depths of the
    flat screen and of the pair, for has_depth()."""
    now = stage.ask("scene")
    if not now.get("ok"):
        stage.unknown("this build has no `scene` command, so only the game's camera was read")
    stage.note(scene=now)
    flat = stage.picture("flat", full=True)  # the world behind the glass lies few pixels apart, so at the headset's own size
    faults = stage.ask("status")["faults"]

    def pair(record=False):
        scene = stage.ask("scene")
        said = scene["pair"]
        if record and scene.get("shot") and said == "drawing":
            stage.note(shot_window=scene["shot"])
        if said.startswith("ended"):
            raise Failed(f"both eyes from the game's camera: {said}")
        return said

    def on_the_glass():
        pair()
        record = stage.picture("deep_first", full=True)
        return record if for_each_eye(record) else None

    reply = stage.ask("scene", "pair", str(PAIR_MS))
    stage.expect(reply.get("ok"), f"the renderer takes a pair from the game's camera: {reply.get('why') or 'yes'}")
    try:
        stage.until("both eyes from the game's camera", lambda: pair() == "drawing", WARM)
        stage.until("a picture for each eye on the big screen", on_the_glass, 3)
        stage.pause(SETTLE)
        deep = stage.picture("deep", full=True)
        began, pairs = stage.clock(), stage.ask("vr", "status")["pairs"]
        camera = watched(stage, 3)
        stage.expect(pair(record=True) == "drawing", "both eyes last until they are measured")
        shown = stage.ask("vr", "status")
        rate = (shown["pairs"] - pairs) / (stage.clock() - began)
    finally:
        stage.ask("scene", "pair", "off")
    stage.until("the single picture of the game", lambda: stage.ask("scene")["pair"] == "off", 5)
    last = submitted(stage)
    after = watched(stage, 1)
    more = submitted(stage) - last
    stage.picture("after")

    depths = {name: depth_of(stage, name, record) for name, record in (("flat", flat), ("deep", deep))}
    stage.note(pairs_per_second=round(rate, 1), pace_of_play=rate >= PLAYED, pair_camera=summed(camera), camera_after=summed(after), relief_px=depths)
    stage.expect(for_each_eye(deep) and not any(plain(stage.folder / f"deep_{eye}.png") for eye in ("left", "right")),
                 "each eye has a picture of its own on the big screen, with something in it")
    stage.expect(shown["state"] == "screen", f"the headset goes on showing the big screen: {shown['state']}")
    stage.expect(more == 0, f"the renderer draws one view again afterwards, and {more} pairs more came")
    stage.expect(math.dist(after[-1]["at"], before[-1]["at"]) < .05 and abs(after[-1]["lens"] - before[-1]["lens"]) < .5,
                 "the game's camera is where it was, with the lens it had")
    stage.expect(stage.ask("status")["faults"] == faults, "the mod did not fault")
    stage.expect(rate >= WORKS, f"a pair that works at all, {WORKS} pairs a second or more: {rate:.1f}")
    return depths


def has_depth(stage, depths):
    """Asked last, so that a visit tells all it can. On the glass the world lies behind it, and not all of it equally far; two eyes in one
    place would show the one without the other, and swapped eyes the world before the glass."""
    if None in (depths[name][1] for name in depths):
        stage.unknown(f"too little in the pictures to measure depth by: {depths}")
    stage.expect(depths["deep"][2] <= depths["flat"][2] - RELIEF, f"the world lies behind the glass: {depths}")
    stage.expect(depths["deep"][1] >= depths["flat"][1] + RELIEF, f"the picture has depth that the flat screen lacks: {depths}")
    stage.expect(depths["around"][1] >= RELIEF, f"and so has the scene all around him: {depths}")


def waited(stage, test, seconds):
    """What test() gave in time, or its last answer: for the way out, which must not hide why a trial failed."""
    end = stage.clock() + seconds
    while not (value := test()) and stage.clock() < end:
        stage.pause(.1)
    return value


def between(one, other):
    """Degrees from one heading to the other, the short way round."""
    return (other - one + 180) % 360 - 180


def sways(stage, yaw):
    """Degrees that the world lies aside in the middle of a turn to each side, against a picture with the head at rest at that same place. A
    head at rest shows nothing of it: a scene that is drawn with one head and shown with another swims only while he turns."""
    aside = []
    for name, way in (("left", 1), ("right", -1)):
        stage.head(yaw=yaw - way * TURN)
        stage.pause(.6)
        stage.sim(f"head to 0 1.7 0 {yaw + way * TURN} 0 0 {2000 * TURN // SPEED}")
        stage.pause(.3)
        turning = stage.picture(f"turning_{name}")
        at = turning["head"]["ypr"][0]
        if abs(between(yaw, at)) > TURN - 3:
            stage.unknown(f"the picture of the turn to the {name} missed it: the head was at {at:.1f}, and turns about {yaw}")
        stage.head(yaw=at)
        stage.pause(.7)
        lens = lens_of(stage.picture(f"turning_{name}_rest"))
        one, other = (numpy.asarray(Image.open(stage.folder / f"turning_{name}{end}_left.png").convert("L"), dtype=numpy.float32) for end in ("", "_rest"))
        found = matched(one, other)
        if not lens or len(found) < ENOUGH:
            stage.unknown(f"too little in the pictures of the turn to the {name} to tell by: {len(found)} places")
        aside.append(round(math.degrees(math.atan(float(numpy.median(found)) * (lens[0] + lens[1]) / one.shape[1])), 2))
    return aside


def around_him(stage, before, yaw):
    """The same camera all around the player, whose head is at `yaw`: the world stands still, upright, and answers to the head alone.
    Returns its depth, for has_depth()."""
    faults, started = stage.ask("status")["faults"], stage.ask("vr", "status")

    def standing(told=None):
        now = stage.ask("scene")
        if now["pair"].startswith("ended"):
            raise Failed(f"a scene all around him: {now['pair']}")
        return now if now["pair"] == "drawing" and now.get("shown") == "around" and stage.ask("vr", "status")["state"] == "eyes" else None

    reply = stage.ask("scene", "pair", str(AROUND_MS), "around")
    stage.expect(reply.get("ok"), f"the renderer takes a pair for all around him: {reply.get('why') or 'yes'}")
    try:
        straight = stage.until("a scene all around him in the headset", standing, WARM)
        first = straight["stand"]
        if straight.get("shot"):
            stage.note(shot_around=straight["shot"])
        stage.picture("around")
        stage.head(yaw=yaw + TURN)
        stage.pause(1)
        aside_view = stage.until("the scene still around the turned head", standing, 2)
        turned = aside_view["stand"]
        if aside_view.get("shot"):
            stage.note(shot_turned=aside_view["shot"])
        deep = stage.picture("around_turned")
        shown = stage.ask("vr", "status")
        aside = sways(stage, yaw)
        made = stage.ask("vr", "status").get("own_made", 0) - shown.get("own_made", 0)
        stage.expect(standing(), "a scene all around him lasts until its turns are measured")
    finally:
        stage.ask("scene", "pair", "off")
        stage.head(yaw=yaw)
    stage.until("the big screen again", lambda: stage.ask("vr", "status")["state"] == "screen" and stage.ask("scene")["pair"] == "off", 6)
    last = submitted(stage)
    stage.pause(1)
    more = submitted(stage) - last
    stage.picture("around_after")

    pairs, named = (shown[name] - started[name] for name in ("pairs", "heads_named"))
    depth = depth_of(stage, "around_turned", deep)
    stage.note(around_relief_px=depth, stand=first, stand_turned=turned, around_pairs=pairs, around_named=named, around_guessed=shown["heads_guessed"] - started["heads_guessed"],
               turn_aside_deg=aside, turn_made=made)
    stage.expect(math.dist(first["at"], before[-1]["at"]) < .05, "he stands where the game's camera is")
    stage.expect(abs(between(first["faces"], first["looks"])) < 5, f"with the scene where the big screen was: {first}")
    stage.expect(turned["at"] == first["at"] and abs(between(first["faces"], turned["faces"])) < .01, f"the world neither turns nor slides: {first}, {turned}")
    stage.expect(abs(between(first["looks"], turned["looks"]) - TURN) < 2, f"and his head turns in it, to the same side: {first}, {turned}")
    stage.expect(named > 0 and named >= .9 * pairs, f"each picture tells which head it was drawn for: {named} of {pairs}")
    if not made:
        stage.unknown("the mod made no pictures in between, and without them no head is looked ahead of: open the game with DS2VR_OWN_FRAMES=1")
    stage.expect(max(map(abs, aside)) <= SWAY, f"the world stands while his head turns, {SPEED} degrees a second to each side: {aside} degrees aside")
    stage.expect(more == 0, f"the renderer draws one view again afterwards, and {more} pairs more came")
    stage.expect(stage.ask("status")["faults"] == faults, "the mod did not fault")
    return depth


def run(stage):
    if stage.context.get("scene") != "interior" or not stage.context.get("scene_sha256"):
        stage.unknown("use the named save copy `interior`")
    stage.context["restore_private_scene"] = True
    stage.until("first-person exploration with no page open", lambda: exploring(stage), 15)
    stage.hands()
    interior_approach(stage)
    offer = stage.until("first-person exploration at the terminal", lambda: exploring(stage), 12).get("ride_offer")
    if offer not in ("terminal_tap", "terminal_hold"):
        stage.unknown(f"the terminal is not offered here: {offer}")
    started = stage.ask("view", "start")
    if not started.get("ok"):
        stage.unknown(f"the game's camera cannot be read: {started.get('why')}")
    opening, cuts_before = [], cuts(stage)

    def opened():
        if now := seen(stage):
            opening.append(now)
        return on_the_page(stage)

    stage.press("x", 1650 if offer == "terminal_hold" else 140)
    try:
        stage.until("a settled page of the terminal", opened, 20)
        stage.pause(scenes.UNFOLD)
        still = watched(stage, 2)
        stage.note(opening_camera=summed(opening) if opening else None, terminal_camera=summed(still),
                   cut_frames=None if cuts_before is None else cuts(stage) - cuts_before)
        depths = drawn_from_it(stage, still)
        depths["around"] = around_him(stage, still, APPROACH[-1][0])
        has_depth(stage, depths)
    finally:
        stage.press("b", 180)
        back = waited(stage, lambda: exploring(stage), 12)  # after a fault too, or the next trial finds no scene
    stage.expect(back, "the terminal gives the controls back")
