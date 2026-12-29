from ammo_trial import ammo_on_copy, watch_reload_gate


def trial(stage):
    """On a private copy with automatic reload off, fire the last round: nothing refills for 2 s, then B reloads once."""
    with ammo_on_copy(stage) as proof:
        start = proof.ready()
        if not 1 <= start["loaded"] <= 8 or not start["reserve"]:
            stage.unknown("need a short loaded magazine with reserve")
        stage.context["restore_private_scene"] = True
        for i in range(start["loaded"] - 1):
            proof.fire(f"shot_{i + 1}")
        watch_reload_gate(proof)
        proof.reload("by_button", lambda _: stage.sim("btn b press 150"), requests=0)
