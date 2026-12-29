"""What the trials of the care action share: what the game says of it, the view over the body, and a sure way out."""
import contextlib
import math

BASE = (.08, 1.0, -.20)  # each grip at the base of the pod: out, up and ahead of the head at 0 1.7 0
EAR = (0.14, 1.66, 0.07, 0, 70, 0)  # the right grip beside the ear, where the stick is the D-pad


def status(stage):
    row = stage.ask("care", "status")
    if not row.get("ok"):
        stage.unknown(f"the game's care action could not be read: {row.get('why')}")
    return row


def grips(up=0.0):
    out, height, ahead = BASE
    return [f"hand {side} grip pose {sign * out} {height + up:.4f} {ahead} 0 0 0" for side, sign in (("l", -1), ("r", 1))]


def view(stage):
    """Where the view stands and faces without the head's own part: its heading and place over the body, and the pitch of the
    game's own camera. The view has no pitch of its own to measure, so only the pictures show whether the horizon is level."""
    frames = stage.ask("path", "marks", "latest").get("frames") or []
    if not frames or len(frames[-1]) != 29:
        stage.unknown("no camera over the body")
    frame = frames[-1]
    turned = lambda at: math.degrees(math.atan2(-frame[at], frame[at + 1]))
    return {"heading": round(turned(14), 1), "aside": round(math.dist(frame[11:13], frame[20:22]), 3),
            "height": round(frame[13] - frame[22], 3), "game_heading": round(turned(5), 1),
            "game_pitch": round(math.degrees(math.asin(max(-1, min(1, frame[7])))), 1)}


def same(one, other):
    """The view of two moments: 2 degrees, 5 cm along the floor and 4 cm up."""
    return (abs((one["heading"] - other["heading"] + 180) % 360 - 180) < 2 and abs(one["aside"] - other["aside"]) < .05
            and abs(one["height"] - other["height"]) < .04)


def told(row):
    """What tells how far the action is. Phase 1 only looks at the pod, phase 2 holds it, and its stage 3 is the rocking."""
    return {key: row.get(key) for key in ("action", "phase", "wanted", "stage", "counts", "takes", "ends")}


def held(stage, seen, seconds=12):
    """Waits until the game has the pod in the player's hands and rocks it. Keeps each step on the way, and the view of it."""
    began, steps = stage.clock(), seen.setdefault("steps", [])
    while (at := stage.clock() - began) < seconds:
        row = status(stage)
        if not steps or told(row) != {key: steps[-1][key] for key in told(row)}:
            steps.append({"at": round(at, 2), **told(row)})
        seen["views"].append(view(stage))
        if row["phase"] == 2 and row["stage"] == 3:
            break
        if not row["active"]:
            stage.expect(False, f"the action goes on by itself until the pod is held: {steps}")
        stage.pause(.1)
    stage.expect(any(each["phase"] == 2 for each in steps), f"the action goes on from looking at the pod to holding it: {steps}")
    stage.expect(steps[-1]["stage"] == 3, f"the player has the pod in the hands and can rock it: {steps}")


def leave(stage):
    """Ends the action whatever became of the trial, so it does not run on into the next one: open hands, then the game's own
    button, then the mod's own end. Says what it took and the last action seen, which is 1 for a player who simply stands."""
    def walks(seconds, ask="status"):
        end = stage.clock() + seconds
        while stage.clock() < end:
            if stage.ask("care", ask).get("action") == 1:
                return True
            stage.pause(.1)
        return False

    if walks(.2):
        return {"by": "nothing", "action": 1}
    stage.sim("grip l 0", "grip r 0")
    if walks(8):
        return {"by": "open hands", "action": 1}
    stage.press("x")
    if walks(4):
        return {"by": "the button", "action": 1}
    before = stage.ask("care", "status")
    done = walks(12, "leave")
    return {"by": "care leave", "stuck": told(before), "action": 1 if done else stage.ask("care", "status").get("action")}


def standing(stage, seen):
    seen["before"] = status(stage)
    if seen["before"]["action"] != 1:
        stage.broken("the player is not simply standing")


@contextlib.contextmanager
def cared(stage):
    """Around a trial: what it sees goes into the evidence, and whatever becomes of it the player walks again after it."""
    seen = {"offer": [], "views": [], "aside": [], "leaving": [], "paces": []}
    stage.note(care=seen)
    try:
        stage.ask("path", "start")
        yield seen
    finally:
        try:
            stage.stick(0, 0)
            seen["way_out"] = leave(stage)
        finally:
            try:
                stage.sim("input clear")
                stage.head()
                stage.hands()
            finally:
                stage.ask("path", "stop")


def take(stage, seen):
    """Both hands close at the base of the pod and hold still until the action runs."""
    stage.head()
    stage.sim("grip l 0", "grip r 0", *grips())
    stage.pause(.6)
    standing(stage, seen)
    seen["stood"] = view(stage)

    stage.sim("grip l 1", "grip r 1")
    end = stage.clock() + 4
    while stage.clock() < end:
        row = status(stage)
        seen["offer"].append(row)
        if row["active"]:
            break
        stage.pause(.05)
    else:
        if not any(row["asked"] for row in seen["offer"]):
            stage.expect(False, "hands that close at the base of the pod ask the game for its offer")
        if not any(row["offered"] for row in seen["offer"]):
            stage.unknown("the game offered no care action here; the rows of `offer` say what it had on the button")
        stage.expect(False, "the held hands begin the care action that the game offers")


def hold(stage, seen):
    """The hands hold it, and neither the action nor the head beside it moves the view."""
    held(stage, seen)
    seen["arrives"] = []  # the pod as the animation brings it into the hands
    for _ in range(4):
        stage.pause(.25)
        seen["views"].append(view(stage))
        seen["arrives"].append(status(stage).get("pod"))
    stage.head(pitch=-45)
    stage.look("held")
    stage.head()
    stood = seen["stood"]
    stage.expect(status(stage)["active"], "the action goes on while the hands hold")
    stage.expect(seen["offer"][-1]["stick"], "the left stick rocks the pod, and not the motion sensor")
    stage.expect(all(same(row, stood) for row in seen["views"]),
                 f"the view neither turns nor sinks: {stood} standing, then {seen['views'][-1]}")
    stage.head(yaw=55)  # past what the action lets the game's camera turn
    for _ in range(6):
        stage.pause(.25)
        seen["aside"].append(view(stage))
    stage.expect(all(same(row, stood) for row in seen["aside"]), f"nor when the head looks aside: {seen['aside'][-1]}")
    stage.head()


def follows(stage, seen):
    """The pod lies in the hands: it goes up and ahead with them and stays there with them, tips with them and comes back down."""
    def rest(up, ahead, tip=0.0):
        """The hands on their way there in half a second, then still. Gives where the game has the pod then."""
        for part in range(1, 26):
            share = part / 25
            lines = []
            for line, sign in zip(grips(), (1, -1)):
                words = line.split()
                words[5] = f"{float(words[5]) + (here[0] + (up - here[0]) * share) + sign * tip * share:.4f}"
                words[6] = f"{float(words[6]) - (here[1] + (ahead - here[1]) * share):.4f}"
                lines.append(" ".join(words))
            stage.sim_sample(*lines)
        here[:] = up, ahead
        stage.pause(1)
        pod = status(stage).get("pod") or {}
        seen["pod"].append({"up": up, "ahead": ahead, "tip": tip, **pod})
        if not pod.get("at"):
            stage.expect(False, f"the pod goes with the hands: {pod}")
        return pod

    here = [0.0, 0.0]
    seen["pod"] = []
    low = rest(0, 0)
    stage.head(pitch=-45)
    stage.look("pod_low")
    high = rest(.2, .15)
    stage.look("pod_high")
    tipped = rest(.2, .15, .05)
    stage.look("pod_tipped")
    back = rest(0, 0)
    stage.head()
    moved = [b - a for a, b in zip(low["at"], high["at"])]
    stage.expect(all(pod["part"] > .99 for pod in (low, high, tipped, back)), f"the hands have it wholly: {seen['pod']}")
    stage.expect(abs(moved[2] - .2) < .03, f"it goes up as far as the hands: {moved[2]:.3f} m of 0.2")
    stage.expect(moved[1] > .05 and abs(moved[0]) < .05, f"and ahead with them: {moved}")
    turn = lambda one, other: math.degrees(2 * math.acos(min(1, abs(sum(a * b for a, b in zip(one["turned"], other["turned"]))))))
    stage.expect(20 < turn(high, tipped) < 45, f"hands of which one is higher tip it: {turn(high, tipped):.0f} degrees")
    stage.expect(turn(low, high) < 15 and turn(low, back) < 15, f"and else it stands as it did: {turn(low, high):.0f} and {turn(low, back):.0f} degrees off")
    stage.expect(math.dist(low["at"], back["at"]) < .05, f"and it comes back with them: {math.dist(low['at'], back['at']):.3f} m off")


def rock(stage, seen):
    """The hands rock it, and the game takes that for a good rock."""
    began = stage.clock()
    while (at := stage.clock() - began) < 7:
        stage.sim_sample(*grips(.05 * math.sin(2 * math.pi * .8 * at)))
        if at > 3 and len(seen["paces"]) < (at - 3) * 4:
            seen["paces"].append({"pad": stage.ask("pad", "status").get("ly"), **status(stage)})
    stage.sim(*grips())
    row = seen["paces"][-1]
    stage.expect(row["active"], "rocking does not end the action")
    if not row["most"]:
        stage.unknown("the game's limits for the rocking could not be read")
    pads = [each["pad"] for each in seen["paces"]]
    stage.expect(None not in pads and max(pads) - min(pads) > 8000, f"the hands move the left stick of the pad: {pads}")
    stage.expect(not any(each["locked"] for each in seen["paces"]) and len({each["ahead"] for each in seen["paces"]}) > 2,
                 f"the game reads that stick: {[round(each['ahead'], 2) for each in seen['paces']]}, locked {row['locked']}")
    stage.expect(row["counts"], "the game counts the rocking now")
    stage.expect(all(row["least"] <= each["pace"] <= row["most"] for each in seen["paces"][len(seen["paces"]) // 2:]),
                 f"the rock is one that the game calls good: {[round(each['pace'], 2) for each in seen['paces']]}, {row['least']} to {row['most']}")


def let_go(stage, seen):
    """The hands open with the head aside: the action ends, and the view is where it was."""
    stage.head(yaw=55)
    stage.sim("grip l 0", "grip r 0")
    stood, over = seen["stood"], None
    end = stage.clock() + 12
    while stage.clock() < end and (over is None or stage.clock() - over < 1.5):
        row = status(stage)
        seen["leaving"].append({**told(row), **view(stage)})
        if row["action"] == 1 and over is None:
            over = stage.clock()
        stage.pause(.04)
    stage.expect(over is not None, "the open hands end the action, and the player stands as before")
    stage.expect(all(same(row, stood) for row in seen["leaving"]), "the view stays where it is on the way out too")
    seen["after"] = status(stage)
    stage.head()
    stage.look("after")


def by_buttons(stage, seen):
    """The game's own buttons begin the action, rock the pod and end it, with the hands away from it."""
    stage.head()
    stage.hands(right=EAR)
    stage.pause(.6)
    standing(stage, seen)
    end = stage.clock() + 4
    while stage.clock() < end:
        row = stage.ask("care", "ask")  # the game offers it in this view only while it is asked
        if row.get("active"):
            break
        stage.stick(0, -1 if row.get("offered") else 0, "r")  # a button that was down before the offer says nothing to the game
        stage.pause(.05)
    else:
        seen["refused"] = {**row, "buttons": stage.ask("pad", "status").get("buttons")}
        stage.unknown("the game's own button began no care action here")
    stage.stick(0, 0, "r")
    stage.hands()
    held(stage, seen)
    stage.look("held")
    began = stage.clock()
    while (at := stage.clock() - began) < 5:
        stage.stick(0, round(abs(math.sin(math.pi * .8 * at)), 3))
        row = status(stage)
        seen["paces"].append({"pad": stage.ask("pad", "status").get("ly"), **told(row),
                              **{key: row[key] for key in ("pace", "ahead", "locked")}})
        stage.pause(.03)
    stage.stick(0, 0)
    last = seen["paces"][-1]
    stage.expect(all(each["action"] == 7 for each in seen["paces"]), f"the stick does not end the action: {last}")
    stage.expect(last["counts"], f"the game counts the rocking now: {last}")
    stage.press("x")
    end = stage.clock() + 12
    while stage.clock() < end and (row := status(stage))["action"] != 1:
        seen["leaving"].append({**told(row), **view(stage)})
        stage.pause(.05)
    stage.expect(row["action"] == 1, f"the game's own button ends it: {told(row)}")
