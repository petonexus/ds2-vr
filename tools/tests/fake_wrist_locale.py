"""A fake VR panel and wrist for the localization trial."""
from fake_player import Panel, Player
from fake_wrist import visible


class LocalePanel(Panel):
    def __init__(self, player):
        super().__init__(player)
        self.language = "en"
        self.selected = None
        self.offset = 0
        self.ignore_language = False
        self.cut_last = False
        self.data = {"title": "Prior sheet", "items": [{"text": "Prior check", "mark": "ok"}]}

    def items(self):
        shown = super().items()
        if self.open and self.tab == "settings" and self.group == 3:
            shown.update({f"language.{direction}": [x, 1.2, self.PLANE]
                          for direction, x in (("less", -0.25), ("more", 0.25))})
        if self.open and self.tab == "run":
            for row in range(len(self.data["items"])):
                if self.offset <= row < self.offset + 4:
                    shown[f"check.{row}"] = shown[f"check.{row}.ok"]
                else:
                    del shown[f"check.{row}.ok"], shown[f"check.{row}.not_ok"]
        return shown

    def act(self, name):
        if name.startswith("language."):
            if not self.ignore_language:
                self.language = "pt-BR" if name.endswith("more") else "en"
        else:
            super().act(name)
            if name.startswith("tab."):
                self.offset = 0

    def answer(self, words):
        if words[:2] == ("list", "temporary"):
            self.selected = self.file, self.data
            return super().answer(("list", words[2]))
        if words == ("list", "restore"):
            if self.selected is None:
                return {"ok": False}
            self.file, self.data = self.selected
            self.selected = None
            return {"ok": True}
        if words[:2] == ("set", "ui_language"):
            self.language = "pt-BR" if words[2] == "1" else "en"
            return {"ok": True}
        answer = super().answer(words)
        if not words:
            answer["language"] = self.language
            answer["temporary_list"] = self.selected is not None
            if self.language == "pt-BR" and "title_pt_br" in self.data:
                answer["list"]["title"] = self.data["title_pt_br"]
        if words[:1] == ("where",) and answer["ok"]:
            name = words[1]
            last = "check." + str(len(self.data["items"]) - 1)
            answer.update(name=name, full=not self.cut_last or name != last)
        return answer


class LocalePlayer(Player):
    def __init__(self):
        super().__init__()
        self.panel = LocalePanel(self)
        self.stale_reads = False
        self.has_orders = True
        self.panel_layer = True

    def stick(self, x, y, side="l"):
        if side == "r" and y < 0 and self.panel.tab == "run":
            self.panel.offset += 1
        super().stick(x, y, side)

    def picture(self, name, count=1, full=False):
        frame = super().picture(name, count, full)
        if name.startswith("rehearsal-"):
            frame["layers"] = [{"type": "quad", "sizeM": [1.25, .78125]}] if self.panel_layer else []
        return frame

    def answer(self, *words):
        result = super().answer(*words)
        if words != ("vr", "status") or not visible(self)[1] or self.panel.open:
            return result
        clock = int(10_000 + self.time * 1000) + self.vital_frames
        reading = 10_000 if self.stale_reads else clock - 1
        language = self.panel.language
        result["last_vitals"] = {"blood": 100, "stamina": 87, "breath": None}
        result["wrist_monitor"].update(
            last_monitor={"language": language, "read_tick_ms": reading, "submitted_tick_ms": clock},
            last_details={"language": language, "orders_read_tick_ms": reading, "cargo_read_tick_ms": reading,
                          "submitted_tick_ms": clock, "actions": int(self.has_orders),
                          "destinations": int(self.has_orders), "goal": True,
                          "backpack": 5, "capacity_kg": 120.5, "weight_kg": 45.2,
                          "warning_at_kg": 45.2, "weight_state": 1})
        return result
