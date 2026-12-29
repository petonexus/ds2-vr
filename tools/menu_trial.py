"""The ways to the game's menu from the world, and what the headset shows until it is there."""
from human_motion import REST, Person, cross, unit, watch, ypr

HAND = -.06, 1.30, -.33  # the left hand of somebody who reads his watch, as in human_wrist
START = 0x10
WAIT = 6  # seconds


def on_the_watch(left, gap):
    """The right grip whose finger lies `gap` metres in front of the watch of this left grip. core/wrist.cpp and core/hand_signs.h
    say where the watch and the fingertip are."""
    eyes = unit([e - h for e, h in zip((0, 1.7, 0), left[:3])])  # `watch` turns the back of the hand there
    along = unit([a - eyes[0] * b for a, b in zip((1, 0, 0), eyes)])
    spot = [p + eyes[i] * (.05 + gap) - along[i] * .03 for i, p in enumerate(left[:3])]
    fingers = unit((-.75, -.35, -.55))  # from the right, a little down and ahead
    up = unit([a - b * fingers[1] for a, b in zip((0, 1, 0), fingers)])
    y, z = tuple(-c for c in fingers), tuple(-c for c in up)  # a grip has the fingers toward -Y and the thumb toward -Z
    x = cross(y, z)
    return (*(s + .10 * b + .03 * c for s, b, c in zip(spot, y, z)), *ypr(x, y, z))


class Menus:
    def __init__(self, stage, seed=3):
        self.stage, self.person, self.rows = stage, Person(stage, seed), []
        stage.note(openings=self.rows)

    def held(self):
        self.stage.sim("btn menu press 1300")

    def touched(self):
        """He looks at the watch and lays a finger of the open right hand on it."""
        left = watch(HAND)
        self.person.act(.5, l=left, r=on_the_watch(left, .25), head=(0, 1.7, 0, 10, -44, 0))
        self.person.act(.4)
        self.person.act(.25, r=on_the_watch(left, .02))
        self.person.act(.25)

    def opens(self, way):
        """Opens the menu that way and says when the game saw Start, when its menu was there and what the headset showed meanwhile."""
        stage = self.stage
        began = stage.clock()
        way()
        row, shown = dict(way=way.__name__), []
        while stage.clock() - began < WAIT:
            now = stage.clock()
            vr, menu, pad = stage.ask("vr", "status"), stage.ask("menu"), stage.ask("pad", "status")
            if pad["buttons"] & START and "start" not in row:
                row["start"] = round(now - began, 3)
            if not shown or shown[-1][1:] != [vr["state"], vr["first_person"], menu.get("pages")]:
                shown.append([round(now - began, 3), vr["state"], vr["first_person"], menu.get("pages")])
            if menu.get("pages") and vr["state"] == "screen":
                row["menu"] = round(now - began, 3)
                break
        row["shown"] = shown
        self.rows.append(row)
        stage.expect("menu" in row, f"{way.__name__}: the game's menu opens: {shown}")
        states = [state for _, state, _, _ in shown]
        flat = states.index("screen")
        stage.expect(stage.ready not in states[flat:], f"{way.__name__}: once flat the picture stays flat until the menu is there: {shown}")
        stage.expect(not stage.ask("panel").get("open"), f"{way.__name__}: the mod's panel stays shut")

    def closes(self):
        stage = self.stage
        self.person.act(.4, **REST)
        stage.pause(1.5)  # it opens with a movement, and a button pressed meanwhile is lost
        stage.press("menu")
        stage.until("both eyes back after the menu", lambda: stage.ask("vr", "status")["state"] == stage.ready, 15)
        stage.expect(not stage.ask("panel").get("open"), "a short press in the menu closes it and opens no panel")
        stage.pause(1)
