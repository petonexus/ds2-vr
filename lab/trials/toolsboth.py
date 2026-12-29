from both_hands_trial import hold_and_open, laid
from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """In a named save copy, both hands hold the ladder's preview, one open hand changes nothing and the second one lays one ladder."""
    stage.ask("set", "ladder.both", "1")
    try:
        run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place", after_build=laid, confirm=hold_and_open)
    finally:
        stage.ask("set", "ladder.both", "0")  # hands that open now lay nothing
        stage.sim("grip l 0", "grip r 0")
        stage.pause(.5)
        stage.ask("set", "ladder.both", "1")  # as the mod starts it
