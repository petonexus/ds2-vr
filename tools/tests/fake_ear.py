import math

from fake_player import Player

EAR = (-0.14, 1.66, 0.07)


class EarPlayer(Player):
    """The left hand at its ear with Grip held shows the game's markings and goes on walking, unless one of these is wrong: they never
    come, go away again every fourth time, come without Grip, stay without the hand or when Grip opens, or Grip reaches the game."""

    def __init__(self, marked=True, flickers=False, open_hand=False, stays=None, scans=False, stops=False):
        super().__init__()
        self.marked, self.flickers, self.open_hand, self.keeps, self.scans_too = marked, flickers, open_hand, stays, scans
        self.left_pad, self.asked, self.ear_frames, self.on = stops, 0, 0, False

    def shows(self):
        grip = self.hands[0]
        there, closed = grip is not None and math.dist(grip[:3], EAR) < 0.12, self.pressed.get(("grip", "l"), 0) > 0.6
        self.on = there and (closed or self.open_hand) or self.on and (self.keeps == "hand" and closed or self.keeps == "grip" and there)
        return self.on

    def answer(self, *words, patience=20):
        answer = super().answer(*words, patience=patience)
        if words == ("pad", "status"):
            return {**answer, "buttons": answer["buttons"] & ~0x100 | (0x100 if self.scans_too and self.shows() else 0)}
        if words != ("vr", "status"):
            return answer
        self.asked += 1
        marks = self.shows() and self.shown == "eyes" and self.marked and not (self.flickers and self.asked % 4 == 0)
        self.ear_frames += marks
        return {**answer, "native_marks": marks, "ear_frames": self.ear_frames, "native_prompts": 0, "marks_apart_mdeg": 4000 if marks else -1}
