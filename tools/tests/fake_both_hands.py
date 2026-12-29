"""A stand-in game whose mod aims a ladder's preview by both closed hands, or by the right one with the left one on it, and lays it when they open."""
import math

from fake_placement import PlacementPlayer


class BothHandsPlayer(PlacementPlayer):
    """Faults: `off` knows no second hand, `lost` drops the preview with the first open hand, `hasty` lays with the first one, `drags`
    takes the spot along with the hand that opens, `finger` pulls the trigger for it, `restless` never gives the same spot twice, `needs` shows nothing
    without the left trigger, `short` hands that go apart choose no length, `alone` a left hand by itself does nothing, `keeps` one that opens lays nothing,
    `tight` a long ladder fits only at the third spot, and `wall` nowhere."""
    LEVEL = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]

    def __init__(self, fault=""):
        super().__init__()
        self.configure_build("slope-2", 107)
        self.fault, self.both, self.left, self.kept, self.looks, self.span = fault, fault != "off", False, None, 0, None
        self.spots = set()
        self.number, self.watched_number, self.laid_number = 0, None, None  # each preview that comes up anew is another one

    def ask_preview(self):
        """The spot along the way of whoever aims: 2 m ahead, and half a metre more from the far one of both hands."""
        left, right = self.hands
        if self.both and self.closed("l") and self.closed("r"):
            way = [b - a for a, b in zip(left[:3], right[:3])]
            yaw = math.degrees(math.atan2(-way[0], -way[2]))
        else:
            yaw = right[3]
        self.looks += self.fault == "restless"
        return [round(-2 * math.sin(math.radians(yaw)) + .2 * self.looks, 4), 0, -2.5 if self.both and self.closed("l") and self.closed("r") else -2]

    def between(self):
        """Both closed hands hold it, or the left one alone, which is enough to show it out before the eyes and well below them."""
        x, y, z = self.hands[0][:3]
        on_it = self.left and math.hypot(x, z) >= .22 and y <= 1.7 - .34
        return self.both and self.closed("l") and (self.closed("r") or on_it) and (self.fault != "needs" or bool(self.pressed.get(("trigger", "l"))))

    def place(self, *hands, **named):
        super().place(*hands, **named)
        span = math.dist(self.hands[0][:3], self.hands[1][:3])
        if not self.between() or self.span is None:
            self.span = span
        elif abs(span - self.span) >= .15 and self.fault != "short":
            self.adjusted, self.span = int(span > self.span), span

    def fits(self, spot):
        if self.closed("l") and self.closed("r") and self.adjusted:
            self.spots.add(tuple(spot))
        return self.fault not in ("tight", "wall") or not self.spots or self.fault == "tight" and len(self.spots) > 2

    def closed(self, side):
        return self.pressed.get(("grip", side), 0) > .6

    def answer(self, *words, **kwargs):
        if words[:2] == ("set", "ladder.both"):
            self.both = words[2] == "1" and self.fault != "off"
            return {"ok": True}
        if words[:2] == ("set", "ladder.left"):
            self.left = words[2] == "1" and self.fault != "alone"
            return {"ok": True}
        reply = super().answer(*words, **kwargs)
        if words == ("gun", "construction", "watch"):
            self.watched_number = self.number
        if words[:2] == ("gun", "construction") and self.laid_number not in (None, self.watched_number):
            reply.update(submitted=0, built=0)  # the receipt is for the preview that was watched
        if words[:2] != ("gun", "placement") or not reply["placement"]:
            return reply
        seen = reply["placement"]
        if self.kept or seen["visible"] or self.between():
            spot = self.kept or self.ask_preview()
            seen.update(visible=True, attack_state=4, preview_position=spot, preview_axes=self.LEVEL,
                        restriction_mask=4, checks_weapon_readiness=self.fits(spot))
        return reply

    def simulate(self, *lines):
        were = self.between()
        spot = self.ask_preview() if were else None
        super().simulate(*lines)
        still = self.closed("l"), self.closed("r")
        if were and any(still) and not all(still) and self.fault != "lost":
            self.kept = spot
            if self.fault == "drags":
                self.kept = [spot[0] + .3, *spot[1:]]
        if were and self.left and not any(still) and self.fault != "keeps":
            self.kept = spot
        if (self.kept and not any(still)) or (self.kept and self.fault == "hasty"):
            self.controls.append((round(self.time * 1000), 64 | 2 * (self.fault == "finger")))
            self.laid_number = self.number
            self.finish_construction(self.answer("gun", "placement")["placement"])
            self.kept = None
        self.number += not self.pressed.get(("trigger", "l")) and not self.between() and not self.kept
