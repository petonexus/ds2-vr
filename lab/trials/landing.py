from act_trial import during, only_hands
from edge_trial import PLACES, Edge, find


def trial(stage):
    """A jump that lands and a climb onto an edge keep the eyes up over the body and leave only his hands, without the pod, and a crouch that he asks for lowers them. Scene slope-2."""
    acts = {}
    stage.note(acts=acts)

    stage.until("the head taken", lambda: stage.ask("vr", "status")["first_person"], 15)
    stage.ask("path", "start")
    stage.head(pitch=-35)
    standing = during(stage, acts, "standing", 1, 0)
    stage.sim("click r down")
    stage.pause(.12)
    stage.sim("click r up")
    jump = during(stage, acts, "jump", 4, 1.0)
    stage.stick(0, -1, side="r")
    stage.pause(.2)
    stage.stick(0, 0, side="r")
    crouch = during(stage, acts, "crouch", 2, 1.5)
    stage.stick(0, -1, side="r")
    stage.pause(.2)
    stage.stick(0, 0, side="r")
    stage.head()
    stage.pause(1.5)
    stage.note(edge=find(stage, PLACES.get(stage.context.get("scene"), ())))
    edge = Edge(stage)
    try:
        edge.close("r")
        stage.ask("path", "start")  # levelling the head for the edge has stopped it
        edge.pull("r", rest=0)
        stage.expect(edge.wait(edge.climbing, 2) is not None, "the pull climbs")
        climb = during(stage, acts, "climb", 5, .8)
    finally:
        edge.open()
        stage.ask("path", "stop")
        stage.head()
    stage.pause(1.5)  # the head has just jumped by 58 degrees and the hand by a metre
    stage.look("after")
    stage.expect(crouch["view"][1] < standing["view"][1] - .3, f"a crouch of the stick lowers the view: {crouch['view']}")
    only_hands(stage, "landing", jump, standing)
    only_hands(stage, "climb", climb, standing)
