"""Head and arm checks using the same body pose in a parked ride or at rest on foot."""
import json
import math

from body_measure import body_mark, context, minus, point
from picture_pose import degrees_between, drawn_pose
from truck_measure import local


SCENES = {
    "open-ground": ((14, True), "board_height_cm", .29),
    "vehicle": ((14, False), "truck_seat_cm", .17),
    "interior": ((1, False), "camera_height_cm", .12),
}


class BodyFit:
    def __init__(self, stage):
        self.stage = stage
        scene = stage.context.get("scene")
        if scene not in SCENES:
            stage.broken("use the parked board, parked truck or quiet interior")
        self.actor, self.key, self.depth = SCENES[scene]
        self.rows, self.last, self.visit = {}, 0, None
        stage.note(body_fit=self.rows, height_control=self.key)
        self.require_pose(start=True)

    def require_pose(self, start=False):
        stage = self.stage
        held = context(stage.ask("arms"))
        vr, menu = stage.ask("vr", "status"), stage.ask("menu")
        pad = stage.ask("pad", "status")
        ready = (held == self.actor and vr.get("state") == "eyes" and vr.get("first_person") is True and
                 menu.get("known") and menu.get("ready") and menu.get("pages") == [])
        if start and not ready:
            stage.broken("start parked or standing in local first person")
        stage.expect(ready, "keep the same first-person posture")
        if not pad.get("fresh") or any(pad.get(key) != 0 for key in ("lx", "ly", "rx", "ry", "lt", "rt", "buttons")):
            stage.unknown("the pose check requires neutral, fresh controls")
        if self.actor[1]:
            visit = vr.get("board_visit")
            if type(visit) is not int or visit <= 0:
                stage.unknown("no confirmed local board visit")
            if self.visit is not None:
                stage.expect(visit == self.visit, "stay on the same local board")
            self.visit = visit
        elif self.actor[0] == 14:
            driver = (vr.get("vehicle_fade") or {}).get("driver") or {}
            if driver.get("camera_set") != 182:
                stage.unknown("no confirmed local truck camera")

    def sample(self, name):
        self.require_pose()
        stage = self.stage
        mark = body_mark(stage, self.actor, self.last)
        self.last = mark["source"]["tick"]
        frame = mark["frame"]
        forward, up = frame[14:17], frame[17:20]
        right = [forward[j] * up[k] - forward[k] * up[j] for j, k in ((1, 2), (2, 0), (0, 1))]
        if not all(.98 < math.hypot(*axis) < 1.02 for axis in (right, forward, up)):
            stage.unknown("no neutral camera basis for the measured headset pose")
        tracked = point(stage, mark.get("eye"), "tracked eye over the root")
        joints = mark["written"]["joints"]

        def joint(side, part):
            return point(stage, (joints.get(side + "_" + part) or {}).get("model"), side + " " + part)

        row = dict(eye=tracked, origin=frame[11:14], native_camera=frame[2:5], root=frame[20:23], frame=frame[0],
                   head=mark["head"], tick=self.last, path_delta_ms=mark["path_delta_ms"],
                   basis=(right, up, [-axis for axis in forward]), joints=mark["distances"],
                   wrists=[joint(s, "wrist") for s in ("left", "right")],
                   shoulders=[joint(s, "shoulder") for s in ("left", "right")],
                   native_shoulders=[(mark["source"]["joints"].get(s + "_shoulder") or {}).get("model") for s in ("left", "right")],
                   sockets=mark["written"].get("sockets"), native_sockets=mark["source"].get("sockets"),
                   right_grip=mark["arm_pose"].get("right_grip"),
                   arm_state=[(mark["arm_pose"].get(s) or {}).get("state") for s in ("left", "right")],
                   collar_turn=mark["arm_pose"].get("collar_turn"))
        first = self.rows.get("front")
        self.rows[name] = row
        if first is not None:
            stage.expect(math.dist(row["root"], first["root"]) < .08,
                         "the parked or standing body stays within 8 cm")
        if self.key == "truck_seat_cm":
            self.chassis(row, first)
        return row

    def chassis(self, row, first):
        stage = self.stage
        native = stage.ask("people", "cabin")
        cab, tick, drive = native.get("truck"), native.get("tick"), native.get("drive")
        if (native.get("ok") is not True or native.get("camera") != 182 or not cab or type(tick) is not int
                or abs(tick - row["tick"]) > 80 or type(drive) not in (int, float) or not math.isfinite(drive)):
            stage.unknown("no fresh native truck pose within 80 ms of the body write")
        position = point(stage, cab.get("position"), "truck position")
        eye = [origin + offset for origin, offset in zip(row["root"], row["eye"])]
        row.update(truck=position, truck_tick=tick, truck_eye=local(stage, cab, eye), native_drive=drive)
        stage.expect(abs(drive) < .06 and (first is None or math.dist(position, first["truck"]) < .035),
                     "the native truck remains parked within 3.5 cm")

    def pose(self, height, name, pitch=-15, lean=(0, 0, 0), hands=(0, 0, 0), picture=False):
        stage = self.stage
        x, y, z = lean
        stage.head(pitch=pitch, x=x, y=height + y, z=z)
        h, v, w = hands
        stage.hands(left=(-.30 + h, height - .24 + v, -.27 + w, 0, 30, 0),
                    right=(.30 + h, height - .24 + v, -.27 + w, 0, 30, 0))
        stage.pause(.65)
        measured = self.sample(name)
        if picture:
            stage.look(name)
            self.pictured(name, (x, height + y, z), pitch)
            self.require_pose()
        return measured

    def pictured(self, name, head, pitch):
        """The numbers and the picture judge the same moment only when both eyes were drawn for the head just measured."""
        try:
            shown = drawn_pose(json.loads((self.stage.folder / f"{name}.json").read_text(encoding="utf-8")))
        except (OSError, ValueError, KeyError, TypeError):
            shown = None
        half = math.radians(pitch) / 2
        if (shown is None or math.dist(shown[0], head) > .01
                or degrees_between(shown[1], (math.sin(half), 0, 0, math.cos(half))) > 1):
            self.stage.unknown(f"the {name} picture was not drawn for the measured head")

    def adjustment(self, key, original, baseline, active):
        stage = self.stage
        value = original[key]
        least = -30 if key == "truck_seat_cm" else -20
        change = -5 if value >= least + 5 else 5
        try:
            accepted = stage.ask("panel", "set", key, str(value + change))
            stage.expect(accepted.get("ok") is True, f"apply temporary {key} by 5 cm")
            stage.pause(.7)
            changed = self.sample(key)
            delta = changed["eye"][2] - baseline["eye"][2]
            wanted = change / 100 if active else 0
            label = "active height fit" if active else "other posture fit"
            stage.expect(abs(delta - wanted) < .02 and math.dist(changed["eye"][:2], baseline["eye"][:2]) < .025,
                         f"{label} gives only the expected eye height change")
        finally:
            restored = stage.ask("panel", "set", key, str(value))
            stage.expect(restored.get("ok") is True and stage.ask("panel").get("fit") == original,
                         f"restore {key} and every saved fit value")
        stage.pause(.7)

    def recenter(self):
        stage = self.stage
        stage.press("menu")
        stage.pause(2.2)
        panel = stage.until("the posture settings", lambda: (p := stage.ask("panel")).get("open") and p, 4)
        stage.expect(panel.get("height_control") == self.key, "the settings row matches the measured posture")
        target = stage.ask("panel", "where", "recenter").get("at")
        stage.expect(bool(target), "the panel offers recentering for this posture")
        stage.point(target)
        stage.until("the tracked ray to hover recenter", lambda: (p := stage.ask("panel")).get("hovered") == "recenter"
                    and p.get("pointer"), 3)
        stage.sim("trigger r .8")
        stage.pause(.25)
        stage.sim("trigger r 0")
        stage.until("the recenter to be accepted",
                    lambda: stage.ask("panel").get("recenter_note") in ("Recentered", "Centralizado"), 3)
        stage.ask("panel", "close")
        stage.pause(.6)

    def expect_offset(self, before, after, offset, label):
        expected = [sum(a * b for a, b in zip(offset, axis)) for axis in zip(*before["basis"])]
        self.stage.expect(math.dist(minus(after["eye"], before["eye"]), expected) < .035, label)

    def run(self, height):
        stage = self.stage
        original = stage.ask("panel").get("fit") or {}
        other = "board_height_cm" if self.key == "camera_height_cm" else "camera_height_cm"
        if not all(type(original.get(key)) in (float, int) for key in (self.key, other)):
            stage.unknown("no independent height controls")
        front = self.pose(height, "front", picture=True)
        if self.key == "camera_height_cm":  # on foot: 044 measured 35 cm between the eyes and the shoulders, a body has 25
            left, right = (front["eye"][2] - shoulder[2] for shoulder in front["shoulders"])
            stage.expect(0 < left <= .28 and 0 < right <= .28,
                         f"each shoulder stands below the eyes by at most 28 cm: left {left:.3f} m, right {right:.3f} m")
        down = self.pose(height, "look_55", -55)
        deep = self.pose(height, "look_72", -72, picture=True)
        for sample in (down, deep):
            stage.expect(abs(sample["eye"][2] - front["eye"][2]) < .02 and
                         math.dist(sample["eye"][:2], front["eye"][:2]) < .035, "pitch alone keeps the eyes in place")
        lean = (.07, -self.depth, -.6 * self.depth)
        bent = self.pose(height, "lean", -72, lean, picture=True)
        self.expect_offset(front, bent, lean, "the tracked lean reaches the eyes in all three axes")
        stage.expect(max(math.dist(a, b) for a, b in zip(bent["wrists"], front["wrists"])) < .08,
                     "the fixed controllers keep both written wrists within 8 cm")
        returned = self.pose(height, "return")
        stage.expect(math.dist(returned["eye"], front["eye"]) < .035, "returning restores the original eyes")
        stage.expect(max(math.dist(a, b) for a, b in zip(returned["shoulders"], front["shoulders"])) < .06,
                     "returning restores both shoulders within 6 cm")

        self.adjustment(self.key, original, returned, True)
        self.adjustment(other, original, returned, False)
        shift = (.04, -.12, -.05)
        shifted = self.pose(height, "before_recenter", lean=shift, hands=shift)
        self.expect_offset(returned, shifted, shift, "start from the shifted tracked pose before recentering")
        for name in ("recenter_once", "recenter_twice"):
            self.recenter()
            same = self.pose(height, name, lean=shift, hands=shift, picture=name == "recenter_twice")
            stage.expect(math.dist(same["eye"], returned["eye"]) < .035, "recenter restores the eye reference")
            stage.expect(max(math.dist(a, b) for a, b in zip(same["wrists"], returned["wrists"])) < .06,
                         "recenter restores both hands relative to the same seated or standing posture")
        stage.expect(stage.ask("panel").get("fit") == original, "the full saved fit remains intact")
