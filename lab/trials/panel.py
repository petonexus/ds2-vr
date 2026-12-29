def trial(stage):
    """A short press of the menu button opens the panel and not the game's menu, a held one the game's menu, the right ray clicks its items on the trigger's release, and B closes it."""
    panel, state = (lambda *words: stage.ask("panel", *words)), (lambda: stage.ask("vr", "status").get("state"))
    turn, path = (lambda: panel().get("fit", {}).get("turn_degrees")), stage.folder / "checklist.json"
    def wait(what, test, seconds=3):
        stage.expect(stage.until(what, test, seconds), what)  # `until` fails on a game that is late, this on one that only says no
    def click(name, what, test):
        def aimed(spot=[]):  # an item may move as its tab fades in: its place is read again, and the hand turned when that changed
            if (at := panel("where", name).get("at")) and [at] != spot:
                stage.point(at)
                spot[:] = [at]
            return (now := panel()).get("hovered") == name and now.get("pointer")
        wait(f"the right ray hovers {name} with the pointer on the panel", aimed)
        before = panel()
        stage.sim("trigger r 1")
        stage.pause(0.3)
        stage.expect((now := panel()).get("frames", 0) > before.get("frames", 0) and all(now.get(k) == before.get(k) for k in ("fit", "tab", "list")), f"while {name} is held the panel is drawn and nothing changes")
        stage.sim("trigger r 0")  # the click is on the release
        wait(what, test)
    path.write_text('{"title": "Panel", "items": [{"id": "walk", "text": "Walk", "mark": null}, {"id": "turn", "text": "Turn", "mark": null}]}', encoding="utf-8")
    stage.expect(state() == stage.ready and panel("list", str(path)).get("items") == 2, "both eyes are up and the panel takes the checklist")
    was, on_view = turn() or 0, lambda: panel("where", "setting.1.more").get("at")
    try:
        stage.press("menu")
        stage.pause(3)  # a press that reached the game would have opened its menu by now
        wait("the panel is open on a short press and the game's menu is shut", lambda: panel().get("open") and state() == stage.ready)
        on_view() or click("group.0", "the comfort settings show", on_view)  # the panel keeps the group that was last on view
        click("setting.1.more", "the turn rises by 15", lambda: turn() == was + 15)
        click("tab.run", "the run tab shows", lambda: panel().get("tab") == "run")
        click("check.0.ok", "the item is marked on the panel and in the file", lambda: (panel().get("list") or {}).get("marked") == 1 and '"ok"' in path.read_text(encoding="utf-8"))
        click("tab.settings", "the settings tab shows", lambda: panel().get("tab") == "settings")
        click("setting.1.less", "the turn is as it was", lambda: turn() == was)
        stage.press("b")
        wait("B closes the panel", lambda: not panel().get("open"))
        for shown, seconds in (("screen", 10), (stage.ready, 15)):
            stage.game_menu() if shown == "screen" else stage.press("menu")
            wait(f"a held press opens the game's own menu and a short one closes it: {shown}", lambda: state() == shown and not panel().get("open"), seconds)
            stage.pause(1.5)  # it opens with a movement, and a button pressed meanwhile is lost
    finally:  # each step alone: one that fails neither stops the rest nor hides the failure that brought us here
        for undo in (lambda: panel("close"), lambda: was == turn() or panel("set", "turn_degrees", str(was)), stage.hands):
            try:
                undo()
            except Exception:
                pass
