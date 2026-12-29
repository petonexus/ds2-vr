import math
import sys

sys.path.insert(0, "tools")
from cargo_hands import bring, cargo, ends, from_the_ground, in_reach, off, triple  # noqa: E402


def trial(stage):
    """A case on the ground comes at the first squeeze with the hand at the player's own floor. Both hands hold it, and the left one keeps it when the right one opens. Slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    case, hands = from_the_ground(stage)
    stage.look("one-hand")
    left_end = in_reach(stage, hands, case)
    bring(stage, hands, "left", left_end)
    stage.sim("grip l 1")
    stage.pause(.8)
    now = cargo(stage)["cargo"]
    stage.expect(now["left"]["also"] == now["right"]["held_id"] and now["right"]["held_id"], f"the left hand holds it too ({now['left']['also']})")
    stage.look("both-hands")
    palm = triple(now["left"]["palm"])
    bring(stage, hands, "left", (*palm[:2], palm[2] + .12))
    raised = sorted(ends(stage, case), key=lambda end: math.dist(end, palm))
    stage.note(raised={"ends": raised, "off_the_left_palm": off(stage, raised, "left"), "also": cargo(stage)["cargo"]["left"]["also"]})
    stage.look("left-raised")
    stage.expect(raised[0][2] > left_end[2] + .06, f"the piece turns with the left hand: {left_end[2]:.2f} to {raised[0][2]:.2f} m")
    stage.sim("grip r 0", "trigger r 0")
    stage.pause(1.5)
    now = cargo(stage)
    stage.look("left-keeps-it")
    stage.note(kept={"held": now["held"], "left": now["cargo"]["left"], "right": now["cargo"]["right"]})
    kept = now["held"]["cargo_left"] and not now["held"]["cargo_right"] and now["cargo"]["right"]["handed_over"] == 1
    stage.expect(kept, "the left hand keeps it when the right one opens")
    stage.sim("grip l 0", "trigger l 0")
    stage.pause(1.8)
    stage.expect(not cargo(stage)["held"]["cargo_left"], "and puts it down when it opens too")
