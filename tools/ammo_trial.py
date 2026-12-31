"""Numerical evidence for the native firearm reload trials."""

from contextlib import contextmanager

from ammo_weapon import AmmoWeapon
from stage import AimedShots

_RELOAD_REQUEST = 128  # core::gun::kReloadRequest


class AmmoTrial:
    def __init__(self, stage, gun, kinds=("pistol",)):
        self.stage, self.gun = stage, gun
        self.identity = self.feed = None
        self.evidence = {}
        stage.note(native_ammo=self.evidence)
        kind = gun.read()["gun"].get("kind")
        # End the physical trigger in the runtime even when the pipe reply is late on an automatic weapon.
        self.pulse_ms = 50 if kind == "long" else None
        if kind not in kinds:
            stage.unknown("the current firearm is outside the ammunition trial's supported grips")

    def sample(self):
        sample = self.stage.ask("gun", "ammo")
        if sample.get("available") is not True:
            self.evidence["last_unavailable"] = sample.get("reason", sample.get("why"))
            return None
        fields = ("tick_ms", "state", "model", "instance", "capacity", "loaded", "reserve", "shots")
        slots = sample.get("magazine_slots")
        if (any(type(sample.get(key)) is not int or sample[key] < 0 for key in fields)
                or not sample["instance"] or not 0 < sample["capacity"] or sample["loaded"] > sample["capacity"]
                or not isinstance(slots, list) or len(slots) != 2
                or any(flag is not None and type(flag) is not bool for flag in slots)):
            self.stage.unknown("the native ammunition reply is incomplete")
        if sample.get("consumes_rounds") is not True or sample.get("consumes_reserve") is not True:
            self.stage.unknown("this ammunition mode does not consume both native counters")
        identity = (sample["model"], sample["instance"], sample["capacity"])
        if self.identity is None:
            self.identity = identity
            self.feed = sample.get("feed")
        self.stage.expect(sample["model"] == self.gun.weapon and identity == self.identity,
                          "the same native weapon instance and capacity remain selected")
        if sample.get("feed") != self.feed:
            self.evidence["feed_change"] = {"original": self.feed, "current": sample}
            self.stage.unknown("the native ammunition mode or parameter changed during the comparison")
        return sample

    def ready(self, *, empty_scope=False):
        deadline = self.stage.clock() + 1.5
        state = 2 if empty_scope else 4
        while self.stage.clock() < deadline:
            sample = self.sample()
            if sample and sample["state"] == state and (not empty_scope or sample["loaded"] == 0):
                return sample
            self.stage.pause(.05)
        if empty_scope:
            self.stage.unknown("the scope did not lower on an empty magazine")
        self.stage.unknown("no stable native ammunition sample with the firearm aimed")

    def fire(self, name, *, follow_refill=False):
        case = self.evidence[name] = {"before": self.ready()}
        before = case["before"]
        if before["loaded"] == 0:
            self.stage.unknown("no loaded round for the deliberate single-shot control")
        shots = self.gun.fire(before["shots"], pulse_ms=self.pulse_ms)
        after = case["after"] = self.ready()
        if follow_refill and before["loaded"] == 1 and before["reserve"] and after["loaded"]:
            # The native game can start a reload before the weapon returns to aim. No reload was requested.
            moved = min(before["capacity"], before["reserve"])
            self.stage.expect(after["tick_ms"] >= before["tick_ms"] and after["shots"] == shots == before["shots"] + 1
                              and after["loaded"] == moved and after["reserve"] == before["reserve"] - moved,
                              "exactly one last shot and an automatic refill entirely from the same reserve")
            case["automatic_transfer"] = moved
            return
        self.stage.expect(after["tick_ms"] >= before["tick_ms"] and after["shots"] == shots == before["shots"] + 1
                          and after["loaded"] == before["loaded"] - 1 and after["reserve"] == before["reserve"],
                          "one deliberate shot consumes exactly one loaded round and leaves reserve alone")

    def controls(self):
        status = self.stage.ask("vr", "status")
        events = status.get("gun_controls")
        if not isinstance(events, dict):
            self.stage.unknown("no controller request history")
        recent, count = events.get("recent"), events.get("count")
        if not isinstance(recent, list) or not recent or type(count) is not int or count < len(recent):
            self.stage.unknown("no complete controller request history")
        if any(not isinstance(event, list) or len(event) != 2
               or any(type(value) is not int or value < 0 for value in event) for event in recent):
            self.stage.unknown("an invalid controller request event")
        return count, recent

    def requests(self, before, after):
        after_count, recent = after
        new = after_count - before[0]
        if not 0 <= new < len(recent) or recent[-1 - new] != before[1][-1]:
            self.stage.unknown("controller request history lost the start of the action")
        window = recent[len(recent) - 1 - new:]
        edges = [current for previous, current in zip(window, window[1:])
                 if current[1] & _RELOAD_REQUEST and not previous[1] & _RELOAD_REQUEST]
        return edges

    def reload(self, name, action, *, requests, cancelled=False):
        before = self.ready()
        case = self.evidence[name] = {"before": before, "native_states": [4], "changed_samples": []}
        missing = min(before["capacity"] - before["loaded"], before["reserve"])
        if missing <= 0:
            self.stage.unknown("the reload needs a missing round and positive native reserve")
        controls = self.controls()
        if controls[1][-1][1] & _RELOAD_REQUEST:
            self.stage.unknown("an older reload request is still active")
        case["reload_request_edges"] = []
        case["controller_history"] = {"start": controls[0], "last": controls[0], "polls": 0}

        def record_requests():
            nonlocal controls
            latest = self.controls()
            case["controller_history"]["last"] = latest[0]
            case["controller_history"]["polls"] += 1
            case["reload_request_edges"].extend(self.requests(controls, latest))
            controls = latest

        action(record_requests)
        deadline = self.stage.clock() + (.8 if cancelled else 3.0)
        entered = False
        while True:
            state = self.gun.read(before["shots"])["gun"]["state"]
            if state != case["native_states"][-1]:
                case["native_states"].append(state)
            ammo = self.sample()
            if ammo:
                changed = case["changed_samples"]
                key = ("state", "loaded", "reserve", "magazine_count", "magazine_slots")
                if not changed or any(ammo.get(field) != changed[-1].get(field) for field in key):
                    changed.append(ammo)
                self.stage.expect(ammo["shots"] == before["shots"], "reload must not discharge the firearm")
            record_requests()
            if state == 8 and not entered:
                entered = True
                if cancelled:
                    break
                deadline = self.stage.clock() + 6.0
            if (entered and state == 4) or self.stage.clock() >= deadline:
                break
            self.stage.pause(.05)
        case["reload_request_held"] = bool(controls[1][-1][1] & _RELOAD_REQUEST)
        self.stage.expect(len(case["reload_request_edges"]) == requests, f"{name}: expected {requests} dispatched reload requests")
        self.stage.expect(not case["reload_request_held"], f"{name}: release the dispatched reload request")
        finished = case["native_states"] == [4] if cancelled else entered and state == 4
        self.stage.expect(finished,
                          f"{name} must {'stay on aim' if cancelled else 'enter native reload and return to aim'}")
        after = case["after"] = self.ready()
        self.stage.expect(after["tick_ms"] >= before["tick_ms"] and after["shots"] == before["shots"],
                          "the reload samples retain the same shot count and tick order")
        moved = 0 if cancelled else missing
        self.stage.expect(after["loaded"] == before["loaded"] + moved and after["reserve"] == before["reserve"] - moved,
                          f"{name}: native stock transfer must move {moved} rounds from reserve")
        native = [sample for sample in case["changed_samples"] if sample["state"] == 8]
        case["native_parts"] = [sample["magazine_slots"] for sample in native]
        if requests and native:
            self.stage.expect(before["tick_ms"] <= case["reload_request_edges"][0][0] <= native[0]["tick_ms"],
                              "the gesture request precedes the native reload sample")

    def compare_button(self):
        self.fire("before_button")
        self.reload("button", lambda _: self.stage.sim("btn b press 150"), requests=0)
        return self.evidence["button"]["native_parts"]

    def compare_reloads(self):
        self.compare_button()
        self.fire("before_gesture")
        self.reload("cancelled_lift", lambda record: _lift(self.stage, 4, record), requests=0, cancelled=True)
        self.reload("completed_lift", lambda record: _lift(self.stage, 12, record), requests=1)
        self.fire("after_gesture")
        self.verify_parts()

    def verify_parts(self):
        for name in ("button", "completed_lift"):
            if not any(True in slots for slots in self.evidence[name]["native_parts"]):
                self.stage.unknown(f"{name}: no original magazine entity verified during native reload")


def _lift(stage, steps, record_requests):
    stage.sim("grip l 0", "hand l grip pose -0.24 1.02 -0.1 0 0 0")
    stage.pause(0.12)
    stage.sim("grip l 1")
    stage.pause(0.2)
    record_requests()
    for i in range(1, steps + 1):
        t = i / 12
        stage.sim(f"hand l grip pose {-0.24+0.28*t:.4f} {1.02+0.32*t:.4f} {-0.1-0.32*t:.4f} 0 0 0")
        if i % 4 == 0:
            record_requests()
    stage.sim("grip l 0")


def dry_clicks(stage, read):
    count = read.get("empty_clicks")
    if type(count) is not int or count < 0:
        stage.unknown("no current count of dry trigger ticks")
    return count


def watch_reload_gate(proof):
    """Watch one final shot and two seconds on aim before any requested reload."""
    stage = proof.stage
    stage.pause(1)
    before = proof.ready()
    stage.expect(before["loaded"] == 1 and before["reserve"] > 0, "start the gate observation on the last round")
    rows = []
    proof.evidence["reload_gate"] = {"before": before, "observed": rows}

    def refusals(row):
        value = row.get("reload_refused")
        if type(value) is not int or value < 0:
            stage.unknown("no native reload refusal counter")
        return value

    initial = refusals(before)
    aimed = proof.gun.read(before["shots"])
    stage.expect(aimed["gun"]["state"] == 4, "still on aim before the last pull")
    controls = proof.controls()

    def fired():
        reply = proof.gun.read()
        stage.expect(reply["gun"]["state"] != 8, "no native reload before B")
        return reply["own"] > aimed["own"]

    stage.sim("trigger r 1")
    try:
        stage.until("the last aimed shot", fired, 2)
    finally:
        stage.sim("trigger r 0")

    def unrequested():
        row = proof.sample()
        if row is None:
            stage.unknown("lost the native ammunition sample after the last round")
        previous = rows[-1] if rows else before
        rows.append(row)
        stage.expect(row["state"] != 8, "no native reload before B")
        stage.expect(row["shots"] <= before["shots"] + 1 and row["loaded"] <= 1 and row["reserve"] == before["reserve"],
                     "at most one last shot, with neither a refill nor any reserve spent")
        if row["tick_ms"] < previous["tick_ms"] or refusals(row) < refusals(previous):
            stage.unknown("native reload proof counters moved backwards")
        return row

    def empty_aim(row):
        return row["state"] == 4 and row["loaded"] == 0 and row["shots"] == before["shots"] + 1

    stage.until("empty aim after the final shot", lambda: empty_aim(unrequested()), 1.5)
    deadline = stage.clock() + 2
    while True:
        row = unrequested()
        stage.expect(empty_aim(row), "remain empty and on aim while no reload is requested")
        if stage.clock() >= deadline:
            break
        stage.pause(.05)
    stage.expect(not proof.requests(controls, proof.controls()), "no controller reload request before B")
    if refusals(row) <= initial:
        stage.unknown("the native reload refusal counter did not increase")


def dry_pull(proof, name, count):
    stage = proof.stage
    before = proof.ready()
    stage.expect(before["loaded"] == 0 and dry_clicks(stage, before) == count, "start at a known empty magazine")
    evidence = proof.evidence[name] = {"start": before, "pulls": []}
    for _ in range(2):
        stage.pause(.4)
        stage.sim("haptics clear")
        start = stage.state().get("hapticR") or {}
        if type(start.get("applied")) is not int:
            stage.unknown("this runtime does not report controller haptics")
        try:
            stage.sim("trigger r 1")
            stage.pause(.6)
        finally:
            stage.sim("trigger r 0")
        stage.pause(.3)
        after = proof.ready()
        felt = stage.state().get("hapticR") or {}
        evidence["pulls"].append({"before": start, "after": felt, "ammo": after})
        count += 1
        stage.expect(all(before[k] == after[k] for k in ("loaded", "reserve", "shots")),
                     "a dry trigger does not fire, spend or reload")
        stage.expect(dry_clicks(stage, after) == count, "each fresh pull clicks once even when held")
        stage.expect(felt.get("applied", 0) > start["applied"] and felt.get("peak", 0) > 0,
                     "the right controller received a haptic pulse")
    return count


@contextmanager
def ammo_on_copy(stage, model=43, kind="pistol"):
    if stage.context.get("scene") != "slope-2" or not stage.context.get("scene_sha256"):
        stage.broken("this ammunition trial requires the slope-2 save copy")
    selection = AmmoWeapon(stage)
    try:
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        selection.find(model, kind)
        gun = AimedShots(stage, draw=False, left=(-.24, 1.02, -.1, 0, 0, 0), right=(.1, 1.5, -.42, 0, 90, 0))
        yield AmmoTrial(stage, gun, kinds=(kind,))
    finally:
        try:
            stage.sim("input clear")
            selection.restore()
        finally:
            try:
                stage.sim("input clear")
            finally:
                stage.weapon(False)


def watch_trigger(proof, record, start, controls):
    """Wait for the game to finish the reload with the original pull still held."""
    stage = proof.stage
    after_reload = None
    rows = record["through_reload"] = []
    began = stage.clock()
    while stage.clock() - began < 8:
        stage.pause(.08)
        now = proof.sample()
        previous, controls = controls, proof.controls()
        stage.expect(not proof.requests(previous, controls), "no gesture request across the automatic reload")
        if not now:
            continue
        rows.append(now)
        stage.expect(now["shots"] <= start["shots"] + start["loaded"], "a fresh pull is needed after the reload")
        if now["state"] == 4 and now["loaded"]:
            if after_reload is None:
                after_reload = stage.clock()
            if stage.clock() - after_reload >= .75:
                return
        else:
            after_reload = None
    stage.unknown("no automatic reload back to a stable loaded aim during the same pull")


def held_magazine(proof, record, *, through_reload=False, empty_final=False, follow_supply=False):
    stage = proof.stage
    start = proof.ready()
    ends = start.get("magazine_ends")
    if type(ends) is not int or not 2 <= start["loaded"] <= 120 or (not start["reserve"] and not empty_final):
        stage.unknown("need a measured finite long gun with a spare magazine")
    stage.context["restore_private_scene"] = True
    trace = []
    record.update(before=start, held=trace)
    stage.pause(1)
    elapsed, shots, controls = stage.clock(), 0, proof.controls()
    try:
        stage.sim("trigger r 1")
        while stage.clock() - elapsed < 32:
            stage.pause(.08)
            now = proof.sample()
            previous, controls = controls, proof.controls()
            stage.expect(not proof.requests(previous, controls), "no gesture reload during continuous fire")
            if now:
                trace.append(now)
                shots = now["shots"] - start["shots"]
                if shots >= start["loaded"] or now["state"] == 8:
                    if through_reload:
                        watch_trigger(proof, record, start, controls)
                    break
                if len(trace) > 32 and trace[-32]["shots"] == now["shots"]:
                    stage.unknown("holding the trigger did not sustain automatic fire")
    finally:
        stage.sim("trigger r 0")
    if shots < start["loaded"]:
        stage.unknown("the long gun did not reach the end of its original magazine")
    if follow_supply and not start["reserve"]:
        transfer = record["released"] = []
        for _ in range(10):
            stage.pause(.07)
            if current := proof.sample():
                transfer.append(current)
    else:
        stage.pause(.7)
    proof.gun.wait(4, "aim after the held trigger", 7)
    after = record["after"] = proof.ready()
    fired = after["shots"] - start["shots"]
    added = 0
    if follow_supply and not start["reserve"] and after["loaded"]:
        witness = next((r for r in [*trace, *record["released"]] if r["state"] == 8 and not r["loaded"]
                        and r["shots"] == after["shots"] and r["reserve"] == after["loaded"]
                        and 0 < r["reserve"] <= start["capacity"]), None)
        if not witness or not start.get("feed"):
            stage.unknown("the original count ran out without a measured supply transfer")
        record["added_reserve"] = added = witness["reserve"]
        stage.expect(fired == start["loaded"] and after["loaded"] == added and not after["reserve"],
                     "one additional reserve was observed entering the same empty long gun")
    stage.expect(start["loaded"] <= fired < start["loaded"] + start["capacity"] and
                 start["loaded"] + start["reserve"] + added - fired == after["loaded"] + after["reserve"],
                 "the original magazine ended once and every shot cost one round")
    stage.expect(after["magazine_ends"] == ends + 1, "one magazine end signalled during sustained fire")
    stage.expect(after["empty_clicks"] == start["empty_clicks"], "no dry click during the held trigger")
    return after


def magazine_draws(stage, prior=None):
    """Count new two-eye draws without inferring visible colour or ammunition from the renderer."""
    status = stage.ask("vr", "status")
    sample = {key: status.get(key) for key in ("spare_held", "spare_ready", "spare_pairs", "empty_pairs")}
    if any(type(value) is not int or value < 0 for value in sample.values()):
        stage.unknown("missing magazine draw counters")
    if prior is not None:
        stage.note(held_draws=sample)
        stage.expect(all(sample[k] > prior[k] for k in sample), "the spare and empty reached both eyes on this lift")
    return sample
