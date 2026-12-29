"""A stand-in game that draws one eye of a pair at a time, or both while a comparison asks for them."""
from pathlib import Path
from unittest import mock

import one_eye_opening
import picture_whole
import relief_look
import whole_cost
from fake_player import Panel
from fake_versus import VersusPlayer


class OneEyePlayer(VersusPlayer):
    STARTS = {"own.single": 1, "own.step": 1, "own.field": 0, "own.across": 0, "own.light": 1, "own.rain": 1, "own.sky": 0, "own.fill": 0, "own.room": 1, "own.empty": 1, "own.near": 0, "own.glow": 1, "own.steps": 1, "own.leaps": 1, "own.yield": 1, "own.each": 0, "own.arms": 2}  # what `get` says of a build

    heeds = 1  # whether own.near does anything

    def __init__(self, whole=1.0, chosen=True):
        super().__init__(own=True)
        self.whole, self.chosen, self.single, self.ones, self.counted = whole, chosen, 1, 0, 0
        self.wide, self.narrow = 0, False  # tiles that own.across asks for, and whether DLSS refuses that
        self.uncounted = False  # pairs with both eyes that no reason was told for
        self.restless, self.quick = False, 0  # whether a right hand that rests before him counts as quick, and the pairs with both eyes for a hand
        self.near, self.hand_up, self.rested = 0, False, 0  # own.near as a trial set it, whether a right hand rests before him, and the pairs with both eyes for that
        self.limbs = {"arms": 0, "body": 0, "p95_px": 1.}  # what it says of the moves of his arms, or None for a build without it
        self.watches, self.raised = True, False  # whether it draws both eyes while a hand is up, and whether one is

    def pictures(self, capture, tag, failures, count):
        assert count <= 32, "the simulator refuses it: finite capture requires 1..32 pairs"
        return super().pictures(capture, tag, failures, count)

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("hand r to grip"): self.count(super().answer("vr", "status")["pairs"]); self.hand_up = float(line.split()[5]) > 1.2
            if line.startswith(("hand l to grip", "hand l grip pose", *["hand r to grip"] * self.restless)): self.count(super().answer("vr", "status")["pairs"]); self.raised = float(line.split()[5]) > 1.2
        super().simulate(*lines)

    def count(self, pairs):
        hand, new, self.counted = self.watches and self.raised, pairs - self.counted, pairs
        rests = self.near and self.hand_up and not hand
        self.ones, self.quick, self.rested = self.ones + (self.single and not hand and not rests) * new, self.quick + (self.single and hand) * new, self.rested + (self.single and rests) * new

    def simulator(self):
        return {**super().simulator(), "recommendedViews": [{"width": 2064, "height": 2208}] * 2}

    def answer(self, *words, patience=20):
        if words == ("get",): return {"ok": True, "values": dict(self.STARTS)}
        if words[:2] == ("set", "own.single"):
            self.single = min(1, int(words[2]))
            return {"ok": True}
        if words[:2] == ("set", "own.near"): self.count(super().answer("vr", "status")["pairs"]); self.near = int(words[2]) * self.heeds
        if words[:2] == ("set", "own.across"):
            self.wide = float(words[2])
            return {"ok": True}
        found = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            self.count(found["pairs"])
            found |= {"one_eye": self.chosen, "one_eye_single": self.ones, "one_eye_both": found["pairs"] - self.ones,
                      "one_eye_whys": {"not asked for": 0 if self.uncounted else found["pairs"] - self.ones - self.quick - self.rested, "a quick hand in view": self.quick, "an arm in view": self.rested},
                      "one_eye_made": round(self.whole * found["pairs"]), "one_eye_wide": 0 if self.narrow else round(1792 * self.wide)}
            if self.limbs: found["one_eye_limbs"] = {"seen": found["pairs"], "points": found["pairs"], "asked": found["pairs"], **self.limbs}
        return found


class OneEyeSharePlayer(OneEyePlayer):
    """Draws one eye larger by itself. A fast look around has both eyes, at 80 %. `stuck`: nothing is found."""
    def __init__(self, stuck=False):
        super().__init__()
        self.stuck, self.free, self.found, self.fast = stuck, True, 80, False

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("head pose"): self.fast = float(line.split()[5]) > 1
        super().simulate(*lines)

    def answer(self, *words, patience=20):
        if words[:2] == ("vr", "share"):
            self.free, self.found = words[2] == "auto", 80
            return {"ok": True}
        found = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            if self.free and not self.stuck: self.found = min(100, self.found + .5)
            if self.fast: self.ones -= 1
            found |= {"one_eye_single": self.ones, "one_eye_both": found["pairs"] - self.ones, "eye_percent": 80 if self.fast else self.found, "eye_share": {"found": self.free}}
        return found


class FormsPlayer(OneEyePlayer):
    """Changes the form of its picture when asked. `stuck`: it stays with both eyes. `keeps`: megabytes that a change leaves behind.
    `takes`: those of the larger eyes."""
    percent, fixed = 80, None  # the size drawn, and one that nobody can change

    def __init__(self, stuck=False, keeps=0, takes=0):
        super().__init__()
        self.takes, self.stuck, self.keeps, self.form, self.middles, self.changes, self.single, self.waits = takes, stuck, keeps, 4, 0, 0, 0, False

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "picture.form"):
            if not self.stuck: self.form = int(words[2])
            self.single, self.changes, self.waits = self.form == 2, self.changes + 1, True
            return {"ok": True}
        if words == ("vr", "status") and self.waits: self.waits, self.time = False, self.time + 1  # what is waited for has come when it is asked for
        if words[:2] == ("vr", "share"): self.percent = self.fixed or (80 if words[2] == "auto" else int(words[2])); return {"ok": True}
        before, found = self.counted, super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            self.middles += found["pairs"] - before
            found |= {"eye_percent": self.percent, "picture_form": {0: "today", 2: "one_eye", 3: "whole", 4: "sharp"}[self.form], "own_middles": self.middles, "own_middle": {2: "made: what each eye is shown, 2688 x 3024", 3: "made: the whole eye, 2688 x 3024"}.get(self.form, "made"), "game_memory": {"used_mb": 9000 + self.keeps * self.changes + (self.takes if self.form == 3 else 0)}}
        return found


class GlitchPlayer(FormsPlayer):
    """Keeps what it was asked to set. `dims`: values of own.glow with which the sun is small for one eye. `acts`: whether own.glow does anything.
    `ovals`: the ways whose sun is narrow for one eye."""
    dims, acts, ovals = {"0"}, True, {"across1"}

    def __init__(self):
        super().__init__()
        self.told, self.gave, self.refresh = [], 0, 90  # and how often an arm at rest gave way

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("refresh "): self.refresh = int(line.split()[1])
        super().simulate(*lines)

    def suns(self, pictures):
        """98 pixels with both eyes and 18 with one, as in run S037. The kind changes in the middle."""
        name = Path((found := list(pictures))[0].filename).name
        small = 18 if name[4] in self.dims else 98
        return [small if "_turn" not in name and (i < len(found) // 2) == ("_both_" in name) else 98 for i in range(len(found))]

    def shapes(self, pictures):
        """Narrower by a fifth while one wide eye is drawn, as in run S122."""
        name = Path((found := list(pictures))[0].filename).name
        return [.8 if any(way in name for way in self.ovals) and (i >= len(found) // 2) == ("_one_" in name) else 1 for i in range(len(found))]

    def answer(self, *words, patience=20):
        if words[0] == "set": self.told.append(words[1:])
        found = super().answer(*words, patience=patience)
        if words == ("vr", "status"): return found | {"one_eye_yields": self.gave, "display_period_ns": 1e9 / self.refresh}
        return found | {"glow_told": super().answer("vr", "status")["pairs"] if self.acts else 0} if words == ("post",) else found


class OpeningPlayer(FormsPlayer):
    """One eye from the start, on a card whose loads take `load` MB and whose larger eyes keep 600 for good. `slow`: the pace after a load."""
    def __init__(self, load=300, stays=False):
        super().__init__()
        self.load, self.stays, self.others, self.loads, self.forms, self.folder = load, stays, 0, 0, set(), self.stage.folder
        self.patch = mock.patch.multiple(one_eye_opening, trip=self.trip, gpu_meter=mock.Mock(meter=mock.Mock(read=lambda: {"used_mb": 16100 - self.room()})))

    def trip(self, _, __): self.loads += 1

    def room(self): return 2600 - self.load * self.loads - 600 * (3 in self.forms)

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "card.others"): self.others = int(words[2]); return {"ok": True}
        self.forms.add(self.form)
        busy = self.others > 50 and not self.stays
        self.single = self.form == 2 and not busy
        found = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            found |= {"one_eye": self.single, "picture_whole": {"free_mb": self.room(), "needs_mb": 900}, "texture_store": {"most_mb": 3500}, "game_memory": {"over_budget": 0, "crowded": busy}}
        return found


class WeighedPlayer(FormsPlayer):
    """With the card's own clock: 20 ms a pair with the crisper middle, and `more` with the larger eyes, of which the lean passes save `saves`."""
    def __init__(self, more=.5, saves=0, **others):
        super().__init__(**others)
        self.more, self.saves, self.lean, self.ran, self.weighed, self.folder = more, saves, 0, 0, 0, self.stage.folder
        self.patch = mock.patch.object(whole_cost, "CardTime", lambda: mock.Mock(read=self.weigh))

    def weigh(self):
        pairs = round(self.time * self.PAIRS)
        self.ran, self.weighed = self.ran + (pairs - self.weighed) * (20 + (self.more - self.saves * self.lean if self.form == 3 else 0)), pairs
        return {(self.stage.state().get("pid"), 0, "3D"): self.ran * 1e4}, 0, 0

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "picture.lean"):
            self.weigh()
            self.lean = int(words[2])
            return {"ok": True}
        return super().answer(*words, patience=patience)


class FullCardPlayer(FormsPlayer):
    """Beside a program that takes the card's memory. `asks`: what a visit after the first needs; the rule before issue 180 asked for as much as the first. `leaves`: MB
    that stay behind when the larger eyes go. `goes`: whether they go at all.
    `falls`: how much faster what the game may still take falls than the card fills, about 1.9 on 25 December 2026."""
    def __init__(self, asks=1100, falls=1, leaves=0, goes=True):
        super().__init__()
        self.asks, self.falls, self.held, self.fillers, self.folder = asks, falls, False, {}, self.stage.folder
        self.leaves, self.goes, self.on, self.left = leaves, goes, False, 0
        self.patch = mock.patch.multiple(picture_whole, os=mock.Mock(environ={"DS2VR_TRIAL_FILL": "x"}), subprocess=mock.Mock(Popen=self.fill, DEVNULL=None),
                                         gpu_meter=mock.Mock(meter=mock.Mock(read=lambda: {"used_mb": 12900 + sum(self.fillers.values())})))

    def fill(self, words, **__):
        one = object()
        self.fillers[one] = int(words[1])
        return mock.Mock(kill=lambda: self.fillers.pop(one, None))

    def answer(self, *words, patience=20):
        found = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            free, needs = 3200 - int(self.falls * sum(self.fillers.values())), self.asks if self.held else 1700
            on = self.form == 3 and (free >= (900 if self.on else needs) or (self.on and not self.goes))
            self.left = 0 if self.form != 3 else self.left + self.leaves * (self.on and not on)
            self.held, self.on = self.held or on, on
            found |= {"own_middle": "made: the whole eye" if on else "made", "game_memory": {"used_mb": 9000 + self.left}, "picture_whole": {"asked": self.form == 3, "on": on, "refused": self.form == 3 and not on,
                      "why": "too little of the card is free" if self.form == 3 and not on else "", "free_mb": free, "needs_mb": needs, "held_by_dlss": self.held}}
        return found


class BesidePlayer(FormsPlayer):
    """Draws about 30 pairs a second as the mod asks for them, or past 151 Hz as fast as its card can: `needs` ms, 2 more at 100 %, and `gives` less with the switch.
    `way`: the switch that does it. `lacks`: what this game does not do or tell: `pairs`, when each came; `larger`, the larger eyes stay;
    `free`, a fast headset lets the pairs go; `card`, it is what they wait for."""
    def __init__(self, needs=20, gives=1.5, way="own.beside", lacks=""):
        super().__init__()
        self.lacks, self.way = lacks, way
        self.needs, self.gives, self.beside, self.refresh, self.done, self.told, self.asks = needs, gives, 0, 90, 0.0, 0.0, 0

    def limit(self):
        return self.refresh / max(2, round(self.refresh / 30)) if self.refresh <= 151 or self.lacks == "free" else 0

    def pace(self):
        card = 1000 / (self.needs + 5 * (self.form == 3) + (0 if self.lacks == "card" else (self.percent - 80) / 10) - self.gives * self.beside)
        return min(self.limit() or card, card)

    def goes(self):
        """All pairs up to now, at the pace that held since it was last asked."""
        new = (self.time - self.told) * self.pace()
        self.done, self.told = self.done + new, self.time
        self.PAIRS = self.done / self.time if self.time else 0

    def tells(self, pairs):
        """What a trial reads to know what holds the pairs, and when each came."""
        return {"pair_limit_hz": round(self.limit()),
                "pair_load": {} if self.lacks == "pairs" else {"last_pair": pairs, "last_pairs": [[1e6 / self.pace(), 1, 1, 1]] * min(pairs, 64)},
                **({"own_middle": "made"} if self.lacks == "larger" and self.time > 60 else {})}

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("refresh "): self.goes(); self.refresh = int(line.split()[1])
        super().simulate(*(line for line in lines if not line.startswith("refresh ")))

    def answer(self, *words, patience=20):
        if words == ("vr", "status") and self.asks:  # the second time it is asked after a change, new pictures are there
            self.asks -= 1
            self.time += not self.asks
        self.goes()
        if words[:2] == ("set", self.way):
            self.beside, self.asks = int(words[2]), 2
            return {"ok": True}
        found = super().answer(*words, patience=patience)
        return found | self.tells(found["pairs"]) if words == ("vr", "status") else found


class ComparePanel(Panel):
    """With the group that compares the forms, its strip and that of the render scale. `deaf`: the stick changes nothing. `wide`: a click on the scale leaves
    the panel as it is, as it did before 25 December 2026."""
    comparing = scaling = deaf = wide = False

    def items(self):
        if not self.open or self.tab != "settings": return super().items()
        if self.scaling: return {name: [x, 1.2, self.PLANE] for name, x in (("setting.6.less", -.3), ("setting.6.more", .3), ("compare.back", .45))}
        if self.comparing: return {f"compare.{name}": [x, 1.2, self.PLANE] for name, x in (("previous", -.3), ("next", .3), ("best", 0), ("back", .45))}
        found = super().items() | {"group.4": [-.45, 1.35, self.PLANE]}
        return found | ({"compare.start": [0, 1.4, self.PLANE]} if self.group == 4 else {})

    def act(self, name):
        if name == "compare.start": self.comparing = True
        else: super().act(name)
        if name.startswith("setting.6.") and not self.wide: self.comparing = self.scaling = True

    def answer(self, words):
        found = super().answer(words)
        return found if words else found | {"comparing": self.open and self.comparing}


class StripPlayer(FormsPlayer):
    """Goes to the next form when the right stick goes out while the strip is on view."""
    def __init__(self, deaf=False, wide=False):
        super().__init__()
        self.panel = ComparePanel(self)
        self.panel.deaf, self.panel.wide = deaf, wide

    def stick(self, x, y, side="l"):
        super().stick(x, y, side)
        if side != "r" or not x or not self.panel.comparing or self.panel.deaf: return
        if self.panel.scaling: self.panel.act("setting.6.more" if x > 0 else "setting.6.less")
        else:
            forms = [4, 3, 2]  # kPictureForms of ds2/picture_form.h
            self.form = forms[(forms.index(self.form) + (1 if x > 0 else -1)) % 3]

    def presses(self, button, ms=250):
        if button == "b" and self.panel.comparing: self.panel.comparing = self.panel.scaling = False
        else: super().presses(button, ms)


class ChangePlayer(FormsPlayer):
    """Draws both eyes while a hand is quick. `deaf`: it does not see the hand."""
    def __init__(self, deaf=False):
        super().__init__()
        self.deaf = deaf

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("hand r grip pose"):
                self.count(OneEyePlayer.answer(self, "vr", "status")["pairs"])
                quick = abs(float(line.split()[4]) - .12) > .001 and not self.deaf
                self.single = self.form == 2 and not quick
        super().simulate(*lines)


class ReliefPlayer(FormsPlayer):
    """Both are too much at 104 refreshes a second; at 90 they only just fit, so both stay but do not
    come back, as in run S020; at 80 there is room. `strong`: the card has time for both at any rate. `sticks`: both do not come back. `restless`: a change each second. `dims`: what a change leaves of the sun. On a board, as in
    open-ground: both eyes are asked for by that, but with own.single 2."""
    def __init__(self, strong=False, sticks=False, restless_=False, dims=1., dark=False):
        super().__init__()
        self.strong, self.sticks, self.changes_all, self.dims, self.on, self.hz, self.one, self.reliefs, self.since, self.fits, self.seen, self.dark = strong, sticks, restless_, dims, 0, 90, False, 0, 0, 0, 0, dark
        self.rides_too = 1

    def simulate(self, *lines):
        for line in lines:
            if line.startswith("refresh "): self.hz = int(line.split()[1]); self.since = self.time
        super().simulate(*lines)

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "own.relief"): self.on, self.one, self.since = int(words[2]), False, self.time; return {"ok": True}
        if words[:2] == ("set", "own.single"): self.rides_too = int(words[2]); return {"ok": True}
        found = super().answer(*words, patience=patience)
        if words == ("get",): return {"ok": True, "values": found["values"] | {"own.relief": 0, "own.single": 1}}
        if words != ("vr", "status"): return found
        if self.rides_too != 2: return found | {"one_eye_single": 0, "one_eye_both": found["pairs"], "one_eye_whys": {"riding": found["pairs"]}}
        waits = 2 if self.hz == 104 else 6
        wants = self.hz == 104 and not self.strong or self.one and (self.sticks or self.hz == 90)
        if self.on and self.time - self.since > waits and (wants != self.one or self.changes_all and self.time - self.since > waits + 1): self.one, self.reliefs, self.since = not self.one, self.reliefs + 1, self.time
        new, self.seen = found["pairs"] - self.seen, found["pairs"]
        self.fits += new * (self.on and not self.one)
        return found | {"one_eye_reliefs": self.reliefs, "one_eye_single": found["pairs"] - self.fits, "one_eye_both": self.fits, "one_eye_whys": {relief_look.FITS: self.fits}}

    def suns(self, pictures):
        """The change is in the middle of the row."""
        count = len(list(pictures))
        return [0 if self.dark else 98 * (self.dims if i == count // 2 else 1) for i in range(count)]

    def run_trial(self, script):
        with mock.patch.multiple(relief_look, suns=self.suns, sharpness=lambda pictures: [1.] * len(list(pictures))): script(self.stage)
