"""Observe the board's native exits, remount and return to walking in one mod load."""

import math

from body_measure import camera


def heading(axis):
    """Degrees to the left of +Y of a world direction."""
    return math.degrees(math.atan2(-axis[0], axis[1]))


def apart(a, b):
    return abs((a - b + 180) % 360 - 180)


class BoardReturn:
    COUNTERS = ("flat_or_fading", "stereo_unique", "heads_guessed", "invalid_projection", "xr_empty", "xr_failures")

    def __init__(self, stage):
        self.stage = stage
        self.chosen = None

    def read(self, label):
        stage = self.stage
        menu = stage.ask("menu")
        held = stage.ask("arms").get("held") or {}
        vr = stage.ask("vr", "status")
        pair = (vr.get("pair_path") or {}).get("latest") or {}
        sample = {
            "action": held.get("action"), "board": held.get("board"), "eyes": vr.get("state") == "eyes",
            "first_person": vr.get("first_person"), "panel": vr.get("panel"),
            "menu_clear": menu.get("known") is True and menu.get("ready") is True and menu.get("pages") == [],
            "visit": vr.get("board_visit"), "offer": vr.get("ride_offer"), "prompt": vr.get("prompt"),
            "tick_ms": vr.get("sample_tick_ms"),
            "state": vr.get("state"), "pair": {field: pair.get(field) for field in ("native", "outcome", "delivery")},
            "selection": vr.get("board_return") or {}, "counters": {name: vr.get(name) for name in self.COUNTERS},
        }
        stage.note(**{label: sample})
        return sample

    @staticmethod
    def ready(sample, action):
        return (
            sample["action"] == action and sample["eyes"] and sample["first_person"] is True
            and sample["menu_clear"] and sample["panel"] is False
            and (action != 14 or sample["board"] is True and bool(sample["visit"]))
        )

    def start(self):
        stage = self.stage
        if stage.context.get("scene") != "open-ground":
            stage.broken("boardreturn starts on the parked board in open-ground")
        sample = self.read("initial")
        if not self.ready(sample, 14):
            stage.broken("start on the local board in first person with a clear menu")
        if sample["selection"].get("available") is not True:
            stage.unknown("the native board selector has no verified hook")
        return self.settle(14, "initial", previous=None)

    def settle(self, action, label, previous=None, timeline=None):
        stage = self.stage

        def current():
            sample = self.read(label)
            if timeline is not None:
                view = {key: sample[key] for key in ("action", "board", "first_person", "state", "pair")}
                if not timeline or timeline[-1]["view"] != view:
                    timeline.append({"tick_ms": sample["tick_ms"], "view": view, "counters": sample["counters"]})
                    stage.note(**{label + "_presentation": timeline})
            return sample if self.ready(sample, action) and (previous is None or sample["visit"] != previous) else None

        stage.until(f"{label} to reach action {action} in first person", current, 12)
        stage.pause(1)  # the old board view may still be reported as eyes before it gives the camera back
        return stage.until(f"{label} to settle", current, 4)

    def remount(self, previous, label):
        stage = self.stage
        offers = []
        # The first orientation remounted the board from this save in run S108/020.
        for yaw, pitch in ((-89, -36), (-70, -32), (-105, -41)):
            stage.head(yaw=yaw, pitch=pitch)
            stage.pause(0.35)
            matches = 0
            for _ in range(6):
                sample = self.read(label + "_offer")
                live = self.ready(sample, 1) and sample["offer"] == "board"
                matches = matches + 1 if live else 0
                if not offers or offers[-1] != [yaw, pitch, sample["offer"], sample["prompt"]]:
                    offers.append([yaw, pitch, sample["offer"], sample["prompt"]])
                stage.note(**{label + "_scan": offers})
                if matches == 2:
                    stage.press("x", 180)
                    mounted = self.settle(14, label, previous, timeline=[])
                    mounted["entry_delta"] = self.projection_delta(sample, mounted, label)
                    entry = stage.ask("vr", "status").get("board_entry") or {}
                    stage.note(**{label + "_native_camera": entry})
                    mounted["entry_trace"] = entry
                    mounted["offer_tick_ms"] = sample["tick_ms"]
                    return mounted
                stage.pause(0.12)
        stage.unknown(f"{label}: the game did not select a native board entry for X")

    def exit_board(self, before, label):
        stage = self.stage
        stage.expect(self.ready(before, 14), f"{label} starts in stereo on the local board")
        stage.press("x", 180)
        after = self.settle(1, label + "_settled", timeline=[])
        evidence = after["selection"]
        selected = evidence.get("selected_set")
        stage.expect(evidence.get("visit") == before["visit"]
                     and evidence.get("wrote") is True and evidence.get("restored") is True and evidence.get("committed") is True
                     and selected in (176, 177) and (evidence.get("after") or {}).get("set") == selected
                     and (evidence.get("after") or {}).get("classification") == 255,
                     f"the same board visit must confirm the native walking set: {evidence.get('outcome')}")
        delta = self.projection_delta(before, after, label)
        stage.expect(delta["stereo_unique"] > 0, f"{label} presents new stereo pairs")
        stage.expect(not any(count for name, count in delta.items() if name != "stereo_unique"),
                     f"{label} presents no flat, fading, guessed or invalid projections: {delta}")

    def projection_delta(self, before, after, label):
        stage = self.stage
        first, last = before["counters"], after["counters"]
        if any(type(count) is not int or count < 0 for count in [*first.values(), *last.values()]):
            stage.unknown(f"{label}: missing projection counters")
        delta = {name: last[name] - first[name] for name in self.COUNTERS}
        stage.note(**{label + "_projection_delta": delta})
        if min(delta.values()) < 0:
            stage.unknown(f"{label}: projection counters reset")
        return delta

    def turn_right(self):
        """Turn with the right stick on the board, so the view leaves the heading of the ride before the player gets off."""
        stage = self.stage
        stage.ask("path", "start")
        try:
            stage.pause(0.35)
            before = heading(camera(stage)["frame"][14:17])
            for _ in range(3):
                stage.stick(1, 0, "r")
                stage.pause(0.2)
                stage.stick(0, 0, "r")
                stage.pause(0.2)
            stage.pause(0.35)
            frame = camera(stage)["frame"]
            self.chosen = heading(frame[14:17])
            turned = apart(before, self.chosen)
            stage.note(board_yaws={"view": round(self.chosen), "camera": round(heading(frame[5:8])), "body": round(heading(frame[23:26]))})
        finally:
            stage.stick(0, 0, "r")
            stage.ask("path", "stop")
        stage.note(board_turn_deg=round(turned))
        if turned < 60:
            stage.unknown(f"the right stick turned the view on the board by only {turned:.0f} degrees")

    def walk(self):
        stage = self.stage
        stage.ask("path", "start")
        try:
            stage.pause(0.35)
            before = camera(stage)
            stage.stick(0, 0.65)
            stage.pause(0.8)
            after = camera(stage)
            sample = self.read("walking")
        finally:
            stage.stick(0, 0)
            stage.ask("path", "stop")
        if after["frame"][0] <= before["frame"][0] or after["head"] <= before["head"]:
            stage.unknown("no newly tracked body position during the walk")
        distance = math.dist(before["frame"][20:22], after["frame"][20:22])
        stage.note(walk_m=round(distance, 3))
        # Pushing forward must go where the view looks. The yaws are the game's camera, the view and the body's, and the way
        # the body went. Noted before the checks, so a failure keeps them.
        at_rest = before["frame"]
        stage.note(stand_yaws={"view": round(heading(at_rest[14:17])), "camera": round(heading(at_rest[5:8])),
                               "body": round(heading(at_rest[23:26]))})
        frame = after["frame"]
        travel = heading([frame[20] - before["frame"][20], frame[21] - before["frame"][21], 0])
        yaws = {"travel": travel, "view": heading(frame[14:17]), "camera": heading(frame[5:8]), "body": heading(frame[23:26])}
        stage.note(walk_yaws={name: round(yaw) for name, yaw in yaws.items()})
        stage.expect(self.ready(sample, 1) and distance >= 0.2, f"the player walks on foot in stereo: {distance:.3f} m")
        # The view the player chose stays: the game's heading comes to it, never the other way round.
        stage.expect(apart(yaws["view"], self.chosen) <= 15, f"the view the player turned to is kept: {yaws['view']:.0f} after {self.chosen:.0f}")
        stage.expect(apart(travel, yaws["view"]) <= 35,
                     f"forward walks where the view looks: {apart(travel, yaws['view']):.0f} degrees apart, {yaws}")

    def expect_entry_trace(self, mounted):
        trace = mounted.get("entry_trace") or {}
        pressed, offered = trace.get("press_tick_ms"), mounted.get("offer_tick_ms")
        rows = trace.get("rows") or []
        if type(pressed) is not int or type(offered) is not int or not offered or pressed < offered or not rows:
            self.stage.unknown("no native camera trace belongs to this remount")
        if trace.get("dropped") or not any((row.get("after") or {}).get("action") == 14 for row in rows):
            self.stage.unknown("the native camera trace does not cover the remount")

        delta = mounted["entry_delta"]
        self.stage.expect(delta["stereo_unique"] > 0, "remount presents new stereo pairs")
        self.stage.expect(not any(count for name, count in delta.items() if name != "stereo_unique"),
                          f"remount presents no flat, fading, guessed or invalid projections: {delta}")

        cut_in = trace.get("cut_in") or {}
        queued, settled = cut_in.get("tick_ms"), trace.get("settled_tick_ms")
        expected_clips = {0x36BBB2D8, 0x0A9DCA90, 0x5D599AE0, 0x1AC30DFF}

        def mounted_camera(row):
            after = row.get("after") or {}
            return (row.get("selected_set") == 183 and after.get("action") == 14 and after.get("set") == 183
                    and after.get("classification") == 16 and after.get("vehicle_type") == 16
                    and after.get("driving") is True and after.get("subject_flag") is True
                    and after.get("own_view") is True and after.get("module_player") is True)

        uninterrupted = all(row.get("same_lease") is True and row.get("tracked_head") is True
                            and row.get("original_service_forced") is True
                            and (row.get("after") or {}).get("set") in (176, 177, 183) for row in rows)
        self.stage.expect(
            cut_in.get("available") is True and cut_in.get("suppressed") is True and cut_in.get("committed") is True
            and cut_in.get("fallback") is False and cut_in.get("clip") in expected_clips
            and type(queued) is int and type(settled) is int and pressed < queued <= settled
            and not trace.get("release_requested_ms") and uninterrupted and any(mounted_camera(row) for row in rows),
            f"remount keeps the verified board camera with the original tracked lease: {cut_in.get('outcome')}",
        )


def press_after_board(stage, visit):
    """Measure the body itself, not the idle movement of the camera. A lost press cannot prove the gate works."""
    from still_punch import moved

    before = stage.ask("vr", "status")
    if (before.get("board_return") or {}).get("visit") != visit or stage.ask("gun").get("gun"):
        stage.broken("need the same board exit and empty hands")
    first = (stage.ask("arms").get("melee") or {}).get("count")
    if first is None:
        stage.unknown("no fighting hook at the walking camera")
    seen = []
    start = stage.clock()

    def down():
        return bool(stage.ask("pad", "status").get("buttons", 0) & 0x2000)

    def series():
        stage.pause(.06)
        for _ in range(32):
            stage.sim("btn b press 115")
            stage.pause(.063)
            pressed = down()
            stage.pause(.107)
            seen.append((pressed, not down()))
        stage.pause(.4)

    motion = moved(stage, series)
    after = stage.ask("vr", "status")
    last = stage.ask("arms")
    count = (last.get("melee") or {}).get("count")
    missed = {str(i + 1): row for i, row in enumerate(seen) if not all(row)}
    stage.note(buttons=len(seen) - len(missed), missed=missed, seconds=stage.clock() - start, before=first, after=count, movement=motion,
               fighting_attempts_blocked=after.get("blow_blocked"), escape_attempts=after.get("blow_escape"))
    stage.expect(len(seen) == 32 and not missed, "32 distinct presses and releases reach the pad")
    stage.expect(after.get("first_person") and (last.get("held") or {}).get("action") == 1, "still on foot after B")
    stage.expect(count == first, "no native fighting move begins on B")
    stage.expect(motion["body_cm"] == 0, f"zero displacement of the body, measured in cm: {motion}")
