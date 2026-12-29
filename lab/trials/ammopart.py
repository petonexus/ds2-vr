from ammo_trial import AmmoTrial
from ammo_weapon import AmmoWeapon
from stage import AimedShots


def trial(stage):
    """Find a native magazine in a carried wheel slot, prove B and gesture reload, and restore the original slot in the slope-2 copy."""
    if stage.context.get("scene") != "slope-2":
        stage.broken("the magazine selection trial requires the slope-2 sandbox")
    selection = AmmoWeapon(stage)
    hands = {"left": (-0.24, 1.02, -0.1, 0, 0, 0), "right": (0.1, 1.5, -0.42, 0, 90, 0)}

    def discover(candidate):
        gun = AimedShots(stage, draw=False, **hands)
        proof = AmmoTrial(stage, gun, kinds=("long",))
        candidate["button_probe"] = proof.evidence
        try:
            return any(True in slots for slots in proof.compare_button())
        finally:
            stage.sim("trigger l 0")
            stage.until("the same slot ready after the button probe", lambda: selection.current() == candidate["choice"], 5)

    try:
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.hands(**hands)
        selection.select(discover)
        gun = AimedShots(stage, draw=False, **hands)
        proof = AmmoTrial(stage, gun, kinds=("pistol", "long"))
        proof.compare_reloads()
    finally:
        try:
            stage.sim("input clear")
            selection.restore()
        finally:
            try:
                stage.sim("input clear")
            finally:
                stage.weapon(False)
