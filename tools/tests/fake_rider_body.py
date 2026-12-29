"""Riders and walkers whose own body can get into their view."""
import math

from fake_board_return import BoardReturnPlayer
from fake_human import FlingPlayer
from fake_player import Player


class SwayPlayer(BoardReturnPlayer):
    """The game throws the hips of a rider half a metre to the inside of a bend. Faults: `loose` draws him where the game has him,
    `floating` takes the feet along with the hips, `tipping` tips his shoulders over, `lying` lays his trunk across the view, `late` never reads the drawn body in the frame of the game's, `calm_game` has a rider who hardly leans, `stuck` never gets off. `jumps` lifts his eyes at once in a bend, `floats` bit by bit."""

    def __init__(self, fault=""):
        super().__init__()
        self.flaw, self.frames, self.risen = fault, [], 0.0

    def path(self, *words):
        """A frame every 20 ms, on a road that goes up and down under the board. The eyes stay over the root."""
        while words and words[0].isdigit() and len(self.frames) < self.time * 50:
            now = len(self.frames) / 50
            bend = abs(self.held[0][0]) * self.driving
            self.risen = .4 * bend if self.flaw == "jumps" else max(0, min(.3, self.risen + (.01 if bend else -.01))) if self.flaw == "floats" else 0
            root = [0, 0, 10 + math.sin(now)]
            self.frames.append([len(self.frames) + 1, now * 1000, .2 * bend, 0, root[2] + 1.7, *[0] * 6, 0, 0, root[2] + 1.57 + self.risen, *[0] * 6, *root, *[0] * 6])
        after = int(words[0]) if words and words[0].isdigit() else 0
        return dict(ok=True, count=len(self.frames), frames=self.frames[after:after + 150])

    def body(self, out, feet=0.0, tip=0.0, lies=0.0, late=0):
        hips = [out, -.10, .95]
        shoulder = lambda side: {"model": dict(x=out * .4 - lies + side * .17, y=-.10, z=1.35 + side * tip)}
        return dict(tick=round(self.time * 1000) - late, anchor=dict(eyes=[0, 0, 1.6], right=[1, 0, 0], up=[0, 0, 1], back=[0, -1, 0]), joints=dict(left_shoulder=shoulder(-1), right_shoulder=shoulder(1)),
                    legs=dict(hips=dict(zip("xyz", hips)), left_foot=dict(x=feet - .2, y=.2, z=.1), right_foot=dict(x=feet + .2, y=-.2, z=.1)))

    def presses(self, button, ms=250):
        if self.flaw != "stuck":
            super().presses(button, ms)

    def answer(self, *words, patience=20):
        if words[0] == "path":
            return self.path(*words[1:])
        row = super().answer(*words, patience=patience)
        if words == ("arms",):
            out = .5 * self.driving * self.held[0][0] * (.2 if self.flaw == "calm_game" else 1)
            drawn = out if self.flaw == "loose" else .2 * out
            row.update(before=self.body(out), written=self.body(drawn, out - drawn if self.flaw == "floating" else 0, out * .3 if self.flaw == "tipping" else 0,
                                                                out * .36 if self.flaw == "lying" else 0, 40 if self.flaw == "late" else 0))
        return row


class GearPlayer(FlingPlayer):
    """A backpack that fades before the eyes. Faults: `always` fades it behind him too, `never` leaves it whole, `unasked` is a pack
    that the game does not ask, `flying` fades what he throws, `stubborn` keeps the piece on his back in sight, `bare` has none,
    `rack` keeps what is on his arms in sight and `lost` never shows it. `short` is a hand that does not reach it, `blind` fades it under the hand."""

    def __init__(self, fault=""):
        super().__init__()
        self.pack_flaw, self.asked, self.faded, self.since = fault, 0, 0, 0.0

    def answer(self, *words, patience=20):
        row = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            frames, self.since = round(70 * (self.time - self.since)), self.time
            near = abs(math.remainder(self.turned[0], 360)) > 60
            self.asked += 0 if self.pack_flaw == "unasked" else frames
            self.faded += frames if self.pack_flaw == "always" or near and self.pack_flaw != "never" else 0
            row["vehicle_fade"] = {key: dict(messages=self.asked, faded=self.faded, light=0 if near else 1, inside_deg=0, off_cm=20)
                                   for key in ("backpack", "load")}
            piece = dict(back=True, pack=False, why="faded" if near else "whole", light=0 if near and self.pack_flaw != "never" else 1)
            racks = []
            for arm in ("left", "right"):
                at_it = self.pack_flaw != "short" and self.hands[1][0] < 0 and arm == "left"
                gone = self.pack_flaw == "lost" or near and self.pack_flaw != "rack" and (not at_it or self.pack_flaw == "blind")
                racks.append(dict(back=False, pack=False, arm=arm, why="faded" if gone else "held", light=0 if gone else 1, left=0 if gone else 1,
                                  hands_cm=[10, 5 if at_it else 60]))
            row["vehicle_fade"]["pieces"] = [] if self.pack_flaw == "bare" else [dict(back=True, pack=False, why="no box on him")] if self.pack_flaw == "unasked" else [
                piece | dict(left=1 if self.pack_flaw == "stubborn" else piece["light"]), *racks]
            if self.pack_flaw == "flying":
                row["vehicle_fade"]["load"]["faded"] += self.did["right"]["thrown"]
        return row


class CarrierPlayer(Player):
    """A floating carrier behind him that he can ride. Faults: `gone` lets the carrier fade under him, `flat` shows the flat screen, `alone` has no carrier."""

    def __init__(self, fault=""):
        super().__init__()
        self.stage.context["scene"] = "slope-2"
        self.carrier_flaw, self.floats = fault, False

    def simulate(self, *lines):
        self.floats ^= "click r down" in lines
        return super().simulate(*[line for line in lines if not line.startswith("click r")])

    def answer(self, *words, patience=20):
        if words == ("arms", "inputs"):
            offered = self.carrier_flaw != "alone" and abs(math.remainder(self.turned[0], 360)) > 100 and not self.floats
            return dict(ok=True, action=29 if self.floats else 1, offers=[dict(function=192, key=29, disabled=False)] if offered else [])
        row = super().answer(*words, patience=patience)
        if words == ("vr", "status"):
            frames = round(70 * self.time) if self.floats else 0
            row.update(state="flat" if self.floats and self.carrier_flaw == "flat" else "eyes",
                       vehicle_fade=dict(body_kept=0,
                                         carrier=dict(messages=frames, restored=frames, kept=0 if self.carrier_flaw == "gone" else frames)))
        return row
