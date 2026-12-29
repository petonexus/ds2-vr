from human_motion import REST, Person, walk_back

LIPS = (.01, 1.61, -.10, 0, 60, 0)  # the palm of a hand that covers the mouth of a head at 1.7 m


def trial(stage):
    """An open hand that closes before the mouth holds the game's own breath, also at a slow walk, and gives it back as it opens. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    person, rows = Person(stage, 5), {}
    stage.note(breath=rows)

    def act(name, seconds, **to):
        person.act(seconds, **to)
        status, gauge = stage.ask("vr", "status"), stage.ask("vitals").get("breath") or {}
        rows[name] = dict(began=status.get("breaths"), may=status.get("breath_open"), running=status.get("running"),
                          left=gauge.get("current"), most=gauge.get("maximum"), stance=stage.ask("arms", "stance").get("stance"),
                          buttons=stage.ask("pad", "status")["buttons"])
        return rows[name]

    try:
        rest = act("rest", 1.5)
        if not rest["may"] or rest["left"] is None:
            stage.unknown(f"no ordinary walk with a breath to hold: {rest}")
        act("open hand at the mouth", .9, r=LIPS, fist_r=(0, 0))
        held = act("held", 3, fist_r=(1, .7))
        stage.look("held")
        slow = act("held at a slow walk", 1.2, walk=(0, .4))
        gone = act("opened", .4, fist_r=(0, 0), walk=(0, 0))
        after = act("after", 3, r=REST["r"])
        stage.look("after")
    finally:
        stage.sim("input clear")
        stage.hands()
        walk_back(stage)
    stage.expect(held["began"] == rest["began"] + 1, f"the game begins to hold the breath, once: {held}")
    stage.expect(held["left"] < rest["left"] - .03 * rest["most"], f"and the breath goes down: {held}")
    stage.expect(slow["left"] < held["left"] and not slow["running"], f"it goes on at a slow walk, which is no run: {slow}")
    stage.expect(after["left"] > gone["left"] and after["began"] == held["began"], f"an open hand breathes again: {after}")
    stage.expect(after["stance"] == rest["stance"], f"and he stands as before: {after}")
