def flag(held, n):
    return int(held["flags"].split()[n // 32], 16) >> (n % 32) & 1  # bit n % 32 of word n // 32


def settle(stage, *lines):
    """Presses these, a pause after each, and says what the hands hold and how far (9 for none) a free piece lies from the right hand."""
    for line in lines:
        stage.sim(line)
        stage.pause(2.5)
    now = stage.ask("arms")
    if not ((now.get("cargo") or {}).get("ready") and now.get("held")):
        stage.broken("not on foot, or the game's hands are not as this build has them")
    return now["held"], 9 if (near := now["cargo"]["right"]["nearest"]) is None else near


def ready(held, near):
    """Both hands empty and a free piece within a step of the right one."""
    return near <= 2 and not (held["cargo_left"] or held["cargo_right"])


def trial(stage):
    """A tap of A takes a free piece that lies in front of the player in first person and opens no menu, on foot with cargo on the back."""
    for turn in range(3):
        held, near = settle(stage)
        if not ready(held, near):  # none lies there: the back gives one, and the right hand puts it down after a close and an open
            stage.ask("arms", "drop")
            held, near = settle(stage, "grip r 1", "input clear")
        if not ready(held, near):
            stage.broken(f"no free piece within a step of two empty hands, and none came off the back ({near} m, {held})")
        if not turn:
            stage.look("near")
        stage.sim("btn a press 300")  # a tap: held on, the game would open the cargo menu instead
        stage.pause(4)
        after, far = settle(stage)
        menu = stage.ask("menu")
        if not menu.get("known"):
            stage.unknown(f"the mod cannot read the game's menus: {menu}")
        stage.expect(not menu.get("pages"), f"no menu opens: {menu}")
        stage.expect(far > 2, f"the piece has left the floor: {far:.1f} m from the hand")
        stage.expect(not (after["cargo_left"] or after["cargo_right"]), f"both hands are empty, A takes it onto the back: {after}")
        seen = [flag(hands, n) for hands in (held, after) for n in (197, 198)]
        stage.expect(seen == [1, 1, 0, 0], f"PICKUP_READY, right then left, goes from 1 1 to 0 0: {seen}")
