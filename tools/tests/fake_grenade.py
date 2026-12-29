from fake_equipment_catalog import EquipmentCatalogPlayer


class GrenadePlayer(EquipmentCatalogPlayer):
    def __init__(self):
        super().__init__()
        self.catalog["items"][-1].update(model=78, category=2, kind="grenade", hand_grenade=True,
                                         grenade_stock={"loaded": 4, "reserve": 2},
                                         stored_grenade_stock={"loaded": 4, "reserve": 2})
        self.catalog["rows"][-1].update(model=78, category=2, equip_offered=True)
        self.gear_open = False
        self.gear_page = 0
        self.bad_cancel = False
        self.hydrate_on_draw = False
        self.create_on_equip = False
        self.launches_per_pull = self.consumed_per_pull = 1
        self.native = {"ok": True, "calls": 0, "created": 0}

    def place(self, *args, **kwargs):
        super().place(*args, **kwargs)
        if self.hands[0][3] != -90 and self.gear_open:
            if self.bad_cancel and self.gear_page:
                self.catalog["selected"] = 10
            self.gear_open = False

    def stick(self, x, y, side="l"):
        if side == "r" and self.hands[0][3] == -90:
            fist = max(self.pressed.get((part, "r"), 0) for part in ("grip", "trigger"))
            if y > .5 and not self.gear_open and fist < .2:  # a closed right hand opens no wheel
                self.gear_open = True
                self.gear_page = 0
        else:
            super().stick(x, y, side)

    def presses(self, button, ms=250):
        if button == "x" and self.gear_open:
            self.gear_page += 1
        elif button == "y":
            self.catalog["selected"] = 0 if self.catalog["selected"] else 10
            if self.catalog["selected"] and self.create_on_equip:
                self.native = {"ok": True, "calls": 1, "created": 1}
        else:
            super().presses(button, ms)

    def simulate(self, *lines):
        super().simulate(*lines)
        if "trigger r 1" in lines and self.catalog["selected"] and self.pressed.get(("trigger", "l")):
            n = self.launches_per_pull
            if n:
                self.catalog["items"][-1]["grenade_stock"]["loaded"] -= self.consumed_per_pull
                self.native = {"ok": True, "calls": self.native["calls"] + n, "created": self.native["created"] + n,
                               "last": {"model": 78, "tick": int(self.time * 1000), "start": [1, 2, 3], "velocity": [1, 4, 2]}}

    def answer(self, *words, patience=20):
        if words == ("gun", "equipment"):
            row = {"open": self.gear_open}
            if self.gear_open:
                row.update(tab="weapons", page=self.gear_page, more=not self.gear_page, models=[78] if self.gear_page else [80])
            return row
        if words == ("gun",):
            state = 4 if self.pressed.get(("trigger", "l")) else 2
            return {"gun": {"id": 78, "kind": "grenade", "state": state} if self.catalog["selected"] else None}
        if words == ("arms", "equipment") and self.hydrate_on_draw:
            answer = {**self.catalog, "items": [dict(item) for item in self.catalog["items"]]}
            item = answer["items"][-1]
            item["stored_grenade_stock"] = {"loaded": 4, "reserve": 2}
            if not self.catalog["selected"]:
                item["grenade_stock"] = {"loaded": 0, "reserve": 0}
            return answer
        if words == ("arms", "grenade"):
            return self.native
        return super().answer(*words, patience=patience)
