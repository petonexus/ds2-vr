"""On to another scene in the middle of a trial, as a long session goes from place to place: what one place leaves behind meets the next."""
import time

import machine
import scenes


def in_the_way(stage):
    """What still keeps the game's load menu from being walked: VR, the mod's first person, or a page of the game. None when the way is free."""
    vr, view, (menu, clear) = stage.ask("vr", "status"), stage.ask("viewpoint", "status"), scenes.look(stage.ask)
    pages = scenes.pages_of(menu)
    free = not vr.get("on") and not vr.get("first_person") and view.get("flag") is not True and clear is True and pages == ()
    return None if free else f"VR {vr.get('on')}, first person {vr.get('first_person')}/{view.get('flag')}, free movement {clear}, pages {pages}"


def trip(stage, name, patience=15):
    """Out of VR, into the scene `name` through the game's own load menu, and back into both eyes. The runner takes the game home afterwards.
    A load that could not be checked still counts when both eyes come back: what it left on the card is there, and the note says what was not seen."""
    run = stage.folder.parents[1]
    copy = next((run / "profile/Documents").iterdir())
    stage.ask("vr", "off", patience=30)
    end = time.monotonic() + patience
    stage.pause(1)
    while seen := in_the_way(stage):
        if time.monotonic() > end:
            stage.broken(f"the way to {name} is not free {patience} s after VR: {seen}")
        stage.pause(.25)
    lost = None
    try:
        scenes.travel(scenes.load(run.parents[2], name), copy, stage.ask, lambda text: None, time.monotonic() + 150)
    except machine.Failed as why:
        lost = why
        stage.note(**{f"trip_{name}": str(why)})
    try:
        stage.eyes()
    except Exception:
        if lost:
            raise lost  # why the load failed says more than what came of it
        raise
