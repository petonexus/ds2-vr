import math

from human_motion import Person, walk_back

LOW = 1.3
LIPS = (.01, LOW - .09, -.10, 0, 60, 0)
WALK = (0, .55)


def run(stage):
    """Compare crouched speed on the same strip before, during and after a breath. Use field-04 for level ground."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    person, rows = Person(stage, 5, LOW), {}
    stage.note(walks=rows)

    def frame():
        row = stage.ask("path", "marks", "latest")["frames"][-1]
        return row[1], row[20:23]

    def state():
        breath = stage.ask("vitals").get("breath") or {}
        stance = stage.ask("arms", "stance").get("stance")
        vr = stage.ask("vr", "status")
        return (stance, vr.get("breaths"), breath.get("current"), vr.get("breath_mmps"), vr.get("breath_sticks"))

    def segment(began, ended):
        seconds = (ended[0] - began[0]) / 1000
        if seconds < .1:
            stage.unknown(f"path recorder did not give a fresh sample: {began}, {ended}")
        return dict(speed=math.dist(began[1], ended[1]) / seconds, rise=ended[1][2] - began[1][2], seconds=seconds)

    def walk(name, holding=False):
        start, before = frame(), state()
        person.act(.7, walk=WALK)
        began = frame()
        person.act(.65)
        ended, after = frame(), state()
        row = rows[name] = dict(start=start[1], before=before, after=after, **segment(began, ended))
        if holding:
            row["release"] = []
            edge = until = frame()
            person.act(.22, fist_r=(0, 0))  # same crouch and stick across the release
            for _ in range(4):
                now = frame()
                row["release"].append(segment(until, now))
                until = now
                if len(row["release"]) < 4:
                    person.act(.22)
            row["released"] = state()
            row["release_total"] = segment(edge, until)
        person.act(.3, walk=(0, 0), fist_r=(0, 0))
        walk_back(stage)
        return row

    stage.head(y=LOW)
    stage.ask("path", "start")
    try:
        stage.until("physical crouch", lambda: stage.ask("arms", "stance").get("stance") == 1, 8)
        person.act(.7, r=LIPS)
        plain = walk("before")
        person.act(.8, fist_r=(1, .7))
        held = walk("held", holding=True)
        person.act(.5)
        after = walk("after")
    finally:
        stage.sim("input clear")
        stage.hands()
        stage.head()
        stage.ask("path", "stop")

    walks = plain, held, after
    if any(row[phase][0] != 1 or row[phase][2] is None for row in walks for phase in ("before", "after")):
        stage.unknown(f"the player did not stay crouched with a readable breath: {rows}")
    if held["before"][1] != plain["after"][1] + 1 or held["after"][2] >= held["before"][2] or held["released"][2] <= held["after"][2]:
        stage.unknown(f"the breath did not drain and recover across the sampled intervals: {held}")
    if held["released"][0] != 1 or any(math.dist(row["start"], plain["start"]) > .35 for row in walks):
        stage.unknown(f"the release changed stance or the walks started on different ground: {rows}")
    speed = (plain["speed"] + after["speed"]) / 2
    if speed < .2 or abs(plain["speed"] - after["speed"]) > .05 * speed:
        stage.unknown(f"the two ordinary walks disagree: {rows}")
    stage.expect(abs(held["speed"] - speed) <= .05 * speed, f"the held breath keeps the crouched walking speed within 5%: {rows}")
    stage.expect(all(abs(part["speed"] - speed) <= .10 * speed for part in held["release"]), f"no speed jump across the release: {held['release']}")
