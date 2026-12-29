"""A game whose gun goes back to the right hip and comes out of it again."""
import math

from fake_human import Followed
from fake_player import Player


class HolsterPlayer(Followed, Player):
    """The hand that has brought the gun to the hip closed, and opens there, puts it away; a closed pull up and ahead draws it. Faults:
    `lowered` puts the gun of any open hand at the hip away, `deaf` none, `slow` draws nothing for a while after, `lost` draws never."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.came, self.closed_at, self.start, self.away_at, self.pulse = fault, False, None, None, -math.inf, -math.inf

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)
        (x, y, z), closed = self.hands[1][:3], self.pressed.get(("grip", "r"), 0) >= .6
        there = .16 <= x <= .43 and .78 <= y <= 1.18 and -.13 <= z <= .14
        if self.drawn:
            self.came = self.came or not there
            put = there and self.came and not closed and (self.closed_at is not None or self.fault == "lowered") and self.fault != "deaf"
            self.closed_at = (self.closed_at or self.time) if there and self.came and closed else None
            if put:
                self.drawn, self.came, self.closed_at, self.away_at, self.pulse = False, False, None, self.time, self.time + .15
            return
        self.start = None if not closed else (x, y, z) if there and self.start is None else self.start
        ready = self.fault != "lost" and not (self.fault == "slow" and self.time - self.away_at < 3)
        if self.start and ready and y - self.start[1] > .20 and self.start[2] - z > .14:
            self.drawn, self.came, self.start, self.pulse = True, False, None, self.time + .15

    def answer(self, *words, patience=20):
        reply = super().answer(*words, patience=patience)
        if words[:2] == ("pad", "status") and self.time < self.pulse:
            reply["buttons"] |= 8
        return reply
