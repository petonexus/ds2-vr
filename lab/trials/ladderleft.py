from both_hands_trial import laid, left_alone
from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """In a named save copy, the left hand alone closes on the ladder that the open right one carries. That shows it, and opening lays it. No trigger."""
    for name in ("ladder.both", "ladder.left"):  # as they start: another trial may have turned one off
        stage.ask("set", name, "1")
    try:
        run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place", after_build=laid, confirm=left_alone)
    finally:
        stage.sim("grip l 0", "grip r 0")
