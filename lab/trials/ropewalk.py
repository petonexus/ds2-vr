import math

from rope_trial import grounded, leave


def trial(stage):
    """On a grounded field rope, move, stop and detach once in stereo. Never detach over a drop."""
    def sample():
        return stage.ask("gun", "construction", "climb")

    start = sample()
    stage.note(rope_start=start)
    if not grounded(start):
        stage.unknown("start attached to a field rope on the ground")
    motion = []
    try:
        stage.stick(.85, 0)
        for _ in range(9):
            stage.pause(.10)
            motion.append(sample() | {"pad": stage.ask("pad", "status")})
            if not grounded(motion[-1]):
                stage.unknown("the slope ended before the short rope walk")
    finally:
        stage.stick(0, 0)
        stage.note(rope_motion=motion)
    stage.pause(.75)
    stopped = sample()
    stage.pause(.55)
    rested = sample()
    stage.note(rope_stopped=stopped, rope_rested=rested)
    if not grounded(stopped) or not grounded(rested):
        stage.unknown("the stop did not remain on a grounded rope")
    stage.expect(math.dist(start["body_position"][:2], stopped["body_position"][:2]) > .08, "the attached body moves")
    stage.expect(math.dist(stopped["body_position"], rested["body_position"]) < .05, "the neutral stick stops the body")
    stage.picture("rope-on-ground")
    leave(stage)
