from terminal_trial import interior_approach


def trial(stage):
    """The game's prompt for an interaction shows in the view while its button is held, and nothing stands there otherwise."""
    status = lambda: stage.ask("vr", "status")
    stage.until("both eyes", lambda: status()["state"] == "eyes", 30)
    stage.until("the interface to reach the mod", lambda: status()["hud_copies"] > 0, 5)
    stage.until("a verdict on the prompt part", lambda: status()["prompt"] != "unknown", 5)
    stage.expect(status()["prompt_light"] == 0, "no prompt panel stands in the view while the game offers nothing")
    interior_approach(stage)
    try:
        stage.sim("btn x down")
        stage.until("the game to offer the prompt", lambda: status()["prompt"] == "text", 3)
        stage.until("the prompt to show in the view", lambda: status()["prompt_light"] == 1, 2)
        before = status()["prompt_frames"]
        stage.pause(0.3)
        stage.expect(status()["prompt_frames"] > before, "the prompt is drawn in the frames that show it")
        stage.picture("prompt")
        stage.sim("btn x up")
        stage.until("the prompt to go", lambda: status()["prompt_light"] == 0, 3)
    finally:
        stage.sim("btn x up")
        stage.pause(0.6)  # the terminal the hold opened shows its page a moment later: let it come, then B closes it
        import scenes
        menu = stage.ask("menu")
        pages = scenes.steady(menu) if menu.get("ok") else None
        stage.note(after_prompt=pages)
        if pages == scenes.TERMINAL or pages in scenes.INTERACTION:
            stage.press("b")  # leave other pages and transitions to the common cleanup
            stage.pause(1.0)
            stage.note(after_back=scenes.steady(stage.ask("menu")))
