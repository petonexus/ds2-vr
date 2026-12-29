"""A stand-in game with the canteen: a left hand that comes to the mouth twice, closed all the way, drinks from it."""
import math

from fake_player import Player

CANTEEN, MOUTH = (-.22, 1.11, .03), (0, 1.61, -.09)


class DrinkPlayer(Player):
    """`fault`: `once` drinks the first time already, `open` with an open hand too, `breath` with a hand that closes at the mouth, `dry`
    takes no water, `deaf` never drinks."""

    def __init__(self, fault="", carried=True):
        super().__init__()
        self.fault, self.carried = fault, carried
        self.grip, self.closed, self.whole, self.away, self.times = (-.17, 1.0, -.1), False, False, True, 0
        self.asks, self.since, self.came = 0, None, 0
        self.stage.sim_sample.side_effect = self.sample

    def sample(self, *lines):
        self.time += .02
        self.hand(lines)

    def simulate(self, *lines):
        super().simulate(*lines)
        self.hand(lines)

    def hand(self, lines):
        for line in lines:
            if line.startswith("hand l grip pose"):
                self.grip = tuple(map(float, line.split()[4:7]))
            if line.startswith("grip l "):
                self.closed = float(line.split()[2]) > .5
        apart = math.dist(self.grip, MOUTH)
        if apart > .32:
            self.away, self.whole = True, self.closed or self.fault in ("open", "breath")
        self.whole &= self.closed or self.fault in ("open", "breath")
        if not self.whole or self.time - self.came > 4:
            self.times = 0
        if apart < .22 and self.away and (self.closed or self.fault != "breath"):
            self.away = False
            if not self.whole:
                return
            self.times, self.came = self.times + 1, self.time
            if self.times >= (1 if self.fault == "once" else 2) and self.fault != "deaf":
                self.asks, self.since, self.times = self.asks + 1, self.time, 0

    def answer(self, *words, patience=20):
        if words != ("drink", "status"):
            return super().answer(*words, patience=patience)
        drinks = self.since is not None and self.time - self.since < 3
        in_hand = drinks and self.time - self.since > .8
        return {"ok": True, "fresh": True, "carried": self.carried, "walks": True, "drinks": drinks, "asked": False,
                "water": 600 - (0 if self.fault == "dry" else 8 * self.asks), "holds": 1000, "asks": self.asks, "begun": self.asks,
                "left": .05 if in_hand else math.dist(self.grip, CANTEEN)}
