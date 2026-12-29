import sys

sys.path.insert(0, "tools")
import gate_trial as gate  # noqa: E402
import menus_trial as menus  # noqa: E402


def trial(stage):
    """The game's own order for the pieces on his back, asked by the mod: none is lost, the arms stay, and a second time finds it in order. Slope-2."""
    stage.context["restore_private_scene"] = True  # the order of the load stays in the scene
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    menus.switch(stage, "cargo.settle", 1)
    stage.hands()
    try:
        ready = lambda: (stage.ask("arms").get("cargo") or {}).get("ready") and menus.settle(stage).get("on")
        if not gate.comes(stage, ready, 5):
            stage.unknown(f"the switch, the game's function or the cargo hands are not there: {menus.settle(stage)}")
        before = menus.load(stage)
        stage.note(before=before, answer="not answered")
        stage.look("before")
        first = menus.ask_to_settle(stage)
        after = menus.load(stage)
        stage.note(first=first, after=after)
        stage.look("after")
        stage.expect(not first["spoiled"], f"the mod found a piece missing: {first}")
        for slot in ("back", "left", "right"):
            stage.expect(sorted(before[slot]) == sorted(after[slot]), f"the same pieces on {slot}: {before[slot]} became {after[slot]}")
        stage.expect(before["left"] == after["left"] and before["right"] == after["right"], "what hangs on his arms stays as it was")
        second = menus.ask_to_settle(stage)
        stage.note(second=second, answer="moved" if first["last"] == "done" else "in order already")
        stage.expect(second["last"] == "in_order" and menus.load(stage) == after, f"the second time finds nothing to do: {second}")
        if first["last"] != "done":
            stage.unknown("this load was in order from the start, so nothing was seen to move")
    finally:
        menus.switch(stage, "cargo.settle", 0)
