import sys

sys.path.insert(0, "tools")
from cargo_hands import LOOK, from_the_back  # noqa: E402


def trial(stage):
    """The left stick walks the cargo list that a held Y opens beside the carrier, with both hands down. Slope-2, with cargo on the back."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    from_the_back(stage)
    stage.hands()
    stage.head(*LOOK["carrier"])  # there the game offered the list, and beside a loose piece it offers only to carry it
    stage.pause(1.5)
    stage.look("offered")
    pages = None
    for hand in ("full", "empty"):
        stage.sim("btn y press 2600")
        end = stage.clock() + 5
        while not pages and stage.clock() < end:
            stage.pause(.1)
            now = stage.ask("menu")
            pages = now if now.get("depth") and now.get("ready") else None
        stage.note(**{hand + "_hand": pages})
        if pages:
            break
        stage.look("no-list-" + hand)
        stage.sim("grip r 0", "trigger r 0")
        stage.pause(2)
    if not pages:
        stage.broken("a held Y opened no list beside the carrier")
    stage.pause(1)
    stage.look("opened")
    pressed = []
    for turn, y in enumerate((-1, -1, 1)):
        stage.stick(0, y)
        stage.pause(.25)
        pressed.append(stage.ask("pad", "status")["buttons"] & 15)
        stage.stick(0, 0)
        stage.pause(.6)
        stage.look(f"step{turn}")
    stage.note(menu=stage.ask("menu"), pressed=pressed)
    stage.press("b")
    stage.until("the world back", lambda: not stage.ask("menu").get("depth"), 8)
    stage.expect(pressed == [2, 2, 1], f"the stick presses down, down and up in the list: {pressed}")
