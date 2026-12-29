import sys

sys.path.insert(0, "tools")
from cargo_grips import carry, close, drop_with_handle, let_go, measured, off_the_edge, right, swing  # noqa: E402


def trial(stage):
    """A floor piece is held by nothing in the middle of a face, by an edge in the drawn glove, and by its handle. Let go, it does not jump. Slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    case = drop_with_handle(stage)
    if middle := case.middle():
        did, _, held = close(stage, "middle", middle)
        stage.expect(not held and did["refused"], f"the middle of a large face holds nothing ({did})")
        case, _ = let_go(stage)
    did, hold, held = close(stage, "edge", case.edge() or stage.broken("no edge away from the handle"))
    stage.expect(held and did["by_edge"] == 1 and hold["edge_held"], f"an edge holds it ({did})")
    turned = case.turned(measured(stage, hold, "piece"))
    stage.expect(turned < 3, f"turned as it lay ({turned:.1f} degrees)")
    off = off_the_edge(stage, case, "edge")
    stage.expect(off < .03, f"the edge lies in the glove that is drawn: {100 * off:.1f} cm from its palm")
    carry(stage, (.25, .5, 1.0), (40, 20, 30))
    off = off_the_edge(stage, case, "carried")
    stage.look("edge-carried")
    stage.expect(off < .03, f"and stays there wherever the hand goes: {100 * off:.1f} cm")
    edge = swing(stage, "edge")
    carry(stage, (.2, .5, .5))
    case, hold = let_go(stage)
    jump = measured(stage, hold, "let_go")
    stage.expect(jump < .06, f"let go, it falls from where it is: {100 * jump:.1f} cm in the first frame")
    did, _, held = close(stage, "handle", case.handle)
    stage.expect(held and did["by_handle"] == 1, f"a hand at the handle takes the handle ({did})")
    handle = swing(stage, "handle")
    stage.expect(edge["strays_placed"] < handle["strays_placed"] + .01 and edge["strays_posed"] < handle["strays_posed"] + .03, f"it follows a moving hand as one held by its handle ({edge}, {handle})")
    let_go(stage)
    stage.expect(not right(stage)[2], "and an open hand is empty")
