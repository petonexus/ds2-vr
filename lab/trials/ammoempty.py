from ammo_trial import dry_clicks, dry_pull, ammo_on_copy


def trial(stage):
    """In the slope-2 test copy, empty a pistol, test dry pulls when possible and again without reserve."""
    with ammo_on_copy(stage) as proof:
        initial = proof.ready()
        total = initial["loaded"] + initial["reserve"]
        if not initial["loaded"] or not initial["reserve"] or total > 36:
            stage.unknown("need a short pistol supply with loaded and spare rounds")
        stage.context["restore_private_scene"] = True
        current = initial
        dry = dry_clicks(stage, initial)
        for index in range(total):
            if current["loaded"] == 0:
                if dry == initial["empty_clicks"]:
                    dry = dry_pull(proof, "before_reload", dry)
                proof.reload(f"reload_{index}", lambda _: stage.sim("btn b press 150"), requests=0)
            proof.fire(f"shot_{index + 1}", follow_refill=True)
            current = proof.ready()
            stage.expect(dry_clicks(stage, current) == dry, "a live round never gives an empty click")
        stage.expect(current["loaded"] == current["reserve"] == 0, "both native counters reached zero")
        dry_pull(proof, "empty_supply", dry)
