from human_run import Runner


def trial(stage):
    """Both arms thrown up jump with a gun in the hand, on the spot and in a run, and an aimed gun stays on the ground. Scene slope: on slope-2 a run ends in a slide."""
    stage.weapon(True) or stage.unknown("the game drew no weapon")
    runner, held = Runner(stage), {}
    gun = lambda: (stage.ask("gun").get("gun") or {}).get("state") or 0
    try:
        for name, walk, fist in (("on the spot", (0, 0), (0, 0)), ("aimed", (0, 0), (1, 0)), ("in a run", (0, 1), (0, 0))):
            runner.rest(f"before {name}", .8, fist_r=fist, walk=(0, 0))
            if walk[1]:
                runner.swing("run", 2, walk=walk)
            runner.throw_up(name)
            held[name] = gun()
            runner.rest(f"after {name}", 1.5, fist_r=(0, 0), walk=(0, 0))
        stage.look("gun-after-the-jumps")
        rows = {row["what"]: {key: row[key] for key in ("hop", "jump", "gap_ms", "top")} for row in runner.rows}
        stage.note(gun_jumps=rows, gun=held)
        for name in ("on the spot", "in a run"):
            stage.expect(rows[name]["hop"] > .15, f"{name}: the arms lift the body with the gun out: {rows[name]}")
        stage.expect(rows["aimed"]["hop"] < .1, f"an aimed gun stays on the ground: {rows['aimed']}")
        stage.expect(all(held.values()), f"and the gun stays in the hand: {held}")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.weapon(False)
