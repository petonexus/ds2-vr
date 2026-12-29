import re

from foe_way import Hunt
from human_motion import Person

TOUCHES = .5  # metres between the middle of a crate and of him at which it cannot have gone past


def trial(stage):
    """A crate thrown at somebody strikes him: the game says so in the line of the throw. Scene open-ground.
    There it gets off the board and walks to people on the map. In any other scene it throws at whoever is near, so a save of his beside a
    small machine says the same of that. The pictures say who it was and what became of him."""
    stage.context["restore_private_scene"] = True  # the crates stay there, and he may not
    hunt = Hunt(stage, Person(stage, 7))
    try:
        hunt.on_foot()
        if hunt.bare():
            stage.broken("need a crate on the back")
        if not hunt.search():
            stage.unknown(f"nobody there: {hunt.way}")
        stage.look("somebody")
        hunt.fight()
        stage.note(fists=stage.ask("fists", "status"))
        if not hunt.lines:
            stage.unknown("no crate was thrown at him")
        if any("struck somebody" in line for line in hunt.lines):
            return
        past = [float(gap) for line in hunt.lines for gap in re.findall(r"at its nearest ([\d.]+) m from an enemy", line)]
        if not past or min(past) > TOUCHES:
            stage.unknown(f"every crate went past him: {hunt.lines}")
        stage.expect(False, f"a crate that goes through him strikes him: {hunt.lines}")
    finally:
        stage.sim("input clear")
        stage.hands()
