"""Evidence for existing controller routes, including native state and negative controls."""
import math

from stage import Outcome

STRAPS = {132, 133, 134, 135}
GUARD = {125, 126, 127, 136, 137, 138}
BREATH_ACTIVE = {157, 158}
BREATH_REQUEST = {155, 156, 159, 160}
INPUTS = ("buttons", "lt", "rt", "lx", "ly", "rx", "ry")
JUMP_BUTTON = 0x1000
RIGHT_SHOULDER = 0x0200


def guard_result(flags):
    return (125 in flags and {127, 137} <= flags, 125 in flags and {126, 138} <= flags)


def dodge_requests(flags):
    return {137, 138} <= flags


def is_dodge(choice):
    return (choice.get("request"), choice.get("state")) in ((2, 0x106), (11, 0x10C))


def breath_motion(base, held, released):
    value, maximum = base["breath"]
    stopped = BREATH_ACTIVE | BREATH_REQUEST
    if (not held or len(released) < 2 or set(base["flags"]) & stopped
            or any(set(row["flags"]) & stopped for row in released[-2:])):
        return False
    active = [row["breath"] for row in held if set(row["flags"]) & BREATH_ACTIVE]
    recovered, capacity = released[-1]["breath"]
    # Native lung capacity can change during the sample. The gauge value and its fullness must move together.
    return any(current < value and current / limit < value / maximum - .001
               and recovered > current and recovered / capacity > current / limit + .001 for current, limit in active)


def held_flags(stage, arms):
    held = arms.get("held") or {}
    raw = held.get("flags", "").split()
    if len(raw) != 12 or any(len(word) != 8 or any(c not in "0123456789abcdefABCDEF" for c in word) for word in raw):
        stage.unknown("no complete native flag sample")
    flags = {n * 32 + b for n, word in enumerate(raw) for b in range(32) if int(word, 16) & (1 << b)}
    if held.get("action") != 1 or held.get("board") or 98 in flags or any(
            held.get("cargo_" + side) is not False for side in ("left", "right")):
        stage.unknown("need an on-foot sample with no drawn weapon and neither hand carrying a piece")
    return flags


def poll(stage, *, xr):
    pad = stage.ask("pad", "status")
    if (pad.get("ok") is not True or pad.get("connected") is not True or pad.get("xr") is not xr
            or (xr and pad.get("fresh") is not True) or type(pad.get("polls")) is not int
            or any(type(pad.get(key)) is not int for key in INPUTS)):
        stage.unknown("the active controller poll could not be read")
    return pad


def quiet(pad):
    return all(pad[key] == 0 for key in INPUTS)


def guard_sample(stage, phase, left=False, right=False):
    before = poll(stage, xr=True)
    stage.sim(f"trigger l {.75 if left else 0}", f"trigger r {.75 if right else 0}")
    stage.pause(.40)
    pad = poll(stage, xr=True)
    arms, balance = stage.ask("arms"), stage.ask("balance")
    observation = {"pad": pad, "held": arms.get("held"), "balance": balance}
    stage.note(**{phase: observation})
    flags = held_flags(stage, arms)
    observation.update(guard=guard_result(flags), straps=sorted(flags & STRAPS), requests=sorted(flags & {137, 138}))
    if pad["polls"] <= before["polls"] or stage.ask("vr", "status").get("first_person") is not True:
        stage.unknown("the trigger change has no fresh first-person poll")
    stage.expect((pad["lt"] > 30, pad["rt"] > 30) == (left, right) and not any(
        pad[key] for key in ("buttons", "lx", "ly", "rx", "ry")), f"{phase} reaches only the intended native triggers")
    guard = guard_result(flags)
    stage.expect(all(not live or pressed for live, pressed in zip(guard, (left, right))),
                 f"{phase} does not raise an unrequested guard")
    if not (left or right):
        stage.expect(quiet(pad) and not (flags & (GUARD | STRAPS)), f"{phase} clears the native pad, guard and strap states")
    return flags


def frames(stage, after="0"):
    path = stage.ask("path", *after.split())
    rows = path.get("frames") or []
    if not rows or any(len(row) != 29 or not all(
            type(row[i]) in (int, float) and math.isfinite(row[i]) for i in (0, 1, 4, 20, 21, 22)) for row in rows):
        stage.unknown("no current native path over the player's body")
    return rows


def wait_on_foot(stage, phase, transient=(13,)):
    deadline = stage.clock() + 4
    observations = []
    while stage.clock() < deadline:
        arms = stage.ask("arms")
        pad = poll(stage, xr=True)
        held = arms.get("held") or {}
        observations.append({"held": held, "pad": pad})
        stage.note(**{phase: observations})
        if held.get("action") == 1 and quiet(pad):
            held_flags(stage, arms)
            return
        if held.get("action") not in (1, *transient):
            stage.unknown("the native action left the expected on-foot context")
        stage.pause(.12)
    stage.unknown("the native controller did not return to basic on-foot action")


def jump_choice(stage):
    choice = stage.ask("arms", "jump")
    if choice.get("ok") is not True or type(choice.get("count")) is not int:
        stage.unknown("the native jump consumer is unavailable")
    return choice


def jump_again(stage, phase):
    """The ordinary jump that has to work once a step is over. The step runs five metres down the hill of slope-2. Where it ends at an
    edge, the player slides off instead and the game chooses nothing (run S103, trial 049). Only a body seen sliding
    excuses a click, twice at most, and the next one points back up the hill."""
    for n in range(3):
        choice, motion = jump_sample(stage, phase + (f"_{n + 1}" if n else ""), side=-1 if n else 1, slides=n < 2)
        if choice:
            return choice, motion
        wait_on_foot(stage, f"{phase}_slid_{n + 1}")


def jump_sample(stage, phase, side=1, slides=False):
    before = jump_choice(stage)
    stage.ask("path", "start")
    try:
        stage.pause(.23)
        base = frames(stage)[-1]
        before_pad = poll(stage, xr=True)
        stage.sim(f"stick l {.65 * side} 0", "click r down")
        stage.pause(.13)
        pad = poll(stage, xr=True)
        stage.sim("click r up", "stick l 0 0")
        stage.pause(1.0)
        choice = jump_choice(stage)
        path = frames(stage, str(base[0]))
        motion = {"rise": max((row[22] - base[22] for row in path), default=0),
                  "travel": max((math.dist(row[20:22], base[20:22]) for row in path), default=0)}
        stage.note(**{phase: {"before": before, "choice": choice, "pad": pad,
                              "from": base[20:23], "path": [row[20:23] for row in path], **motion}})
        if (pad["polls"] <= before_pad["polls"] or len(path) < 3 or path[0][0] != base[0] + 1
                or any(b[0] != a[0] + 1 or b[1] <= a[1] for a, b in zip(path, path[1:]))):
            stage.unknown("the click has no fresh pad and body trace")
        stage.expect(pad["buttons"] == JUMP_BUTTON and pad["lx"] * side > 0 and not (slides and pad["lt"] + pad["rt"]),
                     "only native Jump and the requested direction reach the pad")
        if slides and choice["count"] == before["count"] and motion["rise"] < .05 and base[22] - path[-1][22] > .2:
            return None, motion
        stage.expect(choice["count"] == before["count"] + 1, "the click selects one native jump or step state")
        return choice, motion
    finally:
        stage.sim("click r up", "stick l 0 0")
        stage.ask("path", "stop")


def breathe_sample(stage, logs, phase):
    arms, pad, vitals = stage.ask("arms"), stage.ask("pad", "status"), stage.ask("arms", "vitals")
    scanner, offers = stage.ask("scanner"), stage.ask("arms", "inputs")
    gauge = vitals.get("breath") or {}
    amount = gauge.get("current"), gauge.get("maximum")
    row = {"held": arms.get("held"), "pad": pad, "breath": amount,
           "vitals": vitals, "scanner": scanner.get("scans"), "offers": offers}
    logs.setdefault(phase, []).append(row)
    stage.note(breath_phases=logs)
    if pad.get("connected") is not True or pad.get("xr") is not False or type(pad.get("polls")) is not int or any(
            type(pad.get(key)) is not int for key in INPUTS):
        stage.unknown("no current native flat pad during the breath sample")
    if arms.get("armed") is not True:
        stage.unknown("the native arm observation expired")
    row["flags"] = sorted(held_flags(stage, arms) & (GUARD | STRAPS | BREATH_ACTIVE | BREATH_REQUEST | {280}))
    if (vitals.get("ok") is not True or scanner.get("ok") is not True or type(row["scanner"]) is not int
            or any(type(v) not in (int, float) or not math.isfinite(v) for v in amount)
            or not 0 <= amount[0] <= amount[1] or amount[1] <= 0):
        stage.unknown("the native breath gauge and scanner counter are required")
    stage.expect(not set(row["flags"]) & (GUARD | STRAPS), f"{phase} stays clear of guard and straps")
    return row


def rb(stage, ms):
    answer = stage.ask("pad", "rb", str(ms))
    if answer.get("ok") is not True:
        stage.broken("the native pad refused the right shoulder pulse")


def breath_offer(row):
    """ENABLE_BREATH_HOLD. The breath is no entry in the list of offers, and waiting for one there kept every run from pressing."""
    return 280 in row["flags"]


def hold_breath(stage, logs, label, base):
    if not breath_offer(base):
        return False
    rb(stage, 1500)
    held, released = [], []
    end = stage.clock() + 3.8
    while stage.clock() < end:
        stage.pause(.12)
        row = breathe_sample(stage, logs, label + "_pulse")
        pad = row["pad"]
        stage.expect(row["scanner"] == base["scanner"], f"{label} does not trigger the scanner")
        if pad["polls"] <= base["pad"]["polls"]:
            continue
        if pad["buttons"] == RIGHT_SHOULDER and all(not pad[key] for key in INPUTS[1:]):
            held.append(row)
        elif held and quiet(pad):
            if not released or pad["polls"] > released[-1]["pad"]["polls"]:
                released.append(row)
            if breath_motion(base, held, released):
                break
        else:
            stage.expect(quiet(pad), f"{label} keeps unrelated controls neutral")
    if held and released:
        stage.expect(not (set(released[-1]["flags"]) & (BREATH_ACTIVE | BREATH_REQUEST)),
                     f"{label} releases the native breath flags with the shoulder input")
    return breath_motion(base, held, released)


def fresh_flat_arms(stage):
    stage.ask("arms", "stop")
    if stage.ask("arms", "start").get("ok") is not True:
        stage.unknown("need a new native arm observation with VR off")
    stage.until("a flat native arm sample", lambda: stage.ask("arms").get("held"), 2)


def wait_stance(stage, observations, label, expected=None):
    previous = None
    deadline = stage.clock() + 2.5
    while stage.clock() < deadline:
        reading = stage.ask("arms", "stance")
        observations.setdefault(label, []).append(reading)
        stage.note(breath_stances=observations)
        stance, requested, tick = reading.get("stance"), reading.get("requested"), reading.get("tick")
        if (reading.get("ok") is True and type(stance) is int and stance in (0, 1) and stance == requested
                and type(tick) is int and tick > 0 and (expected is None or stance == expected)):
            if previous and stance == previous[0] and tick > previous[1]:
                return stance
            if not previous or tick >= previous[1]:
                previous = stance, tick
        else:
            previous = None
        stage.pause(.12)
    stage.unknown(f"{label} did not confirm the native stance on two fresh arm samples")


def flat_pad_ready(stage):
    first = stage.ask("pad", "status").get("polls")
    if not stage.ask("pad", "hold", "10000").get("ok"):
        stage.unknown("could not keep the native flat pad present")
    end = stage.clock() + 4
    while stage.clock() < end:
        pad = stage.ask("pad", "status")
        stage.note(flat_pad=pad)
        if (type(first) is int and type(pad.get("polls")) is int and pad["polls"] > first
                and pad.get("connected") is True and pad.get("xr") is False
                and all(pad.get(key) == 0 for key in INPUTS)):
            return
        stage.pause(.12)
    stage.unknown("no fresh neutral native pad after leaving VR")


def run_breath(stage):
    logs, stances, proven = {}, {}, {}
    initial, main_failure = None, None
    stance_changed = False
    stage.sim("input clear")
    xr = stage.ask("vitals")
    native = stage.ask("arms", "vitals")
    stage.note(breath_xr_control={"watch": xr, "native": native})
    xr_gauge, native_gauge = xr.get("breath") or {}, native.get("breath") or {}
    if xr.get("ok") is not True or native.get("ok") is not True or not xr_gauge or not native_gauge:
        stage.unknown("the original and native readers need to agree on a readable XR breath gauge")
    stage.expect(all(abs(xr_gauge[key] - native_gauge[key]) <= .02 * xr_gauge["maximum"]
                     for key in ("current", "maximum")), "the native reader agrees with the XR breath gauge at rest")
    stage.ask("vr", "off", patience=30)
    try:
        stage.until("original controller back", lambda: stage.ask("vr", "status").get("state") == "off"
                    and stage.ask("pad", "status").get("xr") is False, 10)
        stage.pause(1.5)
        flat_pad_ready(stage)
        fresh_flat_arms(stage)
        initial = wait_stance(stage, stances, "initial")
        stage.note(native_breath_modes={"stance_0": ("stand", "crouch")[initial],
                                       "stance_1": ("stand", "crouch")[1 - initial]})
        for index in range(2):
            label = f"stance_{index}"
            stage.ask("pad", "hold", "10000")
            fresh_flat_arms(stage)
            expected = initial if index == 0 else 1 - initial
            wait_stance(stage, stances, label, expected)
            base = breathe_sample(stage, logs, label + "_neutral")
            stage.expect(quiet(base["pad"]) and not set(base["flags"]) & (BREATH_ACTIVE | BREATH_REQUEST),
                         "a stationary stance with neutral controls has no breath hold")
            offered = breath_offer(base)
            if offered:
                stance_changed = True
            active = hold_breath(stage, logs, label, base)
            proven[label] = {"offered": offered, "native_hold": active}
            stage.note(breath_proven=proven)
            if active and wait_stance(stage, stances, label + "_after_hold", 1) != expected:  # it crouches whoever holds the breath
                rb(stage, 120)
                stage.pause(.85)
                wait_stance(stage, stances, label + "_back", expected)
            if index == 0:
                fresh_flat_arms(stage)
                rb(stage, 120)
                stance_changed = True
                stage.pause(.85)
                short = breathe_sample(stage, logs, "short_press")
                stage.expect(quiet(short["pad"]) and short["pad"]["polls"] > base["pad"]["polls"]
                             and not set(short["flags"]) & (BREATH_ACTIVE | BREATH_REQUEST)
                             and short["scanner"] == base["scanner"],
                             "the short shoulder input leaves breath, scanner and native pad neutral")
                wait_stance(stage, stances, "after_short_press", 1 - initial)
        if not any(row["offered"] for row in proven.values()):
            stage.unknown("neither stance offered the native breath hold")
        if any(row["offered"] and not row["native_hold"] for row in proven.values()):
            stage.unknown("a stance with a native offer did not show breath drain and recovery")
    except Outcome as problem:
        main_failure = problem
        raise
    finally:
        try:
            stage.ask("pad", "cancel")
            if stance_changed:
                flat_pad_ready(stage)
                fresh_flat_arms(stage)
                if wait_stance(stage, stances, "before_restore") != initial:
                    rb(stage, 120)
                restored = wait_stance(stage, stances, "restored", initial)
                stage.expect(restored == initial, "the original native stance is restored")
        except Outcome as problem:
            stage.note(breath_restore_issue=str(problem))
            if main_failure is None:
                raise
        finally:
            stage.ask("pad", "cancel")
            stage.ask("arms", "stop")
            stage.eyes()
            stage.first = stage.snapshot()
