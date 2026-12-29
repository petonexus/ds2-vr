"""A stand-in game that offers to climb onto something, and climbs by the pull of a hand on its edge."""
import math

from fake_player import Player

EDGE = (0.0, -0.35, -0.45)  # from the neutral eyes


class EdgePlayer(Player):
    """The game offers a climb after `walks` metres. A hand holds the edge from where it closed, and 12 cm down climb: of one hand,
    or of both when the panel says so. `one` is enough for a mod that forgets that."""

    def __init__(self, walks=1.0):
        super().__init__()
        self.walks, self.closed, self.climbs_until, self.reach, self.need, self.both, self.one = walks, {}, -1.0, 0.2, 0.12, False, False

    def off(self, side):
        y, z = self.hands[side][1:3]
        return max(abs(y - 1.7 - EDGE[1]), abs(z - EDGE[2]))

    def simulate(self, *lines):
        super().simulate(*lines)
        for side, name in enumerate("lr"):
            if f"grip {name} 0" in lines:
                self.closed.pop(side, None)
            if f"grip {name} 1" in lines and self.off(side) <= self.reach:
                self.closed[side] = self.hands[side][1]
        pulled = [side for side, y in self.closed.items() if y - self.hands[side][1] >= self.need]
        if len(pulled) >= (2 if self.both and not self.one else 1):
            self.climbs_until = self.time + 1.5

    def answer(self, *words, patience=20):
        if words[:3] == ("panel", "set", "climb_with_both"):
            self.both = words[3] == "1"
            return {"ok": True}
        if words == ("arms", "ledge"):
            climbing = self.time < self.climbs_until
            offered = not climbing and self.walks is not None and abs(self.where[1]) >= self.walks
            return {"ok": True, "offered": offered, "climbing": climbing, "holding": sum(1 << side for side in self.closed),
                    **({"grip": list(EDGE)} if offered or climbing else {})}
        said = super().answer(*words, patience=patience)
        if words == ("arms",) and self.time < self.climbs_until:
            self.climbs_until = self.time  # it comes to its end while the trial waits
        return said


class FarEdgePlayer(EdgePlayer):
    """Its one edge is behind him to the left, too far to come upon by chance."""

    places = (-9.0, -6.0), (-11.0, -6.0)

    def answer(self, *words, patience=20):
        self.walks = 0 if math.dist(self.where, self.places[1]) < 1.5 else None
        return super().answer(*words, patience=patience)


class LandingPlayer(EdgePlayer):
    """A jump and a climb bend the game's camera and body down for a second and a half. The mod keeps the eyes up and leaves only the hands
    meanwhile. With `sinks` the view goes down with them, with `whole` the body stays in it, and with `wears` the pod does."""

    def __init__(self):
        super().__init__()
        self.folds_from, self.sinks_too, self.whole, self.wears = -9.0, False, False, False

    @property
    def folded(self):
        return 0 <= self.time - max(self.folds_from, self.climbs_until - 1.5) < 1.5

    def simulate(self, *lines):
        super().simulate(*lines)
        if "click r down" in lines:
            self.folds_from = self.time + .8

    def path(self, after):
        frames = super().path(after)
        for frame in frames:  # the eyes fly with the body
            frame[4] += frame[22] - .7 * self.folded
            frame[13] += frame[22] - .7 * (self.folded and self.sinks_too)
        return frames

    def answer(self, *words, patience=20):
        reply = super().answer(*words, patience=patience)
        away = self.folded and not self.whole
        if words == ("vr", "status"):
            reply["vehicle_fade"] = {"gloves": {"folded": self.folded, "body_hidden": away, "worn": {"on_him": 0b1111, "hidden": 0b1111 if away and not self.wears else 0b1000}}}
        return {"ok": True, "hidden": away, "arm": {"from_body": [0, 0, -98.6 if away else 1.4]}} if words == ("odradek",) else reply
