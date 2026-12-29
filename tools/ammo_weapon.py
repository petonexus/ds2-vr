"""Choose a separate native magazine on the trial copy using only offered wheel input."""


class AmmoWeapon:
    def __init__(self, stage):
        self.stage = stage
        self.original = None
        self.candidates = []
        stage.note(magazine_candidates=self.candidates)

    def current(self, old=None):
        deadline = self.stage.clock() + 4
        while self.stage.clock() < deadline:
            choice = self.stage.ask("gun", "slot")
            if choice.get("available") is True and choice.get("state") == 2:
                if old is None or old["slot"] != choice["slot"]:
                    return choice
            self.stage.pause(.08)
        return None

    def cycle(self, old):
        self.stage.sim("grip l 1")
        self.stage.pause(.35)
        self.stage.sim("btn y press 170")
        self.stage.pause(.55)
        self.stage.sim("grip l 0")
        return self.current(old)

    def offered(self):
        self.original = self.current()
        if self.original is None:
            self.stage.unknown("no confirmed original slot to restore after cycling the weapon wheel")
        self.stage.note(original_gun=self.original)
        choice, seen = self.original, set()
        while choice and choice["slot"] not in seen:
            seen.add(choice["slot"])
            yield choice
            choice = self.cycle(choice)

    def find(self, model, kind):
        for choice in self.offered():
            if choice["model"] == model and choice["kind"] == kind:
                self.stage.note(offered_weapon=choice)
                return choice
        self.stage.unknown(f"model {model} is not offered as {kind} in this copy")

    def select(self, discover):
        for choice in self.offered():
            ammo = self.stage.ask("gun", "ammo")
            candidate = {"choice": choice, "ammo": ammo}
            self.candidates.append(candidate)
            if (choice["kind"] in ("pistol", "long") and ammo.get("available") is True
                    and ammo.get("model") == choice["model"] and ammo.get("state") == 2
                    and ammo.get("consumes_rounds") is True and ammo.get("consumes_reserve") is True
                    and ammo.get("loaded", 0) > 0 and ammo.get("reserve", 0) >= ammo["capacity"] - ammo["loaded"] + 2):
                if True in ammo.get("magazine_slots", []):
                    self.stage.note(magazine_gun=choice)
                    return
                if (choice["kind"] == "long" and ammo.get("magazine_count") == 0
                        and ammo.get("magazine_slots") == [False, False]
                        and ammo["reserve"] >= ammo["capacity"] - ammo["loaded"] + 3
                        and discover(candidate)):
                    self.stage.note(magazine_gun=choice)
                    return
        self.stage.unknown("none of the observed offered slots has a confirmed original magazine through ready or native reload with usable stock")

    def restore(self):
        if self.original is None:
            return
        choice, seen = self.current(), set()
        while choice and choice["slot"] != self.original["slot"] and choice["slot"] not in seen:
            seen.add(choice["slot"])
            choice = self.cycle(choice)
        if not choice or (choice["slot"], choice["model"]) != (self.original["slot"], self.original["model"]):
            self.stage.broken("could not restore the exact original offered weapon slot")
        self.stage.note(restored_gun=choice)
