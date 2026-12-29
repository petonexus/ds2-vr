from ammo_trial import ammo_on_copy, held_magazine


def trial(stage):
    """Hold one trigger through the first magazine of the offered long gun on a private slope-2 copy."""
    with ammo_on_copy(stage, 158, "long") as proof:
        held_magazine(proof, proof.evidence)
