"""A small game whose long gun drops, takes, loads and counts its own magazine, with the stage in front of it."""
import re
from unittest.mock import Mock

import stage as stages

STEPS = ("loosen", "drop", "take", "back", "seat", "click", "slide", "rack", "restore")


class MagazinePlayer:
    """The slope-2 long guns and handgun, with a shared round counter for checking the whole trial."""

    empties, takes_reserve, racks_itself, refills_dry = 1, True, False, False
    keeps_pieces, loses_rounds = False, 0  # of a gun that was changed or put away in the middle of a reload
    menu_stays, dies_in = False, None  # a menu that no press closes; the page in which VR off ends the game
    ready = "stereo"

    def __init__(self):
        self.time, self.context, self.notes, self.pictures = 0.0, {"scene": "slope-2", "scene_sha256": "x"}, {}, []
        self.fit = {"auto_reload": 1, "magazine_on_b": 1, "physical_reload": 1}
        self.wheel, self.drawn, self.slot = {4: 43, 12: 158, 13: 47}, False, 4
        self.no_magazine = {43}
        self.loaded, self.capacity, self.reserve, self.shots = 5, 5, 40, 0
        self.place, self.fell = "in", 0.0
        self.steps = dict.fromkeys(STEPS, 0)
        self.trigger, self.aim, self.grip, self.hand = False, False, False, [0, 0, 0]
        self.lifted = self.closed_at = None
        self.taps = 0
        self.stage, self.piece = self, None
        self.picture = Mock(side_effect=lambda name, **_: self.pictures.append(name))
        self.look = Mock()
        self.view, self.seen, self.lost_at = "stereo", True, 0.0
        self.dead, self.pages = False, []  # with the aim held the game opens System alone, which closes with B only
        self.waited, self.into_menu = False, []  # what else was pressed while a menu was open

    # The stage
    def clock(self): return self.time
    def note(self, **facts): self.notes.update(facts)
    def head(self, **_): pass
    def state(self): return {"hapticR": {"applied": self.taps}}
    def hands(self, **_): pass
    def unknown(self, why): raise stages.Unknown(why)
    def broken(self, why): raise stages.Broken(why)
    def sim_sample(self, *lines): self.sim(*lines)

    def expect(self, condition, text):
        if not condition:
            raise stages.Failed(text)

    def weapon(self, out):
        if self.view == "screen":
            self.into_menu.append("weapon")
            self.dead = self.dies_in == self.place
            self.ask("vr", "off")
        if out and not self.drawn:
            self.slot = 4  # the game draws the handgun, whatever was put away
        self.drawn = out
        if not out:
            self.whole()
        return True

    def press(self, button):
        assert button == ("b" if self.pages == [19] and self.waited else "menu"), button
        if self.view == "stereo":
            self.pages = [19] if self.aim else [2, 16, 28]
        closes = self.pages != [19] or button == "b"
        self.waited = self.view == "screen" and not closes
        if self.view == "stereo" and self.pages != [19]:
            self.whole()  # the terminal clears the loose magazines away
        self.view = "screen" if self.view == "stereo" or self.menu_stays or not closes else "stereo"

    def game_menu(self):
        assert self.view == "stereo"
        self.press("menu")

    def whole(self):
        """The game cleans up behind a gun that leaves the hand."""
        if self.place != "in" and not self.keeps_pieces:
            self.place, self.loaded = "in", self.loaded - self.loses_rounds

    def until(self, what, test, seconds):
        end = self.time + seconds
        while not (found := test()):
            if self.time > end:
                raise stages.Failed(f"waited for {what}")
            self.pause(.05)
        return found

    def pause(self, seconds):
        self.time += seconds
        if self.slot != 4 and self.trigger and self.place == "in":
            for _ in range(int(seconds / .03)):
                self.shoot()

    # The gun
    def step(self, name, place):
        self.steps[name] += 1
        self.place = place

    def shoot(self):
        if self.place != "in" or not self.loaded or not self.aim:
            return
        self.loaded -= 1
        self.shots += 1
        if not self.loaded and self.slot != 4 and not self.fit["magazine_on_b"]:
            if self.refills_dry:
                self.loaded = 1
            self.drop()

    def drop(self):
        if self.place != "in" or self.slot == 4 or self.fit["auto_reload"]:
            return
        self.fell = self.time
        self.steps["loosen"] += self.empties
        self.steps["drop"] += self.empties
        self.place = "out"

    def sim(self, *lines):
        for line in lines:
            self.time += .02
            if self.view == "screen" and line.startswith(("btn", "grip")):
                self.into_menu.append(line)
            if line == "input clear":
                self.trigger = self.aim = self.grip = False
            elif line == "btn b press 150":
                self.drop()
            elif line == "btn y press 170" and self.grip:
                self.whole()
                slots = list(self.wheel)
                self.slot = slots[(slots.index(self.slot) + 1) % len(slots)]
            elif found := re.fullmatch(r"hand l valid (on|off)", line):
                self.look_for_hand()
                self.seen, self.lost_at = found[1] == "on", self.time
            elif found := re.fullmatch(r"trigger ([lr]) ([01])", line):
                if found[1] == "l":
                    self.aim = found[2] == "1"
                else:
                    self.trigger = found[2] == "1"
                    if self.trigger and self.place == "bolt":
                        self.step("click", "bolt")
                        self.taps += 2
                    if self.trigger:
                        self.shoot()
            elif line.startswith("trigger r pull"):
                self.shoot()
            elif found := re.match(r"hand l grip pose (\S+) (\S+) (\S+)", line):
                self.hand = [float(value) for value in found.groups()]
                if self.lifted == "hip" and self.grip and self.hand[1] > 1.1 and self.place == "out":
                    self.step("take", "hand")
            elif found := re.fullmatch(r"grip l ([01])", line):
                self.squeeze(found[1] == "1")

    def look_for_hand(self):
        if not self.seen and self.time - self.lost_at > .5 and self.place == "hand":
            self.step("back", "out")

    def squeeze(self, closed):
        self.grip = closed
        if closed:
            self.closed_at = list(self.hand)
            self.lifted = "hip" if self.hand[1] < 1.1 else None
        elif self.place == "hand":
            if self.hand[1] < 1.3:
                return self.step("back", "out")
            moved = min(self.capacity - self.loaded, self.reserve)
            self.loaded += moved
            self.reserve -= moved if self.takes_reserve else 0
            self.step("seat", "bolt")
            if self.racks_itself:
                self.step("rack", "in")
        elif self.place == "bolt" and self.closed_at and self.hand[2] - self.closed_at[2] > .06:
            self.step("slide", "bolt")
            self.step("rack", "in")

    def ask(self, *words):
        if self.dead:
            raise stages.Broken("the game stopped answering")
        self.time += .004
        self.look_for_hand()
        model, kind = self.wheel[self.slot], "pistol" if self.slot == 4 else "long"
        state = 4 if self.aim else 2
        if words == ("panel",):
            return {"fit": self.fit.copy()}
        if words[:2] == ("panel", "set"):
            assert words[2] in self.fit
            self.fit[words[2]] = int(words[3])
            return {"ok": True, "fit": self.fit.copy()}
        if words == ("vr", "status"):
            return {"state": self.view, "gun_controls": {"count": 1, "recent": [[0, 0]]}}
        if words == ("vr", "off"):
            return {"state": "off"}
        if words == ("menu",):
            return {"pages": self.pages if self.view == "screen" else []}
        if words == ("gun",):
            return {"gun": {"id": model, "kind": kind, "state": state}, "shots": self.shots, "own": self.shots}
        if words == ("gun", "slot"):
            return {"available": self.drawn, "slot": self.slot, "model": model, "kind": kind, "state": state}
        if words == ("gun", "ammo"):
            return {"available": True, "tick_ms": round(self.time * 1000), "model": model, "instance": self.slot, "state": state,
                    "loaded": self.loaded, "reserve": self.reserve, "capacity": self.capacity, "magazine_slots": [False, False],
                    "consumes_rounds": True, "consumes_reserve": True, "shots": self.shots}
        assert words == ("gun", "magazine"), words
        out = self.place in ("out", "hand")
        height = max(0.0, 1.4 - 4.9 * (self.time - self.fell) ** 2)
        pieces = [{"visible": True, "motion": 3, "x": 0, "y": 0, "z": height},
                  {"visible": self.place == "hand", "motion": 2, "x": self.hand[0], "y": self.hand[2], "z": self.hand[1]}]
        return {"ok": True, "available": model not in self.no_magazine and not self.fit["auto_reload"], "place": self.place, "loaded": self.loaded,
                "reserve": self.reserve, "steps": dict(self.steps), "pieces": pieces if out else [None, None]}


class ModelPlayer(MagazinePlayer):
    """Trades the first long gun on a named copy and supplies three spare rounds to the selected trial model."""

    def __init__(self):
        super().__init__()
        self.context["scene_sha256"] = "a" * 64
        self.requests, self.lines = [], []
        self.armed = 0
        self.missing = self.already = None

    def shoot(self):
        super().shoot()
        if not self.loaded and self.wheel[self.slot] in (24, 26, 27):
            self.aim = False

    def ask(self, *words):
        if words == ("log", "300"):
            return {"lines": self.lines.copy()}
        if words[:1] == ("set",):
            _, key, value = words
            model = int(value)
            self.requests.append((key, model))
            if key == "gun.reload_trial":
                self.armed = model
                return {"ok": True}
            assert key == "gun.give" and (not model or not self.drawn)
            if model != self.missing:
                was, self.wheel[12] = self.wheel[12], model or 158
                state = "already" if model == self.already else "now"
                self.lines.append(f"[{self.time}] gun.give: gun {model or 158} is carried {state}, in the place of {was}")
                self.loaded, self.reserve = self.capacity, 3 if model and self.armed == model else 0
            return {"ok": True}
        reply = super().ask(*words)
        if words == ("gun", "magazine") and self.fit["physical_reload"] and self.place == "hand":
            pistol = 39 <= self.wheel[self.slot] <= 42
            target = (.087, 1.382, -.412) if pistol else (.074, 1.378, -.514)
            if self.wheel[self.slot] in (*range(28, 36), 147, 148, 155, 156, 225):
                target = (.074, 1.378, -.274)
            offset = max(abs(h - t) for h, t in zip(self.hand, target))
            reply.update(mount_captured=True, mount_error_mm=1000 * offset, mount_rotation_cos=1)
        if words == ("gun", "ammo"):
            reply["feed"] = 1
        if 39 <= self.wheel[self.slot] <= 42:
            if words == ("gun", "slot"):
                reply["kind"] = "pistol"
            elif words == ("gun",):
                reply["gun"]["kind"] = "pistol"
        return reply

    def squeeze(self, closed):
        before = self.place
        super().squeeze(closed)
        if before == "hand" and self.place == "bolt" and 39 <= self.wheel[self.slot] <= 42:
            self.place = "in"
