"""Wrist selection and read-only placement measurements for game trials."""

import math

from equipment_evidence import stand_for_selection
from stage import Failed
from wheel_push import push_open

LADDER_MODELS = {107, 108}
PCC_MODELS = {104, 105, 106}
WRIST = (-0.05, 1.25, -0.3, -90, 0, 135)
LOOK = {"yaw": 27, "pitch": -54}


class ToolWheel:
    def __init__(self, stage):
        self.stage = stage

    def ready(self):
        self.stage.until("both eyes", lambda: self.stage.ask("vr", "status")["state"] == "eyes", 15)
        stand_for_selection(self.stage)

    def held(self):
        return self.stage.ask("gun").get("gun") or {}

    def read(self, tab, page=None):
        row = self.stage.ask("gun", "equipment")
        if row.get("tab") == tab and "models" in row and (page is None or row.get("page") == page):
            return row
        return None

    def open_tools(self):
        s = self.stage
        s.hands(left=WRIST)
        s.head(**LOOK)
        s.pause(.35)
        push_open(s, "the Weapons tab", lambda: self.read("weapons"))
        s.pause(.15)  # let the centered stick and submitted wheel reach successive XR frames
        s.press("a", 220)
        tools = s.until("the Tools tab", lambda: self.read("tools", 0), 3)
        s.pause(.30)  # release A before paging or highlighting
        return tools

    def next_page(self, old, tab="tools"):
        self.stage.press("x", 140)
        page = self.stage.until(f"the next {tab} page", lambda: self.read(tab, old + 1), 3)
        self.stage.pause(.2)
        return page

    def highlight(self, page, model, slot=None):
        index = page["models"].index(model) if slot is None else page["slots"].index(slot)
        angle = math.tau * index / len(page["models"])
        self.stage.stick(math.sin(angle), math.cos(angle), "r")
        self.stage.pause(.15)

    def equip(self, model, slot=None):
        self.stage.press("y", 145)
        def selected():
            item = self.held()
            return item if (item.get("id") == model and item.get("state") == 2
                            and (slot is None or item.get("slot") == slot)) else None
        return self.stage.until("the native selected tool in hand", selected, 5)

    def equip_first(self, models, name):
        page = self.open_tools()
        while models.isdisjoint(page["models"]):
            if not page.get("more"):
                self.stage.unknown(f"the Tools tab offers no {name}")
            page = self.next_page(page["page"])
        model = next(model for model in page["models"] if model in models)
        self.highlight(page, model)
        self.equip(model)
        return model

    def close(self):
        self.stage.sim("input clear")
        self.stage.head()
        self.stage.hands()
        self.stage.until("the wrist wheel to close", lambda: not self.stage.ask("gun", "equipment").get("open"), 2)


def placement(stage, require_hand=False):
    wheel = ToolWheel(stage)
    wheel.ready()
    from_wheel = not wheel.held()
    try:
        if from_wheel:
            page = wheel.open_tools()
            while LADDER_MODELS.isdisjoint(page["models"]):
                if not page.get("more"):
                    stage.unknown("no equipped builder and no ladder offered in Tools")
                page = wheel.next_page(page["page"])
            model = next(model for model in page["models"] if model in LADDER_MODELS)
            wheel.highlight(page, model)
            wheel.equip(model)
        wheel.close()
        preview_from_hand(stage, require_hand)
    finally:
        wheel.close()
        if from_wheel and wheel.held():
            stage.press("y", 180)
            stage.until("empty hands after the placement probe", lambda: not wheel.held(), 4)


def preview_from_hand(stage, require_hand=False, name="ladder"):
    def sample():
        return stage.ask("gun", "placement").get("placement")

    def visible():
        seen = sample()
        return seen if seen and seen.get("visible") and seen.get("preview_position") is not None else None

    def wait_for_preview(name):
        try:
            return stage.until(name, visible, 3)
        except Failed:
            seen = sample()
            status = stage.ask("status")
            if status.get("faults") or not status.get("running"):
                raise
            stage.note(last_preview_read=seen)
            return None

    initial = sample()
    if not initial:
        stage.unknown("the equipped item did not provide a verified construction behavior")
    started = stage.ask("gun", "placement", "start")
    try:
        stage.head(pitch=-17)
        stage.point((-.45, .10, -2.4))
        stage.pause(.2)
        stage.sim("trigger l 1")
        first = wait_for_preview(f"the first visible {name} preview")
        if not first:
            stage.note(before=initial, after=sample())
            stage.picture("builder-no-preview")
            stage.unknown("the game did not show a readable first preview at this site")
        stage.head(yaw=28, pitch=-17)
        stage.pause(.4)
        head = wait_for_preview("the visible preview after the head turn")
        stage.point((.85, .10, -2.4))
        stage.pause(.4)
        hand = wait_for_preview("the visible preview after moving the hand")
        stage.note(base_preview=first, after_head=head, after_hand=hand)
        if not head or not hand:
            stage.picture("builder-preview-lost")
            stage.unknown("the native preview left the test site during a turn")
        stage.picture("builder-preview")
        a = math.dist(first["preview_position"], head["preview_position"])
        b = math.dist(head["preview_position"], hand["preview_position"])
        applied = stage.ask("gun", "placement").get("hand_aim", {})
        stage.note(head_delta_m=a, hand_delta_m=b, hand_aim=applied)
        if require_hand:
            stage.expect(a <= .10 and b > .10, "the native preview follows the right hand with the head independent")
            stage.expect(applied.get("hooked") and applied.get("applied", 0) > started.get("hand_aim", {}).get("applied", 0),
                         "the native construction evaluator used the right-hand transform")
        if min(a, b) > .10 or max(a, b) <= .10:
            stage.unknown("isolated head and hand poses did not establish a single source for preview movement")
        stage.note(follows="head" if a > b else "hand")
    finally:
        stage.sim("trigger l 0", "trigger r 0")
        stage.pause(.3)
        ended = stage.ask("gun", "placement", "stop")
        stage.note(released=ended.get("placement"), trace=ended.get("trace", []))
    stage.expect(not (ended.get("placement") or {}).get("visible"), "releasing LT closes the preview without pressing RT")
    stage.expect((sample() or {}).get("tool") == initial["tool"], "the same native tool is still held after the probe")


def project_input(stage):
    def sample():
        return stage.ask("gun", "placement").get("placement") or {}

    before = sample()
    offered = {row["id"] for row in before.get("offers", ())}
    if before.get("tool") not in PCC_MODELS or len(offered) < 2:
        stage.note(pcc=before)
        stage.unknown("the equipped PCC did not offer two projects")
    stage.ask("gun", "placement", "start")
    try:
        stage.head(pitch=-17)
        stage.point((-.45, .1, -2.4))
        stage.pause(.2)
        stage.sim("trigger l 1")
        def visible():
            row = sample()
            return row if row.get("attack_state") == 4 and row.get("visible") and row.get("preview_position") is not None else None

        base = stage.until("the visible native PCC preview", visible, 4)
        stage.pause(.25)
        prepared = visible()
        if (not prepared or prepared["project"] != base["project"]
                or math.dist(prepared["preview_position"], base["preview_position"]) > .08):
            stage.note(pcc_before=base, unsettled=prepared)
            stage.unknown("the live PCC preview did not settle for a fresh X press")
        before_x = stage.ask("gun", "project")
        stage.note(prepared=prepared, before_x=before_x)
        stage.press("x", 200)

        def moved():
            row = sample()
            return row if row.get("project") in offered - {prepared.get("project")} else None

        try:
            changed = stage.until("the active native project to change", moved, 2)
        except Failed:
            status = stage.ask("status")
            if status.get("faults") or not status.get("running"):
                raise
            stage.note(after_x=sample(), pcc_request=stage.ask("gun", "project"))
            stage.unknown("native X did not change the PCC project in this state")
        request = stage.ask("gun", "project")
        stage.note(after_x=changed, pcc_request=request)
        stage.expect(all(type(before_x.get(key)) is int and request.get(key) == before_x[key] + 1
                         for key in ("cycle_requests", "cycle_accepted")),
                     "a single fresh cycle request reached the game and was accepted")
        stage.expect(request.get("result") == "changed" and request.get("previous") == prepared["project"]
                     and request.get("observed") == changed["project"], "X produced a fresh native project receipt")
        stage.picture("pcc-project-changed")
    finally:
        stage.sim("trigger l 0", "trigger r 0")
        stage.pause(.3)
        ended = stage.ask("gun", "placement", "stop")
        stage.note(released=ended.get("placement"), trace=ended.get("trace", []))
    stage.expect((sample() or {}).get("tool") == before["tool"], "the PCC remains equipped after the unconfirmed project change")


def select_pcc_on_wrist(wheel, wanted=None):
    stage = wheel.stage
    original = stage.ask("gun", "placement").get("placement") or {}
    offered = {row["id"] for row in original.get("offers", ())}
    if wanted is not None and wanted not in offered:
        stage.unknown("the equipped PCC did not offer the requested native project")
    if wanted is not None and original.get("project") == wanted and original.get("attack_state") == 2:
        stage.note(selected_project=original)
        return
    if len(offered) < 2:
        stage.unknown("the equipped PCC did not offer two projects")
    tools = wheel.open_tools()
    if not tools.get("has_projects"):
        stage.unknown("the held PCC does not have a native Projects tab in this build")
    stage.press("a", 220)
    page = stage.until("the PCC Projects tab", lambda: wheel.read("projects", 0), 3)
    stage.pause(.30)
    candidates = (offered - {original["project"]}) if wanted is None else {wanted}
    while candidates.isdisjoint(page["models"]):
        if not page.get("more"):
            stage.unknown("the PCC Projects wheel did not provide the requested native offer")
        page = wheel.next_page(page["page"], "projects")
    wanted = next(model for model in page["models"] if model in candidates)
    wheel.highlight(page, wanted)
    stage.press("y", 145)

    def selected():
        check = stage.ask("gun", "placement").get("placement") or {}
        return check if check.get("project") == wanted and check.get("attack_state") == 2 else None

    try:
        native = stage.until("the selected wrist project to become the active native PCC model", selected, 4)
        stage.note(pcc_project_wheel=page, selected_project=native)
        stage.picture("pcc-wrist-project-changed")
    finally:
        stage.note(pcc_wrist_request=stage.ask("gun", "project"))
    wheel.close()


def equip_pcc_copies(wheel):
    stage = wheel.stage
    page = wheel.open_tools()
    choices = []
    while True:
        models, slots = page["models"], page.get("slots")
        if slots is None or len(slots) != len(models) or len(set(slots)) != len(slots):
            stage.unknown("the offered PCC rows have no distinct native inventory slots")
        choices.extend((page["page"], slot, model) for slot, model in zip(slots, models) if model in PCC_MODELS)
        if not page.get("more"):
            break
        page = wheel.next_page(page["page"])
    stage.note(pcc_offers=[{"page": page, "slot": slot, "model": model} for page, slot, model in choices])
    if not choices:
        stage.unknown("the game offered no PCC in Tools")
    # Exercise the two copies of 105 when the native selector offers them.
    preferred = [choice for choice in choices if choice[2] == 105]
    chosen = preferred[:2] if preferred else choices[:1]
    equipped = []
    for page_number, slot, model in chosen:
        wheel.close()
        if wheel.held():
            stage.press("y", 180)
            stage.until("empty hands before equipping the other PCC copy", lambda: not wheel.held(), 4)
            stage.pause(.2)
        page = wheel.open_tools()
        while page["page"] < page_number and page.get("more"):
            page = wheel.next_page(page["page"])
        if slot not in page.get("slots", ()) or page["models"][page["slots"].index(slot)] != model:
            stage.unknown("the native list changed before the requested PCC slot could equip")
        wheel.highlight(page, model, slot)
        equipped.append(wheel.equip(model, slot))
        stage.note(pcc_equipped=equipped[:])


def run_pcc_trial(stage, *, shortcut=False):
    wheel = ToolWheel(stage)
    wheel.ready()
    inventory = stage.ask("gun", "equipment", "pcc")
    stage.note(pcc_inventory=inventory)
    if not inventory.get("ok"):
        stage.unknown("the native PCC inventory could not be read")
    start = wheel.held()
    if start and start.get("id") not in PCC_MODELS:
        stage.unknown("the scene starts with another tool in hand")
    if not start and inventory.get("models") and not any(item["carried"] for item in inventory["models"]):
        stage.unknown("the native inventory carries no PCC in this save copy")
    try:
        if not start:
            equip_pcc_copies(wheel)
        wheel.close()
        if shortcut:
            project_input(stage)
        else:
            select_pcc_on_wrist(wheel)
    finally:
        wheel.close()
        if not start and wheel.held():
            stage.press("y", 180)
            stage.until("empty hands after the PCC probe", lambda: not wheel.held(), 4)
        after = stage.ask("gun", "equipment", "pcc")
        stage.note(pcc_before=inventory, pcc_after=after)
        if after.get("ok"):
            stage.expect({item["id"]: item["carried"] for item in inventory["models"]} ==
                         {item["id"]: item["carried"] for item in after["models"]},
                         "switching and cancelling preserved the native PCC counts")
    if not after.get("ok"):
        stage.unknown("the native PCC inventory could not be read after the project change")


def run_angle_trial(stage, category=None):
    """Cycle only through offered PCC projects, try native angle inputs and cancel every preview on the named copy."""
    wheel = ToolWheel(stage)
    wheel.ready()
    if (not stage.context.get("scene_sha256") or wheel.held()
            or stage.ask("gun", "construction", "climb").get("action") != 1):
        stage.unknown("the angle trial needs empty hands on foot in a named copy")
    before = angle_inventory(stage)
    try:
        model = wheel.equip_first(PCC_MODELS, "PCC")
        wheel.close()
        find_angle(stage, model, category)
        ready = angle_inventory(stage)[model]
        adjustment_input(stage, compare=True)
        cancelled = angle_inventory(stage)[model]
        stage.note(equipped_before=ready, equipped_after=cancelled)
        if None in ready or None in cancelled or ready[1] + ready[2] < 1:
            stage.unknown("the equipped kit had no verifiable charge")
        stage.expect(ready == cancelled, "adjusting the same equipped PCC preserved its count and charges")
    finally:
        stage.stick(0, 0, "r")
        stage.sim("trigger r 0", "trigger l 0")
        stage.head()
        wheel.close()
        if stage.ask("gun", "construction", "climb").get("action") == 1 and wheel.held():
            stage.press("y", 180)
            stage.until("empty hands after the angle trial", lambda: not wheel.held(), 4)
    after = angle_inventory(stage)
    stage.note(pcc_before=before, pcc_after=after)
    carried = lambda items: {key: row[0] for key, row in items.items()}
    stage.expect(carried(before) == carried(after), "the same number of PCCs returned to the inventory")


def angle_inventory(stage):
    reply = stage.ask("gun", "equipment", "pcc")
    if not reply.get("ok") or not reply.get("models"):
        stage.unknown("no inventory for the angle check")
    return {row["id"]: [row.get(k) for k in ("carried", "loaded_units", "reserve_units")] for row in reply["models"]}


def find_angle(stage, model, category=None):
    """Do not infer a ramp or bridge from its slot. Require an adjustment field in a live preview."""
    trace = []
    stage.note(angle_offers=trace)
    start = stage.ask("gun", "placement").get("placement") or {}
    offers = {row["id"] for row in start.get("offers", [])}
    stage.head(pitch=-17)
    stage.point((-.45, .1, -2.4))
    stage.pause(.3)
    stage.sim("trigger r 0", "trigger l 1")
    try:
        seen = set()
        for i in range(len(offers)):
            def fresh():
                p = stage.ask("gun", "placement").get("placement") or {}
                if (p.get("tool") == model and p.get("project") in offers - seen and p.get("attack_state") == 4
                        and p.get("visible") and not p.get("fire_queue")):
                    return p
                return None

            row = stage.until("a new visible PCC project", fresh, 4)
            stage.pause(.45)
            settled = fresh()
            if not settled or settled["project"] != row["project"]:
                stage.unknown("the active PCC project did not settle")
            trace.append(settled)
            seen.add(settled["project"])
            if "angle_rad" in settled and (category is None or settled.get("category") == category):
                return
            if i + 1 < len(offers):
                stage.press("x", 170)
    finally:
        stage.sim("trigger l 0")
        stage.pause(.6)
    stage.unknown("this PCC offered no verified angle preview")


def compare_angle(stage, kit, project):
    """Survey the original pad on the same preview without issuing a confirmation."""
    from native_control_evidence import flat_pad_ready
    if not stage.context.get("scene_sha256") or kit not in PCC_MODELS:
        return
    rows = []
    stage.note(angle_reference=rows)
    stage.context["restore_private_scene"] = True
    stage.neutral()
    stage.ask("vr", "off", patience=30)
    try:
        stage.until("native pad ownership", lambda: stage.ask("vr", "status").get("state") == "off"
                    and stage.ask("pad", "status").get("xr") is False, 10)
        stage.pause(1)
        flat_pad_ready(stage)
        stage.ask("gun", "placement", "start")

        def sample(control):
            p = stage.ask("gun", "placement", "flat").get("placement") or {}
            pad = stage.ask("pad", "status")
            rows.append(dict(control=control, placement=p, pad=pad))
            return (p.get("angle_rad") if p.get("tool") == kit and p.get("project") == project and p.get("visible")
                    and p.get("attack_state") == 4 and not p.get("fire_queue") and pad.get("xr") is False
                    and pad.get("lt", 0) > 200 and pad.get("rt") == 0 else None)
        if not stage.ask("pad", "lt", "5000").get("ok"):
            return
        stage.pause(1.8)
        first = sample("lt")
        if first is None:
            return
        for control in ("x", "y", "rb", "lb", "up", "down", "left", "right", "ry=28000", "ry=-28000"):
            if not stage.ask("pad", "lt+" + control, "1200").get("ok"):
                return
            stage.pause(.16)
            value = sample(control)
            if value is None or abs(value - first) > .001:
                return
            if not stage.ask("pad", "lt", "2000").get("ok"):
                return
            stage.pause(.38)
            value = sample("lt")
            if value is None or abs(value - first) > .001:
                return
    finally:
        stage.ask("pad", "cancel")
        stage.note(angle_reference_trace=stage.ask("gun", "placement", "stop").get("trace", []))
        stage.pause(.75)
        stage.eyes()
        stage.neutral()
        stage.pause(.6)
        stage.first = stage.snapshot()


def repeat_angle(stage, sample, first, previous, nudges):
    for _ in range(2):
        stage.stick(0, .85, "r")
        stage.pause(.26)
        held = sample()
        stage.pause(.45)
        long_hold = sample()
        stage.stick(0, 0, "r")
        stage.pause(.24)
        released = sample()
        nudges.append(dict(stick=[0, .85], held=held, sustained=long_hold, native=released))
        for state in (held, long_hold, released):
            stage.expect(state.get("project") == first["project"] and state.get("tool") == first["tool"]
                         and state.get("attack_state") == 4 and state.get("visible") and state.get("fire_queue") == 0
                         and "angle_rad" in state, "the angle still belongs to the same visible preview without a confirmation")
        stage.expect(abs(held["angle_rad"] - previous["angle_rad"]) > .001
                     and held["angle_rad"] == long_hold["angle_rad"] == released["angle_rad"],
                     "one more centered stroke changes the angle once and holding it leaves the new value in place")
        previous = released


def adjustment_input(stage, *, compare=False):
    def sample():
        return stage.ask("gun", "placement").get("placement") or {}

    def setting(row):
        return row.get("ladder_variant", row.get("angle_rad"))

    start = sample()
    if not start.get("tool"):
        stage.unknown("the held item is not a verified native builder")
    stage.ask("gun", "placement", "start")
    nudges = []
    try:
        stage.head(pitch=-17)
        stage.point((-.45, .10, -2.4))
        stage.pause(.2)
        stage.sim("trigger l 1")
        original = stage.until("the native adjustable preview", lambda: (s if (s := sample()).get("visible") else None), 3)
        if setting(original) is None:
            stage.note(adjustable_preview=original)
            stage.unknown("the active native project has no verified length or angle field")
        directions = ((0, .85),) if compare else ((.55, 0), (-.55, 0), (0, .55), (0, -.55))
        for x, y in directions:
            stage.stick(x, y, "r")
            stage.pause(.25)
            stage.stick(0, 0, "r")
            stage.pause(.2)
            result = sample()
            nudges.append({"stick": [x, y], "native": result})
            if setting(result) is not None and setting(result) != setting(original):
                break
        if compare and "angle_rad" in result and setting(result) != setting(original):
            stage.expect(result.get("tool") == original["tool"] and result.get("project") == original["project"]
                         and result.get("visible") and result.get("fire_queue") == 0,
                         "the first angle change preserved the visible project without confirming")
            repeat_angle(stage, sample, original, result, nudges)
        if ("ladder_variant" in original and setting(result) == setting(original)
                and result.get("visible") and result.get("attack_state") == 4
                and result.get("tool") == original.get("tool") and result.get("project") == original.get("project")
                and not result.get("fire_queue")):
            stage.press("x", 180)
            stage.pause(.35)
            result = sample()
            nudges.append({"button": "x", "native": result})
        stage.picture("builder-adjust")
    finally:
        stage.stick(0, 0, "r")
        stage.sim("trigger l 0", "trigger r 0")
        stage.pause(.35)
        ended = stage.ask("gun", "placement", "stop")
        stage.note(adjustment_nudges=nudges, released=ended.get("placement"), trace=ended.get("trace", []))
    stage.expect((sample() or {}).get("tool") == start["tool"] and not (ended.get("placement") or {}).get("visible"),
                 "cancellation closes the preview and leaves the same tool equipped")
    trace = ended.get("trace", ())
    if compare and setting(result) == setting(original) and result.get("project") == original.get("project"):
        compare_angle(stage, original.get("tool"), original.get("project"))
    if not any(event.get("adjustment_down") or event.get("adjustment_pressed") for event in trace):
        stage.unknown("no observed control reached a native construction adjustment action")
    if not result.get("visible") or setting(result) is None or setting(result) == setting(original):
        stage.unknown("the native adjustment action did not change the verified setting")
    stage.expect(result.get("project") == original["project"], "the native setting changed within the same project")
