"""A case on the ground beside the floating board, and him on it again (issue 146)."""
from gate_trial import comes
from menus_trial import load
from pack_trial import every


def ride(stage):
    """What the mod says of picking up from a ride: what he rides, the flags the game asks for, and the piece it would take."""
    return stage.ask("arms", "inputs").get("ride") or stage.broken("this mod says nothing of picking up from a ride")


def on_board(stage):
    held = stage.ask("arms").get("held") or {}
    return held.get("action") == 14 and held.get("board") is True and stage.ask("vr", "status").get("first_person") is True


def on_foot(stage):
    held = stage.ask("arms").get("held") or {}
    return held.get("action") == 1 and stage.ask("vr", "status").get("first_person") is True


def get_off(stage):
    stage.press("x", 180)
    stage.until("on foot beside the board, in first person", lambda: on_foot(stage), 12)
    stage.pause(1)


def get_on(stage):
    """On the board again, from where he got off it: he looks round until the game offers it (see board_return_trial.py)."""
    for yaw, pitch in ((-89, -36), (-70, -32), (-105, -41)):
        stage.head(yaw=yaw, pitch=pitch)
        if comes(stage, lambda: stage.ask("vr", "status").get("ride_offer") == "board", 1.5):
            stage.press("x", 180)
            stage.until("on the board again, in first person", lambda: on_board(stage), 12)
            stage.head()
            stage.pause(1)
            return
    stage.unknown("the game did not offer the board again")


def where_is(stage, piece):
    """Where he carries that piece, once he is on foot, or None."""
    now = stage.ask("arms", "cargo")
    return next((place for place in ("back", "left", "right", "worn") if piece in now.get(place, ())), None)


def pieces(stage):
    """All that he carries, each piece as often as it is there."""
    return every(load(stage))


def with_all_the_rest(stage, case, had):
    """On foot again, the case is on him, and he has what he had before he laid it down."""
    place, has = where_is(stage, case), pieces(stage)
    stage.note(case=case, carried=place, had=had, has=has)
    if not place:
        stage.unknown("the case is off the ground and not on him: look at the pictures for where the game put it")
    stage.expect(has == had, f"he has the same pieces as before, each once: {had} to {has}")
