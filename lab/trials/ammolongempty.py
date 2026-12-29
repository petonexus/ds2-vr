from ammo_trial import ammo_on_copy, dry_clicks, dry_pull, held_magazine


def trial(stage):
    """Count up to three long-gun magazines, and test dry pulses only at a verified zero on the private slope-2 copy."""
    with ammo_on_copy(stage, 158, "long") as proof:
        initial = proof.ready()
        if not initial["loaded"] or not 0 < initial["reserve"] <= 2 * initial["capacity"]:
            stage.unknown("need at most three finite magazines in this copy")
        for n in range(3):
            record = proof.evidence[f"magazine_{n + 1}"] = {}
            after = held_magazine(proof, record, empty_final=True)
            if not after["loaded"]:
                if after["reserve"]:
                    stage.unknown("the game left a manual reload between long-gun magazines")
                break
        stage.expect(after["loaded"] == after["reserve"] == 0, "both long-gun counters reached zero")
        stage.pause(.75)
        dry_pull(proof, "empty_supply", dry_clicks(stage, after))
