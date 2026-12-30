"""An open hand that uses or collects what the game offers, as its button would (issues 150 and 152), and the silent count of offers."""
import math
import os

import scenes
from gate_trial import comes
from stage import REST
from truck_measure import Truck
from truck_way import TruckWay

X, Y = 0x4000, 0x8000
COLLECT, OTHERS_ON_Y = 179, (178, 180, 181, 247, 331)  # of kInputFunctions in src/decima/ride_offer.h
STRETCHED = (.15, 1.4, -.55, 0, 0, 0)
LOOKS = 10  # a second at the least. The mod looks every 40 ms, so 25 at its best


def offers(stage):
    """What the mod has counted of the game's offers: looks, missed, and a row for each function that was ever offered."""
    count = stage.ask("vr", "status").get("input_offers") or {}
    names = ("function", "button", "times", "tickets", "ms", "tap_ms", "hold_ms", "refused_ms")
    return dict(looks=count.get("looks", 0), missed=count.get("missed", 0),
                rows={row[0]: dict(zip(names, row)) for row in count.get("rows", ())})


def grown(before, after, function):
    """What came to one function's row between two counts."""
    old, new = before["rows"].get(function, {}), after["rows"].get(function, {})
    return {key: new.get(key, 0) - old.get(key, 0) for key in ("times", "ms", "tap_ms", "hold_ms", "refused_ms")}


def counted(stage, before, seconds):
    """The count goes on by itself, and nearly every look finds the game's table."""
    now = offers(stage)
    looks, missed = now["looks"] - before["looks"], now["missed"] - before["missed"]
    stage.note(input_offers=now, looks=looks, missed=missed, looked_for=round(seconds, 1))
    stage.expect(looks >= LOOKS * seconds, f"the mod looks at the game's offers all the time ({looks} looks in {seconds:.0f} s)")
    stage.expect(missed <= looks * .2, f"and nearly every look finds them ({missed} of {looks} missed)")
    return now


def watch(stage, button, seconds, done=lambda: False):
    """The spans in which the pad had this button, in seconds from now, read as often as the pipe allows."""
    began, spans, down = stage.clock(), [], False
    while (now := stage.clock() - began) < seconds and not done():
        pressed = bool(stage.ask("pad", "status")["buttons"] & button)
        if pressed and not down:
            spans.append([round(now, 3), None])
        if down and not pressed:
            spans[-1][1] = round(now, 3)
        down = pressed
        stage.pause(.02)
    return spans


def run_tap(stage):
    """At the truck's door the game wants a tap. A hand that stays closed must not make a hold of it."""
    Truck(stage, "reach_tap_start")
    way = TruckWay(stage)
    began, first = stage.clock(), offers(stage)
    try:
        way.out()
        way.at_the_door()
        door = offers(stage)
        way.stretch()
        stage.sim("grip r 1")
        spans = watch(stage, X, 2)
        stage.sim("grip r 0")
        stage.hands()
        stage.note(x_pressed=spans)
        stage.expect(len(spans) == 1, f"a hand that closes and stays closed at the door presses X once ({len(spans)} times)")
        stage.expect(spans[0][1] is not None and spans[0][1] - spans[0][0] <= .4,
                     f"where the game wants a tap, X comes up by itself while the hand stays closed ({spans[0]} s)")
        stage.expect(comes(stage, lambda: way.seated(way.read()), 10), "and he gets in, as with the button")
        now = counted(stage, first, stage.clock() - began)
        ride = grown(first, now, 168)
        stage.note(ride_offer_count=ride, at_the_door_count=grown(first, door, 168))
        stage.expect(ride["ms"] > 0, "the count has seen the offer to get in")
        stage.expect(ride["tap_ms"] > 0 and not ride["hold_ms"], f"and that the truck wants a tap ({ride})")
    finally:
        stage.sim("input clear")
        stage.ask("path", "stop")
        stage.head()
        stage.hands()


def run_hold(stage):
    """At a terminal that wants a hold, X is down for as long as the hand is closed, until the game leaves exploration for it.

    A page is only noted: the terminal of field-21 shows none in 20 s, to the button itself either (S018, trial 081)."""
    def exploring():
        info = stage.ask("vr", "status")
        return info if info["state"] == "eyes" and scenes.steady(stage.ask("menu")) == () else None

    def taken():
        return stage.ask("vr", "status")["state"] == "screen"

    def page():
        return scenes.steady(stage.ask("menu")) in (*scenes.INTERACTION, scenes.TERMINAL)

    began, first = stage.clock(), offers(stage)
    stage.hands()
    here = comes(stage, exploring, 15) or {}
    if here.get("ride_offer") != "terminal_hold":
        stage.unknown(f"start before a terminal that wants its button held ({here.get('ride_offer')})")
    stage.context["restore_private_scene"] = True
    opened = False
    try:
        for name, seconds, spare in (("short", .5, 1.5), ("long", 6, 0)):
            stage.hands(right=STRETCHED)
            stage.pause(.6)
            stage.sim("grip r 1")
            spans = watch(stage, X, seconds, taken)
            stage.sim("grip r 0")
            let_go = watch(stage, X, .5)
            stage.note(**{f"x_{name}": spans, f"x_{name}_after": let_go})
            stage.expect(len(spans) == 1, f"a hand that closes before the terminal holds X in one piece ({spans})")
            stage.expect(not let_go or let_go[0][1] is not None and let_go[0][1] < .3, f"and lets it go as it opens ({let_go})")
            opened = comes(stage, taken, spare)
            if name == "short":
                stage.expect(not opened, "a hand that closes for a moment does not open the terminal")
        stage.expect(opened, "a hand that stays closed opens the terminal, as the held button does")
        stage.note(page=bool(comes(stage, page, 10)))
    finally:
        stage.sim("input clear")
        stage.hands()
        if stage.ask("menu").get("pages"):
            stage.pause(scenes.UNFOLD)
            stage.press("b", 180)
            stage.until("the terminal to close", exploring, 12)
        elif opened:
            stage.press("b", 180)
            stage.note(back=bool(comes(stage, exploring, 12)))
    now = counted(stage, first, 0)
    use = grown(first, now, 191)
    stage.note(use_offer_count=use)
    stage.expect(use["hold_ms"] > 0, f"the count has seen that this prompt wants a hold ({use})")


class Gather:
    WAYS = (0, 90, 180, -90)
    LEG = 2.2  # seconds of each way, and back to where it began. DS2VR_TRIAL_LEG looks farther

    def __init__(self, stage):
        self.stage, self.seen = stage, set()
        self.leg = float(os.environ.get("DS2VR_TRIAL_LEG", self.LEG))

    def offered(self):
        """A competing Y row, even if disabled, vetoes the gesture in OnlyCollects."""
        report = self.stage.ask("arms", "inputs")
        if not report.get("ok") or report.get("action") != 1:
            self.stage.unknown("cannot confirm the on-foot offers")
        rows = report.get("offers") or ()
        self.seen |= {row["function"] for row in rows}
        return {row["function"] for row in rows if row["function"] in OTHERS_ON_Y or
                (row["function"] == COLLECT and not row.get("disabled") and not row.get("hold_flag"))}

    def look_for(self):
        """Walks four ways and back with both hands high, until the game offers something to collect. The way he then looks."""
        stage = self.stage
        for yaw in self.WAYS:
            for heading in (yaw, yaw + 180):
                stage.head(yaw=heading, pitch=-15)
                stage.pause(.3)
                began = stage.clock()
                stage.stick(0, 1)
                try:
                    while stage.clock() - began < self.leg:
                        if stage.ask("pad", "status")["buttons"] & Y:
                            stage.expect(False, "a walk with the hands high never presses Y")
                        if COLLECT in self.offered():
                            return heading
                        stage.pause(.05)
                finally:
                    stage.stick(0, 0)
                stage.pause(.3)
        return None

    def low(self, heading, side, distance=.45):
        """An open hand 65 cm under the eyes, out to that side of the head."""
        turn, out = math.radians(heading), distance if side == "r" else -distance
        c, s = math.cos(turn), math.sin(turn)
        low = (c * out, 1.05, -s * out, heading, 0, 0)
        # Turn the resting hand with the head. At 90 degrees its forward offset would otherwise look like a spread arm.
        x, y, z, yaw, pitch, roll = REST["l" if side == "r" else "r"]
        other = (c * x + s * z, y, -s * x + c * z, yaw + heading, pitch, roll)
        left, right = (other, low) if side == "r" else (low, other)
        self.stage.hands(left=left, right=right)

    def reach(self, heading):
        """Return inside the band, cross it with an open hand, then hold. The stick stays neutral throughout."""
        for distance in (.22, .34, .45):
            if self.offered() != {COLLECT}:
                self.stage.unknown("the exclusive crystal offer changed before the reach was complete")
            self.low(heading, "r", distance)
            if distance < .45:
                self.stage.pause(.10)
        return watch(self.stage, Y, 1.2)


def run_low(stage):
    """No saved scene is known to have something to collect near its start, so this looks for it, and says what else was offered."""
    stage.until("first person", lambda: stage.ask("vr", "status")["first_person"], 15)
    if (stage.ask("arms").get("held") or {}).get("action") != 1:
        stage.unknown("start on foot")
    stage.context["restore_private_scene"] = True
    standing = os.environ.get("DS2VR_TRIAL_STANDING") == "1"
    stage.note(collect_mode="reach" if standing else "walk")
    gather, began, first = Gather(stage), stage.clock(), offers(stage)
    try:
        heading = gather.look_for()
        counted(stage, first, stage.clock() - began)
        stage.note(functions_offered=sorted(gather.seen))
        if heading is None:
            stage.unknown(f"the game offered nothing to collect within a few steps (only {sorted(gather.seen)})")
        stage.pause(.6)
        there = gather.offered()
        if COLLECT not in there:
            stage.unknown("he walked past what the game offered to collect")
        stage.picture("before-collecting", full=True)
        gather.low(heading, "r")
        still = watch(stage, Y, .8)
        stage.expect(not still, "a hand parked low without a reach collects nothing while he stands")
        if gather.offered() != there:
            stage.unknown("the offer changed while the hand was parked")
        stage.sim("haptics clear")
        if standing:
            spans = gather.reach(heading)
        else:
            stage.stick(0, .5)
            try:
                spans = watch(stage, Y, 1.2)
            finally:
                stage.stick(0, 0)
        shaken = {side: stage.state()[f"haptic{side}"]["peak"] for side in "LR"}
        left = gather.offered()
        stage.picture("after-collecting", full=True)
        stage.note(y_pressed=spans, offered_before=sorted(there), offered_after=sorted(left), peaks=shaken)
        if there != {COLLECT}:
            stage.expect(not spans, f"where Y could do something else as well, the low hand presses nothing ({sorted(there)})")
            stage.unknown(f"Y could do something else as well here, so the hand rightly kept still ({sorted(there)})")
        if not spans and left != there:
            stage.unknown("the offer changed without a recorded Y tap")
        action = "once from rest" if standing else "while he walks"
        stage.expect(spans and (not standing or len(spans) == 1) and spans[0][1] is not None and spans[0][1] - spans[0][0] < .3,
                     f"a low open hand taps Y {action} ({spans})")
        stage.expect(shaken["R"] > 0 and not shaken["L"], f"and only that hand feels it ({shaken})")
        if COLLECT in left:
            stage.unknown(f"the tap came, but the game still offers to collect here: {spans}, see the two pictures")
    finally:
        stage.sim("input clear")
        stage.head()
        stage.hands()
