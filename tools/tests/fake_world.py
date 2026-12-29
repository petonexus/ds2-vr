"""Games for the trials of what stands near, of a refused site, of Fire in a vehicle, and of a sign and the other tools from the wheel."""
from fake_actions import ActionPlayer
from fake_placement import PlacementPlayer
from fake_player import Player

SIGN = 208


class Near(Player):
    """`rows`: category, distance and height of what stands there."""

    def __init__(self, rows=((9, 40, 3), (9, 90, 0), (3, 12, 0), (28, 800, 5)), left_out=0, read=True, shrinks=0):
        super().__init__()
        self.rows, self.left_out, self.read, self.shrinks, self.looks = rows, left_out, read, shrinks, 0

    def answer(self, *words, **kwargs):
        if words[:2] != ("world", "structures"):
            return super().answer(*words, **kwargs)
        self.looks += 1
        if not self.read:
            return {"ok": True, "read": False, "why": "no list"}
        rows = sorted(self.rows, key=lambda row: row[1])
        return {"ok": True, "read": True, "known": len(rows) + 40 - (self.shrinks if self.looks > 1 else 0), "left_out": self.left_out,
                "nearest": [{"category": kind, "number": i, "away": away, "up": up} for i, (kind, away, up) in enumerate(rows)]}


class Site(PlacementPlayer):
    """`marks` of an aim at the ground and of a higher one, which stay up until a site is good; `good` the aims to the left are; `silent`
    refuses without a mark; `builds` makes something by itself."""

    def __init__(self, marks=(46, 5), offers=(342, 347, 343, 341), good=True, silent=False, builds=False):
        super().__init__()
        self.configure_build("slope", 105)
        self.offer_pages = [[105]]
        self.projects, self.project = list(offers), offers[-1]
        self.marks, self.good, self.silent, self.builds, self.up = marks, good, silent, builds, {}
        self.fired = 0

    def simulate(self, *lines):
        self.fired += "trigger r 1" in lines
        return super().simulate(*lines)

    def answer(self, *words, **kwargs):
        answer = super().answer(*words, **kwargs)
        if words[:2] == ("gun", "placement") and answer["placement"] and answer["placement"]["visible"]:
            p = answer["placement"]
            good = self.good and self.hands[1][3] > 5
            self.up[p["project"]] = set() if good or self.silent else self.up.get(p["project"], set()) | {self.marks[self.hands[1][4] > 24]}
            p.update(restriction_mask=1 if good else 4, checks_weapon_readiness=good, refused_by=sorted(self.up[p["project"]]))
            self.materialization_count += self.builds
        return answer


class Rider(Player):
    """In a parked truck. The faults: `dead` a button that never comes, `sticks` one that stays, `always` one that knows no switch, `aside`
    one at a turn as well, `steers`, `turns`, `mute` guns that do nothing, `unarmed`, `foot`."""

    def __init__(self, fault=""):
        super().__init__()
        self.driving, self.fault = fault != "foot", fault
        self.on, self.down, self.loaded, self.facing, self.right = False, False, 80, 0, (0, 0)
        self.stage.stick.side_effect = self.thumb

    def thumb(self, x, y, side="l"):
        self.right = (x, y)
        fires = (self.on or self.fault == "always") and y < -.7 and 2 * abs(x) < -y or self.fault == "aside" and y < -.4
        self.down = self.fault != "dead" and (fires or self.fault == "sticks" and self.down)
        self.facing += self.fault == "turns" and y < -.7

    def answer(self, *words, **kwargs):
        if words[:2] == ("set", "idea.vehiclefire"):
            self.on = words[2] == "1"
        if words == ("world", "weapons"):
            gun = {"kind": 3, "state": 2 if self.down and self.fault != "mute" else 1, "due": 0, "aimed": False, "model": 119, "loaded": self.loaded}
            return {"ok": True, "ride": True, "left": None, "right": None if self.fault == "unarmed" else gun}
        if words == ("pad", "status"):
            return super().answer(*words, **kwargs) | {"buttons": 0x200 if self.down else 0, "lx": 9000 if self.down and self.fault == "steers" else 0}
        if words[0] == "path" and len(words) == 2 and words[1].isdigit():
            self.yaw = self.facing * 30
        return super().answer(*words, **kwargs)


class Signer(ActionPlayer):
    """The wheel with Sign among its actions, eight signs a page and three kinds. The faults: `absent` no such action, `grabs` the hand that is
    still closed takes one, `nameless` signs, `helps` a call for help on the first page, `lost` a sign that never stands, `twice`, `forgets`
    what was used last, `full` where the game refuses all, `fixed` a kind that A does not leave."""

    VIEWS = {0: [32, 33, 40, 41, 42, 43, 44, 45], 1: [1, 2, 3], 5: [29, 30]}

    def __init__(self, fault=None):
        super().__init__()
        self.slots = [201, 202, 203] + ([] if fault == "absent" else [SIGN])
        self.what, self.group, self.on, self.used = fault, None, False, []
        self.stage.context = {"scene_sha256": "copy"}
        self.told = {"asked": 0, "taken": 0, "world": 7, "result": ""}
        self.stage.until.side_effect = self.until

    def until(self, what, test, seconds):
        for _ in range(round(seconds * 10)):
            if value := test(): return value
            self.pause(.1)
        return self.assert_true(test(), what)

    def view(self):
        rows = self.VIEWS[self.group]
        if self.what == "helps" and self.group == 0:
            rows = [29, *rows[1:]]
        return [slot for slot in self.used if slot in rows and self.what != "forgets"] + [slot for slot in rows if slot not in self.used or self.what == "forgets"]

    def press(self, button, ms=250):
        if button == "a" and self.open and self.group is not None:
            views = list(self.VIEWS)
            self.group = self.group if self.what == "fixed" else views[(views.index(self.group) + 1) % len(views)]
        else:
            super().press(button, ms)

    def put(self, slot):
        self.used = [slot, *(one for one in self.used if one != slot)]
        stands = self.what != "lost"
        self.told = {"asked": self.told["asked"] + 1, "taken": self.told["taken"] + 1, "world": self.told["world"] + stands * (2 if self.what == "twice" else 1),
                     "result": "stands" if stands else "refused"}

    def sim(self, *lines):
        if "grip r 1" in lines and self.open and self.group is not None:
            models, self.models = self.models, self.view()
            index, self.models = self.under(), models
            if index is not None:
                self.put(self.view()[index])
                self.open, self.group = False, None
            return
        if "grip r 1" in lines and self.open and self.tabs[self.tab] == "actions":
            models, self.models = self.models, self.slots
            index, self.models = self.under(), models
            if self.slots[index] == SIGN:
                self.group = 0
                if self.what == "grabs": self.told["asked"] += 1
                return
        super().sim(*lines)

    def hands(self, left=None, right=None):
        super().hands(left, right)
        self.group = self.group if self.open else None

    def ask(self, *words):
        if words[:2] == ("set", "idea.sign"):
            self.on = words[2] == "1"
            return {"ok": True}
        if words == ("sign", "status"):
            rows = [f"{slot - 1}:{5 if slot in (29, 30) else 1}:0" for view in self.VIEWS.values() for slot in view]
            return {"ok": True, "hooked": True, "count": len(rows), "named": 0 if self.what == "nameless" else len(rows), "signs": " ".join(rows)} | self.told
        if words == ("gun", "equipment") and self.open and self.group is not None:
            view = self.view()
            return {"open": True, "tab": "signs", "page": 0, "group": self.group, "models": [0] * len(view), "slots": view,
                    "refused": [5 if self.what == "full" else 0] * len(view)}
        return super().ask(*words)


class Carrier(PlacementPlayer):
    """`more` is what he carries besides. The faults: `always` shows it without the switch, `mixes` the order of the others, `strikes`
    lists what the ship has, `hides` one that the game offers, `nameless` leaves the panel's word and `mute` leaves the
    spray out for want of a name. What is `without` a name stays out rightly."""

    def __init__(self, more=(121, 220), fault="", without=()):
        super().__init__()
        self.more, self.fault, self.without = list(more), fault, [121] if fault == "mute" else list(without)
        self.offer(True)  # as the mod starts it

    def offer(self, on):
        old = [104, 109, 107]
        more = [model for model in self.more[self.fault == "hides":] if model not in self.without] + [215] * (self.fault == "strikes")
        rows = (old[::-1] if self.fault == "mixes" and on else old) + (more if on else [])
        self.offer_pages = [rows[i:i + 2] for i in range(0, len(rows), 2)]

    def answer(self, *words, **kwargs):
        if words[:2] == ("set", "idea.items"):
            self.offer(words[2] == "1" or self.fault == "always")
        if words == ("arms", "equipment"):
            return {"ok": True, "rows": [{"model": model, "mapped": True, "equip_offered": True} for model in [104, 109, 107, 215, *self.more]]}
        found = super().answer(*words, **kwargs)
        if words == ("gun", "equipment") and "models" in found:
            found["named"] = [model > 112 and self.fault != "nameless" for model in found["models"]]
            found["nameless"] = self.without
        return found


class Sprayer(Carrier):
    """A mod that aims the spray by the right grip and turns it by where the hand points. The faults: `deaf` never aims, `stuck` never
    changes the game's way, `always` aims without the switch. Load readings, the left grip and the trigger can fail separately."""

    def __init__(self, fault=""):
        super().__init__()
        self.stage.context = {"scene_sha256": "fixture"}
        self.fault, self.on, self.self_way, self.turned_at = fault, True, False, None
        self.left_tracked, self.cohort, self.percent = True, 1, 100 if fault == "intact" else 60
        self.control_changed = False

    def simulate(self, *lines):
        if "hand l valid off" in lines:
            self.left_tracked = False
        if "hand l valid on" in lines:
            self.left_tracked = True
        if self.self_way and "trigger r 0" in lines and not self.pressed.get(("trigger", "r")) and self.fault == "drifts":
            if not self.control_changed:
                self.percent += 1
                self.control_changed = True
        if self.self_way and "trigger r 1" in lines and self.fault != "unchanged":
            self.percent = min(100, self.percent + (-5 if self.fault == "spoils" else 5))
            self.cohort += self.fault == "swaps-case"
        return super().simulate(*lines)

    def picture(self, name, count=1, full=False):
        frame = super().picture(name, count, full)
        left, right = self.hands
        layers = [{"type": "projection"}]
        if self.answer("vr", "status")["wrist_case"]["shown"] and self.fault != "not-submitted":
            x, y, z = left[:3]
            if self.fault == "fixed-wrist":
                x = (x - .17) / 2
            above = -.05 if self.fault == "under-watch" else .085
            layers.append({"type": "quad", "sizeM": [.075, .023], "pose": [x, y + above, z],
                           "pixelsCoveredL": 1, "pixelsCoveredR": int(self.fault != "right-eye-empty")})
        return frame | {"handL": {"valid": self.left_tracked, "grip": left[:3]}, "handR": {"valid": True, "grip": right[:3]},
                        "layers": layers}

    def answer(self, *words, **kwargs):
        if words[:2] == ("set", "idea.spray"):
            self.on = words[2] == "1" or self.fault == "always"
        found = super().answer(*words, **kwargs)
        if words == ("vr", "status"):
            held = self.tool == 121
            shown = ((held and (self.fault != "hidden" or self.self_way)) or self.fault == "lingers") and (
                self.left_tracked or self.fault == "ignores-tracking")
            count = (2 if self.fault == "two-cases" else 1) if held and self.fault != "empty" else 0
            complete = held and self.fault != "unreadable-inventory"
            read = count if complete and self.fault != "unreadable-piece" else 0
            known = read if self.fault not in ("no-case", "no-percent") else 0
            worst = min(62, self.percent) if self.fault == "two-cases" else self.percent if known else None
            pulls = bool(self.pressed.get(("trigger", "r")))
            return found | dict(spray_held=held, spray_self=self.self_way, spray_at=int(self.self_way),
                                spray_pulls=pulls, spray_fire=(self.fault != "silent" and pulls) or
                                (self.fault == "leaks-trigger" and self.self_way),
                                spray_pieces=count if complete else 0, spray_read=read, spray_cased=known, spray_worst=worst,
                                spray_load=dict(fresh=held, complete=complete, native_pieces=count if complete else None,
                                                cased_without_percent=read if self.fault == "no-percent" else 0,
                                                sample=(1 if self.fault == "stale" else int(self.time * 4) + 1) if held else 0,
                                                cohort=self.cohort if known else 0, tracked_percent=self.percent if known else None),
                                wrist_case=dict(frames=int(self.time * 90), shown=shown, left=self.fault != "right",
                                                percent=worst, rises=False, load=True))
        if words != ("gun",) or self.tool != 121:
            return found
        aims = bool(self.pressed.get(("grip", "r"))) and self.on and self.fault != "deaf"
        wants = aims and abs(self.hands[1][3]) > 90  # its yaw: back to him
        if not aims or wants == self.self_way or self.fault == "stuck":
            self.turned_at = None
        elif self.turned_at is None:
            self.turned_at = self.time
        elif self.time - self.turned_at > .4:
            self.self_way = wants
        return {"gun": found["gun"] | {"state": 4 if aims else 2, "spray_self": self.self_way}}


class Thumb(Player):
    """A mod that draws an upright fist with its thumb up. The faults: `flat` leaves the thumb down, `points` the index finger straight,
    `always` does it without the switch, `resting` also for a thumb on the controller, `leaning` for a hand that is not upright."""

    def __init__(self, fault=""):
        super().__init__()
        self.fault, self.on, self.feels = fault, True, set()

    def simulate(self, *lines):
        self.feels |= {side for side in "lr" if f"thumbrest {side} on" in lines}  # no controller says so before
        return super().simulate(*lines)

    def answer(self, *words, **kwargs):
        if words[:2] == ("set", "idea.thumbup"):
            self.on = words[2] == "1" or self.fault == "always"
        found = super().answer(*words, **kwargs)
        if words != ("arms",):
            return found
        for i, side in enumerate(("left", "right")):
            rests = self.pressed.get(("thumbrest", side[0])) and self.fault != "resting"
            leans = self.hands[i][4] < 53 and self.fault != "leaning"
            if not self.on or not self.pressed.get(("grip", side[0])) or rests or leans or side[0] not in self.feels:
                continue
            tips, wrist = found["written"]["fingertips"][side], found["written"]["joints"][f"{side}_wrist"]["model"]
            if self.fault != "points":
                tips["index"]["model"] = [wrist[0], wrist[1] + .08, wrist[2]]
            if self.fault != "flat":
                tips["thumb"]["model"] = [wrist[0], wrist[1] + .05, wrist[2] + .1]
        return found


class Tipped(PlacementPlayer):
    """The tips of a ladder in the hand, as src/core/tips.h has them. The faults: `never` come, `endless` stay, and `reads` that
    teach him."""

    def __init__(self, fault=""):
        super().__init__()
        self.offer_pages, self.fault, self.fit, self.took, self.drawn = [[109, 107]], fault, {"tips": 1., "tips_when": 1., "tips_seen": 5.}, None, 0

    def wait(self, seconds):
        super().wait(seconds)
        if self.tool != 107 or self.open:
            self.took = None if self.tool != 107 else self.took
            return
        self.took = self.time if self.took is None else self.took
        held = self.time - self.took
        if self.fault != "never" and self.fit["tips"] and (held < 15 or self.fault == "endless"):
            self.drawn += round(90 * seconds) + 1
        if held >= 2.5 and self.fault == "reads":
            self.fit["tips_seen"] = 1.

    def answer(self, *words, **kwargs):
        if words[:2] == ("panel", "set"):
            self.fit[words[2]] = float(words[3])
        if words[:1] == ("panel",):
            return {"ok": True, "fit": self.fit}
        said = super().answer(*words, **kwargs)
        return said | {"site_hint_frames": 7, "ride_hint_frames": self.drawn} if words == ("vr", "status") else said


WORLD = {"standing": Near, "sitewhy": Site, "ridefire": Rider, "signput": Signer, "toolsmore": Carrier, "sprayhand": Sprayer, "thumbup": Thumb, "worldtip": Tipped}
