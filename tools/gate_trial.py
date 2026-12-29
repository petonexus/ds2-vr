"""What the trials share that only ask the game a question: its own pad, its pages, and pictures before and after a press.

The VR session owns the pad while VR is on, and the simulator takes pictures only while it is. So a press of the game's own pad
needs VR off, and its picture needs VR on again. What cannot be told is "not answered", never "no".
"""
import time

import scenes
import wheel
from stage import lens_of, rise_of

EAR = (-0.14, 1.66, 0.07, 0, 70, 0)  # the left grip beside the ear of a head at 1.7 m, as in the trial earmarks
VIEW_MS = (120, 600)                 # of a press of View: a tap, then a hold for a page that did nothing on the tap
QUIET = .05                          # a page of which more than this changes by itself cannot be said to have ignored a press


def comes(stage, test, seconds):
    """What test() gave once it was true, or the last thing it gave: no answer in time is not the mod's fault, as in stage.until."""
    end = stage.clock() + seconds
    while not (value := test()) and stage.clock() < end:
        stage.pause(.1)
    return value


def flat(stage):
    """VR off, with the virtual controller on the game's own pad."""
    stage.ask("vr", "off", patience=30)
    stage.until("VR off and the pad the game's own",
                lambda: stage.ask("vr", "status")["state"] == "off" and not stage.ask("pad", "status")["xr"], 10)
    stage.ask("pad", "hold", "10000")
    if not comes(stage, lambda: stage.ask("pad", "status")["connected"], scenes.CONNECT):
        stage.broken("the game does not pick up the virtual controller")
    stage.pause(1.5)  # a tap right after VR goes off is lost while the game takes its own camera back


def headset(stage):
    """VR on again in the free world, for the checks after every trial: a new session counts its frames from nothing."""
    stage.eyes()
    stage.first = stage.snapshot()


def tap(stage, button, ms=scenes.PRESS_MS):
    """One press of the game's own pad, and whether the game read it: the press begins with the next look it takes at the pad."""
    stage.ask("pad", "hold", "10000")
    reply = stage.ask("pad", button, str(ms))
    if not reply.get("ok"):
        stage.broken(f"the pad refused {button}: {reply.get('why')}")
    polls = stage.ask("pad", "status")["polls"]
    read = comes(stage, lambda: stage.ask("pad", "status")["polls"] > polls, 1)
    stage.pause(ms / 1000)
    return read


def pages(stage):
    """The open pages, bottom first, once they stand still. () is the free world, None what cannot be read."""
    return scenes.steady(stage.ask("menu"))


def reach(stage, wanted):
    return wanted if comes(stage, lambda: pages(stage) == wanted, scenes.UI_WAIT) else None


def above_map(stage):
    now = pages(stage) or ()
    return now if scenes.over_terminal(now) else None


def to_system(stage):
    """From the map to System, as scenes.load_scene goes: the wheel says where it stands only by the page that A opens."""
    presses, known = ("up",), None
    for _ in range(scenes.WHEEL):
        stage.pause(scenes.UNFOLD)
        for button, wait in (("left", scenes.OPEN), *((press, scenes.STEP) for press in presses), ("a", 0)):
            tap(stage, button)
            stage.pause(wait)
        shown = comes(stage, lambda: above_map(stage), scenes.UI_WAIT)
        if shown in (None, scenes.SYSTEM):
            return shown
        tap(stage, "b")
        if not reach(stage, scenes.TERMINAL):
            return None
        presses, known = wheel.way(shown[len(scenes.TERMINAL)], presses, known)
    return None


def open_page(stage, page):
    """From the free world to "map", "system" or "cargo". Its pages, or None."""
    tap(stage, "start")
    if not reach(stage, scenes.TERMINAL):
        if pages(stage) == scenes.SYSTEM_ALONE:
            stage.unknown("Start shows [19] without the map, which only a new game cures")
        return None
    if page == "system":
        return to_system(stage)
    stage.pause(scenes.UNFOLD)
    if page == "map":
        return scenes.TERMINAL
    tap(stage, "a")  # on the map itself, with its wheel not open
    return reach(stage, scenes.CARGO)


def close(stage):
    """B on each page that is open, until the world stays free."""
    scenes.leave(stage.ask, lambda text: None, time.monotonic() + 30)


def see(stage, name):
    """A picture of the page as the headset shows it, and VR off again."""
    reply = stage.ask("vr", "on")
    if "state" not in reply or not comes(stage, lambda: stage.ask("vr", "status")["state"] in ("screen", "eyes"), 30):
        stage.broken(f"VR shows nothing over the page: {reply}")
    stage.pause(1)
    stage.picture(name, full=True)
    flat(stage)


def differs(stage, first, second):
    """The share of the left eye's picture that is not the same. In squares of 8 pixels, so that grain does not count."""
    import numpy as np
    from PIL import Image
    small = []
    for name in (first, second):
        with Image.open(stage.folder / f"{name}_left.png") as picture:
            size = picture.width // 8, picture.height // 8
            small.append(np.asarray(picture.convert("L").resize(size, Image.BOX), dtype=float))
    return round(float((np.abs(small[0] - small[1]) > 12).mean()), 4)


def view_on(stage, page):
    """Whether View does something on a page. The first two pictures have no press between them: what differs there is the page's own."""
    here = open_page(stage, page)
    row = {"answer": "not answered", "pages": here}
    if here:
        see(stage, f"{page}-before")
        see(stage, last := f"{page}-still")
        row["by itself"] = quiet = differs(stage, f"{page}-before", last)
        for ms in VIEW_MS:
            if pages(stage) != here or not tap(stage, "back", ms):
                row["why"] = f"before {ms} ms the page went away, or the game did not read the press"
                break
            stage.pause(1)
            after, name = pages(stage), f"{page}-{ms}"
            see(stage, name)
            row[f"{ms} ms"] = moved = differs(stage, last, name)
            if after != here or moved > max(3 * quiet, quiet + .002):
                row |= {"answer": "changed", "pages after": after}
                break
            last = name
        else:
            row["answer"] = "nothing" if quiet < QUIET else "not answered"
    close(stage)
    return row


def photo(stage):
    """Whether LB with Menu brings up the photo mode in the world, by the game's own state 77. The map instead is what Menu does
    alone, so that is a no."""
    up = lambda: stage.ask("menu").get("photo_mode")
    if up() is not False:
        return {"answer": "not answered", "why": "state 77 cannot be read, or is up already"}
    read = tap(stage, "lb+start", 200)
    came = comes(stage, up, 4)
    row = {"answer": "changed" if came else "nothing" if read and came is False else "not answered", "pages after": pages(stage)}
    for _ in range(4):
        if not up():
            break
        tap(stage, "b", 120)
        stage.pause(1.5)
    if up():
        stage.broken("the photo mode does not close with B")
    close(stage)
    return row


def marks(stage, on):
    """Grip held at the left ear, or let go: the game's own marks in view, or gone."""
    shown = lambda: bool(stage.ask("vr", "status")["native_marks"])
    stage.sim("grip l 0")
    if on:
        stage.hands(left=EAR)
        stage.pause(.3)
        stage.sim("grip l 1")
    else:
        stage.hands()
    stage.until("the marks to come" if on else "the marks to go", lambda: shown() == on, 3)
    stage.pause(1)


def goal_marks(stage, looks=10):
    """What `markers` says over two seconds, as the game writes its list anew all the time. The last good answer and how many of the
    looks gave it."""
    said = []
    for _ in range(looks):
        said.append(stage.ask("markers"))
        stage.pause(.2)
    good = [one for one in said if one.get("ok")]
    if not good or not good[-1]["mission"]:
        return {"answer": "not answered", "why": "no step in the menu, so no mission to look for" if good else said[-1].get("why")}
    places = lambda one: [mark["place"] for mark in one["marks"]]
    same = sum(places(one) == places(good[-1]) for one in good)
    return {"answer": "places" if good[-1]["mine"] else "no place", "looks": looks, "good": len(good), "same": same, **good[-1]}


def pixel(stage, place, record):
    """Where a place in the world should stand in the left eye's picture, from its left upper corner, with the head at rest. None
    behind the player. It is the direction only: the few centimetres from the view to that eye are nothing at this distance."""
    frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
    at, ahead, up = frame[11:14], frame[14:17], frame[17:20]
    side = [ahead[1] * up[2] - ahead[2] * up[1], ahead[2] * up[0] - ahead[0] * up[2], ahead[0] * up[1] - ahead[1] * up[0]]
    right, forward, above = (sum((p - a) * x for p, a, x in zip(place, at, axis)) for axis in (side, ahead, up))
    if forward <= 0:
        return None
    (left, other), (top, bottom) = lens_of(record)[:2], rise_of(record)
    return [round((left + right / forward) / (left + other) * record["width"]),
            round((top - above / forward) / (top + bottom) * record["height"])]


def x_has_a_use(stage):
    """What X would do here instead of marking, as far as the mod can read it: a use, a ride, or a prompt of any kind on the view."""
    now, inputs = stage.ask("vr", "status"), stage.ask("arms", "inputs")
    if not inputs.get("ok"):
        return f"the offers cannot be read: {inputs.get('why')}"
    if inputs["offers"] or now["ride_offer"] != "none" or now["prompt"] != "nothing":
        return {"offers": inputs["offers"], "ride": now["ride_offer"], "prompt": now["prompt"]}
    return None


def lens(stage):
    """The tangent of half the width of the game's own view. A far view has a small one."""
    drawn = stage.ask("view").get("calls", 0)
    comes(stage, lambda: stage.ask("view").get("calls", 0) > drawn, 3)
    frustum = (((stage.ask("view").get("last") or {}).get("record")) or {}).get("frustum")
    return round((frustum["right"] - frustum["left"]) / 2 / frustum["near"], 3) if frustum else None


def mark_from_afar(stage):
    """With VR off: the game's far view by the click of the right stick, X in it, and out again. Whether X was pressed in it."""
    stage.ask("view", "start")
    row = {"lens": [lens(stage)]}
    tap(stage, "rs", 120)
    stage.pause(1.5)
    row["lens"].append(lens(stage))
    wide, far = row["lens"]
    row["far view"] = bool(wide and far) and far < .8 * wide
    if row["far view"]:
        row["x read"] = tap(stage, "x", 150)
        stage.pause(1.5)
        for button in ("rs", "b"):  # the same click should close it; B is the way out of most things
            tap(stage, button, 120)
            stage.pause(1.5)
            row["lens"].append(lens(stage))
            if (row["lens"][-1] or 0) > .8 * wide:
                break
        else:
            stage.broken(f"the game's far view does not close: {row}")
    return row


def y_tap(stage, following=False):
    """The left Y draws what was used last or puts it away, and with the left grip closed takes the next item, as in the trial
    equipment. What is in the hands then."""
    held = lambda: stage.ask("gun").get("gun") or {}
    stage.sim(f"grip l {int(following)}")
    stage.pause(.35)
    stage.sim("btn y press 170")
    stage.pause(.55)
    stage.sim("grip l 0")
    stage.pause(1)
    comes(stage, lambda: held().get("state") not in (1, 9), 4)
    return held()
