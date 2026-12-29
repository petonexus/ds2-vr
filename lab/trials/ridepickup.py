import sys

sys.path.insert(0, "tools")
from cargo_hands import cargo, drop  # noqa: E402
from gate_trial import comes  # noqa: E402
from ride_case import get_off, get_on, on_board, pieces, ride, with_all_the_rest  # noqa: E402


def trial(stage):
    """On the standing board, in first person, the game offers the case beside it: the hand on its side feels it, and A takes it along. Scene open-ground, with cargo on the back."""
    if not on_board(stage):
        stage.broken("start on the parked board in open-ground")
    stage.ask("set", "idea.beside", "1")
    seen = [ride(stage)]
    stage.note(ride=seen)
    get_off(stage)
    had = pieces(stage)
    drop(stage)
    case = cargo(stage)["cargo"]["right"]["put_down_id"]
    stage.head()
    stage.hands()
    stage.pause(1)
    get_on(stage)
    comes(stage, lambda: ride(stage)["piece"], 4)
    seen.append(ride(stage))
    stage.look("the-case-from-the-board")
    first, now = seen
    if not now["piece"] or now["piece"]["refused"]:
        stage.unknown(f"the game offers no case from the board: {now}")  # its own flags beside it say which of them is in the way
    stage.expect(now["first_person"] and now["set_aside"] > first["set_aside"], f"offered in first person, with the look set aside: {now}")
    if abs(now["piece"]["right"]) > .1:
        side = "told_right" if now["piece"]["right"] > 0 else "told_left"
        stage.expect(now[side] > first[side], f"the hand on the side of the case felt it: {now}")

    stage.press("a", 180)  # the game's own button for it on a ride
    gone = comes(stage, lambda: not ride(stage)["piece"], 6)
    stage.pause(1.5)
    seen.append(ride(stage))
    stage.look("taken-along")
    stage.expect(gone and on_board(stage), f"A takes the case, and he stays on the board in first person: {seen[-1]}")
    get_off(stage)
    with_all_the_rest(stage, case, had)
