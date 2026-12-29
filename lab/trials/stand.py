STAND, REST = 100, 8  # seconds, and the number of the game's own rest among the player's actions


def stand(stage, seconds, enough=lambda now, action: False):
    """Nothing moves and nothing is pressed. What was shown and what the figure did, each time either changed."""
    began, seen = stage.clock(), []
    while (at := stage.clock() - began) < seconds:
        now, action = stage.ask("vr", "status"), stage.ask("gun", "construction", "climb").get("action")
        row = [now["state"], action, now.get("screen_reason") or ""]
        if not seen or seen[-1][1:] != row:
            seen.append([round(at, 1), *row])
        if enough(now, action):
            break
        stage.pause(0.25)
    return seen


def trial(stage):
    """A player who only stands there keeps both eyes, with the panel open too. With VR off the game's own rest still comes."""
    away = []

    def lost(now, action):  # goes on for ten seconds after the eyes went, to see what took them
        if now["state"] != stage.ready or action == REST:
            away.append(stage.clock())
        return bool(away) and stage.clock() - away[0] > 10

    still = stand(stage, STAND, lost)
    stage.note(still=still)
    stage.expect(not away, f"both eyes stay for {STAND} s of standing still: {still}")
    stage.press("menu")
    stage.until("the panel is open", lambda: stage.ask("panel").get("open"), 5)
    try:
        panel = stand(stage, STAND, lost)
    finally:
        stage.ask("panel", "close")
    stage.note(panel=panel)
    stage.expect(not away, f"and for {STAND} s with the panel open: {panel}")
    stage.ask("vr", "off", patience=30)
    off = stand(stage, STAND + 20, lambda now, action: action == REST)
    stage.note(off=off)
    stage.expect(off[-1][2] == REST, f"with VR off the figure rests by itself as the game has it: {off}")
