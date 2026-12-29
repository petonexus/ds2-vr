from ammo_trial import AmmoTrial
from stage import AimedShots


def trial(stage):
    """Track native pistol rounds and original magazine slots across firing, B, early release and a completed reload gesture in slope-2."""
    try:
        gun = AimedShots(stage, left=(-0.24, 1.02, -0.1, 0, 0, 0), right=(0.1, 1.5, -0.42, 0, 90, 0))
        proof = AmmoTrial(stage, gun)
        proof.compare_reloads()
    finally:
        try:
            stage.sim("input clear")
        finally:
            stage.weapon(False)
