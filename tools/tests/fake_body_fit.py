"""A parked rider, truck driver and walker with head, arm and fit observations."""
import json
import math

from fake_truck import TruckPlayer


class BodyFitPlayer(TruckPlayer):
    def __init__(self, scene="open-ground", fault=""):
        super().__init__(fault)
        self.stage.context["scene"] = scene
        self.driving, self.riding_board = scene != "interior", scene == "open-ground"
        self.mode = {"open-ground": "board_height_cm", "vehicle": "truck_seat_cm", "interior": "camera_height_cm"}[scene]
        self.panel.fit.update(camera_height_cm=2, board_height_cm=-3, truck_seat_cm=4)
        self.room = [0, self.neutral, 0]
        self.physical = self.room[:]
        self.stage.look.side_effect = self.photograph
        self.photographed = None

    def photograph(self, name):
        """The simulator's record beside each look. `old_picture` keeps showing the pose of the first one."""
        if self.photographed is None or self.fault != "old_picture":
            self.photographed = self.physical[:], self.turned[1]
        (x, y, z), pitch = self.photographed
        half = math.radians(pitch) / 2
        eyes = [{"position": [x + dx, y, z], "orientation": [math.sin(half), 0, 0, math.cos(half)], "fovRadians": [-.9, .9, .9, -.9]}
                for dx in (-.0315, .0315)]
        record = {"submittedProjectionViews": eyes, "views": [{"fovDeg": {"l": -54, "r": 44, "u": 55, "d": -55}}] * 2}
        if self.fault != "no_record":
            (self.stage.folder / f"{name}.json").write_text(json.dumps(record), encoding="utf-8")
        if self.fault == "menu_after_picture" and name == "recenter_twice":
            self.pages = [19]

    def bend(self, yaw=0, pitch=0, roll=0, x=0, y=1.7, z=0):
        super().bend(yaw, pitch, roll, x, y, z)
        self.physical = [x, y, z]

    def wait(self, seconds):
        if self.panel.open:
            self.time += seconds
        else:
            super().wait(seconds)

    def simulate(self, *lines):
        before = self.recenter_hits
        super().simulate(*lines)
        if self.recenter_hits != before and self.fault != "label_only":
            self.room = self.physical[:]

    def answer(self, *words, patience=20):
        lift = (self.panel.fit["board_height_cm"] if self.fault == "wrong_fit" else self.panel.fit[self.mode]) / 100
        level = {"open-ground": 1.57, "vehicle": 1.0, "interior": 1.61}[self.stage.context["scene"]] + lift
        if words == ("path", "marks", "latest"):
            frame = self.path(self.frame)[-1]
            x, y, z = [p - r for p, r in zip(self.physical, self.room)]
            if self.fault == "small_motion_lost" and .01 < abs(y) < .14:
                x = y = z = 0
            tick = round(self.time * 1000) + 1
            frame[11:20] = [0, 0, level, 0, 1, 0, 0, 0, 1]
            drift = .12 if self.fault == "nod_loses_height" and self.turned[1] <= -55 else 0
            height = level + (0 if y < -.2 and self.fault == "head_ignores_lean" else y) - drift
            return dict(recording=True, frames=[frame], marks=[[tick, frame[0], x, -z, height]])
        row = super().answer(*words, patience=patience)
        if words == ("people", "cabin") and self.fault == "drifting_cab" and self.turned[1] <= -55:
            row["truck"]["position"][0] += .12
        if words == ("panel",):
            row["height_control"] = self.mode
        if words == ("arms",):
            for side, hand, sign in zip(("left", "right"), self.hands, (-1, 1)):
                wrist = [hand[0] - self.room[0], self.room[2] - hand[2], level + hand[1] - self.room[1]]
                if self.fault == "hand_loses_reference" and self.physical[1] - self.room[1] < -.2:
                    wrist[2] -= .14
                shoulder = [.17 * sign, .01, level - .25]
                if self.fault == "shoulder_above_eye" and side == "left":
                    shoulder[2] = level + .02
                elbow = [(a + b) / 2 - (i == 2) * .10 for i, (a, b) in enumerate(zip(wrist, shoulder))]
                row["retarget"]["current"][side].update(wrist=wrist, shoulder=shoulder, elbow=elbow)
                for joint, point in zip(("shoulder", "elbow", "wrist"), (shoulder, elbow, wrist)):
                    for key in ("last", "written"):
                        row[key]["joints"][side + "_" + joint] = {"model": point}
        return row
