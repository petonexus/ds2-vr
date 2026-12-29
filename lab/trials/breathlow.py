from human_motion import REST, Person, walk_back

LIPS = (.01, 1.61, -.10, 0, 60, 0)  # as in p_breath: he stands, so the crouch is the game's alone


def trial(stage):
    """The breath held by one who stands: he goes down by himself and stays down as he creeps. With `breath.low` at 0 the view goes up again. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    person, rows = Person(stage, 5), {}
    stage.note(heights=rows)
    stance = lambda: stage.ask("arms", "stance").get("stance")

    def heights():  # metres from the body's root up to the view, and to the game's own camera
        frame = stage.ask("path", "marks", "latest")["frames"][-1]
        return round(frame[13] - frame[22], 2), round(frame[4] - frame[22], 2)

    def breath(low):
        stage.ask("set", "breath.low", str(low))
        person.act(1.2, r=REST["r"], fist_r=(0, 0))
        row = rows[f"low {low}"] = dict(stands=heights(), creeps=[])
        person.act(.9, r=LIPS)
        person.act(2, fist_r=(1, .7))
        row.update(rests=heights(), stance=[stance()])
        for _ in range(12):
            person.act(.2, walk=(0, .9))
            row["creeps"].append(heights())
        row["stance"].append(stance())
        stage.picture(f"creeps_low{low}")
        person.act(3, r=REST["r"], fist_r=(0, 0), walk=(0, 0))
        row.update(after=heights(), rose=round(max(view for view, _ in row["creeps"]) - row["rests"][0], 2))
        return row

    stage.ask("path", "start")
    try:
        kept, free = breath(1), breath(0)
    finally:
        stage.ask("set", "breath.low", "1")
        stage.sim("input clear"), stage.hands()
        walk_back(stage)
        stage.ask("path", "stop")
    if kept["stance"] + free["stance"] != [1] * 4 or free["rose"] < .15:
        stage.unknown(f"the game did not keep him crouched, or the view stays down here without the rule too: {rows}")
    stage.expect(kept["rests"][0] < kept["stands"][0] - .25 and kept["rose"] < .06, f"the view goes down by itself and stays down: {kept}")
    stage.expect(kept["after"][0] > kept["stands"][0] - .06, f"and he stands again as he breathes: {kept}")
