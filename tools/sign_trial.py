"""The game's own list of signs: whether it opens while D-pad down is held, in first person and on the flat screen, and what it offers.
Nothing is written and nothing is placed: a sign goes down only at a press inside the open list, and none is made here. Where the game keeps
the list comes from a file of the lab, named by DS2VR_TRIAL_PLACES."""
import json
import os
from pathlib import Path

import gate_trial as gate
from flock_trial import image_base
from return_trial import Way

EAR = (0.14, 1.66, 0.07, 0, 70, 0)  # the right grip beside the ear of a head at 1.7 m, as in the trial dpad
HOLD, EVERY = 2.0, .1               # seconds that the direction is held, and between two looks
OPEN, ALLOWED = 1, 2                # the flags of a list


def held(stage, way, at, places):
    """The flags of the list over one hold, and its rows from the moment it is open."""
    end, seen, rows = stage.clock() + HOLD, 0, None
    while stage.clock() < end:
        flags = way.read(at + places["signs"]["flags"], 1)
        seen |= flags
        if flags & OPEN and rows is None: rows = listed(way, at, places)
        stage.pause(EVERY)
    return {"opened": bool(seen & OPEN), "allowed": bool(seen & ALLOWED), "rows": rows}


def listed(way, at, places):
    """Category, number and answer of each sign: 18 is one that may be placed here."""
    signs = places["signs"]
    count = min(way.read(at + signs["count"], 1), signs["most"])
    first = at + signs["first"]
    return [[way.read(first + n * signs["each"] + byte, 1) for byte in range(3)] for n in range(count)]


def run(stage):
    if not (named := os.environ.get("DS2VR_TRIAL_PLACES")): stage.broken("DS2VR_TRIAL_PLACES names no file with the places of the game")
    places = json.loads(Path(named).read_text(encoding="utf-8"))
    way = Way(stage, places, image_base(stage.pid))
    at = way.follow("lists")
    stage.hands()
    stage.pause(1)
    rest = way.read(at + places["signs"]["flags"], 1)
    try:
        stage.hands(right=EAR)
        stage.pause(.6)
        stage.stick(0, -1, "r")
        first_person = held(stage, way, at, places)
        stage.picture("first-person")
    finally:
        stage.stick(0, 0, "r")
        stage.hands()
    stage.pause(1)
    gate.flat(stage)
    try:
        stage.ask("pad", "hold", "10000")
        stage.ask("pad", "down", str(round(HOLD * 1000)))
        flat = held(stage, way, at, places)
    finally:
        stage.pause(1)
        gate.headset(stage)
    stage.note(signs={"at_rest": rest, "first_person": first_person, "flat": flat})
    if not flat["opened"]: stage.unknown("the list does not open on the flat screen here either, so first person proves nothing")
    stage.expect(bool(flat["rows"]), "the open list names its signs")
