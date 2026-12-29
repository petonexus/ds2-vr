"""All his cargo in a list that the right hand opens low behind his back (issue 148), and the label on a box before his eyes (issue 140)."""
import math

from body_measure import point
from cargo_grips import triple
from cargo_hands import bring, cargo, from_the_back
from gate_trial import comes
import menus_trial as menus

# The right grip of a player whose eyes are at 1.7 m. Behind the back: 28 cm behind the eyes, 55 below them, nearer the middle than
# the holster. At the shoulder a hand that opens stows. The last one is beside the thigh, where no eye reads a label.
BEHIND, SHOULDER, LOW = (.02, 1.15, .28, 0, 0, 0), (.2, 1.5, .35, 0, 0, 0), (.38, .95, -.10, 0, 0, 0)
NOTES = {"settled": "done", "in_order": "in_order"}  # what the list writes, and the count of the mod that must have grown
AHEAD, UNDER = (.40, .50, .32), .12  # of the held piece from the eyes. How far its near face then is depends on the piece, so three tries


def status(stage):
    return stage.ask("vr", "status")


def listed(stage):
    return cargo(stage)["cargo"]["list"]


def carried(stage):
    """The numbers of the pieces on his back and in both hands, as the game has them. It answers nothing while they change."""
    now = comes(stage, lambda: (r := stage.ask("arms", "cargo")).get("ok") and r, 3)
    return now or stage.unknown("the game's own cargo cannot be read")


def every(now):
    return sorted(now["back"] + now["left"] + now["right"])


def stands(stage):
    """Where the view and the body face, in degrees to the left, and how high the game's camera is over the ground."""
    frame = stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]
    return [math.degrees(math.atan2(-frame[i], frame[i + 1])) for i in (14, 23)], frame[4] - frame[22]


def ready(stage):
    stage.until("first person", lambda: status(stage)["first_person"], 15)
    stage.ask("path", "start")
    stage.pause(.5)
    return carried(stage)


def open_list(stage, name):
    """The open hand comes from the front, rests low behind the back, and the list stands in the headset. Its rows."""
    stage.hands()
    stage.pause(.4)
    shown = status(stage)["cargo_list_frames"]
    stage.hands(right=BEHIND)
    stage.until(f"{name}: the list for a hand that rests behind the back", lambda: listed(stage)["open"], 3)
    rows = comes(stage, lambda: listed(stage)["rows"], 2)
    stage.note(**{name + "_rows": rows})
    if not rows:
        stage.unknown("the list is empty: nothing on him to list in this scene, or the mod read none of it")
    stage.until(f"{name}: the list in the headset", lambda: status(stage)["cargo_list_frames"] > shown, 3)
    return rows


def step(stage, x, y):
    """One short push of the right stick, and the row that is lit after it."""
    stage.stick(x, y, "r")
    stage.pause(.15)
    stage.stick(0, 0, "r")
    stage.pause(.25)
    return status(stage)["cargo_list_row"]


def go_to(stage, row):
    for _ in range(row):
        step(stage, 0, -1)
    lit = status(stage)["cargo_list_row"]
    stage.expect(lit == row, f"{row} pushes down light row {row + 1} (it is row {lit + 1})")


def close_list(stage):
    stage.hands()
    stage.until("a hand that comes to the front to close the list", lambda: not listed(stage)["open"], 2)


def look_through(stage, have, rows):
    """The stick goes through the open list and does nothing else. Then the hand comes to the front, and nothing has changed."""
    ids = [row["id"] for row in rows]
    stage.expect(len(set(ids)) == len(ids) and set(have["back"]) <= set(ids), f"each piece on his back has one row ({ids}, {have['back']})")
    before, faced, last = listed(stage), stands(stage), len(rows) - 1
    lit = [status(stage)["cargo_list_row"], step(stage, 0, -1), step(stage, 0, -1), step(stage, 1, 0), step(stage, 0, 1)]
    wanted = [0, min(1, last), min(2, last), min(2, last), max(min(2, last) - 1, 0)]
    after = stands(stage)
    turned = max(abs(math.remainder(b - a, 360)) for a, b in zip(faced[0], after[0]))
    stage.note(lit=lit, turned=turned, sank=faced[1] - after[1])
    stage.expect(lit == wanted, f"down, down, aside and up light the rows {wanted} ({lit})")
    stage.expect(turned < 1 and abs(faced[1] - after[1]) < .1, f"and turn or crouch nobody ({turned:.1f} degrees, {100 * (faced[1] - after[1]):.0f} cm down)")
    close_list(stage)
    stage.pause(.6)
    then = listed(stage)
    same = all(then[key] == before[key] for key in ("taken", "refused")) and carried(stage) == have
    stage.expect(same, "a list that is only read changes nothing on him")


def take_a_row(stage, have):
    """The grip takes the lit piece out of the list into the right hand, and the hand then stows it at the shoulder."""
    rows = open_list(stage, "again")
    fitting = [n for n, row in enumerate(rows) if row["fits"] and not row.get("settles")]
    if not fitting:
        stage.unknown(f"the game lets the right hand have none of these {len(rows)} pieces")
    wanted = rows[fitting[-1]]["id"]
    go_to(stage, fitting[-1])
    stage.context["restore_private_scene"] = True
    stage.sim("grip r 1")
    comes(stage, lambda: carried(stage)["right"], 5)
    now = carried(stage)
    stage.note(wanted=wanted, then=now, list_then=listed(stage))
    stage.expect(now["right"] == [wanted], f"the lit piece comes into the right hand ({now['right']}, wanted {wanted})")
    stage.until("the list to go with the piece", lambda: not listed(stage)["open"], 1)  # the mod's two threads agree on it within .15 s
    lost = sorted(set(every(have)) - {wanted} - set(every(now)))
    stage.expect(not lost and len(set(every(now))) == len(every(now)), f"no other piece leaves him, and none is there twice (gone: {lost}, now {now})")
    stage.hands(right=(.2, 1.25, -.45, 0, 0, 0))
    stage.pause(.8)
    stage.look("taken")
    stage.hands(right=SHOULDER)
    stage.pause(1)
    stage.sim("grip r 0")
    empty = comes(stage, lambda: not carried(stage)["right"], 5)
    if not empty or cargo(stage)["cargo"]["right"]["stowed_id"] != wanted:
        stage.unknown("the piece did not go back on him at the shoulder, so the last count has nothing to compare")
    return sorted(row["id"] for row in rows)


def run_list(stage):
    have = ready(stage)
    rows = open_list(stage, "first")
    stage.look("list")
    look_through(stage, have, rows)
    whole = take_a_row(stage, have)
    back = sorted(row["id"] for row in open_list(stage, "last"))
    stage.expect(back == whole, f"stowed again, the list has every piece that it had, and each once ({whole}, then {back})")
    close_list(stage)


def shove(stage):
    """The open hand goes up by 14 cm under the pack in a quarter of a second, and rests there again afterwards. A step that waits for the
    simulator's answer takes 70 ms or more, and seven of them are no shove any more."""
    x, low, z = BEHIND[:3]
    for i in range(1, 9):
        stage.sim_forget(f"hand r grip pose {x} {low + .0175 * i:.4f} {z} 0 0 0")
        stage.pause(.025)
    comes(stage, lambda: False, .4)
    stage.hands(right=BEHIND)


def run_shove(stage):
    """The two ways of the hand to the order of the load: a short shove from below while the list is open, and the list's last line."""
    stage.context["restore_private_scene"] = True
    menus.switch(stage, "cargo.settle", 1)
    have = ready(stage)
    if not comes(stage, lambda: menus.settle(stage).get("on"), 5):
        stage.unknown(f"the switch or the game's function is not there: {menus.settle(stage)}")
    refused = menus.settle(stage)["refused"]
    asked = lambda: sum(menus.settle(stage)[word] for word in menus.SETTLED)
    for way in ("shove", "line"):
        rows, first, tries, told = open_list(stage, way), asked(), 0, menus.settle(stage)
        stage.expect(rows[-1].get("settles") and rows[-1]["fits"], f"the last line of the list arranges the load ({rows[-1]})")
        stage.pause(.6)
        stage.expect(asked() == first, "a hand that only rests there arranges nothing")
        if way == "line":
            go_to(stage, len(rows) - 1)
            stage.look("last-line")
            stage.sim("grip r 1")
        while way == "shove" and asked() == first and tries < 3:  # a stall of the bench can make a jump of it, which is none
            shove(stage)
            tries += 1
            stage.pause(.6)
        came = comes(stage, lambda: asked() > first, 2)
        note = comes(stage, lambda: (said := status(stage)["cargo_list_note"]) != "none" and said, 1)
        stage.look(f"{way}-note", full=True)
        now, then = menus.settle(stage), menus.load(stage)
        stage.note(**{way: {"tries": tries, "settle": now, "load": then}})
        stage.sim("grip r 0")
        stage.expect(came and asked() == first + 1, f"{way}: the load is arranged once ({now}, {tries} tries)")
        if now["refused"] > refused:
            stage.unknown(f"{way}: the game's thread did not get to it ({now})")
        stage.expect(note in NOTES and now[NOTES[note]] > told[NOTES[note]], f"{way}: the list says what became of it ({note}, {told} then {now})")
        stage.expect(every(then) == every(have) and not then["right"], f"{way}: the same pieces, and none in the hand ({have} became {then})")
        close_list(stage)


def run_misfit(stage):
    """The grip closes at a row that the game does not give to the right hand."""
    have = ready(stage)
    rows = open_list(stage, "first")
    misfits = [n for n, row in enumerate(rows) if not row["fits"]]
    if not misfits:
        stage.unknown(f"each of the {len(rows)} pieces on this copy fits the right hand, so none can be refused")
    go_to(stage, misfits[0])
    before = listed(stage)
    stage.context["restore_private_scene"] = True
    stage.sim("haptics clear", "grip r 1")
    stage.pause(1)
    now, then, felt = listed(stage), carried(stage), stage.state()["hapticR"]["peak"]
    stage.look("refused")
    stage.note(before=before, after=now, felt=felt)
    stage.expect(then == have, f"a piece that does not fit stays where it is, as all the others ({have}, then {then})")
    stage.expect(now["refused"] == before["refused"] + 1 and now["taken"] == before["taken"], "one closing of the hand is refused once")
    stage.expect(now["open"] and felt > 0, f"the list stays, and the hand feels the refusal ({felt})")
    stage.sim("grip r 0")
    stage.pause(.3)
    close_list(stage)


def shows(stage, seconds=.6):
    """Whether the headset showed the label at any time during the next moments."""
    before = status(stage)["cargo_label_frames"]
    stage.pause(seconds)
    return status(stage)["cargo_label_frames"] > before


def before_eyes(stage, hands, ahead, turn=(0, 0, 0)):
    """Brings the held piece before the eyes, by where the mod says that it is and not by the hand, which is turned that way."""
    for _ in range(2):
        now = cargo(stage)
        eyes = point(stage, now["retarget"]["current"].get("anchor", {}).get("eyes"), "place of the eyes over the body")
        held = now["cargo"]["right"]
        if not held["held_at"] or not held["palm"]:
            stage.unknown("the mod does not say where the held piece is")
        goal = [e + b for e, b in zip(eyes, (0, ahead, -UNDER))]
        bring(stage, hands, "right", [p + g - a for p, g, a in zip(triple(held["palm"]), goal, triple(held["held_at"]))], turn=turn)
    return cargo(stage)["cargo"]["right"]


def run_label(stage):
    ready(stage)
    stage.context["restore_private_scene"] = True
    from_the_back(stage)
    hands = {"left": (-.35, 1.0, -.15, 0, 0, 0), "right": LOW}
    stage.hands(**hands)
    stage.pause(1)
    stage.expect(not shows(stage), "a box beside the thigh has no label")
    for ahead in AHEAD:
        held = before_eyes(stage, hands, ahead)
        seen = comes(stage, lambda: shows(stage, .15), 2)
        if seen:
            break
    label = cargo(stage)["cargo"]["label"]
    stage.note(held=held, label=label, ahead=ahead)
    stage.look("label", full=True)
    stage.expect(seen, f"a box held at rest before the eyes has its label ({label})")
    facts = (label or {}).get("facts") or {}
    stage.expect(label and label["id"] == held["held_id"], f"of the piece in the hand ({label}, {held['held_id']})")
    wear = facts.get("case" if facts.get("cased") else "contents")  # equipment has no case
    if facts.get("kilos") is None or wear is None:
        stage.unknown(f"the label is there, but the mod could not read the weight or the condition of this piece ({facts})")
    stage.expect(0 < facts["kilos"] < 1000 and 0 <= wear <= 100, f"with a weight and a condition that can be ({facts})")
    stage.hands(**{**hands, "right": LOW})
    stage.pause(.4)
    stage.expect(not shows(stage), "it goes with the box")
    before_eyes(stage, hands, ahead)
    stage.expect(comes(stage, lambda: shows(stage, .15), 3), "and comes again when the box does")
    stage.sim("grip r 0", "trigger r 0")
    stage.pause(.35)
    stage.expect(not shows(stage), "a hand that opens has no label over what falls")
