"""Open and cancel the exact native terminal offered to a stationary player."""

import scenes
from stage import Failed


APPROACH = ((180, 1.5), (200, .6))  # degrees that the head looks to, and seconds of walking


def interior_approach(stage):
    """Follow the short two-part path measured in the interior copy, then stop before any interaction."""
    for yaw, duration in APPROACH:
        stage.head(yaw=yaw)
        stage.pause(.5)
        stage.stick(0, 1)
        try:
            stage.pause(duration)
        finally:
            stage.stick(0, 0)
    stage.pause(1.2)


def visits(stage, *, building):
    kind = "construction" if building else "terminal"

    def status():
        return stage.ask("vr", "status")

    def exploring():
        info = status()
        if info["state"] == "eyes" and scenes.steady(stage.ask("menu")) == ():
            return info
        return None

    transitions = []
    stage.note(terminal_states=transitions)

    def page():
        info = status()
        shown = scenes.steady(stage.ask("menu"))
        sample = (info["state"], info.get("ride_offer"), shown)
        if not transitions or transitions[-1] != sample:
            transitions.append(sample)
        if info["state"] == "screen" and shown in (*scenes.INTERACTION, scenes.TERMINAL):
            return shown
        return None

    stage.until("first-person exploration with no page open", exploring, 15)
    stage.hands()
    if not building and stage.context.get("scene") == "interior":
        stage.context["restore_private_scene"] = True
        interior_approach(stage)
    opened = []
    for visit in (1, 2):
        stage.pause(1.0)  # return from the previous page or from the loading fade
        offer = stage.until("first-person exploration before opening the terminal", exploring, 12).get("ride_offer")
        if offer not in (kind + "_tap", kind + "_hold"):
            stage.note(terminal_offer=offer)
            stage.unknown("start beside a foundation that offers the native construction action" if building else
                          "the native interaction is not a regular terminal")
        if not building:
            stage.context["restore_private_scene"] = True
        hold = 850 if building else 1650
        stage.press("x", hold if offer.endswith("_hold") else 140)
        try:
            shown = stage.until(f"a settled native {kind} page", page, 20)
        except Failed:
            stage.note(terminal_menu=stage.ask("menu"), terminal_offer=offer)
            raise
        opened.append(shown)
        stage.note(**{kind + "_pages": opened[:]})
        if visit == 1:
            stage.picture("construction-terminal" if building else "regular-terminal")
        stage.pause(scenes.UNFOLD)
        stage.press("b", 180)
        stage.until(f"the {kind} to release the controls and close its page", exploring, 12)
    stage.expect(opened[0] == opened[1], f"the same native {kind} page opens after cancellation")
