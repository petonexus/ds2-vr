import math

from placement_commit import RIGHT_TRIGGER, lower_hand, run_placement_case
from placement_trial import LADDER_MODELS


def strike(build, target):
    """Lowers the hand slowly, which plants nothing, and then strikes it down with the left trigger held. The right one stays up."""
    stage = build.stage
    lower_hand(stage, target, 1.5)
    stage.pause(.6)
    stage.expect(build.proof()["submitted"] == 0 and not build.uses_after(build.quiet), "a slow way down of 30 cm plants nothing")
    stage.point(target)
    stage.pause(.5)
    build.aimed = stage.until("the preview back where it was", build.preview, 3)
    if build.aimed.get("checks_weapon_readiness") is not True:
        stage.unknown("the game no longer accepts this spot")
    gap = lower_hand(stage, target, .2)
    stage.note(stroke={"longest_wait_s": gap, "aimed": build.aimed["preview_position"]})
    stage.pause(.6)
    stage.sim("trigger l 0")
    if gap > .06:
        stage.unknown("the simulated stroke was too coarse to compare")


def planted(stage, build):
    aimed, built = build.aimed["preview_position"], build.proof()["entity_position"]
    events = build.changes_after(build.quiet) or []
    stage.note(stroke_error_m=math.dist(aimed, built))
    stage.expect(not any(event[1] & RIGHT_TRIGGER for event in events), "the right trigger was never pulled")
    stage.expect(math.dist(aimed, built) <= .08, "the ladder stands within 8 cm of the spot from before the stroke")


def trial(stage):
    """In a named save copy, one stroke of the pointing hand plants one ladder where the hand pointed before it.
    Not in a line with others: on 25 December the scene came back 1391 m away after it, cause unknown, and the next could not start."""
    def confirm(build, target):
        build.quiet = build.controls()
        strike(build, target)

    run_placement_case(stage, LADDER_MODELS, "ladder", 10, "place", after_build=planted, confirm=confirm)
