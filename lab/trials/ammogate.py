from ammo_trial import ammo_on_copy, held_magazine


def trial(stage):
    """Keep the same trigger held past a native long-gun refill and check that firing waits for the next pull."""
    with ammo_on_copy(stage, 158, "long") as proof:
        held_magazine(proof, proof.evidence, through_reload=True)
        proof.stage.pause(.4)
        proof.fire("fresh_pull")
