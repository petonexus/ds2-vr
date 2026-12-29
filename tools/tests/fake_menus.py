"""A game with a load in the wrong order, a structure to like, and a cargo page that lights up under the mouse."""
from PIL import Image

from fake_gates import GatePlayer

ITEMS = [(.1, .25, .5, .35), (.1, .4, .5, .5)]  # of the page: left, top, right, bottom


class MenusPlayer(GatePlayer):
    """`fault`, for the load: "none" no function in this game, "lost" a piece that vanishes, "arm" one that leaves the arm, "sorted" a load in
    order, "stubborn" one that never gets there, "busy" hands that are never free. For the like: "alone" no structure, "asleep" a step
    that does not run, "again" one that offers the same structure for ever, "late" a wish that comes to nothing. For the page: "blind"
    no mouse to read, "never" menus that do not ask, "dark" items that do not light up, "empty" no item, "keys" a mouse that stays."""

    def __init__(self, fault=None):
        super().__init__(fault)
        self.values = {}
        self.slots = {"back": ["1", "2", "3"] if fault == "sorted" else ["3", "1", "2"], "left": ["7"], "right": []}
        self.counts = {"done": 0, "in_order": 0, "refused": 0}
        self.like = {"looks": 0, "given": 0, "lost": 0}
        self.liked = False
        self.mouse, self.until, self.tests, self.pointed = None, 0, 0, 0

    def ask(self, *words, patience=20):
        head, *rest = words
        if head == "set":
            self.values[rest[0]] = float(rest[1])
            return {"ok": True}
        if words == ("arms",):
            on = self.values.get("cargo.settle") == 1 and self.fault != "none"
            return {"ok": True, "cargo": {"ready": True, "settle": {"on": on, "spoiled": self.fault == "lost" and self.counts["done"] > 0, "last": None, **self.counts}}}
        if words == ("arms", "cargo"):
            return {"ok": True, **{name: list(ids) for name, ids in self.slots.items()}}
        if words == ("arms", "settle"):
            return self.settles()
        if head == "like":
            return self.likes(rest[0])
        if head == "menu" and rest:
            return self.points(*rest)
        reply = super().ask(*words, patience=patience)
        return {**reply, "first_person": self.shown == "eyes"} if words[:2] == ("vr", "status") else reply

    def settles(self):
        order = sorted(self.slots["back"])
        done = order != self.slots["back"] or self.fault == "stubborn"
        self.counts["refused" if self.fault == "busy" else "done" if done else "in_order"] += 1
        if self.fault != "busy":
            self.slots["back"] = order[1:] if self.fault == "lost" else order
        if self.fault == "arm":
            self.slots["back"], self.slots["left"] = [*order, "7"], []
        return {"ok": True}

    def likes(self, word):
        on = self.values.get("like.thumb") == 1
        self.like["looks"] += on and self.fault != "asleep"
        offered = on and self.fault != "alone" and (not self.liked or self.fault == "again")
        taken = word == "ask" and offered
        if taken:
            self.like["lost" if self.fault == "late" else "given"] += 1
            self.liked = True
        return {"ok": True, "on": on, "offered": offered, "taken": taken, "things": 0 if self.fault == "alone" else 1, "nearest": 2.0, **self.like}

    def under(self):
        if self.mouse is None or self.time > self.until or self.fault in ("never", "empty"):
            return None
        return next((item for item in ITEMS if item[0] <= self.mouse[0] <= item[2] and item[1] <= self.mouse[1] <= item[3]), None)

    def points(self, word, *place):
        if self.fault == "blind" or not self.pages:
            return {"ok": False, "why": "the menus' mouse cannot be read"}
        if place == ("off",):
            self.mouse = None
        elif word == "point":
            self.mouse, self.until = tuple(map(float, place)), self.time + 3
        elif self.mouse and self.fault != "never":
            self.tests, self.pointed = self.tests + 9, self.pointed + 9
        item, keys = self.under(), self.fault == "keys" and self.pointed > 0
        return {"ok": True, "tests": self.tests, "pointed": self.pointed, "at": [0, 0], "present": False, "mouse_used": keys, "pad_used": not keys,
                "over": int(item is not None), "first": ITEMS.index(item) + 1 if item else 0}

    def picture(self, name, count=1, full=False):
        reply = super().picture(name, count, full)
        item = self.under()
        if item and self.fault != "dark":
            with Image.open(self.stage.folder / f"{name}_left.png") as old:
                new = old.copy()
            new.paste(220, tuple(int(part * 64) for part in item))
            new.save(self.stage.folder / f"{name}_left.png")
        return reply
