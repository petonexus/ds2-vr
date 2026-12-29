from drink_trial import from_wheel
from placement_trial import LADDER_MODELS, ToolWheel


def trial(stage):
    """X on a ladder in the wheel of tools puts the packed ladder into the open right hand, and that hand throws it away.
    Then the canteen of the wheel goes to the mouth. Scene slope-2."""
    wheel = ToolWheel(stage)
    wheel.ready()
    if wheel.held() or any((stage.ask("arms").get("held") or {}).get(f"cargo_{side}") for side in ("left", "right")):
        stage.broken("start on foot with empty hands and a ladder on the back")
    held = lambda: (stage.ask("arms").get("held") or {}).get("cargo_right")
    try:
        page = wheel.open_tools()
        while LADDER_MODELS.isdisjoint(page["models"]):
            if not page.get("more"):
                stage.unknown("the game offered no ladder in Tools")
            page = wheel.next_page(page["page"])
        index = next(i for i, model in enumerate(page["models"]) if model in LADDER_MODELS)
        stage.note(models=page["models"], takes=page.get("takes"))
        stage.expect((page.get("takes") or [False] * 9)[index], "X is there for a packed ladder, with both hands empty")
        wheel.highlight(page, page["models"][index])
        stage.picture("offered")
        stage.press("x", 200)
        stage.until("the ladder in the right hand", held, 4)
        wheel.close()
        stage.expect(not wheel.held(), "it is carried, and not made ready to be placed")
        stage.pause(1.5)
        stage.look("carried")
        stage.expect(held(), "the open hand keeps it")
        stage.sim("grip r 1")
        stage.pause(.8)
        stage.expect(held(), "the hand closes on it")
        stage.sim("grip r 0")
        stage.until("the ladder let go", lambda: not held(), 5)
        stage.note(cargo=stage.ask("arms")["cargo"]["right"])
        stage.pause(1)
        stage.sim("input clear")
        from_wheel(stage, wheel, wheel.open_tools())
    finally:
        wheel.close()
