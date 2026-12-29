"""The length of a ladder by both hands while its preview is up (issue 153): apart for the long one, together for the short one."""
import math

from gate_trial import comes
from placement_commit import builder_counts, builder_units, unit_total
from placement_trial import LADDER_MODELS, ToolWheel
from stage import AIM_PITCH

HAND = (.25, 1.35, -.30)                      # the right one points and stays, so that the preview does
SITE = (-.45, .10, -2.4)                      # where a preview came up in every run of toolsadjust on slope-2
# The game refuses SITE in every survey there, so nothing that opens there could lay a ladder. It took the first of these 20 times out of
# 20 and the next two about every other time, and then comes a fan round him.
SPOTS = ((-.36, 1.45, -2.4), (2.25, 1.15, 1.30), (-2.60, 1.15, 0)) + tuple((2.6 * math.sin(a), height, -2.6 * math.cos(a)) for height in (1.15, .1) for a in (i * math.pi / 6 for i in range(2, 11)))
LAYS = 1.6  # seconds: in toolsboth the game used the tool .6 after the hands had opened, and counted the ladder within 1.4
SPANS = {"start": .50, "apart": .70, "together": .30}  # metres between the hands: 20 cm of way, for the 15 that they need


class LadderHands:
    def __init__(self, stage, model):
        self.stage, self.model, self.name = stage, model, "start"
        self.aim(SITE)

    def aim(self, at):
        x, y, z = (a - b for a, b in zip(at, HAND))
        self.right = (*HAND, math.degrees(math.atan2(-x, -z)), math.degrees(math.atan2(y, math.hypot(x, z))) - AIM_PITCH, 0)
        self.span(self.name)

    def span(self, name):
        self.name = name
        self.stage.hands(left=(HAND[0] - SPANS[name], *HAND[1:], 0, 0, 0), right=self.right)

    def preview(self):
        """The preview that stands before him, with the length that the game says it has. Nothing while there is none."""
        p = self.stage.ask("gun", "placement").get("placement") or {}
        return p if p.get("tool") == self.model and p.get("visible") and p.get("ladder_variant") in (0, 1) else None

    def accepted(self):
        return (self.preview() or {}).get("checks_weapon_readiness") is True

    def spot(self):
        """A spot where the game would build, so that a ladder which is not laid there was left alone by the mod and not by the game."""
        for at in SPOTS:
            self.aim(at)
            self.stage.pause(.3)
            self.stands_again()
            if not self.accepted():
                continue
            self.stage.pause(.4)  # a preview on its way from one place to the next is accepted here and there
            self.stands_again()
            if self.accepted():
                self.stage.note(spot=at)
                self.aim(SITE)
                self.stage.pause(.4)
                return at
        self.stage.unknown("the game accepts no ladder round here, so hands that open could not lay one")

    def stands_again(self):
        """The preview stands. A hitch of the game takes it away, and then only a new pull of the trigger brings it back."""
        if self.preview():
            return
        self.stage.note(lapse=self.stage.ask("gun", "placement").get("placement"))
        self.stage.sim("trigger l 0")
        self.stage.pause(.3)
        self.stage.sim("trigger l 1")
        if not comes(self.stage, self.preview, 4):
            self.stage.unknown("the preview went away before the hands did anything, and a new pull does not bring it back")
        self.stage.pause(.4)

    def close(self, length, asked):
        """Both hands close and stay where they are. That changes nothing."""
        self.stands_again()
        self.stage.sim("grip l 1", "grip r 1")
        self.stage.pause(.6)
        now, presses = self.length(), self.presses()
        self.stage.note(**{f"closed_after_{asked}": {"length": now, "presses": presses}})
        self.stage.expect(now is not None, "the preview stays as both hands close")
        self.stage.expect(presses == asked and now == length, f"two hands that only close ask for no other length ({length} to {now}, {presses - asked} presses)")

    def laid(self):
        """How many ladders the game has counted, or how often it began to use the tool, which comes first. 0 is none."""
        trace = self.stage.ask("gun", "placement").get("trace") or ()
        return self.stage.ask("gun", "construction").get("submitted") or sum(event.get("state") in (3, 6) for event in trace)

    def open_hands(self, at, after):
        """He opens both hands, and his finger keeps the preview up, as to go on with one hand. That lays nothing."""
        stage = self.stage
        self.aim(at)
        stage.pause(.4)
        accepted = self.accepted()
        stage.sim("grip l 0", "grip r 0")
        stage.pause(.8)
        stands, laid = bool(self.preview()), self.laid()
        stage.note(**{f"opened_{after}": {"accepted": accepted, "stands": stands, "laid": laid}})
        stage.expect(stands and laid == 0, f"hands that open {after} with the trigger held lay nothing, and the preview stays (laid {laid}, preview {stands})")
        return accepted

    def keep(self, at):
        """The finger and one hand let go, and the other one only once the preview is gone. He keeps the ladder."""
        stage = self.stage
        self.aim(at)
        stage.pause(.4)
        accepted = self.accepted()
        stage.sim("grip l 0", "trigger l 0")
        stage.pause(2)
        stands = bool(self.preview())
        stage.sim("grip r 0")
        stage.pause(LAYS)
        laid = self.laid()
        stage.note(kept={"accepted": accepted, "stands": stands, "laid": laid})
        stage.expect(not stands and laid == 0, f"one hand that stays closed until the preview is gone lays nothing (laid {laid}, preview {stands})")
        return accepted

    def length(self):
        p = self.preview()
        return p and p["ladder_variant"]

    def presses(self):
        """How often the game took the button that changes the length, since the trace began."""
        return sum(bool(event.get("adjustment_pressed")) for event in self.stage.ask("gun", "placement").get("trace") or ())

    def ask_for(self, way, before, asked):
        """The hands go that way. One press of X comes of it, and the game shows the other length. No picture here: one held the
        simulator for 4 s on 25 December, and the mod let go of the preview meanwhile."""
        stage = self.stage
        self.span(way)
        changed = comes(stage, lambda: self.length() not in (None, before), 1.5)
        stage.pause(.7)
        now, presses = self.length(), self.presses()
        stage.note(**{way: {"before": before, "after": now, "presses": presses}})
        if now is None:
            stage.unknown("the preview went away while the left hand moved")
        stage.expect(presses == asked, f"hands {way} press X once and no more ({presses - asked + 1} times)")
        if not changed:
            self.by_button(way, before)
        stage.expect(now != before, f"hands {way} change the length, and it stays ({before} to {now})")
        return now

    def by_button(self, way, before):
        """The game did not follow the hands. Does it follow the button of the controller?"""
        stage = self.stage
        stage.sim("grip l 0", "grip r 0")
        stage.press("x", 180)
        by_button = comes(stage, lambda: self.length() not in (None, before), 1.5)
        stage.note(by_button=bool(by_button))
        stage.expect(not by_button, f"the game changes the length for the button, but not for hands {way}")
        stage.unknown("one press came and the game kept the length, for the hands as for the button: this ladder has only one here")

    def run(self):
        stage = self.stage
        stage.ask("gun", "placement", "start")
        if not stage.ask("gun", "construction", "start").get("ok"):
            stage.unknown("the mod cannot say whether a ladder was laid")
        try:
            stage.head(pitch=-17)
            self.span("start")
            stage.pause(.2)
            stage.sim("trigger l 1")
            if not comes(stage, self.preview, 4):
                stage.unknown("the game shows no ladder with a length at this site")
            spot = self.spot()
            self.stands_again()
            first = self.length()
            self.close(first, 0)
            ways = ("apart", "together") if first == 0 else ("together", "apart")
            second = self.ask_for(ways[0], first, 1)
            self.open_hands(spot, "after one change")
            self.aim(SITE)
            stage.pause(.4)
            self.close(second, 1)
            self.span("start")  # back to where they began: with the step of 15 cm from the farthest, this asks for the first again
            back = comes(stage, lambda: self.length() == first, 1.5)
            stage.pause(.7)
            stage.note(back={"length": self.length(), "presses": self.presses()})
            stage.expect(back and self.presses() == 2, f"and hands {ways[1]} change it back with one press ({second} to {self.length()}, {self.presses()} presses in all)")
            could = self.keep(spot)
            stage.sim("trigger l 1")
            if not comes(stage, self.preview, 4):
                stage.unknown("the preview does not come back after he let go of it")
            self.close(first, 2)
            if not self.open_hands(spot, "after both changes") or not could:
                stage.unknown("the game no longer accepts the spot, so hands that open there could not lay a ladder")
            stage.sim("trigger l 0")
            stage.pause(LAYS)
            stage.expect(self.laid() == 0, f"and the trigger that he lets go of after that lays nothing either (laid {self.laid()})")
        finally:
            stage.sim("grip l 0", "grip r 0")
            stage.pause(.6)  # without the trigger, hands that open lay it
            stage.sim("trigger l 0", "trigger r 0")
            stage.pause(.35)
            stage.note(trace=stage.ask("gun", "placement", "stop").get("trace", []))
            stage.ask("gun", "construction", "stop")
            stage.hands()


def run_length(stage):
    wheel = ToolWheel(stage)
    wheel.ready()
    if stage.ask("gun", "construction", "climb").get("action") != 1 or wheel.held():
        stage.unknown("start on foot with empty hands")
    try:
        model = wheel.equip_first(LADDER_MODELS, "ladder")
        wheel.close()
        carried = stage.ask("gun", "equipment", "builders")
        units = builder_units(carried, model)
        stage.note(model=model, charges=unit_total(units), carried=builder_counts(carried, "carried"))
        LadderHands(stage, model).run()
        after = stage.ask("gun", "equipment", "builders")
        stage.expect(builder_units(after, model) == units and builder_counts(after, "carried") == builder_counts(carried, "carried"),
                     "no ladder was planted and none was spent")
    finally:
        wheel.close()
        if stage.ask("gun", "construction", "climb").get("action") == 1 and wheel.held():
            stage.press("y", 180)
            stage.until("empty hands after the ladder", lambda: not wheel.held(), 4)
