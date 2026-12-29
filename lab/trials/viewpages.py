import gate_trial as gate


def trial(stage):
    """Whether the map, System and the cargo page do something on the pad's View button, and LB with Menu in the world the photo mode. Scene interior."""
    stage.context["restore_private_scene"] = True  # View may leave a filter on the map
    answers = {}
    stage.note(view=answers)
    stage.hands()
    stage.pause(4)  # a scene that has just come up is not all there yet
    gate.flat(stage)
    for page in ("map", "system", "cargo"):
        answers[page] = gate.view_on(stage, page)
    answers["lb with menu"] = gate.photo(stage)
    gate.headset(stage)
    untold = [name for name, row in answers.items() if row["answer"] == "not answered"]
    if untold:
        stage.unknown(f"no answer for {', '.join(untold)}; the others are in the notes: {answers}")
