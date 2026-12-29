"""The files of a headset run, both in the log folder the mod reads, %LOCALAPPDATA%\\ds2vr: checklist.json, what to test in this
opening (the mod writes the player's marks back into it), and fit.json, the player's own settings, written whenever he changes
one.

The lab keeps both between runs. A headset session puts them into its private profile before the game starts, and takes the
marked checklist and the changed fit out again once the game has closed.
"""
import json
import math
import re
import shutil
from pathlib import Path

import machine
import saves
from launcher.fit import LEARNED

MOST = 40
MARKS = (None, "ok", "not ok")
MORE = ("text_pt_br", "do", "do_pt_br", "see", "see_pt_br")  # its other language, what to press, and what should come of it
FILES = ("checklist.json", "fit.json")
TITLES = ("title", "title_pt_br")
BUILT = ("src/", "cmake/", "CMakeLists.txt", "CMakePresets.json")  # what a build of the mod is made from
SIGNED = re.compile(r" \[[0-9a-f]{8}\+?\]$")


def sign(root):
    """Which build an opening from this checkout is: its commit, with a + when what it is built from has changes since. A headset opening builds
    the checkout itself. Empty for a checkout without Git."""
    import bench_data  # another piece of the bench
    found = bench_data.revision(Path(root))
    if not re.fullmatch("[0-9a-f]{40}", found["commit"] or ""):
        return ""
    return found["commit"][:8] + ("+" if any(name.startswith(BUILT) for name in found["files"]) else "")


def signed(data, build):
    """The list with the build at the end of its title. Every checkout shows the same list, so its own title does not tell them apart."""
    return data | {key: f"{data[key]} [{build}]" for key in TITLES if build and says(data, key)}


def says(data, key):
    """Whether there is something to read under this key. A blank translation is none: the mod and the launcher then show the English."""
    return isinstance(data.get(key), str) and bool(data[key].strip())


def unsigned(data):
    """The list as the lab keeps it, with no build in its titles."""
    return data | {key: SIGNED.sub("", data[key]) for key in TITLES if says(data, key)}


def check(data):
    """The checklist as it is kept, with every mark written out, or machine.Failed saying what the mod could not read."""
    if not isinstance(data, dict) or not isinstance(data.get("title"), str) or not data["title"].strip():
        raise machine.Failed("a checklist is an object with a title")
    if data.get("title_pt_br") is not None and not isinstance(data["title_pt_br"], str):
        raise machine.Failed("title_pt_br must be a text")
    items = data.get("items")
    if not isinstance(items, list) or not 1 <= len(items) <= MOST:
        raise machine.Failed(f"a checklist has 1 to {MOST} items")
    seen = set()
    for number, item in enumerate(items, 1):
        if not (isinstance(item, dict) and all(isinstance(item.get(key), str) and item[key].strip() for key in ("id", "text"))
                and item.get("mark") in MARKS):
            raise machine.Failed(f"item {number} needs an id, a text and a mark that is null, ok or not ok")
        if item["id"] in seen:
            raise machine.Failed(f"two items have the id {item['id']}")
        if any(item.get(key) is not None and not isinstance(item[key], str) for key in MORE):
            raise machine.Failed(f"item {number}: {', '.join(MORE)} must be texts")
        art = item.get("art") or []
        if not isinstance(art, list) or len(art) > 3 or not all(isinstance(name, str) for name in art):
            raise machine.Failed(f"item {number}: art names three drawings at the most")
        seen.add(item["id"])
    return {key: data[key] for key in TITLES if says(data, key)} | {"items": [
        {"id": item["id"], "text": item["text"], "mark": item.get("mark")} | {key: item[key] for key in MORE if says(item, key)}
        | ({"art": item["art"]} if item.get("art") else {}) for item in items]}


def load(path):
    """A checklist file, checked."""
    try:
        return check(json.loads(Path(path).read_text(encoding="utf-8-sig")))
    except OSError as problem:
        raise machine.Failed(f"cannot read {path}: {problem}") from problem
    except ValueError as problem:
        raise machine.Failed(f"{path} is not valid JSON: {problem}") from problem


def command(lab, *words):
    """game checklist <file> keeps that list for the next opening in the headset; without a file it shows the one kept."""
    kept = Path(lab) / "checklist.json"
    if len(words) > 1:
        raise machine.Failed("game checklist [file]")
    if not words:
        if not kept.is_file():
            raise machine.Failed("no checklist is kept yet: game checklist <file> keeps one")
        return load(kept)
    data = load(words[0])
    saves.write_atomic(kept, json.dumps(data, indent=2))
    return {"ok": True, "title": data["title"], "items": len(data["items"])}


def numbers(values):
    return all(type(value) in (int, float) and math.isfinite(value) for value in values)


def whole_fit(data):
    """Whether this is what the mod writes (Fit::Json in src/core/fit.cpp): numbers, and by name the times and the day of each tip that he has learned."""
    if not isinstance(data, dict):
        return False
    learned = data.get(LEARNED, {})
    return (numbers(value for key, value in data.items() if key != LEARNED) and isinstance(learned, dict) and
            all(isinstance(use, list) and len(use) == 2 and numbers(use) for use in learned.values()))


class Progress:
    """Mirror edits from the private copy. Compare to the last accepted snapshot, including explicit clears."""

    def __init__(self, path, initial):
        self.path = path
        self.previous = initial

    def sync(self, current):
        current = unsigned(current)
        if self.previous == current or current["title"] != self.previous["title"]:
            return
        try:
            raw = json.loads(self.path.read_text(encoding="utf-8-sig"))
            kept = check(raw)
            if kept["title"] != current["title"]:
                return
            before = {item["id"]: item for item in self.previous["items"]}
            after = {item["id"]: item for item in current["items"]}
            changed = False
            for item, own in zip(kept["items"], raw["items"]):
                new = after.get(item["id"])
                # Keep a newly assigned task or a mark changed outside this opening.
                if (new and before.get(item["id"]) == item and all(new.get(key) == item.get(key) for key in ("text", "text_pt_br"))
                        and new["mark"] != item["mark"]):
                    own["mark"] = new["mark"]
                    changed = True
            if changed:  # only the marks: the title and the translations stay as the lab wrote them
                saves.write_atomic(self.path, json.dumps(raw, ensure_ascii=False, indent=2))
            self.previous = current
        except (OSError, machine.Failed, ValueError) as problem:
            # Do not advance the snapshot. The next observation or the close will retry.
            print(f"could not keep the checklist marks for the next opening: {problem}", flush=True)


def bring_in(lab, folder, build=""):
    """Put the two files the lab keeps into the folder the mod reads, the list with the `build` in its title. A file that cannot be
    copied is told and not fatal: the test goes on without it."""
    progress = None
    for name in FILES:
        source = Path(lab) / name
        if source.is_file():
            try:
                Path(folder).mkdir(parents=True, exist_ok=True)
                copy = Path(folder) / name
                shutil.copyfile(source, copy)
                if name == "checklist.json":
                    progress = Progress(source, load(copy))
                    if build:
                        saves.write_atomic(copy, json.dumps(signed(json.loads(copy.read_text(encoding="utf-8-sig")), build), ensure_ascii=False, indent=2))
            except (OSError, machine.Failed) as problem:
                print(f"could not bring {name} into the game's log folder: {problem}", flush=True)
    return progress


def take_out(lab, run, folder, progress=None):
    """Keep the last valid marks and fit between runs. Archive the run copy independently of either write."""
    folder = Path(folder)
    if progress is not None:
        try:
            progress.sync(load(folder / "checklist.json"))
        except machine.Failed as problem:
            print(f"keeping the previous checklist marks: {problem}", flush=True)
    try:
        if (folder / "checklist.json").is_file():
            shutil.copyfile(folder / "checklist.json", Path(run) / "checklist.json")
    except OSError as problem:
        print(f"could not keep the marked checklist: {problem}", flush=True)
    try:
        if (folder / "fit.json").is_file():
            text = (folder / "fit.json").read_text(encoding="utf-8")
            if not whole_fit(json.loads(text)):
                raise ValueError("it holds something else than the mod's numbers and learned tips")
            saves.write_atomic(Path(lab) / "fit.json", text)
    except (OSError, ValueError) as problem:
        print(f"the lab keeps the fit it had: the one the game left is not whole ({problem})", flush=True)
