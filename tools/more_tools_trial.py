"""The Tools tab with what the wheel left out."""
import json
import os
from math import dist

from gate_trial import comes
from map_trial import tip_frames
from placement_trial import LADDER_MODELS, ToolWheel

MORE = {121, 122, 208, 209, 220, 221}  # EDSWeaponId: the sprays, the two machines, the companion and the disc
SPRAYS = {121, 122}
STRIKES = {215, 216, 217}  # from the ship: the game offers them in some places, and this wheel never does


def shown(wheel):
    """Every item of the Tools tab, page by page, which of the new ones stand there without the game's word, and which it left out for want of one.
    The wheel is shut again."""
    page, models, unnamed, left_out = wheel.open_tools(), [], [], set()
    while True:
        models += page["models"]
        unnamed += [model for model, named in zip(page["models"], page["named"]) if model in MORE and not named]
        left_out |= set(page["nameless"])
        if not page.get("more"): break
        page = wheel.next_page(page["page"])
    wheel.close()
    return models, unnamed, left_out


def offered(stage):
    """What the game itself offers to his hand now, whatever the wheel shows of it."""
    return {row["model"] for row in stage.ask("arms", "equipment").get("rows", []) if row["mapped"] and row["equip_offered"]}


def trial(stage):
    wheel = ToolWheel(stage)
    wheel.ready()
    if wheel.held():
        stage.broken("start on foot with empty hands")
    try:
        stage.ask("set", "idea.items", "0")
        was, *_ = shown(wheel)
        stage.ask("set", "idea.items", "1")
        now, unnamed, left_out = shown(wheel)
        new = [model for model in now if model in MORE and model not in was]
        game = offered(stage) & (MORE | STRIKES)
        stage.note(tools={"before": was, "now": now, "new": new, "unnamed": unnamed, "left_out_without_a_name": sorted(left_out), "offered_by_the_game": sorted(game)})
        stage.expect(not STRIKES & {*was, *now}, f"the strikes from the ship are not in the tools: {now}")
        stage.expect(not MORE & set(was) - {208}, f"turned off, the tools are as they were: {was}")
        stage.expect(game & MORE <= {*now, *left_out} and not left_out & SPRAYS,
                     f"the wheel shows all that the game offers him of these, {sorted(game & MORE)}, but for what has no name, {sorted(left_out)}: {now}")
        if not new:
            stage.unknown("he carries none of them in this scene")
        stage.expect([model for model in now if model in was] == was, "the others keep their order")
        stage.expect(not unnamed, f"each has the game's own name: {unnamed}")
        model = next((one for one in new if one in SPRAYS), new[0])
        page = wheel.open_tools()
        while model not in page["models"]:
            page = wheel.next_page(page["page"])
        wheel.highlight(page, model)
        stage.look("item-lit")
        wheel.equip(model)
        wheel.close()
        stage.look("item-held")
    finally:
        wheel.close()
        if wheel.held():
            stage.press("y", 180)
            stage.until("empty hands again", lambda: not wheel.held(), 4)
        stage.ask("set", "idea.items", "1")  # as the mod starts it


AHEAD, HIMSELF = (.4, 1.0, -3), (0, 1.2, .1)  # what the can looks at, in the simulator's space
CAN = (.12, 1.2, -.45)
WRIST_AT_REST = (-.17, 1.5, -.42, 0, 70, 0)
WRIST_SHIFTED = (-.37, 1.39, -.42, 0, 70, 0)
SPRAY_STATUS = ("spray_held", "spray_at", "spray_self", "spray_pulls", "spray_fire", "spray_pieces", "spray_read",
                "spray_cased", "spray_worst", "spray_load", "wrist_case")
WRIST_LAYER_M = (.075, .023)  # AmmoPanel's quad width and image aspect ratio


def spray_status(stage):
    status = stage.ask("vr", "status")
    return {key: status[key] for key in SPRAY_STATUS if key in status}


def spray_note(state):
    """The observation counters are for comparisons inside this visit only."""
    return state | {"spray_load": {key: value for key, value in (state.get("spray_load") or {}).items()
                                   if key not in ("sample", "cohort")}}


def spray_bar(stage, label):
    def visible():
        state = spray_status(stage)
        wrist = state.get("wrist_case") or {}
        return state if state.get("spray_held") and wrist.get("shown") and wrist.get("left") else None

    state = comes(stage, visible, 2)
    stage.note(**{label: spray_note(state or spray_status(stage))})
    stage.expect(state, f"case bar on the left wrist while holding the spray ({label})")
    return state


def difference(first, second):
    return [end - start for start, end in zip(first, second)]


def spray_picture(stage, name, *, visible=True):
    frame = stage.picture(name)
    layers = frame.get("layers") or []
    bars = [layer for layer in layers if layer.get("type") == "quad" and len(layer.get("sizeM", [])) == 2 and
            dist(layer["sizeM"], WRIST_LAYER_M) < .002]
    left, right = frame.get("handL") or {}, frame.get("handR") or {}
    left_grip, right_grip = left.get("grip", [])[:3], right.get("grip", [])[:3]
    plane = bars[0].get("pose", [])[:3] if len(bars) == 1 else []
    eyes = [bars[0].get(f"pixelsCovered{eye}", 0) for eye in "LR"] if plane else []
    offset = difference(left_grip, plane) if left.get("valid") and len(left_grip) == len(plane) == 3 else []
    # Stage.picture keeps the complete simulator record by default. Keep only the submission and relative measures here.
    summary = {"width": frame.get("width"), "height": frame.get("height"), "left_tracked": left.get("valid"),
               "right_tracked": right.get("valid"), "bar_quads": len(bars), "bar_covers_both_eyes": len(eyes) == 2 and all(eyes),
               "bar_to_left_mm": [round(value * 1000) for value in offset]}
    (stage.folder / f"{name}.json").write_text(json.dumps(summary, indent=1), encoding="utf-8")
    stage.expect(right.get("valid") is True and left.get("valid") is visible, f"{name}: the capture has the requested grips")
    stage.expect(len(bars) == int(visible), f"{name}: the captured frame has the expected left wrist bar")
    if visible:
        stage.expect(summary["bar_covers_both_eyes"] and len(offset) == 3 and len(right_grip) == 3 and
                     .035 < offset[1] < .16 and dist(offset, (0, 0, 0)) < .18,
                     f"{name}: the captured bar is above the left grip and visible in both eyes")
    return left_grip, right_grip, plane


def check_spray_wrist(stage):
    spray_bar(stage, "left_wrist_start")
    first_left, first_right, first_bar = spray_picture(stage, "spray-left-start")
    try:
        stage.sim("hand l grip pose " + " ".join(map(str, WRIST_SHIFTED)))
        stage.pause(.35)
        shifted_left, shifted_right, shifted_bar = spray_picture(stage, "spray-left-shifted")
        left_move, bar_move = difference(first_left, shifted_left), difference(first_bar, shifted_bar)
        movement = dict(left_mm=round(dist(first_left, shifted_left) * 1000), right_mm=round(dist(first_right, shifted_right) * 1000),
                        bar_mm=round(dist(first_bar, shifted_bar) * 1000), error_mm=round(dist(left_move, bar_move) * 1000))
        stage.note(left_wrist_movement=movement)
        stage.expect(movement["left_mm"] >= 150 and movement["right_mm"] <= 35 and movement["error_mm"] <= 45,
                     "the bar in the capture follows only the left grip")
        stage.sim("hand l valid off")

        def without_left():
            state = spray_status(stage)
            return state if state.get("spray_held") and not (state.get("wrist_case") or {}).get("shown") else None

        lost = comes(stage, without_left, 2)
        stage.note(left_wrist_untracked=spray_note(lost or spray_status(stage)))
        stage.expect(lost, "the left wrist bar disappears while only its grip is untracked")
        spray_picture(stage, "spray-left-untracked", visible=False)
    finally:
        stage.sim("hand l grip pose " + " ".join(map(str, WRIST_AT_REST)), "hand l valid on")

    spray_bar(stage, "left_wrist_restored")
    _, _, restored_bar = spray_picture(stage, "spray-left-restored")
    stage.expect(dist(first_bar, restored_bar) <= .045, "the captured bar returns with its grip")


def spray_window(stage, *, torso, fire):
    """The same observation period and geometry for the control and the pull."""
    rows = []
    stage.sim(f"trigger r {int(fire)}")
    try:
        for _ in range(5):
            stage.pause(.25)
            rows.append(spray_status(stage))
    finally:
        stage.sim("trigger r 0")
    label = "torso_fire" if torso and fire else "torso_control" if torso else "ahead_fire"
    stage.note(**{label: [spray_note(row) for row in rows]})
    for state in rows[1:]:
        stage.expect(state.get("spray_at") == int(torso) and state.get("spray_self") is torso and
                     state.get("spray_pulls") is fire and state.get("spray_fire") is fire,
                     "the trigger reached the game in the intended direction" if fire else "the control keeps the trigger released")
    return rows


def exposure_seconds(stage):
    try:
        seconds = int(os.environ.get("DS2VR_TRIAL_EXPOSE", "0"))
    except ValueError:
        stage.broken("DS2VR_TRIAL_EXPOSE must be a whole number of seconds from 0 to 150")
    if not 0 <= seconds <= 150:
        stage.broken("DS2VR_TRIAL_EXPOSE must be a whole number of seconds from 0 to 150")
    return seconds


def expose_spray_load(stage, seconds):
    """Observe the load at rest with the can equipped and the trigger released."""
    began, rows = stage.clock(), []
    cohort, sample = None, 0
    result = "no_read"
    try:
        for second in range(seconds + 1):
            remaining = began + second - stage.clock()
            if remaining > 0:
                stage.pause(remaining)
            state = stage.ask("vr", "status", patience=1)
            load = state.get("spray_load") or {}
            fresh = (load.get("fresh") and load.get("complete") and load.get("cohort", 0) > 0 and
                     load.get("sample", 0) > sample and state.get("spray_read") == state.get("spray_pieces")
                     and load.get("cased_without_percent") == 0)
            quiet = state.get("spray_pulls") is False and state.get("spray_fire") is False
            same_group = bool(fresh and (cohort is None or load["cohort"] == cohort))
            worst = state.get("spray_worst")
            rows.append(dict(second=round(stage.clock() - began, 2), quiet=quiet, same_group=same_group,
                             worst_percent=worst, tracked_percent=load.get("tracked_percent"),
                             eye_reason=state.get("one_eye_why")))
            if not (quiet and state.get("spray_held") and state.get("first_person") and state.get("state") == "eyes"):
                result = "interrupted"
                stage.unknown("lost the on-foot view, the spray or the released trigger during exposure")
            if not same_group:
                if cohort is None:
                    continue
                result = "lost_group"
                stage.unknown("could not follow the same fresh carried load during exposure")
            cohort, sample = load["cohort"], load["sample"]
            if worst is None:
                result = "no_case"
                break
            if worst < 100:
                result = "worn"
                break
            result = "no_wear"
        return cohort
    finally:
        stage.note(exposure=dict(status=result, limit_seconds=seconds, samples=rows))


def check_spray_repair(stage, before, control, fired, after):
    load = before.get("spray_load") or {}
    baseline = load.get("tracked_percent")
    if baseline is None or baseline == 100:
        if not load.get("fresh") or not load.get("complete"):
            reason = "no complete fresh read of the carried load"
        elif load.get("native_pieces") == 0:
            reason = "nothing in the worn slots"
        elif before.get("spray_read") != before.get("spray_pieces") or load.get("cased_without_percent"):
            reason = "some carried pieces or their cases could not be read"
        elif before.get("spray_worst") is not None and before["spray_worst"] < 100:
            reason = "a worn case was read but it was not the tracked case"
        else:
            reason = "no measured worn case"
        stage.note(repair={"status": "not_tested", "reason": reason})
        return

    def records(rows):
        return [row.get("spray_load") or {} for row in rows]

    during_control, during_fire = records(control), records([*fired, after])
    same_case = all(row.get("fresh") and row.get("cohort") == load.get("cohort") and
                    row.get("tracked_percent") is not None for row in during_control + during_fire)
    distinct_reads = (during_control[-1].get("sample", 0) > load.get("sample", 0) and
                      during_fire[-1].get("sample", 0) > during_control[-1].get("sample", 0))
    if not (same_case and distinct_reads):
        stage.note(repair={"status": "unknown", "same_case": same_case, "fresh_reads_each_window": distinct_reads})
        stage.unknown("the same worn case was not read throughout both spray windows")

    unchanged = all(row["tracked_percent"] == baseline for row in during_control)
    end = during_fire[-1]["tracked_percent"]
    if not unchanged:
        stage.note(repair={"status": "unknown", "same_case": True, "control_stayed_still": False})
        stage.unknown("the case condition changed during the control with the trigger released")

    for state in (before, after):
        wrist = state["wrist_case"]
        stage.expect(state.get("spray_cased") and wrist.get("load") and wrist.get("percent") == state["spray_worst"],
                     "left wrist agrees with the most worn case")
    stage.note(repair={"status": "confirmed" if end > baseline else "failed", "same_case": True,
                       "control_stayed_still": True, "before_percent": baseline, "after_percent": end})
    stage.expect(end > baseline, "the same worn case improves after spraying the torso")


def run_spray(stage):
    """Check the left wrist separately from the trigger. Only a measured improvement counts as a repair."""
    if not stage.context.get("scene_sha256"):
        stage.unknown("use a named save copy: this trial sprays")
    seconds = exposure_seconds(stage)
    stage.context["restore_private_scene"] = True
    wheel = ToolWheel(stage)
    wheel.ready()
    if wheel.held():
        stage.broken("start on foot with empty hands")

    def way(on_self, what):
        stage.expect(comes(stage, lambda: wheel.held().get("spray_self") is on_self, 3), what)

    stage.ask("set", "idea.spray", "1")
    try:
        wheel.equip_first(SPRAYS, "spray")
        wheel.close()
        stage.note(spray_model=wheel.held().get("id"))
        stage.point(AHEAD, hand=CAN)
        check_spray_wrist(stage)
        cohort = expose_spray_load(stage, seconds) if seconds else None
        stage.sim("grip r 1")
        stage.expect(comes(stage, lambda: wheel.held().get("state") == 4, 3), "the closed right hand holds it up")
        way(False, "a can that looks ahead sprays ahead")
        spray_bar(stage, "left_wrist_aimed_ahead")
        stage.point(HIMSELF, hand=CAN)
        way(True, "a can turned to himself makes the game spray himself")
        before = spray_bar(stage, "left_wrist_aimed_at_torso")
        if cohort is not None and (before.get("spray_load") or {}).get("cohort") != cohort:
            stage.unknown("could not follow the same fresh carried load from exposure into the spray control")
        control = spray_window(stage, torso=True, fire=False)
        fired = spray_window(stage, torso=True, fire=True)
        stage.pause(.5)
        after = spray_bar(stage, "after_torso_fire")
        stage.expect(wheel.held().get("spray_self") is True, "it stays so while he sprays")
        stage.point(AHEAD, hand=CAN)
        way(False, "turned ahead again it sprays ahead")
        spray_window(stage, torso=False, fire=True)
        stage.sim("grip r 0")
        stage.expect(comes(stage, lambda: wheel.held().get("state") == 2, 3), "the open hand lets it down")
        spray_bar(stage, "still_held")
        stage.ask("set", "idea.spray", "0")
        stage.sim("grip r 1")
        stage.pause(1)
        stage.expect(wheel.held().get("state") == 2, "turned off, the grip does nothing with it, as before")
    finally:
        stage.sim("trigger r 0", "grip r 0")
        wheel.close()
        if wheel.held():
            stage.press("y", 180)
            stage.until("empty hands again", lambda: not wheel.held(), 4)
        stage.ask("set", "idea.spray", "1")
    stage.pause(.5)
    away = spray_status(stage)
    stage.note(put_away=spray_note(away))
    stage.expect(not away.get("spray_held") and not (away.get("wrist_case") or {}).get("shown"), "bar disappears when the spray is put away")
    stage.note(wrist_proof="confirmed")
    check_spray_repair(stage, before, control, fired, after)


def run_tip(stage):
    """What closed hands do with a ladder stands low at the left as he takes it from the wheel, three tips after each other, and is over."""
    wheel = ToolWheel(stage)
    wheel.ready()
    if wheel.held():
        stage.broken("start on foot with empty hands")

    stage.ask("panel", "set", "tips", "1")
    stage.ask("panel", "set", "tips_when", "1")  # until he has learned them
    stage.ask("panel", "set", "tips_seen", "0")
    try:
        wheel.equip_first(LADDER_MODELS, "ladder")
        wheel.close()
        before, began = tip_frames(stage), stage.clock()
        came = comes(stage, lambda: tip_frames(stage) > before, 1.5)
        stage.picture("tip", full=True)  # first, so that a red one has its picture
        stage.expect(came, "the tip of the ladder comes as he takes it")
        stage.pause(6.5 - (stage.clock() - began))
        stage.picture("tip_next", full=True)
        stage.pause(17 - (stage.clock() - began))
        before = tip_frames(stage)
        stage.pause(2)
        stage.expect(tip_frames(stage) == before, "all three are over by themselves")
        stage.expect(stage.ask("panel")["fit"]["tips_seen"] == 0, "to read them teaches nothing")
    finally:
        wheel.close()
        if wheel.held():
            stage.press("y", 180)
            stage.until("empty hands again", lambda: not wheel.held(), 4)
        stage.ask("panel", "set", "tips_seen", "0")
