import os

STEPS = ("motion", "where", "blend", "eyes")


def trial(stage):
    """The textures behind the made pictures have their rank on the card, and 30 pairs a second hold in a minute of standing and slow turns.
    Scene slope-2, DS2VR_OWN_FRAMES=1. DS2VR_TRIAL_BENCH=<ds2vr_mod.dll> only shows another build beside this one, and judges nothing of it."""
    status, seen = lambda: stage.ask("vr", "status"), {}

    def part(name, seconds, turn=0):
        first, began = status()["pairs"], stage.clock()
        for step in range(seconds // 5):
            if turn:  # to and fro, from where the last one ended
                way = 1 if step % 2 else -1
                stage.sim(f"head pose 0 1.7 0 {-35 * way} 0 0", f"head orbit {turn * way} {70000 // turn}")
            stage.pause(5)
        vr = status()
        seen[name] = {"pairs": round((vr["pairs"] - first) / max(1e-3, stage.clock() - began), 1),
                      "steps": {step: (vr.get("own_steps_us") or {}).get(step) for step in STEPS}}
        stage.note(seen=seen)
        stage.head()

    def run(dll):
        stage.ask("reload", str(dll), patience=60)
        stage.until("VR back after the reload", lambda: status()["state"] == stage.ready, 30)
        stage.pause(4)

    part("standing", 20)
    part("turning", 40, turn=15)
    vr = status()
    stage.note(ranked=vr.get("own_ranked"), refused=vr.get("own_rank_refused"))
    if bench := os.environ.get("DS2VR_TRIAL_BENCH"):
        run(bench)
        part("bench", 20)
        run(stage.dll)
        part("back", 15)
    stage.expect(vr.get("own_ranked"), "the textures were given their rank")
    stage.expect(vr.get("own_rank_refused") == 0, "Windows refused none of them")
    stage.expect(all(seen[name]["pairs"] >= 29 for name in ("standing", "turning")), f"30 pairs a second hold: {seen}")
