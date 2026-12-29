import sys

sys.path.insert(0, "tools")
import gate_trial as gate  # noqa: E402
import menus_trial as menus  # noqa: E402

PLACES = (.2, .3), (.2, .45), (.2, .6), (.7, .4)  # parts of the window, across and down


def trial(stage):
    """Whether an item of the game's cargo page lights up under a mouse that the mod makes up, with the controller still the last device. Scene slope."""
    rows = []
    stage.note(rows=rows, answer="not answered")
    gate.flat(stage)
    try:
        if not gate.open_page(stage, "cargo"):
            stage.unknown("the cargo page did not open")
        menus.screen(stage)
        before = stage.ask("menu", "mouse")
        stage.note(before=before)
        for name in ("rest-1", "rest-2"):
            stage.pause(.7)
            stage.picture(name, full=True)
        quiet = gate.differs(stage, "rest-1", "rest-2")
        for turn, (x, y) in enumerate(PLACES):
            rows.append(menus.point(stage, f"point-{turn}", x, y))
        over = [row for row in rows if row["over"]]
        lit = [row for row in over if row["changed"] > max(3 * quiet, quiet + .002)]
        asked = any(row["pointed"] for row in rows)
        answer = "lights" if lit else "over, but nothing lights" if over else "nothing under it" if asked else "the menus never ask"
        stage.note(quiet=quiet, answer=answer)
        stage.expect(all(row["pad_used"] and not row["mouse_used"] for row in rows), "the controller stays the last device")
        if quiet >= gate.QUIET:
            stage.unknown("the page moves too much by itself")
    finally:
        stage.ask("menu", "point", "off")
        gate.flat(stage)
        gate.close(stage)
        gate.headset(stage)
