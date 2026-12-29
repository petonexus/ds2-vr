from fake_player import Player


class EquipmentCatalogPlayer(Player):
    def __init__(self):
        super().__init__()
        self.catalog = {
            "ok": True, "coverage": "complete", "selected": 0, "remembered": 4, "row_count": 10,
            "items": [{"slot": i + 1, "model": 80 + i, "category": 4 if not i else 51,
                       "detail": 31 if not i else 39, "kind": "unknown"} for i in range(10)],
            "rows": [{"row": i, "slot": i + 1, "model": 80 + i, "category": 4 if not i else 51,
                      "mapped": True, "equip_offered": not i} for i in range(10)]
        }

    def answer(self, *words, patience=20):
        if words == ("arms", "inputs"):
            return {"ok": True, "action": 1, "offers": []}
        if words == ("arms", "zipline"):
            return {"ok": True, "active": False}
        if words == ("vitals",):
            return {"ok": True, "stamina": {"value": 80, "max": 100}}
        if words == ("gun", "equipment", "builders"):
            return {"ok": False, "why": "builder inventory unavailable"}
        if words == ("arms", "equipment"):
            return self.catalog
        return super().answer(*words, patience=patience)
