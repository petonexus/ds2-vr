"""The survey: every manual save of a backup visited once in one open game, to choose scenes from (see scenes.py)."""
import json
import re
from pathlib import Path

import machine
import saves
import scenes


def candidates(lab, backup="latest"):
    """Every manual save of a backup as a scene that is not recorded: the survey's list."""
    store = Path(lab) / "saves"
    with scenes.readable():
        backup, manifest = saves.intact(store, backup)
    found = []
    for entry in manifest["files"]:
        match = re.fullmatch(r"manualsave(\d+)\.dat", entry["path"].rpartition("/")[2])
        if match:
            stored = scenes.Stored(entry["path"], entry["sha256"], entry["size"], entry["mtime_ns"])
            found.append((int(match[1]), scenes.Scene(f"manualsave{match[1]}", (entry["path"],), "not yet sorted", (stored,),
                                                backup, store=store)))
    return [scene for _, scene in sorted(found, key=lambda item: item[0])]


def survey(lab, go, look_at, recover, backup="latest"):
    """Go through the manual saves of a backup once, newest first, in one open game. `go(scene)` takes the game to the
    scene and returns how (the answer of `switch`), `look_at(scene)` returns what was seen, such as {"picture": "path"},
    and `recover()` brings the game back to free movement after a failure (`leave`). Each result goes into
    <lab>/scenes/survey.json as soon as it is known, and a second run skips what is there. A save that cannot be reached
    is recorded with the reason; if the game cannot be brought back to free movement the survey stops with that reason.
    Run it only with Marco's OK for the open game."""
    path = scenes.folder(lab) / "survey.json"
    try:
        rows = json.loads(path.read_text(encoding="utf-8"))["rows"] if path.exists() else []
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise machine.Failed(f"{path} cannot be read: {error}") from error
    done = {row["scene"] for row in rows}
    for scene in sorted(candidates(lab, backup), key=lambda scene: -scene.files[0].mtime_ns):
        if scene.name in done:
            continue
        row, stuck = {"scene": scene.name, "save": scene.saves[0], "backup": scene.backup}, None
        try:
            row["entered"] = go(scene)
            row.update(look_at(scene))
        except machine.Failed as failure:
            row["failed"] = str(failure)
            try:
                recover()
            except machine.Failed as lost:
                stuck = lost
        row["when"] = saves.stamp().isoformat(timespec="seconds")
        rows.append(row)
        scenes.folder(lab).mkdir(parents=True, exist_ok=True)
        saves.write_atomic(path, json.dumps({"format": 1, "rows": rows}, indent=1))
        if stuck:
            raise machine.Failed(f"survey stopped at {scene.name}: {row['failed']}; and the game is not back in free "
                                 f"movement: {stuck}")
    return rows
