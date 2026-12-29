"""Finite native stock and a separate mod request history for the pistol trial."""
import math

from fake_player import Player


class AmmoPlayer(Player):
    def __init__(self):
        super().__init__()
        self.chosen, self.instance = 43, 1
        self.capacity, self.loaded, self.reserve = 8, 8, 20
        self.pending_reload = False
        self.parts = [True, False]
        self.ammo_available = True
        self.gun_controls = [[0, 0]]

    def tick(self):
        return round(1000 * self.time)

    def refill(self):
        delta = min(self.capacity - self.loaded, self.reserve)
        self.loaded += delta
        self.reserve -= delta

    def fire(self, pull):
        before = self.shots
        super().fire(pull)
        self.loaded -= self.shots - before

    def tap_b(self, ms):
        before = self.reloading_until
        super().tap_b(ms)
        if self.reloading_until > before:
            self.pending_reload = True

    def record_reload(self):
        tick = max(self.tick(), self.gun_controls[-1][0])
        self.gun_controls.extend(([tick, 128], [tick + 70, 0]))

    def magazine_grip(self, pressure):
        before = self.reloading_until
        super().magazine_grip(pressure)
        if self.reloading_until > before:
            self.record_reload()

    def answer(self, *words):
        if self.pending_reload and self.time >= self.reloading_until:
            self.pending_reload = False
            self.refill()
        status = super().answer(*words)
        if words == ("gun", "ammo"):
            if not self.ammo_available or not status["gun"]:
                return {"ok": True, "available": False, "reason": "no stable supported firearm"}
            return {"ok": True, "available": True, "tick_ms": self.tick(), "model": self.chosen,
                    "instance": self.instance, "state": status["gun"]["state"], "loaded": self.loaded,
                    "reserve": self.reserve, "capacity": self.capacity, "magazine_slots": self.parts.copy(),
                    "magazine_count": 1,
                    "consumes_rounds": True, "consumes_reserve": True, "shots": self.shots}
        if words == ("gun",) and status["gun"]:
            status["gun"]["kind"] = "pistol"
        if words == ("vr", "status"):
            status["gun_controls"] = {"count": len(self.gun_controls), "recent": self.gun_controls[-64:]}
        return status


class AmmoPartPlayer(AmmoPlayer):
    def __init__(self):
        super().__init__()
        self.stage.context["scene"] = "slope-2"
        self.slot = 4
        self.slots = {4: (43, "pistol", 0), 12: (47, "long", 1), 18: (43, "pistol", 0)}
        self.stock = {}
        self.visits = [self.slot]
        self.parts_during_reload = True
        self.parts_only_during_reload = False

    automatic = False

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("trigger r pull "):
                self.fire(1)
                self.fire(0)
                self.time += .015
            else:
                super().simulate(line)
                if self.automatic and line == "trigger r 1" and self.slots[self.slot][1] == "long":
                    self.fire(0)
                    self.fire(1)

    def tap_y(self, ms):
        if not self.pressed.get(("grip", "l")):
            return super().tap_y(ms)
        order = tuple(self.slots)
        self.stock[self.slot] = (self.loaded, self.reserve)
        self.slot = order[(order.index(self.slot) + 1) % len(order)]
        self.chosen, _, _ = self.slots[self.slot]
        self.loaded, self.reserve = self.stock.get(self.slot, (self.capacity, 20))
        self.instance += 1
        self.visits.append(self.slot)

    def answer(self, *words):
        if words == ("gun", "slot"):
            if not self.drawn:
                return {"ok": True, "available": False}
            model, kind, _ = self.slots[self.slot]
            state = super().answer("gun")["gun"]["state"]
            return {"ok": True, "available": True, "slot": self.slot, "model": model, "state": state, "kind": kind}
        result = super().answer(*words)
        if words == ("gun", "ammo") and result["available"]:
            _, _, count = self.slots[self.slot]
            if result["state"] == 8 and not self.parts_during_reload:
                count = 0
            if result["state"] != 8 and self.parts_only_during_reload:
                count = 0
            result["magazine_count"], result["magazine_slots"] = count, [bool(count), False]
        if words == ("gun",) and result["gun"]:
            result["gun"]["kind"] = self.slots[self.slot][1]
        return result


class ForeEndPlayer(AmmoPartPlayer):
    fixed_axis = False
    repeat_on_transfer = False
    trigger_ends_first = False
    drops_aim_on_transfer = False

    def __init__(self):
        super().__init__()
        self.slots[12] = (158, "long", 1)
        self.fore_end = False
        self.transfer_rays = []

    def holds_gun(self):
        return self.fore_end if self.chosen == 158 else super().holds_gun()

    def simulate(self, *lines):
        if lines == ("grip l squeeze 50", "trigger r pull 75"):
            tick = self.tick()
            self.fire(1)
            self.fire(0)
            self.gun_controls.append([tick + 1, 4 | 2 | 32 | 64])
            self.transfer_rays.append({"id": self.chosen, "supported": self.fore_end, "input": tick + 1, "tick": tick + 20})
            self.fore_end = False
            self.pressed["grip", "l"] = 0
            aim = 0 if self.drops_aim_on_transfer else 32
            self.gun_controls.append([tick + 50, 0 if self.trigger_ends_first else 2 | 64 | aim])
            if self.repeat_on_transfer:
                self.gun_controls.extend([[tick + 51, 2], [tick + 65, 2 | 64]])
            self.gun_controls.append([tick + 75, 0])
            self.time += .075
            return
        for line in lines:
            if line in ("input clear", "grip l 0"):
                self.fore_end = False
            if line == "grip l 1" and self.chosen == 158 and not self.pressed.get(("grip", "l")):
                left, right = self.hands
                self.fore_end = not self.off_gun and (self.grabby or
                    abs(left[2] - (right[2] - .30)) <= .08)
            super().simulate(line)

    def arms(self):
        result = super().arms()
        if self.chosen != 158:
            return result
        pose = result["retarget"]
        pose["supporting"] = self.fore_end
        current = pose["current"]
        current["gun_axis"] = [0, 0, -1]
        if self.fore_end:
            if not self.fixed_axis:
                axis = [left - right for left, right in zip(self.hands[0][:3], self.hands[1][:3])]
                current["gun_axis"] = [component / math.hypot(*axis) for component in axis]
            right = current["right"]["wrist"]
            left = [right[0], right[1] + .30, right[2]]
            current["left"]["wrist"] = left
            result["written"]["joints"]["left_wrist"]["model"] = left
        return result

    def answer(self, *words):
        if words == ("gun", "rays", "start"):
            self.transfer_rays = []
            self.gun_controls.append([self.tick(), 4])
        if words[:2] == ("gun", "rays"):
            return {"count": len(self.transfer_rays), "records": self.transfer_rays, "rejected": 0}
        result = super().answer(*words)
        if words == ("pad", "status") and self.fore_end:
            result["lt"] = 255
        if words == ("gun", "ammo") and result.get("available"):
            result["support"] = self.fore_end
        return result


class BarrelPlayer(ForeEndPlayer):
    """A left hand that closes near the barrel holds it there by the side its palm is on, and steers only from there on."""
    jumps = takes_all = False

    def __init__(self):
        super().__init__()
        self.closed = None

    def simulate(self, *lines):
        for line in lines:
            if line in ("input clear", "grip l 0"):
                self.closed = None
            if line == "grip l 1" and self.chosen == 158 and not self.pressed.get(("grip", "l")):
                self.closed = self.hands[0] if math.dist(self.hands[0][:3], self.hands[1][:3]) < .45 or self.takes_all else None
            super().simulate(line)
            self.fore_end = self.closed is not None

    def arms(self):
        result = super().arms()
        pose = result["retarget"]
        if pose and self.chosen == 158:
            ahead, pose["barrel_hold"], pose["support_hold"] = [0, 0, -1], None, {"gun": 158}
            if self.closed:
                if self.closed[5] != -90:  # the palm of the usual hold looks up
                    pose["barrel_hold"] = {"gun": 158}
                start = [0, 0, 0] if self.jumps else [a - b for a, b in zip(self.hands[0][:3], self.closed[:3])]
                ahead = [a * 3 + b for a, b in zip(start, ahead)] if not self.jumps else [.1, 0, -1]
            pose["current"]["gun_axis"] = [c / math.hypot(*ahead) for c in ahead]
        return result


class ScopePlayer(BarrelPlayer):
    """Trades its long gun for the one that `gun.give` names and back, and counts frames with the scope's circle."""
    # The circle stays, there is no sniper, the circle goes soon after it opened, the game's own scope is seen in pieces,
    # a strip of its shade in the circle, a picture of its own for each eye, a shot for each question of the game, a pulse,
    # and a circle before the hand that brings the magazine. Of the other guns: a pull that nobody counts, and one that nobody feels.
    stuck = refuses = lost = shards = strip = two = restless = shaky = blind = silent = numb = lowered = bare = False  # bare: a wrist without rounds
    faint = 0  # how strong the game's own vibration feels while it goes on
    loose = False  # a left hand that no given gun takes
    twin = False  # a second gun of the old model, for which the mod leaves the given one where it is

    def __init__(self):
        super().__init__()
        self.stage.context.update(scene="slope-2", scene_sha256="copy")
        self.circles = 0
        self.trades, self.log = [], ["version 1 is running"]

    def aiming(self):
        return super().aiming() or bool(self.drawn and self.pressed.get(("grip", "r")))

    def simulate(self, *lines):
        for line in lines:
            self.lowered = (self.lowered or line.startswith("btn b")) and line not in ("grip r 0", "input clear")
        super().simulate(*lines)

    def arms(self):
        result = super().arms()
        if self.drawn and self.slots[self.slot][0] != 158 and result["retarget"]:
            result["retarget"]["supporting"] = bool(self.pressed.get(("grip", "l"))) and not self.loose
        return result

    def fire(self, pull):
        before, strongest = self.shots, self.peaks[1]
        super().fire(pull)
        self.peaks[1] = strongest if self.numb else self.peaks[1]  # numb: the count goes on with the game's faint one, the mod's own does not come
        self.applied[1] += 0 if self.numb or self.shots == before else 9
        self.shots = before if self.silent else self.shots

    def answer(self, *words):
        if words[:2] == ("set", "gun.give"):
            self.trades.append(int(words[2]))
        if self.trades and not self.drawn and not self.refuses:  # only with nothing in the hand, whenever that is
            old, new = self.slots[12][0], self.trades[-1] or 158
            stays = self.twin and new == 158 != old
            if old != new and not stays:
                self.slots[12] = (new, "long", 1)
            if old != new:
                self.log.append(f"[{self.time:.3f}] gun.give: gun {new} is carried {'already' if stays else 'now'}, in the place of {0 if stays else old}")
                self.log.append(f"[{self.time:.3f}] gun.give: gun {new} is loaded with 4")
        if words[0] == "log":
            return {"ok": True, "lines": self.log[-int(words[1]):]}
        if words[0] == "set" and words[1] == "gun.give":
            return {"ok": True}
        if words[0] == "tech29":
            return {"ok": True, "recent": []}
        if words == ("rumble",):
            return {"ok": True, "right_felt": self.faint}
        reply = super().answer(*words)
        if words == ("vr", "status"):
            held = self.pressed.get(("grip", "r")) or (self.stuck and self.circles)
            open_ = self.drawn and self.slots[self.slot][0] in range(24, 28) and held and not (self.lost and self.circles)
            open_ = open_ and (self.blind or not self.lowered and self.loaded > 0)
            self.circles += 40 if open_ else 0
            self.shots += 25 if open_ and self.restless else 0
            self.applied[1] += 9 if open_ and (self.shaky or self.faint) else 0
            self.peaks[1] = max(self.peaks[1], .9 if open_ and self.shaky else self.faint)
            reply = dict(reply, scope_frames=self.circles, wrist_ammo={"shown": bool(self.drawn) and not self.bare, "loaded": 4})
        return reply

    def picture(self, name, count=1, full=False):
        if name.partition("-")[0] not in ("open", "aside", "shot"):
            return super().picture(name, count, full)
        from PIL import Image, ImageDraw
        views = [dict(l=-54, r=44, u=55, d=-55), dict(l=-44, r=54, u=55, d=-55)]
        for side, view in zip(("left", "right"), views):
            left, right, up, down = (math.tan(math.radians(abs(view[way]))) for way in "lrud")
            image = Image.new("RGB", (128, 128), (90, 120, 160) if self.shards else (0, 0, 0))
            corner = [((x + left) / (left + right) * 128, (up - y) / (up + down) * 128) for x, y in ((-.36, .36), (.36, -.36))]
            ImageDraw.Draw(image).ellipse([*corner[0], *corner[1]], fill=(180, 190, 200))
            if self.strip:
                image.paste(tuple(level // 2 for level in (180, 190, 200)), (int(corner[0][0]) + 8, 74, int(corner[1][0]) - 8, 77))
            if self.two and side == "left":
                image.paste((90, 95, 100), (int(corner[0][0]) + 10, 68, int(corner[0][0]) + 20, 78))
            image.save(self.stage.folder / f"{name}_{side}.png")
        return {"width": 128, "height": 128, "layerCount": 1, "views": [{"fovDeg": view} for view in views]}


class MaserPlayer(ScopePlayer):
    """The given guns gather a charge while the trigger is held. The maser, 59, lets it go only after two seconds, the bola gun at once.
    The maser counts no bullet of the mod's, the bola gun has one round and leaves the hand with it."""
    # The aim comes down as the charge begins, half of it fires, a full one fires by itself, a second shot in all pulls or in one, and none.
    drops = eager = leaks = twice = extra = deaf = False
    hides = False  # the wrist shows no rounds while the trigger is held
    began = shot = None  # when the trigger went down, and when the game fired last

    def __init__(self):
        super().__init__()
        self.rounds, self.bolas, self.fired = {59: 16, 55: 1}, 0, 0

    def gather(self, model):
        """The finger opens."""
        for_s, self.began = self.time - self.began, None
        if self.drops or self.deaf or for_s < (0 if model == 55 or self.eager else 2):
            return
        self.shot, self.fired = self.time, self.fired + 1
        self.rounds[model] -= 1 + (model == 59 and (self.twice or self.extra and self.fired == 1))
        self.bolas += model == 55

    def simulate(self, *lines):
        model = self.slots[self.slot][0]
        for line in lines:
            if line == "trigger r 1":
                self.began = self.time
            elif line == "trigger r 0" and self.began is not None and model in self.rounds:
                self.gather(model)
            super().simulate(line)

    def answer(self, *words):
        reply, model = super().answer(*words), self.slots[self.slot][0]
        since = self.time - self.shot if self.shot is not None else 99
        if words == ("vr", "status"):
            spent = self.leaks and self.began is not None and self.time - self.began > 2
            reply["wrist_ammo"] = {"shown": bool(self.drawn and self.rounds.get(model)) and not self.bare and not (self.hides and self.began is not None),
                                    "loaded": self.rounds.get(model, 4) - spent}
        if words == ("gun",):
            reply["shots"] = self.bolas
            if reply["gun"] and (self.began is not None or since < .3 or self.twice and .6 < since < .9):
                reply["gun"]["state"] = 6 if self.began is None else 2 if self.drops else 5
        return reply


class HeavyPlayer(ScopePlayer):
    """Lays the heavy machine gun down with X and picks it up with A. The game's own scene is `played`, the gun `stays` down, or no
    scene is asked for at all (`quiet`)."""
    played = stays = quiet = laid = False
    clips = 0

    def arms(self):
        result = super().arms()
        result["held"]["right"] = self.drawn
        return result

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("btn x") and self.drawn and self.slots[self.slot][0] == 140:
                self.drawn, self.laid = False, True
            elif line.startswith("btn a") and self.laid:
                self.laid, self.drawn, self.clips = False, not self.stays, self.clips + (not self.quiet)
                self.picked = self.time
        super().simulate(*lines)

    def answer(self, *words):
        reply = super().answer(*words)
        if words == ("vr", "status"):
            flat = self.played and self.clips and self.time - self.picked < 1.6
            clip = dict(tick_ms=self.clips, clip=0x593AA92A, omitted=not self.played, kept="another scene waits" * self.played)
            reply = dict(reply, state=reply["state"] if not flat else "flat", board_return={"last_clip": clip if self.clips else None})
        return reply


class EmptyPlayer(AmmoPartPlayer):
    def __init__(self):
        super().__init__()
        self.stage.context.update(scene="slope-2", scene_sha256="f" * 64)
        self.capacity, self.loaded, self.reserve = 3, 3, 2
        self.ends, self.dry, self.fault, self.auto = 0, 0, None, False

    def fire(self, pull):
        if self.loaded or not pull:
            super().fire(pull)
            if pull and (not self.loaded or self.fault == "early_end") and self.fault != "no_end":
                self.ends += 1
                if self.fault != "missing_taps":
                    self.applied[1] += 2
                    self.peaks[1] = .52
            if pull and self.fault == "last" and not self.loaded:
                self.dry += 1
            if self.auto and pull and not self.loaded and self.reserve:
                self.refill()
                if self.fault == "extra":
                    self.loaded += 1
        elif not self.pulled:
            self.pulled = True
            self.dry += {"miss": 0, "repeat": 2}.get(self.fault, 1)
            if self.fault != "silent":
                self.applied[1] += 1
                self.peaks[1] = .25

    def answer(self, *words):
        reply = super().answer(*words)
        if words == ("gun", "ammo"):
            reply["feed"] = 2 if self.fault == "another_mode" and self.shots else 1
            reply["empty_clicks"] = self.dry
            reply["magazine_ends"] = self.ends
        return reply


class ReloadGatePlayer(EmptyPlayer):
    def __init__(self):
        super().__init__()
        self.refuse, self.brief_reload = True, False
        self.refusals, self.emptied_at = 0, None

    def fire(self, pull):
        loaded = self.loaded
        super().fire(pull)
        if loaded == 1 and self.loaded == 0 and self.reserve:
            self.emptied_at = self.time
            self.refusals += self.refuse

    def answer(self, *words):
        reply = super().answer(*words)
        if words == ("gun", "ammo") and reply.get("available"):
            reply["reload_refused"] = self.refusals
            if self.brief_reload and self.emptied_at is not None and .73 <= self.time - self.emptied_at <= .86:
                reply["state"] = 8
        return reply


class HeldPlayer(EmptyPlayer):
    def __init__(self):
        super().__init__()
        self.slots[12] = (158, "long", 1)
        self.stock[12] = (3, 6)
        self.supplies = 0
        self.last_supply = None
        self.auto = True

    def simulate(self, *lines):
        self.short = any(line.startswith("trigger r pull ") for line in lines)
        super().simulate(*lines)

    def fire(self, pull):
        if pull and self.loaded and not self.short and self.chosen == 158 and self.fault != "single":
            self.shots += self.loaded
            self.loaded = 0
            self.pulled = True
            self.ends += int(self.fault != "no_end")
            if self.supplies and not self.reserve:
                self.reserve = self.last_supply if self.supplies == 1 and self.last_supply else self.capacity
                self.supplies -= 1
            if self.auto and self.reserve:
                self.pending_reload = True
                self.reloading_until = self.time + .65
        else:
            super().fire(pull)

    def refill(self):
        super().refill()
        if self.fault == "resume" and self.pulled and self.loaded:
            self.shots += 1
            self.loaded -= 1
