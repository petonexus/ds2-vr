"""What the game says to him in first person: the words over the cargo after a scan, and its notices in the corner (issue 114). How they look
is for the eye: the pictures are at full size. Whether something is written over a piece is measured. A notice is made as the way-back trial makes one, with the places that DS2VR_TRIAL_PLACES names."""
import json
import math
import os
from pathlib import Path

import cargo_hands
import gate_trial as gate
import return_trial
import sensor_measure

LASTS, COMES, SHOWS = 8, 3, 15  # seconds that the words stay after a scan, that something takes to come up, and that a notice takes to its end
ASIDE = {"left": (-.45, .9, .3, 0, 0, 0), "right": (.45, .9, .3, 0, 0, 0)}  # behind the hips, out of the view
EYE, LAYER, FAR = 1.7, 5, (.9, 1.8)  # metres: the head's height, the game's interface before it, how far off the piece has to lie, and better lies
WRITTEN = 120  # points of the simulator's picture. The game's small mark of a place, with two letters, has about 25


def status(stage): return stage.ask("vr", "status")


def words(stage):
    """A scan brings the game's own words over the cargo for a while, without the hand at the ear, and with the switch off it brings none."""
    seen = {}
    stage.note(words=seen)
    stage.head()
    stage.hands()
    stage.pause(4)  # a scene that has just come up is not all there yet
    stage.expect(not status(stage)["native_marks"], "no words before the scan")
    for switch in ("0", "1"):
        stage.ask("set", "idea.cargowords", switch)
        stage.pause(LASTS + 2)
        before = status(stage)
        sensor_measure.scan(stage, 1.7, False)
        stage.hands()
        began = stage.clock()
        came = gate.comes(stage, lambda: status(stage)["native_marks"], COMES)
        stage.pause(1.5)
        stage.picture(f"scan-{switch}", full=True)
        shown = status(stage)
        gone = gate.comes(stage, lambda: not status(stage)["native_marks"], LASTS + COMES)
        lasted = round(stage.clock() - began, 1)
        stage.pause(.5)
        after = status(stage)
        seen[switch] = {"came": bool(came), "frames": shown["word_frames"] - before["word_frames"],
                        "ear": after["ear_frames"] - before["ear_frames"], "lasted": lasted}
        if switch == "0":
            stage.expect(not came, f"with the switch off a scan brings no words: {seen}")
            continue
        stage.expect(came, f"the game's marks are up after a scan: {seen}")
        stage.expect(seen[switch]["frames"] > 0 and not seen[switch]["ear"], f"and they are drawn over the view, without the ear: {seen}")
        stage.expect(gone and lasted > LASTS / 2, f"they stay for a while and go by themselves: {seen}")
        frames = after["word_frames"]
        stage.pause(1)
        stage.expect(status(stage)["word_frames"] == frames, "and nothing of them is drawn after that")


def written(folder, first, second, record, at=0.0):
    """How many points of the first picture are not in the second, alike in both eyes at the distance of the game's interface, around
    `at`: to the right of the view's middle, as a tangent. What lies in the world nearer or farther is not at the same place in both."""
    import numpy as np
    from PIL import Image
    tan = lambda degrees: math.tan(math.radians(degrees))
    across, up = np.arange(at - .35, at + .35, 1 / 900), np.arange(.40, -.15, -1 / 900)
    changes = []
    for eye, side in ("left", -1), ("right", 1):
        lens = next(view["fovDeg"] for view in record["views"] if view["eye"] == eye)
        both = []
        for name in first, second:
            with Image.open(Path(folder) / f"{name}_{eye}.png") as picture: seen = np.asarray(picture.convert("RGB"), dtype=float)
            high, wide = seen.shape[:2]
            x = (across - side * record["derived"]["ipdM"] / 2 / LAYER - tan(lens["l"])) / (tan(lens["r"]) - tan(lens["l"])) * wide
            y = (tan(lens["u"]) - up) / (tan(lens["u"]) - tan(lens["d"])) * high
            both.append(seen[np.ix_(y.astype(int).clip(0, high - 1), x.astype(int).clip(0, wide - 1))])
        changes.append(both[0] - both[1])
    left, right = changes
    return int(((np.abs(left).max(2) > 30) & (np.abs(right).max(2) > 30) & (np.abs(left - right).max(2) < 45)).sum())


def piece(stage):
    """The nearest free piece, from his feet: metres to the right, ahead and up. Or None."""
    at = cargo_hands.cargo(stage)["cargo"]["right"]["nearest_at"]
    return at and tuple(round(at[way], 2) for way in "xyz")


def before_a_piece(stage):
    """A free piece some steps ahead of him, in the middle of the view, with no hand in it. Where it lies."""
    cargo_hands.drop(stage)
    stage.sim("input clear")
    stage.head()
    stage.hands(**ASIDE)
    stage.pause(1.5)
    at = piece(stage) or stage.broken("no free piece is near after one was put down")
    for _ in range(12):
        if at[1] >= FAR[1]: break
        for way in -.6, .6:  # one step back, and the same step ahead again if the game no longer lists the piece from there
            stage.stick(0, way)
            stage.pause(.4)
            stage.stick(0, 0)
            stage.pause(.6)
            at = piece(stage)
            if at: break
        else: stage.broken("the piece is lost on the way back from it")
        if way > 0: break
    if at[1] < FAR[0] or abs(at[0]) > at[1] / 2: stage.broken(f"no free piece lies ahead of him: {at}")
    return at


def names(stage):
    """Over a free piece in the middle of the view something is written after a scan, in both eyes, and it goes with the switch."""
    at = before_a_piece(stage)
    stage.ask("set", "idea.cargowords", "1")
    stage.pause(LASTS + 2)
    try:
        sensor_measure.scan(stage, EYE, False)  # with the head straight, so that the pulse goes to the piece
        began = stage.clock()
        stage.hands(**ASIDE)
        stage.head(pitch=round(math.degrees(math.atan2(at[2] - EYE, at[1])), 1))
        up = gate.comes(stage, lambda: status(stage)["native_marks"], COMES)
        stage.pause(max(0, 2.5 - (stage.clock() - began)))
        record = stage.picture("name", full=True)
        still = status(stage)["native_marks"]
        stage.ask("set", "idea.cargowords", "0")  # the same scan, and only the words go
        gone = gate.comes(stage, lambda: not status(stage)["native_marks"], COMES)
        stage.pause(.3)
        for name in "bare", "bare-again": stage.picture(name, full=True)
    finally:
        stage.ask("set", "idea.cargowords", "1")
    aside = at[0] / math.hypot(at[1], EYE - at[2])
    points, noise = written(stage.folder, "name", "bare", record, aside), written(stage.folder, "bare", "bare-again", record, aside)
    seen = {"piece": at, "points": points, "noise": noise}
    stage.note(name=seen)
    stage.expect(up and still and gone, f"the marks are up for the picture and go with the switch: {bool(up), still, bool(gone)}")
    if noise > WRITTEN: stage.unknown(f"the scene itself changes too much there to tell: {seen}")
    stage.expect(points > max(WRITTEN, 3 * noise), f"something is written over the piece in both eyes: {seen}")


PLAIN, CAUTION = 0, 1  # how much a line of the game matters (decima/notices.h)
FIRING = (.08, 1.34, -.10, 0, 90, 0)


def line_of(stage):
    """The game's list of notices, with one there to make others like it."""
    if not (places := os.environ.get("DS2VR_TRIAL_PLACES")): stage.broken("DS2VR_TRIAL_PLACES names no file with the places of the game")
    way = return_trial.Way(stage, json.loads(Path(places).read_text(encoding="utf-8")), return_trial.image_base(stage.pid))
    stage.head()
    stage.hands()
    if not way.notices(): stage.unknown("no notice is there to make another like it")
    return way


def corner(stage):
    """A notice of the game shows in the corner in first person and runs out. Of the important ones alone, an ordinary one runs out unseen.
    With the setting off it waits in line as before."""
    way, seen = line_of(stage), {}
    flags = lambda at: way.read(at, 4)
    line = lambda: sum(not mark & return_trial.SHOWN for _, mark in way.notices())
    stage.note(corner=seen)
    seen["line at the start"] = line()
    gate.comes(stage, lambda: not line(), 45)
    seen["line after a while"] = left = line()  # one of a kind that the game does not show here stays in it
    stage.pause(3)
    try:
        for place, wish, urgency in (("on", 2, PLAIN), ("ordinary", 1, PLAIN), ("important", 1, CAUTION), ("off", 0, CAUTION), ("on again", 2, PLAIN)):
            stage.ask("panel", "set", "game_notices", str(wish))
            stage.pause(1)
            before = status(stage)
            at, began = way.one_more(urgency), stage.clock()
            up = gate.comes(stage, lambda: status(stage)["notice_frames"] > before["notice_frames"], COMES)
            stage.pause(.8)  # it fades in
            stage.picture(f"notice-{place.replace(' ', '-')}", full=True)
            over = gate.comes(stage, lambda: flags(at) & return_trial.SHOWN, SHOWS if place != "off" else 5)
            seen[place] = {"up": bool(up), "over": bool(over), "seconds": round(stage.clock() - began, 1), "state": status(stage)["state"]}
            if place == "off":
                stage.expect(not up and not over, f"with the setting off nothing shows and the notice waits: {seen}")
                continue
            if place == "ordinary": stage.expect(not up, f"an ordinary one is not shown to who asked for the important ones: {seen}")
            else: stage.expect(up, f"the notice is drawn in the corner: {seen}")
            stage.expect(over, f"and it has been shown to its end: {seen}")
            stage.expect(gate.comes(stage, lambda: line() <= left, 2 * SHOWS), f"no more are left in line than before, {line()} are: {seen}")
            stage.pause(2)
            frames = status(stage)["notice_frames"]
            stage.pause(1)
            stage.expect(status(stage)["notice_frames"] == frames, f"and the corner is empty again: {seen}")
    finally:
        stage.ask("panel", "set", "game_notices", "2")


def aimed(stage):
    """A notice that comes while a gun is aimed waits, and shows once the gun is down. In his test two of them ran out unseen meanwhile."""
    way, seen = line_of(stage), {}
    line = lambda: sum(not mark & return_trial.SHOWN for _, mark in way.notices())
    stage.note(aimed=seen)
    gate.comes(stage, lambda: not line(), 45)
    stage.weapon(True) or stage.unknown("the game drew no weapon")
    try:
        stage.hands(right=FIRING)
        stage.sim("grip r 1")
        stage.pause(1.5)
        stage.picture("aim-before", full=True)
        before = status(stage)["notice_frames"]
        at = way.one_more(CAUTION)
        early = gate.comes(stage, lambda: status(stage)["notice_frames"] > before, 6)
        ran = bool(way.read(at, 4) & return_trial.SHOWN)
        stage.picture("aim-notice", full=True)
        stage.sim("grip r 0")
        up = gate.comes(stage, lambda: status(stage)["notice_frames"] > before, COMES + SHOWS)
        stage.pause(.8)
        stage.picture("aim-over", full=True)
        over = gate.comes(stage, lambda: way.read(at, 4) & return_trial.SHOWN, SHOWS)
        seen.update(early=bool(early), ran_out_unseen=ran, up=bool(up), over=bool(over))
        stage.expect(not early and not ran, f"the notice waits while the gun is aimed: {seen}")
        stage.expect(up and over, f"and it shows to its end once the gun is down: {seen}")
    finally:
        stage.sim("input clear")
        stage.weapon(False)
