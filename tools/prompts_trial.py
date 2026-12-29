"""What the game offers on X, Y and B around the player, and the list before an open hand that picks one of them (issue 152)."""
import math
import os

from offer_trial import X, Y
from vehicle_hands import get_out

NAMES = {115: "Y", 116: "X", 118: "B"}  # the pad's buttons, as input_offers has them
BUTTONS = {"X": X, "Y": Y, "B": 0x2000}
VIEWS = {"ahead": (0, 0), "down": (0, -50), "left": (60, -10), "right": (-60, -10)}
HANGS = {"left": (-.25, .95, -.05, 0, 0, 0), "right": (.25, .95, -.05, 0, 0, 0)}  # the simulator's own rest is a hand held out to the mod
SHORT = .5  # seconds that the hand stays closed: longer than a tap, and half of what the game's own holds take, so none is finished


def offered(stage):
    return stage.ask("vr", "status")["prompts"]["offered"]


def around(stage):
    """The four views from where he stands: what a hand could answer there, and the pad's own rows."""
    rows = {}
    for view, (yaw, pitch) in VIEWS.items():
        stage.head(yaw=yaw, pitch=pitch)
        stage.pause(1.5)
        pad = stage.ask("arms", "inputs")
        if not pad.get("ok") or "prompts" not in stage.ask("vr", "status"):
            stage.unknown(f"the pad could not be read: {pad.get('why')}")
        rows[view] = {"hand": offered(stage), "pad": pad["offers"]}
    return rows


def walk_to_two(stage, leg):
    """Four ways and back, this many seconds each, until the game offers two at once and still does as he stands. The head's yaw there."""
    for yaw in (0, 90, 180, -90):
        for heading in (yaw, yaw + 180):
            stage.head(yaw=heading)
            stage.pause(.3)
            left = leg
            while left > 0:
                began = stage.clock()
                stage.stick(0, .6)
                while stage.clock() - began < left and len(offered(stage)) < 2:
                    stage.pause(.05)
                stage.stick(0, 0)
                left -= stage.clock() - began
                stage.pause(.6)
                if len(offered(stage)) > 1:
                    return heading
    return None


def at_row(stage, yaw, row):
    """The open right hand half a metre ahead, 12 cm lower for each prompt. It comes out anew, so the first row is where it came out."""
    x, z = -.5 * math.sin(math.radians(yaw)), -.5 * math.cos(math.radians(yaw))
    stage.hands(**HANGS)
    stage.pause(.4)
    for down in range(row + 1):
        stage.hands(left=HANGS["left"], right=(x, 1.65 - .12 * down - .02 * bool(down), z, yaw, 70, 0))
        stage.pause(.6)


def closes(stage, seconds):
    """The buttons that the pad had while the hand was closed, by their letters."""
    seen, began = set(), stage.clock()
    stage.sim("grip r 1")
    while stage.clock() - began < seconds:
        down = stage.ask("pad", "status")["buttons"]
        seen |= {letter for letter, bit in BUTTONS.items() if down & bit}
        stage.pause(.02)
    stage.sim("grip r 0")
    return seen


def pick(stage, yaw, there):
    """The list opens, 12 cm lower is the next row, and a hand that closes presses the lit button alone. What wants a tap comes last,
    since the game does it."""
    before, lit = stage.ask("vr", "status")["prompts"], []
    for row in range(len(there)):
        at_row(stage, yaw, row)
        lit.append(stage.ask("vr", "status")["prompts"]["lit"])
        stage.picture(f"list-{row}", full=True)
    after, near = stage.ask("vr", "status")["prompts"], stage.ask("arms")["cargo"]["right"]["nearest"]
    stage.note(list={"lit": lit, "opened": after["opened"] - before["opened"], "pressed": after["pressed"] - before["pressed"]})
    stage.expect(after["pressed"] == before["pressed"], "an open hand presses nothing")
    if not after["shown"] and near is not None and near < .4:
        stage.unknown("a piece of cargo beside the hand comes before the prompts: another place, please")
    stage.expect(after["shown"] and lit == list(range(len(lit))), f"the list stands there, and 12 cm lower is the next one: {lit}")
    answers = {}
    stage.note(answers=answers)
    ready = sorted((row for row in range(len(there)) if there[row]["ready"]), key=lambda row: not there[row]["hold"])
    for row in ready:
        if offered(stage) != there:
            stage.unknown(f"the game offers something else by now: {offered(stage)}")
        at_row(stage, yaw, row)
        letters = closes(stage, SHORT)
        answers[f"{there[row]['button']} {there[row]['function']}"] = sorted(letters)
        stage.expect(letters == {there[row]["button"]}, f"the hand that closes at row {row} presses {there[row]['button']} and nothing else: {sorted(letters)}")
        stage.hands(**HANGS)
        stage.pause(1)
        if not there[row]["hold"]:
            break
    if not ready:
        stage.unknown("none of them may be pressed by a hand here")


def run(stage):
    if (stage.ask("arms").get("held") or {}).get("action") == 14:
        stage.context["restore_private_scene"] = True
        get_out(stage)
    rows = around(stage)
    stage.note(prompts=rows, all_day={f"{NAMES[row[1]]} {row[0]}": row[2:] for row in stage.ask("vr", "status")["input_offers"]["rows"] if row[1] in NAMES})
    most = max(rows, key=lambda view: len(rows[view]["hand"]))
    (yaw, pitch), there = VIEWS[most], rows[most]["hand"]
    leg = float(os.environ.get("DS2VR_TRIAL_LEG", 0))
    if len(there) < 2 and leg:
        stage.context["restore_private_scene"] = True
        yaw, pitch = walk_to_two(stage, leg), 0
        there = offered(stage) if yaw is not None else []
        stage.note(walked_to=yaw, there=there)
    elif not there:
        stage.unknown("nothing that a hand could answer is offered here: the pad's own rows are in the notes")
    elif len(there) < 2:
        return stage.picture("one-prompt")
    if len(there) < 2:
        stage.unknown(f"no place on his way offers two at once: {there}")
    stage.hands(**HANGS)
    stage.ask("set", "prompts.pick", "1")
    try:
        stage.head(yaw=yaw, pitch=pitch)
        stage.pause(.5)
        pick(stage, yaw, there)
    finally:
        stage.sim("grip r 0")
        stage.hands()
        stage.ask("set", "prompts.pick", "0")
