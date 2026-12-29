"""A game whose Odradek stands at the left shoulder, which a scan opens, on foot and on the board."""
import math

from fake_player import Player


class SensorPlayer(Player):
    def __init__(self, board=False):
        super().__init__()
        self.hangs = False  # an arm that hangs from the camera, as the game has it in first person
        self.swings = False  # an arm that turns with the head while the player crouches
        self.trunk = True  # whether the mod draws a trunk to measure from
        self.reach = -0.2  # metres ahead of the eyes that the open arm brings the sensor: the game has it behind them
        self.scanning = True  # whether the hand at the ear, or a tap of the left grip on the board, starts a scan here
        if board:
            self.driving = self.riding_board = True
            self.stage.context["scene"] = "open-ground"

    def place(self, *words, **how):
        def at_ear():
            grip = self.hands[1]
            return grip is not None and math.dist(grip[:3], (0.14, self.head_y - 0.04, 0.07)) < 0.12
        was = at_ear()
        super().place(*words, **how)
        self.scans += at_ear() and not was and self.scanning and not self.driving

    def simulate(self, *lines):
        was = self.pressed.get(("grip", "l"), 0)
        super().simulate(*lines)
        self.scans += was > 0.5 >= self.pressed.get(("grip", "l"), 0) and self.scanning and self.driving

    def axes(self, way):
        way = math.radians(way)
        return {"right": [math.cos(way), math.sin(way), 0], "forward": [-math.sin(way), math.cos(way), 0], "up": [0, 0, 1]}

    def answer(self, *words, patience=20):
        eyes, head = [*self.where, 1.72], self.turned[0]
        if words == ("view",):
            return {"last": {"record": {"position": eyes, "basis": self.axes(self.yaw + head)}}}
        if words == ("odradek",):
            trunk = math.copysign(max(abs(head) - 60, 0), head)  # it follows the head from 60 degrees
            way = head if self.hangs or (self.swings and self.crouched) else trunk
            at = (-0.1, 0.5, 0) if self.hangs else (-0.4, self.reach, 0.05)
            aside = [sum(a * b for a, b in zip((at[0], at[1]), axis)) for axis in zip(
                *(self.axes(way - trunk)[name][:2] for name in ("right", "forward")))]
            axes = self.axes(self.yaw + trunk)
            sensor = {"world": [eye + sum(a * axes[name][i] for a, name in zip((*aside, at[2]), ("right", "forward", "up")))
                                for i, eye in enumerate(eyes)]}
            if self.trunk:
                sensor["from_trunk"] = [*aside, 1.72 + at[2]]
            return {"ok": True, "at_camera": self.hangs, "body_drawn": True, "to_parent": self.crouched, "animation": 87, "sensor": sensor}
        return super().answer(*words, patience=patience)
