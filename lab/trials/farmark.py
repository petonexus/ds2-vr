import gate_trial as gate


def trial(stage):
    """Whether X puts the game's mark on what is ahead: in first person, then with VR off in the game's own far view. Scene slope-2."""
    stage.context["restore_private_scene"] = True  # a mark stays in the world
    seen = {}
    stage.note(mark=seen)
    stage.head()
    stage.hands()
    stage.pause(4)  # a scene that has just come up is not all there yet
    if use := gate.x_has_a_use(stage):
        stage.unknown(f"X would not mark here: {use}")
    gate.marks(stage, True)
    stage.picture("rest", full=True)
    stage.pause(1.5)
    stage.picture("still", full=True)
    stage.sim("btn x down")
    seen["x in first person"] = bool(gate.comes(stage, lambda: stage.ask("pad", "status")["buttons"] & 0x4000, 1))
    stage.sim("btn x up")
    stage.pause(1.5)
    stage.picture("first-person", full=True)
    seen["by itself"], seen["after x"] = gate.differs(stage, "rest", "still"), gate.differs(stage, "still", "first-person")
    gate.flat(stage)
    seen["far view"] = gate.mark_from_afar(stage)
    gate.headset(stage)
    gate.marks(stage, True)
    stage.picture("far-view", full=True)  # beside first-person: VR came back, so only an eye can compare them
    gate.marks(stage, False)
    if not (seen["x in first person"] and seen["far view"].get("x read")):
        stage.unknown(f"X was not pressed both ways: {seen}")
