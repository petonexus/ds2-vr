from ladder_trial import jump_at_the_top
from perf_measure import fit
from placement_commit import run_placement_case
from placement_trial import LADDER_MODELS


def trial(stage):
    """At the last bar of a ladder of its own, with the way ahead refused, both hands pulled down jump. In a private copy of slope-2."""
    before = stage.ask("panel").get("fit", {}).get("immersive_climbing", 1)
    fit(stage, "immersive_climbing", 1)
    try:
        run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place", after_build=jump_at_the_top)
    finally:
        fit(stage, "immersive_climbing", before)
        stage.neutral()
