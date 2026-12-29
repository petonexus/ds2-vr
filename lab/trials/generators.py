import os

from versus import SCALE, Versus, orbit, still, turning

WARM = 90  # seconds: Hybrid builds its programs for about 20, and DLSS-G was never timed
KEPT = ("pairs_per_s", "submitted_per_s", "longest_ms", "card_percent", "card_mb")


def trial(stage):
    """The OFXR generator of this opening makes pictures, so many for each pair of the game, at 80 and at 60 % drawn.
    An opening for each: DS2VR_BENCH_OFXR=3+hybrid, auto+hybrid or auto+dlssg. Then full pictures of a turn, each beside what
    the game itself draws from that place: tools/versus_read.py compares them."""
    run, before, began, said = Versus(stage), stage.ask("panel").get("fit", {}).get(SCALE), stage.clock(), {}
    try:
        if not stage.ask("vr", "status").get("frame_generation"):
            stage.unknown("OFXR is not in this opening")
        while (made := measured(stage, run, "warm", 2, turning(30, 10))["made_per_pair"]) < .5 and stage.clock() - began < WARM:
            pass
        stage.note(generator=os.environ.get("DS2VR_BENCH_OFXR"), began_after_s=round(stage.clock() - began), warm_made=made)
        stage.expect(made >= .5, "the generator makes pictures")
        for scale in ("80", "60"):
            stage.ask("panel", "set", SCALE, scale)
            stage.pause(3)
            said["still" + scale] = measured(stage, run, "still" + scale, 5, still())
            said["turn" + scale] = measured(stage, run, "turn" + scale, 8, turning(60, 35))
        stage.note(said=said)
        stage.neutral()
        run.truth("turnfull", orbit(60, -50), at=.8)
        stage.expect(not any(row["changed"].get("xr_failures") for row in run.rows.values()), "no frame of the headset failed")
    finally:
        stage.ask("panel", "set", SCALE, str(before))
        run.close()


def measured(stage, run, name, seconds, pose):
    """One move, with the made pictures for each pair that the game drew."""
    counts = [(stage.state()["endFrames"], stage.ask("vr", "status")["pairs"])]
    run.move(name, seconds, pose)
    counts.append((stage.state()["endFrames"], stage.ask("vr", "status")["pairs"]))
    shown, pairs = (last - first for first, last in zip(*counts))
    return {"made_per_pair": round(shown / pairs - 1, 2) if pairs else 0} | {key: run.rows[name][key] for key in KEPT}
