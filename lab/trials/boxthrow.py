from cargo_flight import right
from human_motion import Person
from human_throw import throw

ENDS = {"1": "struck nobody and came down", "0": "it could strike nobody, by the switch"}


def trial(stage):
    """The game takes a thrown crate for a blow and looks for somebody on its way, and the log has a line for each throw. Scene slope-2.
    With cargo.strikes 0 it is a mere crate, as up to R39. Nobody stands there: whom it hurts, and how, needs his headset."""
    stage.context["restore_private_scene"] = True  # the crates stay where they fell
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if right(stage)[1]:
        stage.broken("start with an empty right hand")
    said = lambda: stage.ask("arms")["cargo"].get("throws") or {}
    person, rows, lines = Person(stage, 7), [], []
    stage.note(throws=rows, lines=lines)
    try:
        person.act(1)
        for on, end in ENDS.items():
            stage.ask("set", "cargo.strikes", on)
            before = said().get("told", 0)
            throw(stage, person, "ahead", rows)
            if not rows[-1]["thrown"]:
                stage.unknown(f"the crate was not thrown: {rows}")
            stage.until("the line of the throw", lambda: said().get("told", 0) > before, 8)
            lines.append(said()["last"])
            stage.expect(lines[-1].startswith("throw: the right hand threw a piece at ") and end in lines[-1], f"with cargo.strikes {on}: {lines[-1]}")
    finally:
        stage.ask("set", "cargo.strikes", "1")
        stage.sim("input clear")
        stage.hands()
