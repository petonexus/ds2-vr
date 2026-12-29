from ammo_weapon import AmmoWeapon
from weapon_support import LONG_FRONT, LONG_OFFSET, LONG_RIGHT, check_barrel, check_fore_end, held_trigger_transfer


def trial(stage):
    """Open the model 158 fore-end during one measured trigger pulse, with no new accepted fire edge or extra shot."""
    if stage.context.get("scene") != "slope-2":
        stage.broken("the fore-end transfer requires the slope-2 sandbox")
    selection = AmmoWeapon(stage)
    try:
        if not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        stage.hands(left=(*LONG_FRONT, 0, 90, 0), right=(*LONG_RIGHT, 0, 90, 0))
        weapon = selection.find(158, "long")

        def pose(name, left, squeeze, expected=False):
            return check_fore_end(stage, name, left, LONG_RIGHT, squeeze, weapon, expected)

        pose("before_transfer", LONG_FRONT, 0)
        centred = pose("centred_fore_end", LONG_FRONT, 1, True)
        moved = pose("offset_fore_end", LONG_OFFSET, 1, True)
        held_trigger_transfer(stage, weapon)
        released = pose("after_trigger_release", LONG_OFFSET, 0)
        check_barrel(stage, centred, moved, released)
    finally:
        try:
            stage.sim("input clear")
            selection.restore()
        finally:
            try:
                stage.sim("input clear")
            finally:
                stage.weapon(False)
