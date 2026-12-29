"""One deliberate construction in a named scene's private save copy."""

import math

from placement_trial import ToolWheel, select_pcc_on_wrist
from rope_trial import flat_baseline
from stage import AIM_PITCH, Failed


TARGETS = ((-.45, .1, -2.4), (.85, .1, -2.4), (0, .2, -1.6), (-.95, .15, -1.7),
           (.95, .15, -1.7), (.15, .1, -3.2), (-1.2, -.25, -2.6), (1.2, -.25, -2.6),
           (-.35, -.25, -1.3), (.45, -.25, -1.3))
RIGHT_TRIGGER, FIRE_REQUEST = 2, 64  # core::gun::kRightTrigger and kFireRequest
OBSERVE_SECONDS = 14


def builder_counts(row, field):
    if row.get("ok"):
        models = row.get("models", ())
        counts = {item["id"]: item[field] for item in models if field in item}
        if set(counts) == set(range(104, 113)):
            return counts
    return None


def builder_units(row, model):
    if row.get("ok"):
        for item in row.get("models", ()):
            if item["id"] == model and all(key in item for key in ("loaded_units", "reserve_units", "finite_units")):
                return {key: item[key] for key in ("loaded_units", "reserve_units", "finite_units")}
    return None


def unit_total(units):
    return units["loaded_units"] + units["reserve_units"] if units and units["finite_units"] else None


class Construction:
    def __init__(self, stage, model, name, category, project, *, rope_motion=True):
        self.stage, self.model, self.name, self.category = stage, model, name, category
        self.project = project
        self.rope_motion = rope_motion
        self.confirm = None  # another way to plant than the right trigger: called with the aimed spot
        self.require_steep = False
        inventory = stage.ask("gun", "equipment", "builders")
        self.before = builder_counts(inventory, "carried")
        self.units_before = builder_units(inventory, model)
        self.exit_attempted = False

    def proof(self, operation=None):
        words = ("gun", "construction")
        return self.stage.ask(*words, operation) if operation else self.stage.ask(*words)

    def preview(self):
        read = self.stage.ask("gun", "placement")
        p = read.get("placement") or {}
        if (p.get("tool") == self.model and p.get("attack_state") == 4 and p.get("visible")
                and p.get("category") == self.category and (self.project is None or p.get("project") == self.project)
                and p.get("preview_position") is not None
                and p.get("restriction_mask") is not None):
            return p
        return None

    def try_preview(self, target, seconds):
        self.stage.point(target)
        self.stage.pause(.20)
        try:
            return self.stage.until(f"the {self.name} preview at {target}", self.preview, seconds)
        except Failed:
            status = self.stage.ask("status")
            if status.get("running") and not status.get("faults"):
                return None
            raise

    def matches_site(self, candidate, case):
        if not candidate:
            return False
        if self.require_steep:
            # The visible mesh and creation descriptor use different frames. Only attachment proves a climb.
            axis = candidate.get("placement_axis")
            if not axis or not candidate.get("placement_position") or not (math.cos(math.radians(50)) <= abs(axis[2]) <= 1.01):
                return False
        if self.category in (3, 10, 12) and case != "cancel":
            return candidate.get("checks_weapon_readiness") is (case == "place")
        return case != "blocked" or bool(candidate["restriction_mask"] & ~2)

    def site(self, case):
        stage = self.stage
        results = []
        # Keep the first anchor and ladder rays from the live slope-2 trials.
        targets = TARGETS if case == "blocked" or self.category == 11 else (TARGETS[1], TARGETS[0], *TARGETS[2:])
        if case == "place" and self.category in (3, 10, 12):
            # A rocky downhill fan can reject every placement. Survey back across the slope and uphill as well.
            targets += tuple((2.6 * math.sin(angle), height, -2.6 * math.cos(angle))
                             for height in (.1, 1.15) for angle in (i * math.pi / 6 for i in range(2, 11)))
        if self.require_steep:
            # On slope-2 the steepest accepted ray faces the hillside just left of centre.
            if stage.context.get("scene") == "slope-2":
                fan = tuple((x, h, -2.4) for h in (1.45, 1.4, 1.38, 1.50, 1.55)
                            for x in (-.36, -.68, 0., -1., -1.32, .32))
                targets = fan + targets
            targets += tuple((2.6 * math.sin(a), h, -2.6 * math.cos(a))
                             for h in (1.45, .78) for a in (i * math.pi / 8 for i in range(16)))
        if case == "place" and self.category == 12:
            targets = tuple((3.4 * math.sin(a), h, -3.4 * math.cos(a))
                            for h in (1.35, 1.48, 1.63, 1.80, 1.22, 1.10, .95) for a in (i * math.pi / 12 for i in range(24))) + targets
        if case == "place" and self.category == 3 and stage.context.get("scene") == "field-04":
            # The same leftward ray was clear once and restricted on the next visit only millimetres away.
            nearby = tuple((-2.6, 1.15, offset * .24) for offset in (0, 1, -1, 2, -2, 3, -3, 4, -4))
            targets = nearby + targets
        stage.head(pitch=-17)
        stage.point(targets[0])
        captured = False
        stage.sim("trigger r 0", "trigger l 1")
        try:
            for at in targets:
                candidate = self.try_preview(at, 1.8)
                results.append({"aim": at, "preview": candidate})
                if self.matches_site(candidate, case):
                    return at
                if not captured and self.category == 12 and candidate:
                    stage.pause(.9)
                    stage.picture("bridge-restriction", full=True)
                    captured = True
        finally:
            stage.sim("trigger r 0", "trigger l 0")
            stage.pause(.35)
            stage.note(site_search=results)
        condition = ""
        if self.category in (3, 10, 12) and case != "cancel":
            condition = " that reaches the native weapon readiness check" if case == "place" else " on the direct native refusal branch"
        elif case == "blocked":
            condition = " with restriction bits set"
        if self.require_steep:
            condition += " with a steep placement axis"
        stage.unknown(f"this copy did not provide a visible {self.name} preview{condition}")

    def watch(self, target, case):
        stage = self.stage
        stage.point(target)
        stage.sim("trigger r 0", "trigger l 0")
        stage.pause(.25)
        before = stage.ask("gun", "placement", "start").get("hand_aim", {}).get("applied", 0)
        stage.sim("trigger l 1")
        candidate = self.try_preview(target, 3)
        stage.pause(.20)
        settled = self.preview()
        if (not candidate or not self.matches_site(settled, case) or candidate["project"] != settled["project"]
                or candidate["restriction_mask"] != settled["restriction_mask"]
                or math.dist(candidate["preview_position"], settled["preview_position"]) > .08):
            stage.unknown(f"the {self.name} preview and restriction bits did not settle")
        hand_aim = stage.ask("gun", "placement").get("hand_aim", {})
        stage.note(hand_aim=hand_aim)
        if hand_aim.get("applied", 0) <= before:
            stage.unknown("the native evaluator has no right-hand aim witness")
        watched = self.proof("watch")
        if (not watched.get("watching") or watched.get("watch_tool") != self.model
                or watched.get("watch_project") != settled["project"]
                or watched.get("watch_restriction_mask") != settled["restriction_mask"]
                or math.dist(watched["watch_position"], settled["preview_position"]) > .05):
            stage.unknown("the native construction proof could not follow this exact preview")
        if self.require_steep:
            payload = watched.get("watch_payload") or {}
            if (not payload.get("descriptor") or not payload.get("position")
                    or math.dist(payload["position"], settled["placement_position"]) > .05
                    or math.dist(candidate["placement_position"], settled["placement_position"]) > .08):
                stage.unknown("the ladder placement frame did not settle before RT")
        return settled

    def controls(self):
        return self.stage.ask("vr", "status").get("gun_controls", {})

    def changes_after(self, before):
        """Every control change since `before`, or None when the history does not reach back to it. A new VR session starts an
        empty history, and only the last 64 changes are kept."""
        now = self.controls()
        if any(type(row.get("count")) is not int or not isinstance(row.get("recent"), list) for row in (before, now)):
            return None
        recent, new = now["recent"], now["count"] - before["count"]
        if not 0 <= new <= len(recent):
            return None
        if before["recent"] and (new == len(recent) or recent[-1 - new] != before["recent"][-1]):
            return None
        return recent[len(recent) - new:]

    def uses_after(self, before):
        changes = self.changes_after(before)
        return None if changes is None else [event for event in changes if event[1] & FIRE_REQUEST]

    def observation(self):
        stage = self.stage
        native, climb = self.proof(), self.proof("climb")
        placement = stage.ask("gun", "placement").get("placement")
        inventory = stage.ask("gun", "equipment", "builders")
        return {"native": native, "climb": climb, "placement": placement,
                "stock": builder_counts(inventory, "carried"), "offered": builder_counts(inventory, "offered"),
                "units": builder_units(inventory, self.model)}

    def settle(self, *, allow_refusal):
        stage = self.stage
        start = stage.clock()
        idle_at, transitions = None, []
        use_seen, attachment_seen = False, False
        try:
            while stage.clock() - start < OBSERVE_SECONDS:
                now = stage.clock()
                read = self.observation()
                native, action, p = read["native"], read["climb"], read["placement"] or {}
                state = (action.get("action"), p.get("attack_state"), bool(p.get("visible")),
                         p.get("fire_queue"), native["submitted"], native["built"])
                rope = (action.get("rope_mode"), action.get("attached_number"))
                if not transitions or transitions[-1]["state"] != state or transitions[-1]["rope"] != rope:
                    transitions.append({"seconds": round(now - start, 3), "state": state,
                                        "rope": rope, "body_position": action.get("body_position")})
                if self.category in (10, 12) and p.get("attack_state") == 6:
                    now_at = p.get("preview_position")
                    poses = transitions[-1].setdefault("committing", [])
                    if not poses or poses[-1].get("position") != now_at:
                        poses.append({"seconds": round(now-start, 3), "position": now_at, "axes": p.get("preview_axes")})
                if native["built"]:
                    return read
                use_seen = use_seen or p.get("attack_state") in (3, 6)
                attachment_seen = attachment_seen or action.get("rope") or action.get("ladder")
                ready = (action.get("action") == 1 and p.get("attack_state") == 2 and not p.get("visible")
                         and p.get("fire_queue") == 0 and not native["submitted"] and read["stock"] == self.before
                         and read["units"] == self.units_before)
                idle_at = (idle_at if idle_at is not None else now) if ready else None
                if (allow_refusal and not (use_seen or attachment_seen) and idle_at is not None
                        and now - start >= 4 and now - idle_at >= 2):
                    trace = stage.ask("gun", "placement").get("trace", ())
                    use_seen = any(event.get("state") in (3, 6) for event in trace)
                    if not use_seen:
                        return read
                status = stage.ask("status")
                if status.get("faults") or not status.get("running"):
                    stage.broken("the native placement observation lost the running mod")
                stage.pause(.18)
        finally:
            stage.note(settlement_transitions=transitions)
        if attachment_seen:
            stage.note(attachment_without_receipt=read)
            stage.unknown("the player attached during the attempt but no matching native creation was observed")
        if allow_refusal and (use_seen or read["native"]["submitted"]):
            stage.unknown("the game entered a use animation without an observed final construction outcome")
        if allow_refusal:
            stage.unknown("the native controls did not return to a stable ready state after the attempt")
        stage.expect(False, f"the native {self.name} to materialize or the attempt to settle without a spend")

    def exit_climb(self):
        stage = self.stage
        current = self.proof("climb")
        if not (current.get("ladder") or current.get("rope")):
            return current
        self.exit_attempted = True
        stage.stick(0, 0)
        if current.get("rope"):
            if current.get("rope_vertical") is not False or not current.get("same_structure"):
                stage.note(exit_deferred=current)
                return current
            stage.press("x", 180)
        else:
            stage.sim("click r down")
            stage.pause(.12)
            stage.sim("click r up")

        def on_foot():
            row = self.proof("climb")
            return row if row.get("action") == 1 else None

        try:
            return stage.until("native climb exit to return to on-foot action", on_foot, 5)
        except Failed:
            stage.note(exit_attempt=self.proof("climb"))
            return self.proof("climb")

    def use_rope(self):
        stage = self.stage
        measured = {}
        try:
            def attached():
                row = self.proof("climb")
                return row if row.get("rope") and row.get("same_structure") and row.get("body_position") else None

            start = stage.until("attachment to the newly created field rope", attached, 6)
            measured["attached"] = start
            if start.get("rope_vertical") is not False:
                # The slope decides this, not the mod. A wall needs its own descent and brake check.
                stage.unknown("the new rope is not on the ground, so this walk cannot test it")
            stage.hands()
            stage.stick(0, 0)
            stage.pause(5)  # allow the full assembly and automatic attachment animation before testing input
            start = attached()
            if not start or start.get("rope_vertical") is not False:
                stage.unknown("the newly created rope did not stay grounded")
            measured["ready"] = start
            measured["offers"] = stage.ask("arms", "inputs")
            pulses = []
            measured["pulses"] = pulses
            for direction in (-.90, .90):
                pulse = {"stick_y": direction, "trace": []}
                pulses.append(pulse)
                stage.stick(0, direction)
                try:
                    for _ in range(11):
                        stage.pause(.11)
                        active = attached()
                        pulse["trace"].append({"climb": active, "pad": stage.ask("pad", "status")})
                        if not active or active.get("rope_vertical") is not False:
                            stage.unknown("the short walk left the ground or the newly built rope")
                        if math.dist(start["body_position"], active["body_position"]) >= .15:
                            break
                finally:
                    stage.stick(0, 0)
                coast = measured["coast"] = []
                released = stage.clock()

                def sample_pause(at):
                    stage.pause(max(0., at - (stage.clock() - released)))
                    row = self.proof("climb")
                    pad = stage.ask("pad", "status")
                    coast.append({"elapsed": stage.clock() - released, "climb": row, "pad": pad})
                    if not row.get("same_structure") or row.get("rope_vertical") is not False or not row.get("body_position"):
                        stage.unknown("the rope or ground changed while measuring the stop")
                    if not (pad.get("xr") and pad.get("fresh") and pad.get("lx") == pad.get("ly") == 0):
                        stage.unknown("the rope stop requires fresh neutral XR input")
                    return row

                sample_pause(.12)
                moved = sample_pause(.35)
                pulse["result"] = moved
                stage.expect(moved.get("same_structure") and moved.get("body_position")
                             and moved.get("rope_vertical") is False,
                             "the player remained grounded on the same newly created rope during the input")
                travel = math.dist(start["body_position"], moved["body_position"])
                if travel >= .12:
                    break
                start = moved
            stopped = sample_pause(.75)
            paused = sample_pause(1.)
            rested = sample_pause(1.30)
            steady = math.dist(stopped["body_position"], rested["body_position"])
            measured.update(moved=moved, paused=paused, rest_drift_m=steady)
            stage.expect(all(r.get("same_structure") and r.get("body_position") for r in (moved, paused)),
                         "the player moved and paused on the same newly created rope")
            drift = math.dist(moved["body_position"], paused["body_position"])
            measured.update(travel_m=travel, pause_drift_m=drift)
            if (travel < .12 or drift > .08) and rested.get("same_structure"):
                measured["native_pad_control"] = flat_baseline(stage, rested)
            stage.expect(travel >= .12, "the native rope moved the body by at least 12 cm")
            stage.expect(steady <= .05, "the body stayed within 5 cm between 750 and 1300 ms after release")
            stage.expect(drift <= .08, "the body stayed within 8 cm during the pause")
        finally:
            stage.stick(0, 0)
            measured["after_exit"] = self.exit_climb()
            stage.note(rope_use=measured)
        stage.expect(measured["after_exit"].get("action") == 1, "native Action detached the ground rope and returned the player to foot")

    def attempt(self, target, case):
        stage = self.stage
        candidate = self.watch(target, case)
        controls = self.controls()
        stage.context["restore_private_scene"] = True
        if case == "cancel":
            stage.sim("trigger l 0", "trigger r 1")
        elif self.confirm:
            self.confirm(self, target)
            return self.aimed, controls  # both hands hold it elsewhere than the one that looked for the site
        else:
            stage.sim("trigger r 1")
        stage.pause(.20)
        stage.sim("trigger r 0", "trigger l 0")
        return candidate, controls

    def run(self, case, target):
        stage = self.stage
        candidate, controls = self.attempt(target, case)
        try:
            result = self.settle(allow_refusal=case != "place")
            if result["native"]["built"]:
                self.accepted(case, candidate, result)
            else:
                self.rejected(case, result, controls)
        finally:
            end = self.observation()
            trace = stage.ask("gun", "placement", "stop")["trace"]
            stage.note(placement_attempt={"case": case, "preview": candidate, "stock_before": self.before,
                                          "units_before": self.units_before,
                                          "after": end, "forwarded_rt": self.uses_after(controls), "trace": trace})

    def rejected(self, case, result, controls):
        stage = self.stage
        changes = self.changes_after(controls)
        uses = [event for event in changes or () if event[1] & FIRE_REQUEST]
        if changes is None or (case == "blocked" and not uses):
            stage.unknown("the pad trace could not establish whether RT reached the native game")
        if not any(event[1] & RIGHT_TRIGGER for event in changes):
            stage.unknown("the control history never saw the right trigger pulled")
        stage.expect(result["stock"] == self.before and result["native"]["submitted"] == 0,
                     "the game returned to ready with no construction or change in carried packages")
        if unit_total(self.units_before) is None:
            stage.unknown("the native inventory did not expose finite units for the selected tool")
        stage.expect(result["units"] == self.units_before, "the selected tool retained its native units")
        if case == "cancel":
            stage.expect(not uses, "an RT pull on the LT release frame never reaches the game")
        stage.picture("builder-refused")

    def accepted(self, case, candidate, result):
        stage = self.stage
        proof = result["native"]
        stage.expect(proof["submitted"] == 1 and proof["built"] == 1 and proof["tool"] == self.model
                     and proof["project"] == candidate["project"] and proof["category"] == self.category,
                     "the game materialized exactly one structure for the observed project")
        mesh_distance = math.dist(candidate["preview_position"], proof["entity_position"])
        stage.note(mesh_distance_m=mesh_distance, mesh_within_35cm=mesh_distance <= .35)
        if self.require_steep:
            queued = proof.get("queue_payload") or {}
            position = candidate["placement_position"]
            stage.expect(queued.get("descriptor") and queued.get("number_word") == proof["number"]
                         and queued.get("position") and math.dist(position, queued["position"]) <= .05
                         and math.dist(position, proof["entity_position"]) <= .35,
                         "the registered ladder and queued position match the pre-confirmation placement frame")
        else:
            stage.expect(mesh_distance <= .35, "the created native structure is within 35 cm of the hand preview")
        if self.category == 11:
            if callable(self.rope_motion):
                self.rope_motion(stage, proof["number"])
            elif self.rope_motion:
                self.use_rope()
            else:
                self.release_created_rope(proof["number"])
        self.verify_spend()
        complete = self.proof()
        stage.expect(complete["submitted"] == 1 and complete["built"] == 1
                     and complete.get("factory_payload_hits", 1) == 1,
                     "the single factory receipt remained unique after the native unit count settled")
        stage.picture("builder-placed")
        stage.expect(case == "place", "the game accepted this attempt, so it did not prove refusal")

    def release_created_rope(self, number):
        stage = self.stage

        def attached():
            reply = self.proof("climb")
            return reply if reply.get("rope") and reply.get("same_structure") and reply.get("attached_number") == number else None

        before = stage.until("the attachment to the exact new rope before counting the spent unit", attached, 6)
        after = self.exit_climb()
        stage.note(rope_spend_attachment={"before": before, "after": after})
        stage.expect(after.get("action") == 1, "native Action detached the new ground rope before counting the spent unit")

    def verify_spend(self):
        stage = self.stage
        before = unit_total(self.units_before)
        if before is None or before < 1:
            stage.unknown("the created structure matched the preview, but the selected tool had no verified finite unit count")

        last = None

        def spent():
            nonlocal last
            last = builder_units(stage.ask("gun", "equipment", "builders"), self.model)
            return unit_total(last) == before - 1

        try:
            stage.until("the count of the selected tool to decrease by exactly one native unit", spent, 5)
        finally:
            remaining = unit_total(last)
            stage.note(unit_spend={"before": self.units_before, "after": last,
                                  "delta": before - remaining if remaining is not None else None})


def lower_hand(stage, target, seconds, metres=.30, tips=17, hand=(.25, 1.35, -.3)):
    """The right hand that points at `target`, as stage.point holds it, goes down and tips with the wrist. Gives the longest wait
    between two poses."""
    x, y, z = (a - b for a, b in zip(target, hand))
    yaw, pitch = math.degrees(math.atan2(-x, -z)), math.degrees(math.atan2(y, math.hypot(x, z))) - AIM_PITCH
    began, last, gap = stage.clock(), 0, 0
    while last < 1:
        way = min(1, (stage.clock() - began) / seconds)
        gap, last = max(gap, (way - last) * seconds), way
        done = way * way * (3 - 2 * way)
        (stage.sim if way == 1 else stage.sim_sample)(
            f"hand r grip pose {hand[0]} {hand[1] - metres * done:.4f} {hand[2]} {yaw:.3f} {pitch - tips * done:.3f} 0")
        if way < 1:
            stage.pause(.010)
    return gap


def run_placement_case(stage, models, name, category, case, scene=None, project=None, *, rope_motion=True, after_build=None, confirm=None):
    current = stage.context.get("scene")
    if not current or not stage.context.get("scene_sha256") or (scene and current != scene):
        stage.unknown(f"use a named save-copy scene prepared for {name}")
    wheel = ToolWheel(stage)
    wheel.ready()
    if stage.ask("gun", "construction", "climb").get("action") != 1:
        stage.unknown("start the placement trial in native on-foot action")
    if wheel.held():
        stage.unknown("start with empty hands to prove wheel selection")
    trial = None
    try:
        model = wheel.equip_first(models, name)
        wheel.close()
        if project is not None:
            select_pcc_on_wrist(wheel, project)
        trial = Construction(stage, model, name, category, project, rope_motion=rope_motion)
        trial.require_steep = category == 10 and after_build is not None and confirm is None  # only a climb needs it
        trial.confirm = confirm
        if not trial.before or not trial.before.get(model):
            stage.unknown("a carried instance could not be counted in the native inventory")
        if not trial.proof("start").get("ok"):
            stage.unknown("the native submission and creation observers are unavailable")
        target = trial.site(case)
        trial.run(case, target)
        if after_build:
            after_build(stage, trial)
    finally:
        stage.sim("trigger l 0", "trigger r 0")
        state = stage.ask("gun", "construction", "climb")
        if (trial and stage.context.get("restore_private_scene")
                and (state.get("ladder") or state.get("rope")) and not trial.exit_attempted):
            trial.exit_climb()
        if trial and trial.exit_attempted:
            stage.note(placement_after_exit=trial.observation())
        stage.ask("gun", "construction", "stop")
        wheel.close()
        if stage.ask("gun", "construction", "climb").get("action") == 1 and wheel.held():
            stage.press("y", 180)
            stage.until("empty hands after the placement trial", lambda: not wheel.held(), 4)
