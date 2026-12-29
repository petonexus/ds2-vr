from edge_trial import Edge, find
from grenade_trials import GrenadeWheel


def trial(stage):
    """A closed hand at an edge keeps what is out: the left one rests there and the right one aims. Its pull puts the gun or grenade away and then climbs. Scene slope-2."""
    wheel, rows = GrenadeWheel(stage), []
    grenade = wheel.candidate()
    stage.note(armed_edge=rows, edge=find(stage))
    edge = Edge(stage)
    out = lambda: (wheel.held().get("kind"), wheel.held().get("state") or 0)
    try:
        for name, draws, side, short, rests in (("grenade", lambda: wheel.equip(grenade), "r", 0, None), ("gun, left hand", lambda: stage.weapon(True), "l", .15, (2, 1)),
                                                ("gun", lambda: stage.weapon(True), "r", 0, (4, 0))):  # the state of the gun, and the hands on the edge
            for _ in range(2):  # a draw that is lost is asked for again
                wheel.held() or (draws(), stage.pause(.8))
            row = dict(out=name, before=out(), offered=edge.offered(2))
            rows.append(row)
            if rests and row["offered"]:
                edge.close(side, short)
                stage.pause(1)
                row.update(rests=(out()[1], edge.holding() or 0), wanted=rests)  # who aims has no offer, and so no hand on it
                stage.look(f"closed-{len(rows)}")
                edge.open()
                stage.pause(1)
            edge.close(side, short, rest=.05)
            row["pull"] = edge.pull(side, .08, rest=0)
            row["away_s"] = edge.wait(lambda: not wheel.held(), 5)
            row.update(holds_on=edge.holding(), climbed=edge.climbing())
            stage.look(f"put-away-{len(rows)}")
            edge.open()
            wheel.held() and stage.weapon(False)
        all(row["before"][0] for row in rows) or stage.unknown(f"the game drew nothing for one of them: {rows}")
        stage.expect(all(row["offered"] for row in rows), f"the edge is offered whatever is out: {rows}")
        stage.expect(all(row["away_s"] is not None and row["holds_on"] and not row["climbed"] for row in rows), f"a pull puts it away and holds, and nobody climbs yet: {rows}")
        stage.expect(all(row.get("rests") == row.get("wanted") for row in rows), f"without a pull the gun stays, and the right hand aims: {rows}")
        edge.close("r")
        edge.pull("r")
        stage.expect(edge.wait(edge.climbing, 2) is not None, "then the pull climbs")
        stage.until("he stands again", lambda: stage.ask("arms")["held"]["action"] == 1, 8)
    finally:
        edge.open()
        stage.head()
