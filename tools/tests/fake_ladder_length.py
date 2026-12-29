"""A ladder in the preview with two lengths, for hands that pull it long and push it short (src/core/ladder_length.h)."""
import math

from fake_placement import PlacementPlayer
from stage import AIM_PITCH


class LengthPlayer(PlacementPlayer):
    """The flaws: `deaf` hands press nothing, `eager` ones press as they close, `twice` they press two times, `oneway` they never ask
    for the short one, `weak` the game does not take their press and takes the button's, `plants` the ladder is spent on the way,
    `far` no preview comes up here, and `single` a kit that has only the one length. Opened with the trigger held, `lays` hands lay the
    ladder at once, `late` ones when the trigger goes too, `breath` ones as the first hand lets go without it, and `hides` ones take the preview away. `refused` is a game that takes no spot, `lapse` one that drops the
    preview once until the trigger is pulled anew, and `shuts` a mod that drops it as both hands close."""

    def __init__(self, flaw=""):
        super().__init__()
        self.configure_build("slope-2", 107)
        self.flaw, self.from_span, self.opened, self.lays_at = flaw, None, False, None
        self.lapsed, self.pulled_at = flaw == "lapse", None

    def span(self):
        return math.dist(self.hands[0][:3], self.hands[1][:3])

    def previewing(self):
        return self.tool == 107 and bool(self.pressed.get(("trigger", "l")))

    def change_length(self, hands):
        self.adjustments.append({"adjustment_pressed": 10})
        if self.flaw != "single" and not (hands and self.flaw == "weak"):
            self.adjusted ^= 1

    def simulate(self, *lines):
        super().simulate(*lines)
        if "trigger l 1" in lines and not self.pulled_at:
            self.pulled_at = self.time
        elif "trigger l 0" in lines and self.pulled_at:
            self.lapsed = False
        self.pull_ladder()

    def place(self, *hands, **named):
        super().place(*hands, **named)
        self.pull_ladder()

    def pull_ladder(self):
        closed = self.previewing() and all(self.pressed.get(("grip", side), 0) > .6 for side in "lr")
        if not closed:
            held = bool(self.pressed.get(("trigger", "l")))
            if self.accepts() and self.flaw in (("lays",) if held else ("breath",)) and self.from_span is not None or self.opened and not held and self.flaw == "late":
                self.adjustments.append({"state": 6})  # the game uses the tool, and counts the ladder later
                self.lays_at = self.time + 1.3
            self.opened = held and (self.opened or self.from_span is not None)
            self.from_span = None
            return
        self.opened = False
        if self.from_span is None:
            self.from_span = self.span()
            if self.flaw == "eager":
                self.change_length(True)
        way = self.span() - self.from_span
        if abs(way) < .15 or self.flaw == "deaf" or self.flaw == "oneway" and way < 0:
            return
        self.from_span = self.span()
        if (way > 0) != bool(self.adjusted):
            self.change_length(True)
            if self.flaw == "twice":
                self.adjustments.append({"adjustment_pressed": 10})
            if self.flaw == "plants":
                self.tool_stock[107] -= 1

    def presses(self, button, ms=250):
        if button == "x" and self.previewing():
            return self.change_length(False)
        super().presses(button, ms)

    def accepts(self):
        """Not on the ground where the lengths are tried, but where the hand points at the hillside before him, as slope-2 has it."""
        return self.hands[1][4] + AIM_PITCH > 0 and self.flaw != "refused"

    def answer(self, *words, **kwargs):
        if self.lays_at and self.time >= self.lays_at:
            self.commit_count, self.lays_at = self.commit_count + 1, None
        said = super().answer(*words, **kwargs)
        if words[:2] == ("gun", "placement") and said["placement"]:
            said["placement"].update(restriction_mask=1 if self.accepts() else 2, checks_weapon_readiness=self.accepts())
            if self.lapsed and self.pulled_at and self.time > self.pulled_at + .5:
                said["placement"].update(visible=False, preview_position=None)
            if self.flaw == "far" or self.flaw == "hides" and self.opened or self.flaw == "shuts" and self.from_span is not None:
                said["placement"].update(visible=False, preview_position=None)
        return said
