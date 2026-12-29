from menu_trial import Menus


def trial(stage, times=2):
    """A finger on the watch and a held menu button each open the game's menu, with no flash of both eyes before it, and a short press closes it."""
    menus = Menus(stage)
    stage.look("before")
    for _ in range(times):
        for way in menus.touched, menus.held:
            menus.opens(way)
            menus.closes()
    stage.look("after")
