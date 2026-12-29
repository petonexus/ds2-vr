def trial(stage, changes=20):
    """Twenty times in a row the menu opens as a screen that stands in the room, closes, and both eyes come back."""
    seconds = {"screen": [], "eyes": []}
    stage.look("before")
    for number in range(1, changes + 1):
        for shown, pause in ("screen", 1.5), ("eyes", 0.5):
            began = stage.clock()
            stage.game_menu() if shown == "screen" else stage.press("menu")
            stage.until(f"{shown} in change {number}", lambda: stage.ask("vr", "status")["state"] == shown, 15)
            seconds[shown].append(round(stage.clock() - began, 2))
            stage.pause(pause)
    stage.look("after")
    stage.note(changes=changes, **{f"seconds_to_{shown}": {"most": max(all_of), "mean": round(sum(all_of) / len(all_of), 2)}
                                   for shown, all_of in seconds.items()})
