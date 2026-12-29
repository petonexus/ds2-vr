from edge_trial import Edge, find


def trial(stage):
    """A hand that closes on an edge is drawn round it, and only its pull down climbs, or that of both. Needs something to climb near the start."""
    stage.note(edge=find(stage))
    edge = Edge(stage)
    try:
        for text, short, down in (("a hand that closes short of the edge climbs nothing", .70, .25), ("nor does one that only rests on it", 0, .05)):
            edge.close("r", short)
            edge.pull("r", down)
            stage.expect(not edge.climbing(), text)
            edge.open()
            stage.pause(.4)
        edge.near("l", .20)  # before the other one: this levels the head, and closing looks down at the edge
        edge.close("r")
        stage.pause(.6)
        stage.look("a-light-for-the-free-hand")
        edge.open()
        stage.pause(.4)
        stage.ask("panel", "set", "climb_with_both", "1")
        edge.close("lr")
        stage.expect(edge.holding() == 3, f"both hands are on the edge: {edge.holding()}")
        stage.look("on-the-edge")
        pulls = [edge.pull("r")]
        stage.note(pulls=pulls)
        stage.expect(not edge.climbing(), "with both asked for, one that pulls is not enough")
        pulls.append(edge.pull("l"))
        stage.expect(edge.wait(edge.climbing, 2) is not None, f"both make the game climb: {pulls}")
        stage.picture("on-the-way-up")
        stage.until("he stands again", lambda: stage.ask("arms")["held"]["action"] == 1, 8)
    finally:
        stage.ask("panel", "set", "climb_with_both", "0")
        edge.open()
        stage.head()
