from both_hands_trial import grips_alone, laid_by_grips
from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """In a named save copy, both grips alone show a ladder, choose its length and lay it. No trigger is pulled for it."""
    stage.ask("set", "ladder.both", "1")
    try:
        run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place", after_build=laid_by_grips, confirm=grips_alone)
    finally:
        stage.ask("set", "ladder.both", "0")  # hands that open now lay nothing
        stage.sim("grip l 0", "grip r 0")
        stage.pause(.5)
        stage.ask("set", "ladder.both", "1")  # as the mod starts it
