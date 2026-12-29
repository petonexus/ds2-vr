from human_motion import Person
from human_throw import throw


def trial(stage):
    """His backpack and its load stay whole behind him, still and on a walk, and fade where a throw or a look back has them near his eyes. Scene slope-2."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    stage.weapon(False)  # a gun that an earlier trial left out keeps the hand from his back
    person, rows, seen = Person(stage, 7), [], {}
    stage.note(gear=seen, throws=rows, hands=stage.ask("arms").get("held"))

    def read():
        fade = stage.ask("vr", "status").get("vehicle_fade") or {}
        return {key: dict(fade.get(key) or {}) for key in ("backpack", "load")}

    def phase(name, seconds, **act):
        before, places = read(), []
        for _ in range(max(1, round(seconds / .3))):
            person.act(.3, **act)
            now = read()
            places.append({key: [now[key].get(what) for what in ("light", "inside_deg", "off_cm")] for key in now})
        seen[name] = {key: dict(faded=now[key].get("faded", 0) - before[key].get("faded", 0),
                                messages=now[key].get("messages", 0) - before[key].get("messages", 0), places=[row[key] for row in places]) for key in now}

    try:
        person.act(1)
        for name in ("ahead", "across"):
            before, after = read(), throw(stage, person, name, rows, during=stage.picture) or read()
            seen["throw " + name] = {key: {what: after[key].get(what, 0) for what in ("light", "inside_deg", "off_cm")} |
                                     dict(faded=after[key].get("faded", 0) - before[key].get("faded", 0)) for key in after}
        person.act(1.2)
        phase("still", 1.5)
        phase("walk", 2.4, walk=(0, .8))
        person.act(.8, walk=(0, 0))
        phase("look back", 1.2, head=(0, 1.7, 0, 95, -15, 0))
        stage.look("over-the-shoulder")
    finally:
        stage.sim("input clear")
        stage.neutral()
    quiet = sum(seen[name][key]["faded"] for name in ("still", "walk") for key in ("backpack", "load"))
    stage.expect(seen["still"]["backpack"]["messages"] > 0, f"the backpack is asked for its opacity: {seen['still']}")
    stage.expect(quiet == 0, f"behind him nothing fades: {seen}")
    stage.expect(not any(seen[name]["load"]["faded"] for name in ("throw ahead", "throw across")), f"a thrown piece flies whole: {seen}")
    stage.expect(seen["look back"]["backpack"]["faded"] > 0, f"and what is before his eyes from close by does: {seen['look back']}")
