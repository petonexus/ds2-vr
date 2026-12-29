from cargo_flight import right
from human_motion import Person
from human_throw import judge, throw


def trial(stage):
    """A crate thrown with a person's arm leaves as the hand opens, faster than the arm, and the hand takes the next. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if right(stage)[1]:
        stage.broken("start with an empty right hand")
    person, rows = Person(stage, 7), []
    stage.note(throws=rows)
    try:
        person.act(1)
        for name in ("ahead", "across", "ahead"):
            throw(stage, person, name, rows)
        judge(stage, rows)
    finally:
        stage.sim("input clear")
        stage.hands()
