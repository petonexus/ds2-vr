"""Native offers and wrist button transitions for placement trials."""

import math

from fake_player import Player


class PlacementPlayer(Player):
    @classmethod
    def for_trial(cls, name):
        player = {"toolsladderuse": LadderStepPlayer, "ladderdown": LadderHandsPlayer, "laddertop": LadderTopPlayer, "ladderpull": LadderTopPlayer, "toolsropepull": RopePullPlayer, "toolsropewall": RopePullPlayer, "toolsropeback": RopePullPlayer, "toolscqpvisit": PostPlayer, "toolspostopen": PostPlayer,
                  "toolsbridge": PostPlayer, "toolscarry": CarryPlayer, "toolsstrike": StrikePlayer}.get(name, cls)()
        if name in ("toolsaim", "toolsadjust"):
            player.preview_uses = "hand"
        if name in ("toolsconfirm", "toolsstrike", "ladderdown", "laddertop", "ladderpull", "toolsladderuse", "toolsrope", "toolsropewalk", "toolsropespend", "toolsropepull", "toolsropewall", "toolsropeback", "toolscancel", "toolsropeblock", "toolsladderblock"):
            player.configure_build("slope-2", 109 if name.startswith("toolsrope") else 107)
        if name in ("toolscqpbuild", "toolscqpblock", "toolscqpfield", "toolscqpvisit", "toolspostopen", "toolsbridge"):
            player.configure_build("field-04" if name in ("toolscqpfield", "toolscqpvisit", "toolspostopen", "toolsbridge") else "open-ground", 105)
            player.offer_pages = [[105]]
            player.projects = [342, 341, 348] if name == "toolsbridge" else [342, 341]
            player.project = 342
            player.fixed_block_mask = 2 if name == "toolscqpblock" else 1
        if name in ("toolsangle", "toolschiral"):
            player = cls.for_trial("toolscqpfield")
            player.x_changes_project = True
            player.adjusts = True
            player.angle_project = 341
            if name == "toolschiral":
                player.projects.extend((351, 350))
                player.angle_project = 350
        if name == "toolspostopen":
            player.near_offer = "terminal_hold"
        if name == "terminalvisit":
            player.stage.context.update(scene="field-21", scene_sha256="fixture")
            player.terminal_offer = "terminal_hold"
        if name == "toolsterminal":
            player.terminal_offer = "construction_hold"
        if name in ("toolsrope", "toolsropewalk", "toolsropespend", "toolsropepull", "toolsropewall", "toolsropeback"):
            player.accept_flagged_preview = True
            player.construction_delay = 1.7
        if name == "toolsadjust":
            player.adjusts = True
        if name in ("toolsropewall", "toolsropeback"):
            player.wall_at = 75
        return player

    def __init__(self):
        super().__init__()
        self.tab = ""
        self.page = 0
        self.offer_pages = [[104], [109, 107]]
        self.tool = self.highlighted = None
        self.tool_slot = self.highlighted_slot = None
        self.cancelled = 0
        self.equipped = []
        self.equipped_slots = []
        self.right_stick = (0, 0)
        self.preview_uses = "head"
        self.preview_sticks = False
        self.preview_delay = self.show_at = 0
        self.hand_updates = 0
        self.projects = [320, 321]
        self.project = self.projects[0]
        self.x_changes_project = True
        self.tool_stock = {}
        self.tool_units = {}
        self.commit_count = self.materialization_count = 0
        self.materialize = True
        self.proof = {}
        self.forwarded = []
        self.controls = [(0, 0)]  # each change of the controls as the mod records it: 2 the right trigger, 64 a fire request
        self.unseen_trigger = False
        self.accept_flagged_preview = False
        self.construction_delay = 0
        self.pending_construction = None
        self.rope_attached = False
        self.rope_mode = 0
        self.world_buttons_while_attached = []
        self.terminal_offer = ""
        self.terminal_open = False
        self.adjusts = False
        self.adjusted = 0
        self.adjustments = []
        self.fixed_block_mask = None
        self.project_receipt = {"result": "none"}
        self.cycles = 0
        self.angle_project = None

    def configure_build(self, scene, model):
        self.stage.context.update(scene=scene, scene_sha256="fixture")
        self.offer_pages = [[104], [model]]
        self.tool_stock = {model: 2}
        self.preview_uses = "hand"
        self.project = 361 if model < 109 else 363

    def slots(self):
        first = 1 + sum(len(page) for page in self.offer_pages[:self.page])
        return list(range(first, first + len(self.offer_pages[self.page])))

    def answer(self, *words, **kwargs):
        if words == ("status",):
            return super().answer(*words, **kwargs) | {"running": True, "faults": 0}
        if words == ("gun", "equipment"):
            if not self.tab:
                return {"open": False}
            tools = self.tab == "tools"
            projects = self.tab == "projects"
            return {"open": True, "tab": self.tab, "page": self.page,
                    "models": self.projects if projects else self.offer_pages[self.page] if tools else [],
                    "slots": list(range(1, len(self.projects) + 1)) if projects else self.slots() if tools else [],
                    "has_projects": self.tool in (104, 105, 106),
                    "more": tools and self.page + 1 < len(self.offer_pages)}
        if words == ("gun", "project"):
            return {"ok": True, "cycle_requests": self.cycles, "cycle_accepted": self.cycles} | self.project_receipt
        if words == ("gun", "equipment", "pcc"):
            models = [model for page in self.offer_pages for model in page]
            return {"ok": True, "selector_available": True,
                    "models": [{"id": item, "carried": models.count(item), "offered": models.count(item),
                                "loaded_units": models.count(item), "reserve_units": 0, "finite_units": True}
                               for item in (104, 105, 106)]}
        if words == ("gun", "equipment", "builders"):
            return {"ok": True, "models": [{"id": item, "carried": self.tool_stock.get(item, 0),
                                            "offered": self.tool_stock.get(item, 0), "finite_units": True,
                                            "loaded_units": self.tool_units.get(item, self.tool_stock.get(item, 0)),
                                            "reserve_units": 0}
                                          for item in range(104, 113)]}
        if words[:2] == ("gun", "construction"):
            if words[-1] == "climb":
                status = {"ok": True, "action": 11 if self.rope_attached else 1, "ladder": False,
                          "rope": self.rope_attached, "same_structure": self.rope_attached,
                          "body_position": [*self.where, 0]}
                if self.rope_attached and self.rope_mode in (0, 1, 2):
                    status.update(rope_mode=self.rope_mode, rope_vertical=self.rope_mode != 0, attached_number=13134)
                return status
            self.proof = {} if words[-1] == "start" else self.proof
            current = {"ok": True, "submitted": self.commit_count, "built": self.materialization_count} | self.proof
            if words[-1] == "watch":
                p = self.answer("gun", "placement")["placement"]
                current.update(watching=bool(p), watch_tool=p["tool"], watch_project=p["project"],
                               watch_position=p["preview_position"], watch_restriction_mask=p["restriction_mask"])
            return current
        if words == ("vr", "status"):
            status = super().answer(*words, **kwargs)
            if self.terminal_offer:
                status.update(state="screen" if self.terminal_open else "eyes", ride_offer=self.terminal_offer)
            return status | {"gun_controls": {"count": len(self.controls), "recent": self.controls[-64:]}}
        if words == ("menu",) and self.terminal_offer:
            return {"ok": True, "known": True, "ready": True, "pages": [4] if self.terminal_open else []}
        if self.rope_attached and words == ("pad", "status"):
            return super().answer(*words, **kwargs) | {"lx": round(32767 * self.held[0][0])}
        if words == ("gun",):
            return {"gun": {"id": self.tool, "state": 2, "slot": self.tool_slot} if self.tool else None}
        if words[:2] == ("gun", "placement"):
            if words[-1] == "start":
                self.adjustments.clear()
            requested = self.pressed.get(("trigger", "l")) and self.time >= self.show_at
            firing = self.pending_construction is not None
            visible = bool(self.tool and (requested or self.preview_sticks or firing))
            x = self.turned[0] if self.preview_uses == "head" else self.hands[1][3]
            position = [x / 10, 0, -2] if visible else None
            if visible and self.preview_uses == "hand":
                self.hand_updates += 1
            placement = dict(tool=self.tool, visible=visible, preview_position=position,
                             project=self.project, attack_state=6 if firing else 4 if requested else 2,
                             category=10 if not self.tool or self.tool < 109 else 11,
                             restriction_mask=int(x > 0) if self.fixed_block_mask is None else self.fixed_block_mask,
                             fire_queue=int(firing),
                             offers=[{"id": project} for project in self.projects])
            if self.angle_project and self.project in (351, self.angle_project):
                placement["angle_rad"] = .1 * self.adjusted
                placement["category"] = {350: 15, 351: 16}.get(self.project, 3)
            if self.tool in (107, 108):
                placement["ladder_variant"] = self.adjusted
                if self.fixed_block_mask is None:
                    placement["restriction_mask"] = 1 if x > 0 else 2
            if self.tool in (104, 105, 106) and self.project in (341, 342, 348):
                placement["category"] = {341: 3, 342: 4, 348: 12}[self.project]
            if self.tool in (107, 108) or placement["category"] in (3, 12):
                placement["checks_weapon_readiness"] = bool(placement["restriction_mask"] & ~2)
            return {"placement": placement if self.tool else None, "trace": self.adjustments,
                    "hand_aim": {"hooked": self.preview_uses == "hand", "applied": self.hand_updates}}
        return super().answer(*words, **kwargs)

    def stick(self, x, y, side="l"):
        if side != "r":
            return super().stick(x, y, side)
        self.right_stick = (x, y)
        if self.adjusts and self.tool and self.pressed.get(("trigger", "l")) and math.hypot(x, y) > .5:
            self.adjusted ^= 1
            self.adjustments.append({"adjustment_pressed": 4})
        if y > .65 and not self.tab and self.turned[1] < -30:
            self.tab = "weapons"
        elif self.tab in ("tools", "projects") and math.hypot(x, y) > .65:
            models = self.projects if self.tab == "projects" else self.offer_pages[self.page]
            i = round(math.atan2(x, y) / math.tau * len(models))
            self.highlighted = models[i % len(models)] if models else None
            self.highlighted_slot = self.slots()[i % len(models)] if models and self.tab == "tools" else None

    def choose_project(self, desired):
        self.project_receipt = {"result": "changed", "previous": self.project, "desired": desired, "observed": desired}
        self.project = desired

    def presses(self, button, ms=250):
        if self.driving:
            return super().presses(button, ms)
        if self.rope_attached and button in ("x", "y"):
            self.world_buttons_while_attached.append(button)
            if button == "x" and self.rope_mode == 0:
                self.rope_attached = False
                return
        if button == "x" and self.terminal_offer.startswith(("terminal_", "construction_")):
            self.terminal_open = True
            return
        if button == "b" and self.terminal_open:
            self.terminal_open = False
            return
        if (button == "x" and not self.tab and self.tool in (104, 105, 106)
                and self.pressed.get(("trigger", "l")) and self.x_changes_project):
            self.cycles += 1
            self.choose_project(self.projects[(self.projects.index(self.project) + 1) % len(self.projects)])
            return
        if self.tab and self.right_stick == (0, 0):
            if button == "a":
                if self.tab == "weapons":
                    self.tab = "tools"
                elif self.tab == "tools" and self.tool in (104, 105, 106):
                    self.tab = "projects"
                else:
                    self.tab = "weapons"
                self.page, self.highlighted = 0, None
            if button == "x" and self.tab == "tools":
                self.page, self.highlighted = (self.page + 1) % len(self.offer_pages), None
        if button == "y":
            if self.tab == "projects" and self.highlighted in self.projects:
                self.choose_project(self.highlighted)
                self.tab, self.highlighted = "", None
            elif self.tab and self.highlighted is not None:
                self.tool = self.highlighted
                self.tool_slot = self.highlighted_slot
                self.equipped.append(self.tool)
                self.equipped_slots.append(self.tool_slot)
                self.tab, self.highlighted = "", None
            elif not self.tab and self.tool:
                self.tool = None

    def bend(self, *args, **kwargs):
        super().bend(*args, **kwargs)
        if self.tab and self.turned[1] >= -30:
            self.cancelled += self.highlighted is not None
            self.tab, self.page, self.highlighted = "", 0, None

    def simulate(self, *lines):
        left = bool(self.pressed.get(("trigger", "l")))
        right = bool(self.pressed.get(("trigger", "r")))
        super().simulate(*lines)
        if "trigger l 1" in lines:
            self.show_at = self.time + self.preview_delay
        if self.tool_stock and not right and "trigger r 1" in lines and not self.unseen_trigger:
            self.controls.append((round(self.time * 1000), 2))
        if self.tool_stock and left and "trigger l 0" not in lines and not right and "trigger r 1" in lines:
            self.forwarded.append((round(self.time * 1000), 64))
            self.controls.append((round(self.time * 1000), 2 | 64))
            p = self.answer("gun", "placement")["placement"]
            if p and p["visible"] and p.get("checks_weapon_readiness", not p["restriction_mask"] or self.accept_flagged_preview):
                if self.construction_delay:
                    self.pending_construction = self.time + self.construction_delay, p
                    self.adjustments.append({"state": 6})
                else:
                    self.finish_construction(p)

    def finish_construction(self, p):
        self.commit_count += 1
        self.materialization_count += self.materialize
        if self.tool in self.tool_units:
            self.tool_units[self.tool] -= 1
        else:
            self.tool_stock[self.tool] -= 1
        self.proof = {"tool": self.tool, "project": p["project"], "category": p["category"],
                      "number": 13134,
                      "entity_position": p["preview_position"] if self.materialize else None}
        self.rope_attached = p["category"] == 11 and self.materialize
        self.tool = None

    def wait(self, seconds):
        super().wait(seconds)
        if self.rope_attached and self.held[0][0] and not self.stuck:
            self.where[0] += self.held[0][0] * seconds
        if self.pending_construction and self.time >= self.pending_construction[0]:
            _, p = self.pending_construction
            self.pending_construction = None
            self.finish_construction(p)

    def until(self, what, test, seconds):
        if not what.startswith("the first visible "):
            return super().until(what, test, seconds)
        end = self.time + seconds
        while self.time < end:
            current = test()
            if current:
                return current
            self.wait(.05)
        return super().until(what, test, seconds)


class WaterPlayer(PlacementPlayer):
    def __init__(self):
        super().__init__()
        self.configure_build("field-04", 105)
        self.stage.baseline = {"eyes.separation": 1}
        self.scale = 1
        self.water_pulses = 0
        self.equal = self.keeps_lenses = False  # the lenses asked for, and a simulator that never changes them
        self.orbit, self.orbits = None, True
        self.lag, self.margin = .5, .6  # of a picture taken while the head turns, in degrees
        self.vertical_margin = .6

    def simulate(self, *lines):
        super().simulate(*lines)
        for line in lines:
            if line.startswith("fov "):
                self.equal = line != "fov profile" and not self.keeps_lenses
            elif line.startswith("head orbit ") and self.orbits:
                self.orbit = self.time

    def bend(self, *args, **kwargs):
        super().bend(*args, **kwargs)
        self.orbit = None

    def picture(self, name, count=1, full=False):
        """As the simulator writes it: the lenses, the head it was shown at, and the pose and lenses it was drawn with."""
        turning = self.orbit is not None and self.time - self.orbit < 2.4
        yaw = self.turned[0] + 15 * min(2.4, self.time - self.orbit if self.orbit is not None else 0)
        lag, margin, vertical = (self.lag, self.margin, self.vertical_margin) if turning else (0, 0, 0)
        edges = [(-49, 49), (-49, 49)] if self.equal else [(-54, 44), (-44, 54)]

        def upright(degrees):
            return [0, math.sin(math.radians(degrees) / 2), 0, math.cos(math.radians(degrees) / 2)]

        return super().picture(name, count, full) | {
            "head": {"pos": [0, 1.7, 0], "quat": upright(yaw), "ypr": [yaw, self.turned[1], 0]},
            "views": [{"fovDeg": {"l": l, "r": r, "u": 55, "d": -55}} for l, r in edges],
            "submittedProjectionViews": [
                {"position": [x, 1.7, 0], "orientation": upright(yaw - lag),
                 "fovRadians": list(map(math.radians, (l - margin, r + margin, 55 + vertical, -55 - vertical)))}
                for x, (l, r) in zip((-.0315, .0315), edges)]}

    def wait(self, seconds):
        before = self.where[:]
        super().wait(seconds)
        if self.speed < 0:
            self.where = [2 * a - b for a, b in zip(before, self.where)]

    def answer(self, *words, **kwargs):
        if words[:2] == ("set", "eyes.separation"):
            self.scale = float(words[2])
            return dict(ok=True)
        if words == ("vitals",):
            wet = min(10, max(0, round(self.where[1] - 124)))
            self.water_pulses = max(wet, self.water_pulses)
            self.applied = [self.water_pulses, self.water_pulses]
            return dict(ok=True, percent=dict(stamina_state="water" if wet else "normal", stamina=98 - wet))
        status = super().answer(*words, **kwargs)
        if words == ("vr", "status"):
            status.update(water_cues=self.applied[0], separation_mm=63 * self.scale)
        return status


class LadderStepPlayer(PlacementPlayer):
    grade = .92
    anchor_shift = mesh_offset = 0
    sideways = False
    offered_key = 74
    same_ladder = True
    climbing = False
    last_step = first_step = block_down = False
    step_sign = 0
    height = 0

    def presses(self, button, ms=250):
        if self.materialization_count and self.offered_key == 74 and button == "x":
            self.climbing = True
            return
        super().presses(button, ms)

    def simulate(self, *lines):
        super().simulate(*lines)
        if self.climbing:
            if "click r down" in lines:
                self.climbing = False
            for line in lines:
                if line.startswith("grip "):
                    self.step_sign = 0
                    index = int(line.split()[1] == "r")
                    self.start_y = self.hands[index][1]
                for index, side in enumerate(("l", "r")):
                    if not line.startswith(f"hand {side} grip pose") or not self.pressed.get(("grip", side)) or self.step_sign:
                        continue
                    dy = self.hands[index][1] - self.start_y
                    if dy > .22:
                        self.step_sign = -1
                        self.first_step = True
                        if not self.block_down:
                            self.height -= .4
                    elif dy < -.22:
                        self.step_sign = 1
                        self.last_step = True
                        if not self.sideways:
                            self.height += .4

    def answer(self, *words, **kwargs):
        if self.materialization_count and words == ("arms", "inputs"):
            return dict(ok=True, action=1, offers=[dict(function=192, key=self.offered_key, disabled=False)])
        if self.climbing and words == ("gun", "construction", "climb"):
            return dict(ok=True, action=24, ladder=True, rope=False, same_structure=self.same_ladder,
                        body_position=[1, 1.4 if self.sideways and self.last_step else 1, self.height])
        result = super().answer(*words, **kwargs)
        if words == ("gun", "placement") and result.get("placement"):
            z = self.grade
            p = result["placement"]
            p["preview_axes"] = [[math.sqrt(1 - z*z), 0, -z], [z, 0, math.sqrt(1 - z*z)], [0, -1, 0]]
            p["placement_axis"] = p["preview_axes"][0]
            if p["preview_position"]:
                p["placement_position"] = list(p["preview_position"])
                p["placement_position"][1] += self.mesh_offset
        if words == ("gun", "construction", "watch"):
            self.watched = self.answer("gun", "placement")["placement"]
        if words[:2] == ("gun", "construction") and getattr(self, "watched", None):
            payload = dict(descriptor=True, number_word=13134, category_byte=10,
                           position=self.watched["placement_position"], axis=self.watched["placement_axis"])
            result.update(watch_payload=payload, queue_payload=payload)
            if result.get("entity_position"):
                result["entity_position"] = list(payload["position"])
                result["entity_position"][1] += self.anchor_shift
        if self.climbing and words == ("pad", "status"):
            y = 32767 * self.step_sign
            result.update(ly=y, lx=0, xr=True, fresh=True)
        return result


class StrikePlayer(PlacementPlayer):
    """The mod plants what a quick stroke of the right hand strikes at, at the spot from before it. Faults: `slow` plants on any way
    down, `drags` takes the spot along with the hand, `deaf` plants nothing."""
    fault = ""
    high = None  # when and where the hand last was up

    def __init__(self):
        super().__init__()
        self.stage.sim_sample.side_effect = lambda *lines: self.stage.sim(*lines)

    def simulate(self, *lines):
        super().simulate(*lines)
        height = self.hands[1][1]
        if self.high is None or height >= self.high[1]:
            self.high = self.time, height, self.answer("gun", "placement")["placement"]
        elif self.high[1] - height > .28 and self.pressed.get(("trigger", "l")) and not self.commit_count and self.fault != "deaf":
            if self.time - self.high[0] < .5 or self.fault == "slow":
                self.forwarded.append((round(self.time * 1000), 64))
                self.controls.append((round(self.time * 1000), 64))
                spot = self.high[2]
                if self.fault == "drags":
                    spot = spot | {"preview_position": [spot["preview_position"][0], 0, -1.4]}
                self.finish_construction(spot)
            self.high = self.time, height, self.high[2]


class LadderHandsPlayer(LadderStepPlayer):
    """The mod says where the ladder is, and which bar each closed hand has."""

    def __init__(self):
        super().__init__()
        self.stage.sim_sample.side_effect = lambda *lines: self.stage.sim(*lines)

    def answer(self, *words, **kwargs):
        if self.climbing and words == ("arms", "ladder"):
            held = {name: {"missed_m": .001} for name, side in (("left", "l"), ("right", "r")) if self.pressed.get(("grip", side))}
            return {"ok": True, "ladder_spot": [0, -3, -.4, 1, 0, 0, 0, 1, 0, .4, .17, 8, 3], "stands": 1, **held}
        return super().answer(*words, **kwargs)


class LadderTopPlayer(LadderHandsPlayer):
    """Hangs 2.3 m under the end of a ladder of 9.7 m. The hands take him up and down, and the stick up from 3.5 m under it. A step
    from 2.2 m ends on the ground above. Faults: `stuck` leaves the stick without any use, as in the headset session of 24 December,
    `loose` climbs by it everywhere, `turns` has the view go round at the top, `flat` shows the game's own camera there. With the way
    ahead refused, both hands that pull down from 2.75 m jump him up, unless `helpless`; `falls` has him land under the ladder's end."""
    fault = ""
    TOP = 9.7
    over = False
    refuses, high = "1", None

    def __init__(self):
        super().__init__()
        self.height = 7.4
        self.fits = {"immersive_climbing": 1}

    def wait(self, seconds):
        super().wait(seconds)
        up = self.held[0][1] > .5
        if self.climbing and up and self.fault != "stuck" and (self.height > self.TOP - 3.5 or self.fault == "loose"):
            self.height += .5 * seconds
        if self.climbing and self.height > self.TOP - 2.2 and up:
            self.climbing, self.over, self.height = False, True, self.TOP + .1

    def simulate(self, *lines):
        super().simulate(*lines)
        if not (all(self.pressed.get(("grip", side), 0) > .6 for side in "lr") and all(self.hands) and self.climbing
                and self.height > self.TOP - 2.75):
            self.high = None
            return
        at = [hand[1] for hand in self.hands]
        self.high = [max(pair) for pair in zip(self.high or at, at)]
        if min(high - y for high, y in zip(self.high, at)) >= .15 and self.refuses == "2" and self.fault != "helpless":
            self.climbing, self.over, self.height = False, True, self.height - 3 if self.fault == "falls" else self.TOP + .1

    def answer(self, *words, **kwargs):
        if words == ("panel",):
            return super().answer(*words, **kwargs) | {"fit": dict(self.fits)}
        if words[:2] == ("panel", "set"):
            self.fits[words[2]] = int(words[3])
            return {"ok": True, "fit": dict(self.fits)}
        if words[:2] == ("set", "ladder.top"):
            self.refuses = words[2]
            return {"ok": True}
        result = super().answer(*words, **kwargs)
        if self.climbing and words == ("arms", "ladder"):
            result["ladder_spot"][11:] = [self.TOP, self.height]
        if words[:2] == ("path", "marks"):
            for f in result.get("frames", ()):
                f[22] = self.height
                if self.over and self.fault == "turns":
                    f[14], f[15] = 1, 0
        if words == ("vr", "status") and self.over and self.fault == "flat":
            result["flat_or_fading"] = (result.get("flat_or_fading") or 0) + 40
        return result


class RopePullPlayer(PlacementPlayer):
    """A rope along which the stick moves the player at the game's own speed, and so does a closed hand that comes down 10 cm, by a step."""
    climb_speed, step = .45, .40
    height = owed = 0.0
    deaf = any_hand = turns_around = bounces = False
    wall_at = None  # the way he has to look to walk over an edge
    whole = packed = False  # his body, or only what he wears, stays in sight on the rope, wherever he looks
    left_over = frozenset()  # what of him does so over his shoulder: the sensor, the pod, or the rack on his left arm
    walked = 0.0

    def __init__(self):
        super().__init__()
        self.high = {}  # where each closed hand began, for as long as it has a step to give

    def simulate(self, *lines):
        before = list(self.hands)
        super().simulate(*lines)
        grips = [self.any_hand or self.pressed.get(("grip", side), 0) >= .75 for side in "lr"]
        for side, (was, now, grip) in enumerate(zip(before, self.hands, grips)):
            if not grip or (self.any_hand and now[1] > was[1]):
                self.high.pop(side, None)  # the next hold counts anew
            elif self.high.setdefault(side, now[1]) - now[1] >= .1:
                self.high[side] = -math.inf  # it has had its step
                self.owed = min(self.owed + self.step, 2 * self.step) if self.rope_attached and not self.deaf else 0

    def wait(self, seconds):
        super().wait(seconds)
        if self.rope_attached:
            step = min(self.owed, self.climb_speed * seconds)
            self.owed -= step
            looks_away = self.turns_around and abs(self.turned[1]) > 20
            push = self.held[0][1] * self.climb_speed * seconds
            if self.turned[0] and push > 0:  # with his face to the valley
                self.walked += push * (self.turned[0] == self.wall_at)
                push = push if self.rope_mode and self.bounces else -push
                self.rope_mode = int(self.walked > 1)
            self.height += push - (step if looks_away else -step)

    def answer(self, *words, **kwargs):
        result = super().answer(*words, **kwargs)
        if self.rope_attached and words == ("gun", "construction", "climb"):
            result["body_position"] = [1, 2, self.height]
        if self.rope_attached and words == ("pad", "status"):
            result["ly"] = 32767 if self.owed else round(32767 * self.held[0][1])
        if self.rope_attached and words == ("vr", "status"):
            result["vehicle_fade"] = dict(backpack=dict(light=0 if abs(self.turned[0]) > 60 and not self.packed else 1), gloves=dict(state="shown", aside_deg=abs(self.turned[0]), body_hidden=abs(self.turned[0]) > 60 and not self.whole))
            away = abs(self.turned[0]) > 60
            result["vehicle_fade"]["gloves"]["worn"] = dict(on_him=7, hidden=7 if away and "pod" not in self.left_over else 4)
            result["vehicle_fade"]["pieces"] = [dict(arm="left", left=.24 if away and "rack" in self.left_over and self.turned[0] > 0 else 0 if away else 1), dict(arm="", left=0)]
        if self.rope_attached and words == ("odradek",):
            result["hidden"] = abs(self.turned[0]) > 60 and "sensor" not in self.left_over
        return result


class RopePlayer(Player):
    def __init__(self):
        super().__init__()
        self.rope, self.vertical, self.stuck_on_rope = True, False, False
        self.progress = 0.0

    def presses(self, button, ms=250):
        if self.rope and button == "x":
            self.rope = False
        super().presses(button, ms)

    def wait(self, seconds):
        if self.rope and not self.stuck_on_rope:
            self.progress += math.hypot(*self.held[0]) * seconds
        super().wait(seconds)

    def answer(self, *words, **kwargs):
        if words == ("arms", "inputs"):
            return {"ok": True, "action": 11, "offers": [{"function": 192, "key": 79, "disabled": False}]}
        if words == ("gun", "construction", "climb"):
            return dict(ok=True, action=11 if self.rope else 1, rope=self.rope, rope_vertical=self.vertical,
                        body_position=[2, self.progress, 1.5])
        return super().answer(*words, **kwargs)


class PostPlayer(PlacementPlayer):
    near_offer = "construction_hold"
    post = None

    def answer(self, *words, **kwargs):
        if words == ("arms", "inputs"):
            return dict(ok=True, action=1, offers=[])
        if self.post and self.materialization_count and math.dist(self.where, self.post[:2]) <= 1.5:
            self.terminal_offer = self.near_offer
        result = super().answer(*words, **kwargs)
        if words == ("vr", "status"):
            result.setdefault("ride_offer", "none")
        if words[:2] == ("gun", "placement") and result.get("placement") and result["placement"]["visible"]:
            if not self.post:
                self.post = [self.where[0]-2.2, self.where[1]+.3, 0]
            result["placement"]["preview_position"] = self.post
        return result


class CarryPlayer(PlacementPlayer):
    """X on an item of the tools puts it into the open right hand, which lets it go as it opens. Faults: `locked` offers none for the
    hand, `equips` makes it ready instead, `drops` loses it as the hand closes, `sticks` never lets it go.
    The canteen is the last item of the last page: `thirsty` gives it and never drinks, `greedy` drinks with the hand at the side,
    `bare` drinks with the canteen still at the hip."""

    def __init__(self, fault=""):
        super().__init__()
        self.fault, self.carried, self.closed = fault, False, False
        self.offer_pages[-1] = [*self.offer_pages[-1], 0]
        self.given, self.asks = False, 0

    def slots(self):
        return [200 if not model else slot for model, slot in zip(self.offer_pages[self.page], super().slots())]

    def answer(self, *words, **kwargs):
        found = super().answer(*words, **kwargs)
        if words == ("drink", "status"):
            return {"ok": True, "asks": self.asks, "drinks": self.asks > 0, "left": .07 if self.asks and self.fault != "bare" else .63}
        if words == ("gun", "equipment") and found.get("models"):
            found["takes"] = [self.fault != "locked"] * len(found["models"])
        if words == ("arms",):
            found = {**found, "held": {**found["held"], "cargo_right": self.carried}}
        return found

    def presses(self, button, ms=250):
        if button == "x" and self.tab == "tools" and self.right_stick != (0, 0):
            self.carried = True
            if self.fault == "equips":
                self.tool = self.highlighted
            self.tab, self.highlighted = "", None
            return
        if button == "y" and self.tab and self.highlighted_slot == 200:
            self.tab, self.highlighted, self.given = "", None, True
            self.asks += self.fault == "greedy"
            return
        super().presses(button, ms)

    def simulate(self, *lines):
        super().simulate(*lines)
        if self.given and self.fault != "thirsty" and any(line.startswith("hand l grip pose 0.0200 1.6200") for line in lines):
            self.asks, self.given = self.asks + 1, False
        closed = self.pressed.get(("grip", "r"), 0) > .5
        if closed and self.fault == "drops" or self.closed and not closed and self.fault != "sticks":
            self.carried = False
        self.closed = closed
