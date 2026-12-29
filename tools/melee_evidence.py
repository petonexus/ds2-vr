"""Compare the native try-start choice with the separate action observation."""
import functools


def own_blows(trial):
    """For a trial of what the game does with a punch: it begins each blow itself, as for a fist that could have none lent."""
    @functools.wraps(trial)
    def run(stage):
        stage.ask("set", "punch.lend", "0")
        try:
            return trial(stage)
        finally:
            stage.ask("set", "punch.lend", "2")  # as every opening starts
    return run


def evidence(stage):
    melee = stage.ask("arms").get("melee")
    if melee is None:
        stage.unknown("the local native melee request is unavailable")
    return melee


def require_move(stage, before, move, description):
    after = evidence(stage)
    stage.expect(after["count"] == before["count"] + 1 and after["move"] == move and after["tick"] > before["tick"],
                 f"one {description} request was chosen")
    stage.note(melee_request=after)
    return after
