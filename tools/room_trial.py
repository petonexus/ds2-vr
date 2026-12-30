"""The player's room in the ship, seen through the player's eyes: the eyes over the shoulders of the body that sits there, a mark
for each thing that can be done, its words where the player looks, and the way to the next place."""
import math

import body_measure
import gate_trial as gate
from board_return_trial import heading
from stage import Failed, Unknown

# From each shoulder up to the eyes, in metres. A body has 25 cm. One that leans back in a bed has less, and none has 35, which is
# what the player saw as a head far above the shoulders.
EYES_OVER = .05, .30
BESIDE = 75  # degrees that the view may face away from the body at a place: 60 that the mod allows, and what the body sways
YAWS, PITCHES = range(-75, 76, 15), (0, -30)
# The button of each choice (EDSFunction), from the game's own table of keys. The others have the D-pad or a stick.
BUTTONS = {307: "y", 308: "x", 309: "a", 310: "b", 311: "x", 312: "y"}
ANSWER = 156  # the game's own question at the end of a talk: Y goes on, B goes back
LOADING = 12  # the page number of the game's loading screen (scenes.py)
ACTS = {6, 19, 20}  # the game's states while a scene of it has the picture, 19 a film from a file: those that free movement never has
LOADS, SKIPS = 120, 8  # seconds of loading on the way out, which took 45, and how often A is held to skip a scene before this gives up
EAR = .14, 1.66, .07, 0, 70, 0  # the right grip beside the ear of a head at 1.7 m: its stick is the D-pad there (core::EarPad)
STRETCH = 6  # seconds without a scene, a page or first person after the loading: more than a scene leaves between two of its films
MIRROR = 15  # seconds in which first person comes back after VR goes on, where nothing holds it
CHOOSE = 150  # seconds after which no other choice is begun
FAR = 115  # degrees that a head and the neck under it look aside at most
MOST_PAGES = 6
AROUND = {"ahead": (0, 0), "left": (60, 0), "right": (-60, 0), "down": (0, -50)}


def status(stage):
    now = stage.ask("vr", "status")
    return now, now.get("room") or {}


def shown(stage):
    """The room at a place that is shown in first person, or None."""
    now, room = status(stage)
    ready = now.get("state") == "eyes" and now.get("first_person") and room.get("shown") and room.get("interface")
    return room if ready else None


def arrive(stage, seconds=15):
    """Both eyes in the room, with its own interface. A scene that is elsewhere is the bench's fault."""
    room = status(stage)[1]
    if not room:
        stage.broken("this build of the mod says nothing of the player's room")
    stage.expect(room["known"], "the mod knows this build's room")
    try:
        return stage.until("first person at a place of the room, with the room's interface", lambda: shown(stage), seconds)
    except Failed:
        now, room = status(stage)
        stage.note(room=room, screen=now.get("screen_reason"))
        if room.get("place") is None:
            stage.broken("start at a place of the player's room")
        raise


def losses(stage):
    """How often first person has given a place back for want of its marks."""
    return status(stage)[1].get("losses", 0)


def names_stay(stage, before, seconds=5):
    """The names of what can be done are there in first person and stay. In his headset they were gone for good after the game's
    terminal (25 December 2026), so a trial that sees first person come back has not seen enough."""
    try:
        stage.until("the names at the place in first person", lambda: (shown(stage) or {}).get("marks"), 8)
        rows, end = [], stage.clock() + seconds
        while stage.clock() < end:
            stage.pause(.5)
            rows.append((shown(stage) or {}).get("marks", 0))
    finally:
        now, room = status(stage)
        stage.note(room_names={"room": room, "screen": now.get("screen_reason")})
    stage.expect(all(rows), f"the names stay there: {rows}")
    stage.expect(losses(stage) == before, "and the mod never had to give the place back to the flat screen")


def over_shoulders(stage):
    """How far the eyes stand above each shoulder, over the same root."""
    stage.ask("path", "start")
    try:
        stage.pause(.6)
        arms = stage.ask("arms")
        record = arms.get("written") or arms.get("last") or {}
        joints = record.get("joints") or {}
        eyes = body_measure.camera(stage, record.get("tick"))["height"]
        return [round(eyes - body_measure.point(stage, (joints.get(f"{side}_shoulder") or {}).get("model"), f"{side} shoulder")[2], 3)
                for side in ("left", "right")]
    finally:
        stage.ask("path", "stop")


def faces(stage):
    """How many degrees the view faces to the left of the body that sits there, with the head ahead."""
    stage.ask("path", "start")
    try:
        stage.pause(.4)
        frame = body_measure.camera(stage)["frame"]
        return round((heading(frame[14:17]) - heading(frame[23:26]) + 180) % 360 - 180)
    finally:
        stage.ask("path", "stop")


def neutral(stage):
    """The height at which the head is where the body has it. Without a measured one the head stands as the bench puts it."""
    try:
        return stage.neutral_height()
    except Unknown as why:
        stage.note(neutral=f"not measured: {why}")
        return 1.7


def pictures(stage, prefix, height, seen):
    """What the player sees at a place, before anything is measured or judged: a person decides with these."""
    for name, (yaw, pitch) in AROUND.items():
        stage.head(yaw=yaw, pitch=pitch, y=height)
        stage.pause(.6)
        stage.look(f"{prefix}-{name}")
        now, room = status(stage)
        seen[f"{prefix}-{name}"] = {"state": now.get("state"), "first_person": now.get("first_person"), "room": room}
    stage.head(y=height)


def sit(stage, height, places):
    """Measure the body of the place where the player is now. `fit` judges it at the end."""
    room = arrive(stage)
    stage.head(y=height)
    row = {"place": room["place"], "eyes_over_shoulders_m": None}
    places.append(row)
    try:
        row["view_left_of_body_deg"] = faces(stage)
        row["eyes_over_shoulders_m"] = over_shoulders(stage)
    except Unknown as why:
        row["why"] = str(why)
    return room


def fit(stage, places):
    for row in places:
        gaps = row["eyes_over_shoulders_m"]
        stage.expect(gaps is None or all(EYES_OVER[0] < gap < EYES_OVER[1] for gap in gaps),
                     f"at place {row['place']} the eyes stand over the shoulders of their own body: {gaps} m")
        way = row.get("view_left_of_body_deg")
        stage.expect(way is None or abs(way) < BESIDE, f"at place {row['place']} the view faces ahead of the body: {way} degrees to its left")
    if any(row["eyes_over_shoulders_m"] is None for row in places):
        stage.unknown(f"the shoulders were not read at each place: {places}")


def aim(stage, room):
    """For each mark, how far under it the game's own camera has it, in degrees, while the player looks straight at it. The game takes
    a mark near the middle of its camera, which stands higher than the eyes. A number for a person, no verdict."""
    stage.ask("path", "start")
    try:
        stage.pause(.6)
        frame = body_measure.camera(stage)["frame"]
    finally:
        stage.ask("path", "stop")
    game, eyes = frame[2:5], frame[11:14]
    up = lambda at, place: math.degrees(math.atan2(place[2] - at[2], math.dist(at[:2], place[:2])))
    return [{"action": action, "metres": round(math.dist(eyes, place), 2), "under_deg": round(up(eyes, place) - up(game, place), 1)}
            for action, *place in room.get("marks_at") or []]


def caption_evidence(room):
    """Indices into this sample's marks_at. A shared button cannot tell which mark is in focus."""
    if not room.get("shown") or not room.get("interface") or "focus_mask" not in room:
        return {}
    slots = range(len(room.get("marks_at") or []))
    labels = {name: [i for i in slots if room.get(name + "_mask", 0) & (1 << i)] for name in ("focus", "sleep", "pack")}
    return {**labels, **{key: room.get(key) for key in ("named_marks", "sleep_frames", "pack_frames")}}


def sweep(stage, height):
    """What the game marks, and names, for each way that the head looks. A look without first person is a row of its own."""
    rows = []
    for pitch in PITCHES:
        for yaw in YAWS:
            stage.head(yaw=yaw, pitch=pitch, y=height)
            stage.pause(.4)
            room = shown(stage) or {}
            rows.append({"yaw": yaw, "pitch": pitch, "lost": not room, "marks": room.get("marks", 0),
                         "looked_at": room.get("looked_at", 0), "action": room.get("action", -1)})
            if evidence := caption_evidence(room):
                rows[-1]["captions"] = evidence
    stage.head(y=height)
    return rows


def offers(stage, height):
    """The head turned to each mark of the place in turn, and what the game says there. Two marks can share a button, and one can stand
    beside another or far aside, so a look in steps does not find them all. The game goes by the middle of its own camera."""
    stage.head(y=height)
    marks = (shown(stage) or {}).get("marks_at") or []
    stage.ask("path", "start")
    try:
        stage.pause(.6)
        frame = body_measure.camera(stage)["frame"]
    finally:
        stage.ask("path", "stop")
    game, ahead, rows = frame[2:5], heading(frame[14:17]), []
    for action, *place in marks:
        way = [a - b for a, b in zip(place, game)]
        yaw = round((heading(way) - ahead + 180) % 360 - 180, 1)
        row = {"action": action, "mark": [round(value, 1) for value in place], "yaw": yaw,
               "pitch": round(math.degrees(math.atan2(way[2], math.hypot(*way[:2]))), 1)}
        rows.append(row)
        if abs(yaw) <= FAR:
            stage.head(yaw=yaw, pitch=row["pitch"], y=height)
            stage.pause(.5)
            room = shown(stage) or {}
            row["named"] = bool(room.get("looked_at")) and room.get("action") == action
    stage.head(y=height)
    return rows


def look_around(stage):
    places, seen, height = [], {}, neutral(stage)
    stage.note(room_places=places, room_seen=seen)
    stage.hands()
    before = arrive(stage)
    pictures(stage, "rest", height, seen)
    sit(stage, height, places)
    stage.note(room_aim=aim(stage, status(stage)[1]))
    rows = sweep(stage, height)
    stage.note(room_marks=rows)
    named = {row["action"]: row for row in reversed(rows) if row["looked_at"]}
    for number, row in enumerate(list(named.values())[:3], 1):
        stage.head(yaw=row["yaw"], pitch=row["pitch"], y=height)
        stage.pause(.5)
        stage.look(f"mark-{number}")
    stage.head(y=height)
    marks = max(row["marks"] for row in rows)
    stage.expect(not any(row["lost"] for row in rows), "first person stays while the player looks around")
    stage.expect(marks, "the game marks what can be done at this place")
    stage.expect(named, "it says what to press for the one that the player looks at")
    stage.expect(marks == 1 or len(named) > 1, "each of the marks answers to the look, not always the same one")
    stage.expect(arrive(stage)["frames"] > before["frames"], "the marks are drawn over both eyes")
    fit(stage, places)


def pages(stage):
    return stage.ask("menu").get("pages") or []


def outside(now, room):
    return bool(now.get("state") == "eyes" and now.get("first_person") and room.get("known") and room.get("place") is None)


def acts(stage):
    """The states of a scene that the game plays now, and none under a menu or while either cannot be read."""
    menu = stage.ask("menu")
    return sorted(ACTS & set(stage.ask("scene").get("states") or [])) if menu.get("known") and menu.get("pages") == [] else []


def stretch(stage):
    """What stands behind the flat screen where the player walks and no scene plays: the game's states, how many views it draws (the
    two eyes need a single one) and its mirror surfaces. The states alone tell a stretch from a scene, not what the camera does."""
    now = stage.ask("vr", "status")
    return {"states": stage.ask("scene").get("states"), "views": (stage.ask("view").get("last") or {}).get("view_count"),
            "mirror": now.get("mirror"), "why": now.get("screen_reason")}


def visit(stage, rests):
    """VR off and on again, with the mirror's switch turned in between, once the pair has let the renderer go."""
    stage.ask("vr", "off", patience=30)
    stage.until("VR off", lambda: status(stage)[0].get("state") == "off", 10)
    stage.pause(1)
    stage.ask("set", "mirror.rest", rests)
    stage.ask("vr", "on")


def mirror_and_back(stage, name):
    """Where the game has a mirror surface the mod holds it back for first person. A visit of VR with the switch off keeps the flat
    screen, as in run S053, and the next one with it on has first person: so the surface was the reason. The switch turns
    only between two visits, because a pair cannot give the renderer back to a game that draws two views. A surface that the game does
    not draw from here says nothing about the reason, and nothing against the way out."""
    eyes = lambda: outside(*status(stage))
    mirror = stage.ask("vr", "status").get("mirror") or {}
    stage.note(room_mirror=mirror)
    if not mirror.get("rests"):
        return
    try:
        visit(stage, "0")
        came = gate.comes(stage, eyes, MIRROR)
        drawn = stretch(stage)
        stage.note(room_mirror_drawn=drawn, room_mirror_told=not came)
        stage.expect(not (drawn["mirror"] or {}).get("rests"), f"the switch gives the game its mirror back: {drawn}")
        if not came:
            stage.picture(f"{name}-mirror")
            stage.expect(drawn["views"] == 2, f"the flat screen stays because the game draws two views with its mirror: {drawn}")
    finally:
        visit(stage, "1")
    stage.until("first person again without the mirror", eyes, 20)
    stage.first = stage.snapshot()  # a new session counts its frames from nothing
    stage.look(f"{name}-no-mirror")


def answer(stage):
    """The left one of the two answers that a scene can wait for, which A does not skip (S068, 005): a push of the D-pad."""
    stage.head()
    stage.hands(right=EAR)
    stage.pause(.4)
    stage.stick(-1, 0, "r")
    stage.pause(.5)
    stage.stick(0, 0, "r")
    stage.hands()
    stage.pause(1)


def scene_and_pause(stage, name):
    """The scene that the game plays, for a person to look at, and the game's own pause in it: a short press of the menu button opens it,
    it stays, and another one closes it, but only where a page stands: it would open the pause that the first one did not. Numbers and
    pictures, no verdict: nothing of it keeps the player from getting out."""
    said = {"states": acts(stage), "vr": stage.ask("vr", "status").get("state")}
    stage.note(room_scene=said)
    stage.picture(f"{name}-scene-1")
    stage.pause(6)
    stage.picture(f"{name}-scene-2")
    if not acts(stage):
        return
    stage.press("menu")
    said["pause"] = []
    for _ in range(8):
        stage.pause(.5)
        said["pause"].append({"pages": pages(stage), "states": stage.ask("scene").get("states"), "panel": stage.ask("panel").get("open")})
    stage.picture(f"{name}-scene-paused")
    if pages(stage):
        stage.press("menu")
        stage.pause(1.5)
    said["pause_left"] = pages(stage)


def after_choice(stage, name, seconds=75, scene=scene_and_pause):
    """First person again after a choice, at a place or out of the room. A page of the game that the choice opens is photographed and
    closed with B, and so is the question at the end of a talk. The loading screen is waited out, LOADS seconds at most, and the
    count of `seconds` begins again after it. A scene that the game plays then is seen, paused once and skipped as a player does it,
    A held down until the circle beside it is full, and where it stays all the same it is given an answer. One that stays after SKIPS
    of both ends this. A stretch that is played, with the flat screen and no scene, is none: nothing is skipped there, and what the game
    draws in it is noted (stretch). Returns what the room says then and the pages that were closed."""
    closed, asked, since, loaded, held, played = [], [], [stage.clock()], [], [], []

    def back():
        open_now = pages(stage)
        if LOADING in open_now:
            loaded[:] = [*loaded[:1], stage.clock()] if loaded else [stage.clock()]
            stage.note(room_loading_s=round(loaded[-1] - loaded[0], 1))
            if loaded[-1] - loaded[0] <= LOADS:
                since[0] = stage.clock()
        if stage.clock() - since[0] > seconds:
            where = f", in a stretch that is played: {stretch(stage)}" if played else ""
            raise Failed(f"first person where the choice ends: not after {seconds} s without the loading screen{where}")
        if LOADING in open_now:
            stage.pause(1)
            return None
        if open_now:
            if len(closed) >= MOST_PAGES:
                stage.unknown(f"B does not close the pages {open_now}: read the picture {name}-page-{len(closed)}")
            closed.append(open_now)
            stage.pause(1)
            stage.picture(f"{name}-page-{len(closed)}")
            stage.press("b", 250)
            stage.pause(1)
            return None
        now, room = status(stage)
        if room.get("place") is None and room.get("action") == ANSWER:
            asked.append(stage.clock())
            if stage.clock() - asked[0] >= 2:
                stage.press("b", 250)
                asked.clear()
            return None
        there = shown(stage) or (room if outside(now, room) and not acts(stage) else None)
        if not there and loaded and stage.clock() - loaded[-1] >= 3 and acts(stage):
            if not held:
                scene(stage, name)
                since[0] = stage.clock()  # what was measured in it, up to a minute, is not the way out's time
            if len(held) >= SKIPS:
                stage.unknown(f"A held down does not end the scene: read the pictures {name}-scene-2 and {name}-stuck")
            if before := acts(stage):
                stage.press("a", 4000)
                stage.pause(3)
                stage.picture(f"{name}-skip-{len(held) + 1}")  # the circle fills as A stays down
                stage.pause(3)
                held.append({"states": before, "after": acts(stage)})
                if held[-1]["after"]:
                    answer(stage)
                    stage.picture(f"{name}-answer-{len(held)}")
                    held[-1]["answered"] = acts(stage)
                stage.note(room_scene_skips=held)
                since[0] = stage.clock()
        if there or not loaded or acts(stage):
            played.clear()
        elif not played or played[0] is not None and stage.clock() - played[0] >= STRETCH:
            if played:
                stage.note(room_stretch=stretch(stage))
                stage.picture(f"{name}-stretch")
            played[:] = [None if played else stage.clock()]
        return there
    try:
        return stage.until("first person where the choice ends", back, 2 * seconds + LOADS), closed
    except (Failed, Unknown):
        now, room = status(stage)
        stage.picture(f"{name}-stuck")
        stage.note(room=room, screen=now.get("screen_reason"))
        raise


def change_place(stage, most=6, leave=False, scene=scene_and_pause):
    """Do what the game offers, up to `most` times: the flat screen while the body walks, and first person where it ends. With
    `leave`, until the player stands outside the room, and what has Y goes first, as the suit has: the likely way out."""
    places, visits, seen, unpressed, offered, height = [], [], {}, {}, {}, neutral(stage)
    stage.context["restore_private_scene"] = True  # the body ends somewhere else
    stage.note(room_places=places, room_visits=visits, room_seen=seen, room_other_buttons=unpressed, room_offers=offered)
    stage.hands()
    given_back = losses(stage)
    arrive(stage)
    pictures(stage, "start", height, seen)
    began = stage.clock()
    for number in range(1, most + 1):
        if stage.clock() - began > CHOOSE:
            break
        room = sit(stage, height, places)
        found = offers(stage, height)
        offered[f"{number} at {room['place']}"] = found
        options = [row for row in found if row.get("named")]
        others = sorted({row["action"] for row in options if row["action"] not in BUTTONS})
        if others:
            unpressed[room["place"]] = others
        done = [(visit["from"], visit["mark"]) for visit in visits]
        everywhere = {visit["action"] for visit in visits}
        fresh = [row for row in options if row["action"] in BUTTONS and (room["place"], row["mark"]) not in done]
        fresh.sort(key=lambda row: row["action"] != 307 if leave else row["action"] in everywhere)
        if not fresh:
            break
        row, action = fresh[0], fresh[0]["action"]
        stage.head(yaw=row["yaw"], pitch=row["pitch"], y=height)
        stage.pause(.5)
        stage.look(f"before-{number}")
        stage.press(BUTTONS[action], 300)
        pressed = stage.clock()
        try:
            stage.until("the choice", lambda: status(stage)[1].get("place") is None or pages(stage), 3)
        except Failed:
            stage.unknown(f"{BUTTONS[action].upper()} does nothing for action {action}: read the button in the picture before-{number}")
        stage.until("the flat screen while the body gets up", lambda: status(stage)[0].get("state") == "screen", 3)
        after, closed = after_choice(stage, f"after-{number}", scene=scene)
        visits.append({"from": room["place"], "action": action, "mark": row["mark"], "to": after["place"], "pages": closed,
                       "flat_s": round(stage.clock() - pressed, 1)})
        pictures(stage, f"arrived-{number}", height, seen)
        if after["place"] is None:
            break
    stage.expect(visits, "something can be done at the first place")
    left = visits[-1]["to"] is None
    if leave and not left:
        stage.unknown(f"no choice led out of the room: {visits}")
    stage.expect(losses(stage) == given_back, f"no place lost its names in first person: {status(stage)[1]}")
    if not left:
        sit(stage, height, places)
    fit(stage, places)
    if left:  # last, because VR goes off for it
        mirror_and_back(stage, f"arrived-{len(visits)}")
