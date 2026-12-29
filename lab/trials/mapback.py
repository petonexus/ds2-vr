NO_BACKPACK, NEAR = 317, (197, 198)  # action flags: the player carries no backpack; a free piece lies within a step
def up(stage, flag):
    """Whether an action flag is up, or None while the game says nothing of the hands, as when the mod takes them again."""
    words = (stage.ask("arms").get("held") or {}).get("flags", "").split()
    return bool(int(words[flag // 32], 16) >> flag % 32 & 1) if len(words) > flag // 32 else None
def pages(stage):
    menu = stage.ask("menu")
    if not menu.get("known"):
        stage.unknown(f"the mod cannot read the game's menus: {menu}")
    return list(menu.get("pages") or [])

def hold(stage, off=None):
    """The left Y held 3 s: half a second to tell it from a tap, then the game's own hold of about two; unchecked with no off."""
    stage.pause(1)  # after a menu the view blends back, and a button held while it does presses nothing
    stage.sim("btn y down")
    stage.pause(3)
    stage.sim("btn y up")
    if off is not None:
        stage.until(f"the backpack {'off' if off else 'on again'} after the left Y held", lambda: up(stage, NO_BACKPACK) is off, 8)
        stage.expect(not pages(stage), f"no menu opens as the backpack goes {'off' if off else 'on'}")
        stage.expect(not stage.ask("gun").get("gun"), "a backpack hold never draws a weapon on release")

def trial(stage):
    """Left Y taps draw and stow in VR where available. Holding Y toggles the backpack without a draw. Scene interior."""
    if up(stage, NO_BACKPACK) is not False or any(up(stage, flag) for flag in NEAR):
        stage.broken("not on foot with the backpack on and no free piece within a step, where a held Y is the cargo menu")
    stage.sim("btn y press 200")
    stage.pause(1.5)  # a menu would have opened by now
    stage.expect(not pages(stage), "no menu opens after a tap of the left Y")
    if gun := stage.ask("gun").get("gun"):
        stage.note(at_second_tap=gun)
        stage.until("weapon ready to stow", lambda: (stage.ask("gun").get("gun") or {}).get("state") in (2, 4), 4)
        stage.sim("btn y press 200")
        stage.pause(2)
        if stage.ask("gun").get("gun"):
            stage.weapon(False)  # recovery only
            stage.expect(False, "a second tap should stow the weapon without leaving VR")
    try:
        hold(stage, True)
        hold(stage, False)
    finally:
        if up(stage, NO_BACKPACK) and not stage.ask("menu").get("pages"):  # left off, it would break every run after this one:
            hold(stage)  # one more try, which hides nothing that went wrong
    stage.look("end")
