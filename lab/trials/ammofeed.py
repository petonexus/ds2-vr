from ammo_trial import ammo_on_copy, dry_clicks, dry_pull, held_magazine


def trial(stage):
    """Follow up to three observed refills after the initial long-gun supply, then check two dry pulls on the copy."""
    with ammo_on_copy(stage, 158, "long") as proof:
        initial = proof.ready()
        if initial["reserve"] != 2 * initial["capacity"] or initial["capacity"] > 120:
            stage.unknown("need the verified long gun with exactly two spare magazines")
        for n in range(6):
            record = proof.evidence[f"magazine_{n + 1}"] = {}
            after = held_magazine(proof, record, empty_final=True, follow_supply=True)
            if not after["loaded"]:
                if after["reserve"]:
                    stage.unknown("the game has not transferred the remaining native reserve")
                break
        else:
            stage.unknown("the game supplied ammunition through the bounded six-magazine observation")
        stage.pause(.75)
        stable = proof.ready()
        stage.expect(stable["loaded"] == stable["reserve"] == 0 and stable["shots"] == after["shots"],
                     "zero supply persisted on the same active weapon before testing dry pulls")
        dry_pull(proof, "empty_supply", dry_clicks(stage, stable))
