from placement_trial import LADDER_MODELS, ToolWheel, adjustment_input


def trial(stage):
    """Trace native length or angle adjustment with the right stick, then X for a ladder. Cancel without placing."""
    wheel = ToolWheel(stage)
    wheel.ready()
    if stage.ask("gun", "construction", "climb").get("action") != 1:
        stage.unknown("the adjustment trial requires a confirmed on-foot action")
    selected_here = not wheel.held()
    try:
        if selected_here:
            wheel.equip_first(LADDER_MODELS, "ladder")
            wheel.close()
        adjustment_input(stage)
    finally:
        if selected_here:
            wheel.close()
            if stage.ask("gun", "construction", "climb").get("action") == 1 and wheel.held():
                stage.press("y", 180)
                stage.until("empty hands after the adjustment trial", lambda: not wheel.held(), 4)
