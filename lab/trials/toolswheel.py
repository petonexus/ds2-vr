from placement_trial import LADDER_MODELS, ToolWheel


def trial(stage):
    """Cancel a wrist selection, equip an offered ladder, then stow it without placing it."""
    wheel = ToolWheel(stage)
    wheel.ready()
    if wheel.held():
        stage.broken("start on foot with empty hands and a ladder in inventory")
    try:
        page = wheel.open_tools()
        while LADDER_MODELS.isdisjoint(page["models"]):
            if not page.get("more"):
                stage.unknown("the game offered no ladder in Tools")
            page = wheel.next_page(page["page"])
        model = next(model for model in page["models"] if model in LADDER_MODELS)
        wheel.highlight(page, model)
        wheel.close()
        stage.expect(not wheel.held(), "lowering the wrist with a highlight equips nothing")
        retry = wheel.open_tools()
        while retry["page"] < page["page"]:
            retry = wheel.next_page(retry["page"])
        stage.expect(model in retry["models"], "the ladder is still offered after cancellation")
        wheel.highlight(retry, model)
        equipped = wheel.equip(model)
        stage.picture("ladder-held")
        stage.note(page=page["page"], models=page["models"], equipped=equipped)
    finally:
        wheel.close()
        if wheel.held():
            stage.press("y", 180)
            stage.until("empty hands after stowing the ladder", lambda: not wheel.held(), 4)
