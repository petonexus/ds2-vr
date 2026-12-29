from fake_player import Player


class NativeControlPlayer(Player):
    def __init__(self):
        super().__init__()
        self.strap_only = False
        self.breath_available = True
        self.breath_only_crouched = False
        self.breath_actuates = True
        self.hold_until = self.hold_from = -10.0
        self.jump_click = False
        self.slides, self.refuses, self.sliding = 0, False, False  # clicks after a step that end in a slide, or in nothing at all
        self.choice = {"ok": True, "count": 0, "tick": 0, "request": 0, "state": 0}
        self.arm_probe = True

    def flags(self):
        active = [self.pressed.get(("trigger", side), 0) > .5 for side in "lr"]
        flags = set()
        for pressed, guard, mode, strap in zip(active, (137, 138), (127, 126), (133, 132)):
            if pressed:
                flags.update((strap,) if self.strap_only else (125, guard, mode))
        if self.breath_available and (not self.breath_only_crouched or self.crouched):
            flags.add(280)
        if self.breath_actuates and self.hold_from + .2 < self.time < self.hold_until:
            flags.add(157)
        return flags

    def simulate(self, *lines):
        super().simulate(*lines)
        if "click r down" in lines:
            self.jump_click = True
            dodge = {137, 138} <= self.flags()
            after_step = self.choice["state"] == 0x106 and not dodge
            self.sliding = after_step and self.slides > 0
            self.slides -= self.sliding
            if self.sliding or after_step and self.refuses:
                return
            self.choice.update(count=self.choice["count"] + 1, tick=round(1000 * self.time),
                               request=2 if dodge else 1, state=0x106 if dodge else 0x101)
        elif "click r up" in lines or "input clear" in lines:
            self.jump_click = False

    def path(self, after):
        frames = super().path(after)
        if after and self.sliding:
            for index, frame in enumerate(frames):
                frame[20], frame[22] = min(.8, index * .06), -min(.57, index * .05)
        elif after and self.choice["state"] == 0x106:
            for index, frame in enumerate(frames):
                frame[20] = min(.35, index * .04)
                frame[22] = 0
        return frames

    def answer(self, *words, patience=20):
        if words == ("arms", "jump"):
            return self.choice.copy()
        if words == ("arms", "stance"):
            return {"ok": self.arm_probe, "stance": int(self.crouched), "requested": int(self.crouched),
                    "tick": round(self.time * 1000)}
        if words == ("arms", "inputs"):
            return {"ok": True, "action": 1, "offers": []}
        if words in (("arms", "start"), ("arms", "stop")):
            self.arm_probe = words[-1] == "start"
            return {"ok": True}
        if words == ("arms",):
            flags = self.flags()
            return {"ok": True, "armed": self.arm_probe or self.shown != "off",
                    "held": {"action": 1, "board": False, "cargo_left": False, "cargo_right": False,
                             "flags": " ".join(f"{sum(1 << (b % 32) for b in flags if b // 32 == w):08x}" for w in range(12))}}
        if words[:2] == ("pad", "rb"):
            if int(words[-1]) == 120:
                self.crouched = not self.crouched
            else:
                self.hold_from, self.hold_until = self.time, self.time + int(words[-1]) / 1000
                self.crouched = self.crouched or self.breath_actuates
            return {"ok": True}
        if words == ("pad", "status"):
            status = super().answer(*words, patience=patience)
            status["buttons"] |= 0x1000 if self.jump_click else 0x0200 if self.hold_from < self.time < self.hold_until else 0
            status["lx"] = round(32767 * self.held[0][0])
            return status
        if words in (("vitals",), ("arms", "vitals")):
            if words == ("vitals",) and self.shown == "off":
                return {"ok": False, "why": "no stereo eye pair"}
            amount = 100.0
            if self.breath_actuates and self.time > self.hold_from:
                amount -= max(0, 25 * (min(self.time, self.hold_until) - self.hold_from)
                              - 30 * max(0, self.time - self.hold_until))
            return {"ok": True, "breath": {"current": amount, "maximum": 100.0}}
        if words == ("view", "build", "start") or words == ("pad", "cancel"):
            return {"ok": True}
        if words == ("path", "marks", "latest"):
            return {"ok": True, "frames": self.path(self.frame)[-5:]}
        return super().answer(*words, patience=patience)


class GuardImpactPlayer(NativeControlPlayer):
    def __init__(self):
        super().__init__()
        self.hits = []
        self.next_hit = None
        self.arm_hit = True
        self.last_blood = 100
        self.hit_time = -10.0
        self.blood_unavailable_after_hit = 0
        self.gauge_delay = [0, 0]  # seconds before the gauge shows each hit
        self.shown_blood = 100
        self.hit_during_read = False
        self.blocks_everything = False

    def simulate(self, *lines):
        super().simulate(*lines)
        if self.hits and "trigger l 0.75" in lines and "trigger r 0.75" in lines:
            self.arm_hit = True

    def answer(self, *words, patience=20):
        if words == ("arms", "guard"):
            if self.arm_hit:
                self.next_hit = self.time + .06
                self.arm_hit = False
            elif self.next_hit is not None and self.time >= self.next_hit:
                guarded = {137, 138} <= self.flags()
                self.last_blood -= (0 if self.blocks_everything else 10) if guarded else 20
                hit = {"serial": len(self.hits) + 1, "kind": 15, "before": [20, 8, 0, 0],
                       "after": [0, 0, 0, 0] if guarded and self.blocks_everything else
                       [10, 4, 0, 0] if guarded else [20, 8, 0, 0]}
                if guarded:
                    hit.update(left=True, right=True)
                self.hits.append(hit)
                self.hit_time = self.time
                self.next_hit = None
            return {"ok": True, "count": len(self.hits), "hits": list(self.hits)}
        if words == ("vitals",):
            if self.time - self.hit_time < self.blood_unavailable_after_hit:
                return {"ok": False, "why": "hit reaction"}
            if self.hit_during_read and len(self.hits) == 1:
                self.hit_during_read = False
                self.hits.append({**self.hits[0], "serial": 2})
                self.last_blood -= 20
            if self.hits and self.time - self.hit_time >= self.gauge_delay[min(len(self.hits), 2) - 1]:
                self.shown_blood = self.last_blood
            return {"ok": True, "blood": {"current": self.shown_blood, "maximum": 100}}
        return super().answer(*words, patience=patience)
