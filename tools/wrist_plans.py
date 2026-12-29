"""The catalog trial uses only its own evidence folder for marked rehearsal files."""
import json
import re
import sys
from contextlib import contextmanager

from launcher import rehearsals
from wrist_locale import capture_rehearsal, cleanup, click, show


def profile_checklist(stage):
    run, evidence = stage.sim_folder.resolve(), stage.folder.resolve()
    local = run / "profile/AppData/Local"
    checklist = local / "ds2vr/checklist.json"
    if (evidence.parent != run / "trials" or not re.fullmatch(r"\d+-wristplans", evidence.name)
            or not local.is_dir() or checklist.resolve() != checklist):
        stage.broken("wristplans needs private trial evidence and a private profile")
    return checklist


def contents(path):
    return path.read_bytes() if path.is_file() else None


@contextmanager
def private_catalog(stage):
    ordinary = profile_checklist(stage)
    runtime = stage.ask("simulator")
    if runtime.get("ok") is not True or runtime.get("headset"):
        stage.broken("wristplans needs the private simulator runtime")
    panel = lambda *words: stage.ask("panel", *words)
    original = panel()
    if (original.get("language") not in rehearsals.LANGUAGES or original.get("open")
            or original.get("temporary_list") or original.get("rehearsals")):
        stage.broken("wristplans needs the closed VR panel before a catalog is loaded")
    recipes = rehearsals.catalog()
    ready = [recipe for recipe in recipes.values() if recipe["ready"]]
    if len(ready) < 2:
        stage.broken("wristplans needs two or more ready recipes")
    before = contents(ordinary)
    lab = stage.folder.resolve()
    catalog = rehearsals.prepare_catalog(lab, recipes, ready[0]["id"])
    requested = False
    try:
        requested = True
        stage.expect(panel("list", "rehearsals", str(catalog)).get("ok") is True,
                     "the visor loads the catalog prepared in the trial evidence")
        now = panel()
        stage.expect(now.get("rehearsals") == len(ready) and (now.get("rehearsal") or {}).get("id") == ready[0]["id"],
                     "all ready recipes and the initial preselection reach the visor")
        stage.note(ready_rehearsals=len(ready), ready_steps=sum(len(recipe["en"]["items"]) for recipe in ready))
        yield panel, ready, original
        stage.expect(contents(ordinary) == before, "the ordinary private checklist is unchanged byte for byte")
    finally:
        interrupted = sys.exc_info()[0] is not None
        failed = []
        if requested:
            try:
                if panel().get("rehearsals") and not panel("rehearsal", "default").get("ok"):
                    failed.append("ordinary checklist selection")
            except Exception:
                failed.append("ordinary checklist selection")
        failed += cleanup(stage, panel, original, False)
        try:
            if contents(ordinary) != before:
                failed.append("ordinary checklist bytes")
        except OSError:
            failed.append("ordinary checklist bytes")
        stage.note(wrist_plans_cleanup=failed)
        if failed and not interrupted:
            stage.broken("could not restore " + ", ".join(failed))


def open_run(stage, panel):
    stage.press("menu")
    stage.until("the VR panel opens", lambda: panel().get("open"), 3)
    run_tab(stage, panel)


def run_tab(stage, panel):
    click(panel, stage, "tab.run")
    stage.until("the Run tab is open in VR", lambda: panel().get("tab") == "run", 3)


def choose(stage, panel, index, recipe, *, scan=False):
    click(panel, stage, "rehearsals.toggle")
    stage.until("the native rehearsal picker opens", lambda: panel("where", "rehearsal.0").get("full"), 3)
    name = f"rehearsal.{index}"
    if scan:
        stage.expect(not panel("where", name).get("at"), "the last rehearsal begins below the viewport")
        for row in range(index + 1):
            show(panel, stage, f"rehearsal.{row}")
        stage.expect(panel("where", "rehearsals.toggle").get("full"), "the picker control remains on-screen after scrolling")
        capture_rehearsal(stage, "plans-picker", "bottom")
    click(panel, stage, name)

    def selected():
        now = panel()
        active = now.get("rehearsal")
        wanted = active is None if recipe is None else (active or {}).get("id") == recipe["id"]
        return now if now.get("open") and now.get("tab") == "run" and wanted else False

    return stage.until("the selected rehearsal opens while the VR panel stays open", selected, 3)


def check_recipe(stage, now, recipe, language, marks):
    expected = recipe[language]
    sheet = now.get("list") or {}
    stage.expect(now.get("language") == language and sheet.get("title") == expected["title"]
                 and sheet.get("items") == len(expected["items"]), "the entire selected rehearsal uses the current VR language")
    stage.expect(sheet.get("marked") == marks, "the selected rehearsal has its own kept result")


def inspect_sheets(stage, panel, recipes, language, *, last_marked):
    shown = {}
    stage.note(**{"rows_" + language: shown})
    for index, recipe in enumerate(recipes, 1):
        active = choose(stage, panel, index, recipe)
        check_recipe(stage, active, recipe, language, int(last_marked and index == len(recipes)))
        key = recipe["id"]
        shown[key] = 0
        for row in range(len(recipe[language]["items"])):
            show(panel, stage, f"check.{row}")
            shown[key] += 1
        if key in ("clarity", "tools", "construction", "delivery"):
            capture_rehearsal(stage, f"{key}-{language}", "bottom")
    stage.expect(len(shown) == len(recipes), "each rehearsal has its own scrollable rows")


def mark_last(stage, panel, recipe, language):
    check_recipe(stage, panel(), recipe, language, 0)
    last = len(recipe[language]["items"]) - 1
    show(panel, stage, f"check.{last}")
    click(panel, stage, f"check.{last}.ok")
    path = rehearsals.kept_path(stage.folder.resolve(), recipe)

    def written():
        data = json.loads(path.read_text(encoding="utf-8"))
        return data["items"][last].get("mark") == "ok"

    stage.until("the last step writes its mark to the trial checklist", written, 3)
