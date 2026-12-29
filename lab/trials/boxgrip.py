import sys

sys.path.insert(0, "tools")
from cargo_hands import bring, cargo, from_the_ground  # noqa: E402


def trial(stage):
    """A case taken from the ground with the Grip can be swung at somebody for as long as the Grip holds it. Slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    _, hands = from_the_ground(stage)

    def expect(what):
        now = cargo(stage)["cargo"]["right"]
        stage.note(**{what.replace(" ", "_"): {key: now[key] for key in ("held_id", "to_swing_id")}})
        stage.expect(now["held_id"] and now["to_swing_id"] == now["held_id"], f"the held case is offered for a blow, {what}")

    expect("by the Grip alone")
    bring(stage, hands, "right", (.25, .50, 1.35))
    expect("carried elsewhere")
    stage.sim("trigger r 1")
    stage.pause(.5)
    expect("with the trigger as well")
    stage.sim("trigger r 0")
    stage.pause(.5)
    expect("and without it again")
    stage.look("held")
    stage.sim("grip r 0")
    stage.pause(1.5)
    stage.expect(not cargo(stage)["held"]["cargo_right"] and not cargo(stage)["cargo"]["right"]["to_swing_id"], "an open hand offers none")
