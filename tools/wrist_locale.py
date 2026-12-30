"""Change the language from within the panel and reread both physical wrist layers."""
import json
import math
import sys
from contextlib import contextmanager

from launcher import rehearsals

WATCH = (-0.05, 1.25, -0.3, -90, 0, 135)
PALM_UP = (*WATCH[:5], -45)
PANEL_WIDTH = 1.25  # metres: kMetres of src/ds2/panel.cpp


def nudge(stage, x, y):
    stage.stick(x, y, "r")
    stage.pause(.10)
    stage.stick(0, 0, "r")
    stage.pause(.08)


def show(panel, stage, name):
    def on_screen():
        at = panel("where", name)
        return at if at.get("full") else None

    for _ in range(48):
        if at := on_screen():
            return at
        nudge(stage, 0, -1)
    stage.expect(False, f"the entire checklist row or control {name} can be scrolled into view")


def click(panel, stage, name):
    show(panel, stage, name)
    aimed_at = None

    def aimed():
        nonlocal aimed_at
        where = panel("where", name)
        if where.get("full") and where.get("at"):
            if where["at"] != aimed_at:
                aimed_at = where["at"]
                stage.point(aimed_at)
            return panel().get("hovered") == where.get("name")
        return False

    stage.until(f"aim at {name} inside the panel", aimed, 3)
    stage.sim("trigger r 1")
    stage.pause(0.13)
    stage.sim("trigger r 0")


def language_from_panel(panel, stage, language):
    if panel().get("tab") != "settings":
        click(panel, stage, "tab.settings")
        stage.until("the Settings tab in VR", lambda: panel().get("tab") == "settings", 3)
    if panel().get("language") != language:
        portuguese = language == "pt-BR"
        nudge(stage, 1 if portuguese else -1, 0)
        word = "language.more" if portuguese else "language.less"
        click(panel, stage, "group.3")
        stage.until("the group of settings with the language", lambda: panel("where", word).get("at"), 3)
        click(panel, stage, word)
        stage.until("the VR language row changes the preference", lambda: panel().get("language") == language, 3)


def fresh_sample(sample, previous, language, *read_fields):
    if not sample or sample.get("language") != language:
        return False
    submitted = sample.get("submitted_tick_ms")
    if type(submitted) is not int or submitted <= previous.get("submitted_tick_ms", 0):
        return False
    return all(type(read := sample.get(field)) is int and previous.get(field, 0) < read <= submitted
               and submitted - read <= 1000 for field in read_fields)


def submitted_quads(frame, *widths):
    return all(any(layer["type"] == "quad" and abs(layer["sizeM"][0] - width) < .01
                   for layer in frame.get("layers", ())) for width in widths)


def capture_rehearsal(stage, label, position):
    frame = stage.picture(f"rehearsal-{label}-{position}", full=True)
    stage.expect(submitted_quads(frame, PANEL_WIDTH), f"the compositor submits the rehearsal in {label} at the {position}")


def wrist(stage, language, label, previous):
    stage.head()
    stage.hands(left=PALM_UP)
    stage.pause(.3)
    stage.hands(left=WATCH)
    stage.head(yaw=27, pitch=-54)

    def monitor():
        status = stage.ask("vr", "status")
        sample = status.get("wrist_monitor", {}).get("last_monitor")
        values = status.get("last_vitals") or {}
        if (fresh_sample(sample, previous.get("monitor", {}), language, "read_tick_ms")
                and any(type(values.get(key)) is int and 0 <= values[key] <= 100 for key in ("blood", "stamina", "breath"))):
            return {**sample, "vitals": values}
        return False

    alive = stage.until(f"fresh native monitor read submitted in {language}", monitor, 6)

    def details():
        sample = stage.ask("vr", "status").get("wrist_monitor", {}).get("last_details")
        return sample if fresh_sample(sample, previous.get("details", {}), language,
                                      "orders_read_tick_ms", "cargo_read_tick_ms") else False

    shown = stage.until(f"fresh order and cargo reads submitted in {language}", details, 6)
    stage.expect(submitted_quads(stage.picture(f"wrist-locale-{label}", full=True), .08, .567),
                 f"the physical monitor and orders/cargo panel are submitted together in {language}")
    return {"monitor": alive, "details": shown}


def cleanup(stage, panel, prior, temporary):
    failed = []

    def restore_language():
        if panel().get("language") != prior["language"]:
            panel("set", "ui_language", "1" if prior["language"] == "pt-BR" else "0")
        return panel().get("language") == prior["language"]

    def restore_list():
        if temporary:
            panel("list", "restore")
        now = panel()
        return not now.get("temporary_list") and now.get("list") == prior.get("list")

    for name, undo in (("language", restore_language), ("checklist", restore_list),
                       ("panel", lambda: panel("close").get("ok")), ("trigger", lambda: stage.sim("trigger r 0") is not False),
                       ("stick", lambda: stage.stick(0, 0, "r") is not False), ("head", lambda: stage.head() is not False),
                       ("hands", lambda: stage.hands() is not False)):
        try:
            if not undo():
                failed.append(name)
        except Exception:
            failed.append(name)
    return failed


@contextmanager
def temporary_rehearsal(stage):
    panel = lambda *words: stage.ask("panel", *words)
    prior = panel()
    if prior.get("language") not in rehearsals.LANGUAGES or prior.get("open") or prior.get("temporary_list"):
        stage.broken("the trial needs a ready, closed VR panel without a temporary checklist")
    plans = rehearsals.catalog()

    def sheet(language):
        primary, extra = (plans[key][language] for key in ("wrist", "clarity"))
        return {"title": primary["title"], "items": primary["items"] + extra["items"]}

    fixture = rehearsals.bilingual(sheet("en"), sheet("pt-BR"))
    path = stage.folder.resolve() / "checklist.json"
    path.write_text(json.dumps(fixture, ensure_ascii=False), encoding="utf-8")
    requested = False
    try:
        stage.until("both eyes", lambda: stage.ask("vr", "status").get("state") == stage.ready, 30)
        requested = True
        stage.expect(panel("list", "temporary", str(path)).get("ok") is True,
                     "the panel takes a separate temporary rehearsal")
        yield panel, fixture, path
    finally:
        interrupted = sys.exc_info()[0] is not None
        failed = cleanup(stage, panel, prior, requested)
        stage.note(wrist_locale_cleanup=failed)
        if failed and not interrupted:
            stage.broken("could not restore " + ", ".join(failed))


def rehearse(stage, panel, sheet, path, label, language, mark=None, marked=0):
    stage.head()
    stage.hands()
    stage.press("menu")
    stage.until("the VR panel opens", lambda: panel().get("open"), 3)
    language_from_panel(panel, stage, language)
    click(panel, stage, "tab.run")
    stage.until("the Run tab is open", lambda: panel().get("tab") == "run", 3)
    live = panel()
    header = live.get("list") or {}
    title = sheet["title_pt_br"] if language == "pt-BR" else sheet["title"]
    stage.expect(header.get("title") == title and header.get("items") == len(sheet["items"]),
                 f"the loaded rehearsal renders its {language} title and all items")
    stage.expect(header.get("marked") == marked, "existing marks survive the in-panel language change")
    stage.until("the Run tab layer reaches both eyes", lambda: panel().get("frames", 0) > live["frames"], 3)
    capture_rehearsal(stage, label, "top")
    for index in range(len(sheet["items"])):
        for control in (f"check.{index}", f"check.{index}.ok", f"check.{index}.not_ok"):
            show(panel, stage, control)
    if mark:
        last = len(sheet["items"]) - 1
        button = "ok" if mark == "ok" else "not_ok"
        click(panel, stage, f"check.{last}.{button}")

        def changed():
            kept = json.loads(path.read_text(encoding="utf-8"))
            return kept["items"][last]["mark"] == mark and kept.get("title_pt_br") == sheet["title_pt_br"]

        stage.until("the last item keeps its mark and both translations on disk", changed, 3)
    capture_rehearsal(stage, label, "bottom")
    stage.press("b")
    stage.until("B closes the VR panel", lambda: not panel().get("open"), 3)


def confirm_native_sources(stage, observed):
    fields = ("goal", "actions", "destinations", "backpack", "left", "right", "weight_kg", "capacity_kg",
              "warning_at_kg", "weight_state")
    baseline = None
    for sample in observed.values():
        details = sample["details"]
        if type(details.get("actions")) is not int or details["actions"] <= 0:
            stage.unknown("the private scene supplies no revealed order on the submitted wrist page")
        if type(details.get("destinations")) is not int or details["destinations"] <= 0:
            stage.unknown("the submitted wrist page has no revealed order destination")
        if not (any(type(details.get(key)) is int and details[key] >= 0 for key in ("backpack", "left", "right"))
                and all(type(details.get(key)) in (int, float) and math.isfinite(details[key]) and details[key] >= 0
                        for key in ("weight_kg", "capacity_kg"))):
            stage.unknown("the private scene supplies no confirmed volume, weight and capacity together")
        current = tuple(details.get(field) for field in fields)
        if baseline is not None and current != baseline:
            stage.unknown("the reported order or cargo values changed between language samples")
        baseline = current
    stage.expect(baseline is not None, "fresh wrist layers in both languages report matching order counts and cargo values")
