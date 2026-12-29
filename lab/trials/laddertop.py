from ladder_trial import over_the_top
from perf_measure import fit
from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """With immersive climbing the hands climb a ladder of its own, and up its last steps the stick does too. In a private copy of slope-2."""
    before = stage.ask("panel").get("fit", {}).get("immersive_climbing", 1)
    fit(stage, "immersive_climbing", 1)
    try:
        run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place", after_build=over_the_top)
    finally:
        fit(stage, "immersive_climbing", before)
        stage.neutral()
