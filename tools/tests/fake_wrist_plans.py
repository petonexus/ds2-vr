"""The panel catalog protocol and a clipped viewport for the stage rehearsal tests."""
import json
from pathlib import Path

from launcher import rehearsals
from fake_wrist_locale import LocalePanel, LocalePlayer


class RehearsalPanel(LocalePanel):
    def __init__(self, player, ordinary):
        super().__init__(player)
        self.file = ordinary
        self.default = ordinary, self.data
        self.choices = []
        self.plan = None
        self.picking = self.hide_last = self.drop_result = False

    def items(self):
        shown = super().items()
        if self.open and self.tab == "run" and self.choices:
            shown["rehearsals.toggle"] = [.65, 1.95, self.PLANE]
            if self.picking:
                shown = {key: value for key, value in shown.items() if not key.startswith("check.")}
                count = len(self.choices) + int(not self.hide_last)
                for i in range(self.offset, min(self.offset + 4, count)):
                    shown[f"rehearsal.{i}"] = [.15, 1.75 - .12 * (i - self.offset), self.PLANE]
        return shown

    def act(self, name):
        if name == "rehearsals.toggle":
            self.picking = not self.picking
            self.offset = 0
        elif name.startswith("rehearsal."):
            self.pick(int(name.split(".")[1]))
        else:
            super().act(name)

    def pick(self, index):
        self.picking = False
        self.offset = 0
        if index == 0:
            self.file, self.data = self.default
            self.plan = None
        else:
            self.plan = self.choices[index - 1]
            self.file = rehearsals.kept_path(self.root, self.plan)
            self.data = json.loads(self.file.read_text(encoding="utf-8"))
            if self.drop_result:
                self.data["items"][-1]["mark"] = None
        return {"ok": True}

    def answer(self, words):
        if words[:2] == ("list", "rehearsals"):
            catalog = Path(words[2])
            index = json.loads(catalog.read_text(encoding="utf-8"))
            self.root = catalog.parent.parent
            self.choices = index["plans"]
            selected = next((i + 1 for i, plan in enumerate(self.choices) if plan["id"] == index.get("selected")), 0)
            return self.pick(selected)
        if words == ("rehearsal", "default"):
            return self.pick(0)
        answer = super().answer(words)
        if not words:
            answer.update(rehearsals=len(self.choices), rehearsal=self.plan)
        return answer


class RehearsalPlayer(LocalePlayer):
    def __init__(self):
        super().__init__()
        self.stage.sim_folder = self.stage.folder / "run"
        self.stage.folder = self.stage.sim_folder / "trials/001-wristplans"
        self.stage.folder.mkdir(parents=True)
        self.ordinary = self.stage.sim_folder / "profile/AppData/Local/ds2vr/checklist.json"
        self.ordinary.parent.mkdir(parents=True)
        self.panel = RehearsalPanel(self, self.ordinary)
        self.runtime = {"ok": True}
        self.ordinary.write_text(json.dumps(self.panel.data), encoding="utf-8")

    def answer(self, *words):
        if words == ("simulator",):
            return self.runtime
        return super().answer(*words)
