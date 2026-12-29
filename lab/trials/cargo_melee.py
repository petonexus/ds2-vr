from melee_evidence import evidence, require_move


def trial(stage):
    """A tracked swing with a confirmed crate and closed grip requests cargo melee once, on foot with cargo on the back."""
    stage.hands(left=(-.24, 1.34, -.22, 0, 0, 0), right=(.22, 1.43, -.16, 0, 0, 0))
    stage.pause(1)
    if (stage.ask("arms").get("held") or {}).get("cargo_right"):
        stage.broken("start with an empty right hand")
    try:
        stage.ask("arms", "drop")
        stage.sim("grip r 1")
        stage.pause(2)
        start = stage.ask("arms")
        cargo = (start.get("cargo") or {}).get("right", {})
        if not (start.get("held") or {}).get("cargo_right") or not (piece := cargo.get("held_id")):
            stage.broken("need a confirmed piece from the back in the right hand")
        before = evidence(stage)
        stage.pause(.16)
        stage.expect(evidence(stage) == before, "the held crate does not strike at rest")
        time = stage.clock()
        for i in range(1, 7):
            stage.sim(f"hand r grip pose .22 1.43 {-.16 - .067 * i:.3f} 0 0 0")
        if stage.clock() - time > .24:
            stage.unknown("the simulated swing was too slow to compare")
        stage.pause(.10)
        stage.until("the native melee action after a closed swing",
                    lambda: (stage.ask("arms").get("held") or {}).get("action") == 18, 1.5)
        chosen = require_move(stage, before, "cargo", "cargo melee")
        stage.pause(1.5)
        stage.until("return to the native on-foot action", lambda: (stage.ask("arms").get("held") or {}).get("action") == 1, 4)
        after = stage.ask("arms")["cargo"]["right"]
        stage.expect(evidence(stage) == chosen and after["thrown"] == cargo["thrown"],
                     "the committed swing requested melee once and supplied no throw")
        stage.note(held_before=piece, held_after=after["held_id"], release_after=after["put_down_id"])
        if after["held_id"] == piece:
            stage.sim("grip r 0")
            stage.until("put down the same piece after the strike", lambda: not stage.ask("arms")["held"]["cargo_right"], 3)
            released = stage.ask("arms")["cargo"]["right"]
            stage.expect(released["put_down_id"] == piece and released["thrown"] == after["thrown"],
                         "the later open hand puts the same piece down without throwing")
    finally:
        stage.sim("input clear")
        stage.hands()
