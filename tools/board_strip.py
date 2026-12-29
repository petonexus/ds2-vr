"""What lab/trials/boardstrip.py does: the ground before the board at full speed in single refreshes, and whether a shadow on it ends at a level line."""
import json
import shutil

from board_jump import EYES, LOW, ROAD, THROTTLE, pose, rides
from body_measure import BoardRun, camera
from human_ride import heading

MOST, LONG, STRAIGHT = 10, 9, 6  # single refreshes in one ride, the seconds they may take, and degrees off his way that still count as straight on
DRAWN, MADE = 1, 2               # the fewest pictures of each sort that settle it
FULL, SLOW = 10, 5               # metres a second as the pictures begin, and later: he goes at 6.5 without the turbo, so below 5 something stands in his way
CALM, SEEN, SWINGS = .15, .12, 1.2  # seconds without steering before an order, for the refresh it is to be shown in, and at most to get straight again
ZONE, SHADE, RUN = .82, 1.25, .065  # from here down in a picture; how much lighter the ground below the line is; the part of the width it takes


def level_end(path):
    """The widest place, as a part of the picture's width, where something dark ends at one level row with light ground under it, and that row
    counted from the lower edge. Then the part of the ground there that lies in shadow. What is black, such as a tyre, is no shadow."""
    import numpy as np
    from PIL import Image

    with Image.open(path) as image:
        grey = np.asarray(image.convert("L")).astype(np.float32)
    height, width = grey.shape
    zone = grey[int(height * ZONE):]
    ground = float(np.median(zone))
    shadow = float(((zone > 45) & (zone < .62 * ground)).mean())
    rows = np.cumsum(np.vstack([np.zeros((1, width), np.float32), zone]), 0)
    mean = lambda a, b: (rows[b] - rows[a]) / (b - a)
    hits = np.zeros(zone.shape, bool)
    for y in range(9, len(zone) - 6):
        above, under, before = mean(y - 3, y), mean(y + 2, y + 5), mean(y - 9, y - 6)
        step = under - above
        hits[y] = (above > 45) & (above < .8 * ground) & (under > SHADE * above) & (under > .75 * ground) & (step > 3 * abs(before - above))
    best, line = 0, None
    for y in range(9, len(zone) - 6):
        run = gap = 0
        for hit in hits[y:y + 5].any(0):  # the line goes in steps of four pixels
            run, gap = (run + gap + 1, 0) if hit else (run, gap + 1)
            if gap > 3: run = gap = 0
            if run > best: best, line = run, len(zone) - y
    return {"level": round(best / width, 3), "from_below": line, "shadow": round(shadow, 3)}


def counts(stage):
    status = stage.ask("vr", "status")
    if not status.get("own_frames"): stage.unknown("this opening makes no pictures of its own: DS2VR_OWN_FRAMES=1")
    return status["own_made"] + status["own_plain"], status["own_made"], status["own_beyond"]


def kinds(polls):
    """What each refresh showed, by its number in the mod's count: `drawn` as the game drew it, `made 1` and `made 2` after that, `past` when the
    next pair was late. One that two polls do not tell from its neighbours is left out."""
    found, since = {}, None
    for (a, made, past), (b, made_by, past_by) in zip(polls, polls[1:]):
        new, more, late = b - a, made_by - made, past_by - past
        if more not in (0, new) or late not in (0, new):
            since = None
            continue
        for number in range(a + 1, b + 1):
            since = 0 if not more else None if since is None else since + 1
            found[number] = "drawn" if not more else "past" if late else f"made {since}" if since else "made"
    return found


def pictures(stage, name, count, tag):
    """The refreshes asked for with `order`: {the simulator's number of the frame: its files' stem}."""
    capture, failures = stage.sim_folder / "capture", stage.state()["captureFailures"]
    found = {}
    for stem in stage.arrived(capture, tag, failures, count)[0]:
        number = json.loads((capture / f"{stem}.json").read_text(encoding="utf-8"))["frameIndex"]
        for end in ("_left.png", "_right.png", ".json"): shutil.move(capture / (stem + end), stage.folder / f"{name}_f{number}{end}")
        (capture / (stem + "_sbs.png")).unlink(missing_ok=True)
        found[number] = stage.folder / f"{name}_f{number}"
    return found


def order(stage, name, count, send=None, view=None):
    """Asks for the next `count` refreshes in a row at half their size."""
    view, tag = view or stage.state()["recommendedViews"][0], f"{stage.folder.name}-{name}"
    (send or stage.sim)(f"capture size {view['width'] // 2} {view['height'] // 2}", f"capture tag {tag}", f"capture next {count}")
    return tag


def apart(stage):
    """How far the simulator's number of a frame is from the mod's, told in two ways: by its count of ended frames, and by the picture asked for
    meanwhile, which is that of the next frame. The headset's thread stands still for it, so that the two counts do not race."""
    stage.sim("pace step")
    try:
        stage.pause(.2)
        shown, ended, tag = counts(stage)[0], stage.state()["endFrames"], order(stage, "next", 1)
    finally:
        stage.sim("pace free")
    return min(pictures(stage, "next", 1, tag)) - shown - 1, ended - shown


def watch(stage, polls, seconds):
    end = stage.clock() + seconds
    while stage.clock() < end: polls.append(counts(stage)), stage.pause(.002)


def take(stage, polls, way):
    """Single refreshes while he rides on: {tag: his speed and way after it}. In a row they would hold the headset's thread up, and then every one
    falls between two pairs, none on a drawn one. The simulator takes .6 s to write one and refuses every order until then (S109), so he
    steers meanwhile, and the next is asked for once nothing is outstanding. An order that got lost leaves no picture, and costs only its time."""
    view, came, began, tries = stage.state()["recommendedViews"][0], {}, stage.clock(), 0
    while len(came) < MOST and stage.clock() - began < LONG:
        stage.stick(0, 0)
        watch(stage, polls, CALM)
        tag, asked, tries = order(stage, f"ground{tries}", 1, stage.sim_forget, view), stage.clock(), tries + 1
        watch(stage, polls, SEEN)
        while True:
            now, late = rides(stage, .2, 0, THROTTLE, way), stage.clock() - asked
            free = not stage.state()["captureFiniteOutstanding"]
            if free and (abs(now["off_deg"]) <= STRAIGHT or late > SWINGS) or late > LONG: break
        if now["speed"] < SLOW: break
        if free and (stage.sim_folder / "capture" / f"{tag}.json").exists(): came[tag] = {key: now[key] for key in ("speed", "off_deg")}
    return came, tries


def run(stage):
    ride, rows, polls = BoardRun(stage), [], []
    stage.ask("set", "board.turbo", "1")
    stage.ask("path", "start")
    try:
        stage.sim(*pose(EYES, LOW))
        stage.pause(1)
        ride.sample(0)  # says so if he does not ride it
        counts(stage)
        way = heading(*camera(stage)["frame"][23:25]) + ROAD
        rides(stage, 1.5, 0, THROTTLE, way)
        rides(stage, 1.5, .35, THROTTLE, way)
        for _ in range(8):  # up again, as in `boardturbo`, until he goes straight on: it swings by 20 degrees after the start
            last = rides(stage, .3, 0, THROTTLE, way)
            if abs(last["off_deg"]) <= STRAIGHT: break
        stage.stick(0, 0)
        came, tries = take(stage, polls, way) if last["speed"] >= FULL else ({}, 0)
        stage.sim("trigger r 0")
        shown = {number: (stem, how) for tag, how in came.items() for number, stem in pictures(stage, "ground", 1, tag).items()}
        kind, (between, told) = kinds(polls), apart(stage)
    finally:
        stage.ask("path", "stop")
        stage.sim("input clear")
        stage.stick(0, 0)
        stage.head()
        stage.hands()
    for number, (stem, how) in sorted(shown.items()):
        rows.append({"frame": number, "kind": kind.get(number - between, "not told"), **how} | {eye: level_end(f"{stem}_{eye}.png") for eye in ("left", "right")})
    stage.note(ride=last, polls=len(polls), orders=tries, frames_apart=[between, told], pictures=rows)
    line = lambda row: max(row[eye]["level"] for eye in ("left", "right")) >= RUN
    drawn = [row for row in rows if row["kind"] == "drawn"]
    stage.note(lines={kind: [sum(map(line, some)), len(some)] for kind in sorted({row["kind"] for row in rows}) if (some := [row for row in rows if row["kind"] == kind])})
    if last["speed"] < FULL: stage.unknown(f"the board does not go at full speed: {last}")
    if between != told: stage.unknown(f"the kinds may be one refresh off, so judge by eye: {between} or {told} frames apart")
    made = sum(row["kind"].startswith("made") for row in rows)
    if len(drawn) < DRAWN or made < MADE:
        stage.unknown(f"it takes at least {DRAWN} picture that the game drew and {MADE} made ones: {len(drawn)} and {made} came of {tries} orders")
    if max(row[eye]["shadow"] for row in rows for eye in ("left", "right")) < .02: stage.unknown("no shadow lies on the ground before him")
    stage.expect(not any(map(line, drawn)), f"no shadow ends at a level line in a picture that the game drew: {[row for row in drawn if line(row)]}")
