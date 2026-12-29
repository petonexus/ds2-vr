"""The left wrist beside a menu and in the world, and the mark from afar: what the trials watchview, goalarrow and marktrigger share."""
import math

import gate_trial as gate
from action_trial import LOOK_FAR, Actions
from human_motion import watch
from menu_trial import HAND, START, Menus, on_the_watch

VIEW, X = 0x20, 0x4000
LABEL = 3, .11            # how many times as wide as high the label at the wrist is, and the most that it is wide, in metres
WRIST = -.05, 1.25, -.3, -171, -33, 105  # the left grip and the head of somebody who opens the orders, as in the trial wrist
LOOK = 27, -54
ORDERS = .567             # metres: the width of the panel with the goal
EAR = -.14, 1.66, .07, 0, 70, 0  # the left grip beside the ear of a head at 1.7 m, as in the trial earmarks
LOW = (-.4, .95, -.1, 0, -30, 0), (.4, .95, -.1, 0, -30, 0)  # both hands out of the picture
NEAR, OUT = .15, .42      # metres ahead of the eyes: his hands went from 13 to 43 cm (S014, 48:03)
OFF = 12                  # degrees that the arrow may be off: half a step, the 4 that it waits, and a panel that still follows


def wrap(degrees):
    return (degrees + 180) % 360 - 180


def latest(stage):
    """The newest frame of `path`: position, forward and up of the camera from 2 on, of the view from 11 and of the body from 20."""
    return stage.ask("path", str(stage.ask("path")["count"] - 1))["frames"][-1]


class Finger:
    """The right index finger on the watch and off it, while somebody reads the game's own pad."""

    def __init__(self, stage):
        self.stage, self.menus, self.left, self.rows = stage, Menus(stage), watch(HAND), {}
        stage.note(finger=self.rows)

    def goes(self, name, gap, seconds=.6, **fists):
        """The finger goes that many metres from the watch and stays there. View and Start, as often as each went down meanwhile."""
        down, was = [], self.stage.ask("pad", "status")["buttons"]

        def read(_):
            nonlocal was
            now = self.stage.ask("pad", "status")["buttons"]
            down.extend(word for word, button in (("view", VIEW), ("start", START)) if now & ~was & button)
            was = now
        person = self.menus.person
        person.act(.25, r=on_the_watch(self.left, gap), watch=read, **fists)
        person.act(seconds, watch=read)
        self.rows[name] = down
        self.stage.expect(not was & VIEW, f"{name}: View is let go again")
        return down

    def label(self, name):
        """The label that hangs at the wrist in a picture."""
        record = self.stage.picture(name, full=True)
        hand = record["handL"]["grip"]
        return [layer["sizeM"] for layer in record["layers"] if layer["type"] == "quad" and math.dist(layer["pose"][:3], hand[:3]) < .16
                and layer["sizeM"][0] <= LABEL[1] and abs(layer["sizeM"][0] / layer["sizeM"][1] - LABEL[0]) < .2]


class Goal:
    """The way to the goal on the watch against the game's own mark."""

    def __init__(self, stage):
        self.stage, self.rows = stage, []
        stage.note(arrows=self.rows)
        said = gate.goal_marks(stage)
        stage.note(goal=said)
        if said["answer"] == "not answered":
            stage.unknown(f"the marks of the current mission cannot be told: {said['why']}")
        self.marks = [mark for mark in said.get("marks", []) if mark["kind"] in (3, 4) and mark["task"] < 0]

    def shown(self):
        return self.stage.ask("vr", "status")["goal_arrow"]

    def look(self, yaw):
        """He turns there and only then looks at his watch, so that the panel opens straight before him."""
        stage, (x, y, z, turn, *rest) = self.stage, WRIST
        stage.hands()
        stage.head(yaw=yaw)
        stage.pause(.6)
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        stage.hands(left=(x * c + z * s, y, z * c - x * s, turn + yaw, *rest))
        stage.head(yaw=yaw + LOOK[0], pitch=LOOK[1])
        stage.pause(1)

    def reads(self, yaw):
        """The arrow with the player turned that way: beside the goal, along the floor to its mark, and as far as it is."""
        stage = self.stage
        self.look(yaw)
        record, arrow = stage.picture(f"goal-{len(self.rows)}", full=True), self.shown()
        panel = [layer["pose"] for layer in record["layers"] if layer["type"] == "quad" and abs(layer["sizeM"][0] - ORDERS) < .01]
        stage.expect(len(panel) == 1, "the panel with the goal is open")
        row = {"yaw": yaw, "arrow": arrow}
        self.rows.append(row)
        if not self.marks:
            return stage.expect(not arrow["shown"], f"no arrow for a goal without a place: {arrow}")
        stage.expect(arrow["shown"], f"an arrow beside the goal: {self.marks}")
        frame = latest(stage)
        view, ahead, body = frame[11:14], frame[14:17], frame[20:23]
        mark = min(self.marks, key=lambda mark: math.dist(mark["place"], body))
        far, (east, north) = math.dist(mark["place"], body), (p - v for p, v in zip(mark["place"][:2], view))
        row |= {"mark": mark, "metres": round(far, 1)}
        if mark["radius"] and far <= mark["radius"]:
            return stage.expect(arrow["here"] and arrow["step"] is None, f"inside the area it says that he is there: {row}")
        stage.expect(not arrow["here"] and abs(arrow["metres"] - far) <= max(2, .06 * far), f"the metres to the mark: {row}")
        if math.hypot(east, north) < 3:
            stage.unknown(f"he stands on the mark, which lies in no direction: {row}")
        # Clockwise from above: the mark from the room's front, and the panel from the room's front.
        head = record["head"]["pos"]
        row["wanted"] = wanted = round(math.degrees(math.atan2(east, north) - math.atan2(ahead[0], ahead[1])
                                                    - math.atan2(panel[0][0] - head[0], head[2] - panel[0][2])) % 360, 1)
        row["off"] = off = None if arrow["step"] is None else round(wrap(5 * arrow["step"] - wanted), 1)
        stage.expect(off is not None and abs(off) <= OFF, f"the arrow points along the floor to the mark: {row}")


class FarMark:
    """The trigger inside the circle that the wheel opened."""

    def __init__(self, stage):
        self.stage, self.actions, self.rows = stage, Actions(stage), []
        stage.note(pulls=self.rows)

    def says(self):
        return self.stage.ask("farmark")

    def opens(self):
        """The circle, and the game's own offer of a mark in it."""
        stage = self.stage
        stage.expect(self.says()["ok"] and self.says()["on"], f"the trigger's mark is there and on: {self.says()}")
        self.actions.choose(LOOK_FAR)
        gate.comes(stage, lambda: self.says()["offer"] == "ready", 3)
        said = self.says()
        stage.expect(said["open"] and said["turned"], f"the camera's ray goes with the head: {said}")
        if said["offer"] == "none":
            stage.unknown(f"the game offers no mark here, so the trigger may press nothing: {said}")

    def pulls(self, name, yaw, pitch):
        """One long pull while he looks there: X once, the game's mark where he looks, and the circle still open."""
        stage = self.stage
        for lower in 0, 4, 8, 12:  # the ridge is not as high everywhere
            stage.head(yaw=yaw, pitch=pitch - lower)
            stage.pause(1)
            if (before := self.says()).get("found") and before["offer"] == "ready":
                break
        down, was = 0, stage.ask("pad", "status")["buttons"]
        if not before.get("found") or before["offer"] != "ready":
            stage.unknown(f"{name}: nothing stands in the middle of the view: {before}")
        stage.sim("trigger r 1")
        end = stage.clock() + 1
        while stage.clock() < end:
            now = stage.ask("pad", "status")["buttons"]
            down, was = down + bool(now & ~was & X), now
            stage.pause(.02)
        stage.sim("trigger r 0")
        stage.pause(.5)
        after = self.says()
        self.rows.append({"name": name, "before": before, "after": after, "x": down})
        stage.expect(down == 1 and after["pressed"] == before["pressed"] + 1, f"{name}: one pull presses X once: {self.rows[-1]}")
        stage.expect(after["open"], f"{name}: the circle stays open")
        spare = max(3, .05 * math.dist(before["place"], self.eye()))  # a slope far away runs along the view
        stage.picture(name, full=True)  # with the mod's pin over the mark, which the game itself does not draw in there
        # The game wrote two more into its list for one press on 25 December 2026, and the one that lies nearest is judged.
        stage.expect(after.get("marks", 0) > before.get("marks", 0) and math.dist(after["mark"], before["place"]) < spare,
                     f"{name}: the game marks what is in the middle: {self.rows[-1]}")
        stage.expect(after.get("in_circle", 0) > 0, f"{name}: the mark shows in the circle: {self.rows[-1]}")
        return after["mark"]

    def by_hands(self, pushes):
        """Both open hands before the eyes go forward and back that many times, a quarter of a second each way."""
        def at(ahead):
            return [f"hand {side} grip pose {x:.3f} 1.67 {-ahead:.3f} 0 0 0" for side, x in (("l", -.09), ("r", .09))]

        stage = self.stage
        stage.hands((-.09, 1.67, -NEAR, 0, 0, 0), (.09, 1.67, -NEAR, 0, 0, 0))
        stage.pause(.3)
        for _ in range(pushes):
            for here, there in ((NEAR, OUT), (OUT, NEAR)):
                for i in range(1, 9):
                    stage.sim_sample(*at(here + (there - here) * i / 8))
                    stage.pause(.03)
        stage.sim(*at(NEAR))
        stage.pause(.5)
        return self.says()["open"]

    def shows(self):
        """After the circle: the game's marks over the view, gone by themselves, and with the hand at the ear once more. One picture of each."""
        stage, status = self.stage, lambda: self.stage.ask("vr", "status")
        stage.expect(gate.comes(stage, lambda: status()["native_marks"], 1.5), "the game's marks show as the circle closes")
        stage.hands(*LOW)
        stage.pause(.5)
        frames = status()["ear_frames"]
        stage.picture("marks-after-the-circle", full=True)
        stage.expect(status()["ear_frames"] > frames, "and they are drawn over the view")
        gone = gate.comes(stage, lambda: not status()["native_marks"], 8)
        stage.expect(gone, "they go by themselves")
        stage.pause(.5)
        stage.picture("no-marks", full=True)
        stage.hands(left=EAR)
        stage.sim("grip l 1")
        there = gate.comes(stage, lambda: status()["native_marks"], 3)
        stage.pause(.6)
        stage.picture("marks-at-the-ear", full=True)
        stage.sim("grip l 0")
        stage.hands()
        stage.expect(there, "the hand at the ear shows them again")

    def eye(self):
        return latest(self.stage)[11:14]

    def turned(self, first, second, degrees):
        """The marks lie as far from each other as the head turned, clockwise from above."""
        stage, at = self.stage, self.eye()
        one, two = (math.degrees(math.atan2(place[0] - at[0], place[1] - at[1])) for place in (first, second))
        stage.note(turned=round(wrap(two - one), 1))
        stage.expect(abs(wrap(two - one) - degrees) < 2, f"the mark goes with the head: {wrap(two - one):.1f} degrees, not {degrees}")
