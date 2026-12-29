from ammo_weapon import AmmoWeapon
from weapon_support import LONG_FRONT, LONG_OFFSET, LONG_RIGHT, LONG_SIDE, check_barrel, check_fore_end, fire_supported


def trial(stage):
    """Verify the carried model 158 takes a new grip at its fore-end, aims, fires and releases it in the slope-2 copy."""
    if stage.context.get("scene") != "slope-2":
        stage.broken("the fore-end trial requires the slope-2 sandbox")
    selection = AmmoWeapon(stage)
    try:
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.hands(left=(*LONG_SIDE, 0, 90, 0), right=(*LONG_RIGHT, 0, 90, 0))
        weapon = selection.find(158, "long")

        def pose(name, left, squeeze, expected=False):
            return check_fore_end(stage, name, left, LONG_RIGHT, squeeze, weapon, expected)

        pose("open_beside", LONG_SIDE, 0)
        pose("beside_the_gun_is_far", LONG_SIDE, 1)
        pose("closed_pass_through", LONG_FRONT, 1)
        pose("open_at_fore_end", LONG_FRONT, 0)
        centred = pose("closed_at_fore_end", LONG_FRONT, 1, True)
        shifted = pose("shifted_fore_end", LONG_OFFSET, 1, True)
        fire_supported(stage, weapon)
        released = pose("released_fore_end", LONG_SIDE, 0)
        check_barrel(stage, centred, shifted, released)
    finally:
        try:
            stage.sim("input clear")
            selection.restore()
        finally:
            try:
                stage.sim("input clear")
            finally:
                stage.weapon(False)
