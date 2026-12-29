def trial(stage):
    """The menu opens as a screen, closes, and both eyes come back."""
    def state():
        return stage.ask("vr", "status")["state"]

    stage.look("world")
    stage.game_menu()
    stage.until("the menu as a screen", lambda: state() == "screen", 10)
    stage.pause(1.5)  # it opens with a movement, and a button pressed meanwhile is lost
    stage.picture("menu")  # for a person to look at: too dark and too flat to be judged as a pair of eyes
    stage.press("menu")  # B does not close it
    stage.until("both eyes back after the menu", lambda: state() == stage.ready, 15)
    stage.look("closed")
