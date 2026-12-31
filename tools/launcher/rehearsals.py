"""Editable, bilingual rehearsal sources and one marked copy per revision."""
import json
import re
from pathlib import Path

import machine
import run_files
import saves

SOURCES = Path(__file__).with_name("rehearsals")
FOLDER = "launcher-rehearsals"
LANGUAGES = ("en", "pt-BR")
REVIEWS = ("review-r48", "review-r47", "review-r46", "review-r45")


def catalog():
    plans = {}
    for path in sorted(SOURCES.glob("*.json")):
        if path.stem == "default" or not re.fullmatch(r"[a-z][a-z0-9-]{0,63}", path.stem):
            raise machine.Failed(f"invalid rehearsal name: {path.name}")
        raw = json.loads(path.read_text(encoding="utf-8-sig"))
        if (not isinstance(raw, dict) or type(raw.get("revision")) is not int or not 1 <= raw["revision"] < 2**31
                or type(raw.get("ready")) is not bool):
            raise machine.Failed(f"{path.name}: rehearsal needs a revision and ready status")
        scenes = raw.get("scenes")
        if not isinstance(scenes, list) or any(not isinstance(scene, str) or not scene for scene in scenes):
            raise machine.Failed(f"{path.name}: rehearsal needs a list of scene names")
        checklists = {language: run_files.check(raw.get(language)) for language in LANGUAGES}
        for sheet in checklists.values():
            if len(sheet["title"].encode("utf-8")) > 200 or any(
                    len(item["id"].encode("utf-8")) > 64 or len(item["text"].encode("utf-8")) > 200 for item in sheet["items"]):
                raise machine.Failed(f"{path.name}: the VR panel would truncate a title, step or ID")
        ids = [[item["id"] for item in sheet["items"]] for sheet in checklists.values()]
        if ids[0] != ids[1] or any(item["mark"] is not None for sheet in checklists.values() for item in sheet["items"]):
            raise machine.Failed(f"{path.name}: both languages need the same ordered IDs and empty starting marks")
        plans[path.stem] = {"id": path.stem, "revision": raw["revision"], "ready": raw["ready"], "scenes": scenes, **checklists}
    return plans


def folder(lab):
    root = lab.resolve() / FOLDER
    if root.resolve() != root:
        raise machine.Failed("the rehearsal folder points outside its own path")
    return root


def kept_path(lab, plan, legacy_language=None):
    directory = folder(lab) / plan["id"] / str(plan["revision"])
    if legacy_language:
        directory /= legacy_language
    path = directory / "checklist.json"
    if path.resolve() != path:
        raise machine.Failed("the rehearsal checklist points outside its own path")
    return path


def preview(lab, plans, language):
    result = []
    for plan in plans.values():
        path = kept_path(lab, plan)
        sheet = display(path, language) if path.is_file() else draft(lab, plan, language)
        result.append({key: plan[key] for key in ("id", "revision", "ready", "scenes")} | sheet)
    return result


def display(path, language):
    """The kept list in one language alone: that of the panel in the headset, which may not be the page's."""
    sheet = run_files.load(path)
    for part, key in ((sheet, "title"), *((item, "text") for item in sheet["items"])):
        translated = part.pop(f"{key}_pt_br", None)
        if language == "pt-BR" and translated:
            part[key] = translated
    return sheet


def reviewed(sheet, selection, reply):
    """Annotate the displayed copy only when this panel reports a matching review and verdict."""
    active = reply.get("rehearsal")
    revision = selection.get("revision")
    if (selection.get("id") not in REVIEWS or selection.get("language") or not isinstance(active, dict)
            or active.get("id") != selection["id"] or type(revision) is not int or revision <= 0
            or type(active.get("revision")) is not int or active["revision"] != revision):
        return sheet
    stamps = active.get("opening_marks")
    if not isinstance(stamps, list) or len(stamps) > len(sheet["items"]):
        return sheet
    marks = {item["id"]: item["mark"] for item in sheet["items"]}
    times = {}
    for row in stamps:
        if not isinstance(row, dict):
            return sheet
        key, mark, at = (row.get(k) for k in ("id", "mark", "at"))
        if (not isinstance(key, str) or key in times or mark not in ("ok", "not ok") or marks.get(key) != mark
                or not isinstance(at, str) or not re.fullmatch(r"(?:[01][0-9]|2[0-3]):[0-5][0-9]:[0-5][0-9]", at)):
            return sheet
        times[key] = at
    return dict(sheet, review_revision=revision, items=[
        dict(item, marked_at=times[item["id"]]) if item["id"] in times else item for item in sheet["items"]])


def draft(lab, plan, language):
    """Import marks from the previous per-language format on first use of the bilingual revision."""
    saved = []
    for legacy in LANGUAGES:
        path = kept_path(lab, plan, legacy)
        if path.is_file():
            saved.append((path.stat().st_mtime_ns, legacy, run_files.load(path)))
    marks = {item["id"]: item["mark"] for _, _, sheet in sorted(saved) for item in sheet["items"] if item["mark"]}
    return {"title": plan[language]["title"], "items": [
        {**item, "mark": marks.get(item["id"])} for item in plan[language]["items"]]}


def bilingual(english, portuguese):
    return {"title": english["title"], "title_pt_br": portuguese["title"],
            "items": [{**item, "text_pt_br": other["text"]}
                      for item, other in zip(english["items"], portuguese["items"], strict=True)]}


def keep(lab, plan):
    """Initialize once. The native panel writes marks to one file regardless of the chosen language."""
    path = kept_path(lab, plan)
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.is_file():
        run_files.load(path)
    else:
        sheet = bilingual(draft(lab, plan, "en"), plan["pt-BR"])
        saves.write_atomic(path, json.dumps(sheet, ensure_ascii=False, indent=2))
    return path


def mark_review(lab, data):
    """The launcher holds the switch lock. A stale page cannot overwrite a different verdict."""
    # A page opened before the R46 update can still post an R45 mark.
    key = data.get("plan", "review-r45")
    if (key not in REVIEWS or set(data) - {"plan"} != {"revision", "item", "previous", "mark"} or type(data["revision"]) is not int
            or data["previous"] not in run_files.MARKS or data["mark"] not in run_files.MARKS):
        return False
    plan = catalog().get(key)
    if not plan or not plan["ready"] or plan["revision"] != data["revision"]:
        return False
    ids = [item["id"] for item in plan["en"]["items"]]
    if data["item"] not in ids:
        return False
    path = keep(lab, plan)
    raw = json.loads(path.read_text(encoding="utf-8-sig"))
    items = run_files.check(raw)["items"]
    index = ids.index(data["item"])
    if [item["id"] for item in items] != ids or items[index]["mark"] != data["previous"]:
        return False
    raw["items"][index]["mark"] = data["mark"]
    saves.write_atomic(path, json.dumps(raw, ensure_ascii=False, indent=2))
    return True


def manifest(lab):
    path = folder(lab) / "active.json"
    if path.resolve() != path:
        raise machine.Failed("the active rehearsal points outside its own path")
    return path


def catalog_path(lab, selected):
    path = folder(lab) / (f"catalog-{selected}.json" if selected else "catalog.json")
    if path.resolve() != path:
        raise machine.Failed("the rehearsal catalog points outside its own path")
    return path


def switch_lock(lab):
    path = folder(lab) / "switch.lock"
    if path.resolve() != path:
        raise machine.Failed("the rehearsal lock points outside its own path")
    return path


def prepare_catalog(lab, plans, selected):
    """Keep one marked file per ready recipe and create the visor's index under the same root."""
    choices = []
    for plan in plans.values():
        if plan["ready"]:
            keep(lab, plan)
            choices.append({key: plan[key] for key in ("id", "revision")})
    if not choices:
        return None
    path = catalog_path(lab, selected)
    saves.write_atomic(path, json.dumps({"selected": selected, "plans": choices}, indent=2))
    return path


def choice(reply):
    selected = reply.get("rehearsal")
    if not isinstance(selected, dict):
        return None
    key, revision = selected.get("id"), selected.get("revision")
    if isinstance(key, str) and re.fullmatch(r"[a-z][a-z0-9-]*", key) and type(revision) is int and 0 < revision < 2**31:
        return {"id": key, "revision": revision}
    return None


def loaded(lab, child):
    """Only a sheet installed by this launcher for this exact Windows process."""
    path = manifest(lab)
    if not child or not path.is_file():
        return None
    active = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(active, dict) or active.get("child") != child:
        return None
    key, revision, language = (active.get(field) for field in ("id", "revision", "language"))
    if (not isinstance(key, str) or not re.fullmatch(r"[a-z][a-z0-9-]*", key)
            or type(revision) is not int or revision < 1 or (language is not None and language not in LANGUAGES)):
        return None
    return active
