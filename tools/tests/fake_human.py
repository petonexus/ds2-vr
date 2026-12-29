"""Games for the trials that move like a person. Each does what the player asked for, and each has the faults seen in the headset."""
import math
import re
from unittest import mock

import human_wrist
from fake_ammo import ForeEndPlayer
from fake_board_return import BoardReturnPlayer
from fake_cargo_flight import CargoFlightPlayer, trajectory
from fake_grenade import GrenadePlayer
from fake_melee import MeleePlayer
from fake_native_control import NativeControlPlayer
from fake_player import Player, rotate, turned
from fake_truck import TruckPlayer
from human_throw import thrown


class Followed:
    """Keeps the whole stream of poses, as the headset thread sees it, and not only the last pose of a batch."""

    def follow(self):
        self.stage.sim_sample.side_effect = lambda *lines: self.stage.sim(*lines)

    def clock(self):
        self.time += .0005  # reading the clock takes no time worth a step
        return self.time

    def head_line(self, lines):
        for line in lines:
            if line.startswith("head pose"):
                x, y, z, yaw, pitch, roll = map(float, line.split()[2:])
                self.bend(yaw, pitch, roll, x, y, z)


class PunchPlayer(Followed, MeleePlayer):
    """Strikes when a closed fist goes 24 cm ahead at chest height within 0.15 s, which no swinging arm does. Faults: `finger` wants the index
    open, `still` refuses a walking player, `eager` takes any closed fist that moves, `twice` strikes again on the way. `skips` is the
    simulator's: it holds the hand of the first fist for 60 ms on its way, and `stalls` does so to every fist."""
    BETWEEN = .6  # seconds from one punch to the next that counts

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.piece, self.trail, self.rest, self.skipped = fault, None, {"l": [], "r": []}, -math.inf, -math.inf

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)
        self.swing_steps = 0  # the base player's own rule counts poses, not seconds
        for side, hand in zip("lr", self.hands):
            grip, trigger = (self.pressed.get((what, side), 0) for what in ("grip", "trigger"))
            closed = grip > .7 and not (self.fault == "finger" and trigger > .2)
            low = hand[1] < 1.2 or hand[1] > 1.6
            if not closed or (low and self.fault != "eager") or (self.fault == "still" and self.speed):
                self.trail[side] = []
                continue
            self.trail[side] = [row for row in self.trail[side] if self.time - row[0] < (.3 if self.fault == "eager" else .15)] + [(self.time, hand[2])]
            far = max(z for _, z in self.trail[side]) - hand[2]
            if far > .06 and (self.fault == "stalls" and self.time - self.skipped > 1 or self.fault == "skips" and self.skipped < 0):
                self.time += .06
                self.skipped, self.trail[side] = self.time, []
                continue
            if far > .24 and self.time - self.rest > (.02 if self.fault == "twice" else self.BETWEEN):
                self.rest, self.trail[side] = self.time, []
                self.tap_b(90)
                self.trail[side] = [(self.time, hand[2] + .2)] if self.fault == "twice" else []


class QuickPunchPlayer(PunchPlayer):
    """Takes the next fist while the blow before is on, by beginning that one afresh. Faults: `slow` lets such a fist go without a
    blow, `extra` gives one blow too many, `anew` never begins a blow afresh, `endless` keeps the hands."""
    BETWEEN = .5  # nobody is near (core/punch_motion.cpp, kAgainMs)

    def __init__(self, fault=""):
        super().__init__(fault)
        self.all = {"thrown": 0, "again": 0, "blows": 0}

    def tap_b(self, milliseconds):
        self.all["thrown"] += 1
        during = self.time - self.struck < self.strike_for
        if self.fault == "slow" and during:
            return
        self.all["again"] += during and self.fault != "anew"
        self.all["blows"] += 2 if self.fault == "extra" and during else 1
        self.struck = self.time

    def arms(self):
        report = super().arms()
        if self.fault == "endless" and self.all["blows"]:
            report["held"]["action"] = 18
        return report

    def answer(self, *words, patience=20):
        if words == ("fists", "status"):
            return {"ok": True, "thrown": self.all["thrown"], "all": {"again": self.all["again"], "unasked": 0}}
        if words == ("fists",):
            return {"ok": True, "blows": self.all["blows"], "reach": False, "fighting": False, "touches": [0, 0]}
        return super().answer(*words, patience=patience)


class RunPunchPlayer(PunchPlayer):
    """The same on a walk or a run, by the click or by arms that swing. The blow lets the stick go, stops the player and presses B 40 ms
    later. Faults: `lariat` begins another move from a run, `pushed` keeps the stick, `lame` never runs, `mute` never presses B,
    `falls` loses the ground on a run."""

    def __init__(self, fault=""):
        super().__init__(fault)
        self.apart, self.clicked, self.body, self.fell = [], False, [], -math.inf

    def simulate(self, *lines):
        super().simulate(*lines)
        self.clicked = (self.clicked ^ ("click l down" in lines)) and self.speed != 0
        self.apart = [row for row in self.apart if self.time - row[0] < .35] + [(self.time, self.hands[1][1] - self.hands[0][1])]
        far = [row[1] for row in self.apart]
        self.running = self.fault != "lame" and self.speed != 0 and (self.clicked or max(far) - min(far) > .08)

    def arms(self):
        report = super().arms()
        if self.time - self.fell < 3:
            report["held"]["action"] = 21
        return report

    def tap_b(self, milliseconds):
        if self.fault == "falls" and self.running:
            self.fell = self.time
            return
        super().tap_b(milliseconds)
        if self.fault == "lariat" and self.running:
            self.melee = dict(self.melee, move="other")

    def wait(self, seconds):
        self.stuck = self.time - self.struck < .6
        super().wait(seconds)
        self.body.append([len(self.body) + 1, 1000 * self.time, 0, 0, 1.7, *[0] * 15, *self.where, 0])

    def answer(self, *words, patience=20):
        if words[0] == "path" and words[1:] and words[1].isdigit():
            return {"ok": True, "frames": self.body[int(words[1]):][:150]}
        if words == ("arms", "stance"):
            return {"ok": True, "stance": 0, "requested": 0}
        said, since = super().answer(*words, patience=patience), self.time - self.struck
        if words == ("vr", "status"):
            return {**said, "running": self.running}
        if words == ("pad", "status") and since < .13:
            return {**said, "ly": said["ly"] if self.fault == "pushed" else 0, "buttons": said["buttons"] | (0x2000 if since >= .04 and self.fault != "mute" else 0)}
        return said


class CratePlayer(PunchPlayer):
    """The same with a crate in the fist, which hits once a swing and leaves with the fingers. Faults: `stop` wants the hand to rest
    after the blow, `eager` hits on a walk, `late` lets go when an animation ends, `loses` lets go on a walk. `nobody` is within reach
    to be hit, and `wild` hits all the same."""

    def __init__(self, fault=""):
        super().__init__(fault)
        self.leaving = None

    def simulate(self, *lines):
        super().simulate(*lines)
        if self.fault in ("stop", "nobody"):
            self.melee = dict(self.melee, count=0, move="")
        if self.fault == "loses" and self.speed and self.in_hand:
            self.in_hand = self.grabs = False
            self.did["right"]["put_down"] += 1

    def answer(self, *words, patience=20):
        if words == ("fists",):
            return {"ok": True, "reach": self.fault not in ("nobody", "wild"), "fighting": False, "touches": [0, 0]}
        return super().answer(*words, patience=patience)

    def cargo(self):
        """Keeps the piece in the hand for as long as the animation runs."""
        if self.fault != "late" or not self.in_hand or self.pressed.get(("grip", "r"), 0) > .4 or not self.closed_on:
            self.leaving = None
            return super().cargo()
        self.leaving = self.leaving or self.time
        if self.time - self.leaving > .9:
            return super().cargo()
        grip, self.pressed["grip", "r"] = self.pressed["grip", "r"], 1
        report = super().cargo()
        self.pressed["grip", "r"] = grip
        return report


class RunnerPlayer(Followed, Player):
    """Walks where the stick says and runs while both hands swing against each other, or after a click until the next one. Faults:
    `deaf` runs by the click alone, `drops` walks between two strokes, `stays` runs on with arms at rest, `alone` presses for arms
    without a stick, `steals` lets arms that rest end the run of a click, `plain` runs no faster by the arms, `slack` only says so, and `heavy` never
    jumps, `trips` walks as the arms wind up for it. `leans` is none: the animation's eyes are low in a run."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.trail, self.clicked, self.by_arms, self.body, self.low, self.leapt, self.swung = fault, [], False, False, [], 0, -9, -9
        self.panel.fit["run_pace_percent"] = 20.

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)
        self.clicked ^= "click l down" in lines
        self.trail = [row for row in self.trail if self.time - row[0] < .35] + [(self.time, self.hands[1][1] - self.hands[0][1])]
        apart = [far for _, far in self.trail]
        swings = max(apart) - min(apart) > .08 and not (self.fault == "drops" and abs(apart[-1]) > .15)
        if self.fault == "trips" and max(hand[1] for hand in self.hands) < 1.05:
            swings = False
        self.swung = self.time if swings else self.swung
        leaps = self.by_arms and not self.clicked and self.fault not in ("trips", "drops") and (self.time - self.swung < .6 or self.time - self.leapt < 2.4)
        if self.by_arms and not swings and self.fault == "steals":
            self.clicked = False
        self.by_arms = self.fault != "deaf" and (swings or leaps or self.fault == "stays" and self.by_arms) and (self.speed != 0 or self.fault == "alone")
        self.clicked &= self.speed != 0
        self.running = self.by_arms or self.clicked
        heights = [hand[1] for hand in self.hands]
        self.low = self.time if max(heights) < 1.2 else self.low
        if min(heights) > 1.75 and self.time - self.low < .35 and self.speed and self.fault != "heavy":
            self.leapt, self.low = self.time, 0

    def pace(self):
        return 1 + self.panel.fit["run_pace_percent"] / 100 if self.by_arms and self.fault != "plain" else 1

    def wait(self, seconds):
        before = list(self.where)
        super().wait(seconds)
        if self.fault != "slack":
            self.where = [b + self.pace() * (now - b) for b, now in zip(before, self.where)]
        gone = self.time - self.leapt
        self.body.append([len(self.body) + 1, 1000 * self.time, 0, 0, 1.3 if self.running and self.fault == "leans" else 1.7, *[0] * 15, *self.where, max(0, 3 * gone - 5 * gone * gone)])

    def answer(self, *words, patience=20):
        if words[0] == "path" and words[1:] and words[1].isdigit():
            return {"ok": True, "frames": self.body[int(words[1]):]}
        if words == ("arms", "stance"):
            return {"ok": True, "stance": 0, "requested": 0}
        said = super().answer(*words, patience=patience)
        return {**said, "running": self.running, "arm_pace": round(100 * self.pace())} if words == ("vr", "status") else said


class WatchPlayer(Followed, Player):
    """Gauges on the back of the left hand, drawn as their two bars, and a wheel under the right thumb while the wrist is watched.
    Faults: `aside` turns the text by a quarter, `over` upside down, `big` is 15 cm wide, `gone` shows nothing, `bold` shows them on a hand whose back faces aside too,
    `crouch` lets the stick through, `one` opens the same page both ways."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.tab = fault, None
        self.stage.picture.side_effect = self.shoot

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)

    def sense(self):
        own = self.held[1]
        watched = self.turned[1] < -30
        if watched and abs(own[1]) > .65:
            self.tab = "weapons" if own[1] > 0 or self.fault == "one" else "tools"
        elif not watched:
            self.tab = None
        if watched and self.fault != "crouch":
            self.held[1] = (0, 0)
        super().sense()
        self.held[1] = own

    def shoot(self, name, count=1, full=False):
        """The simulator's record of a picture, with the head level: only the place of the gauges and their turn matter here."""
        from PIL import Image, ImageDraw
        size, hand = .15 if self.fault == "big" else .08, self.hands[0]
        views = [dict(pos=[x, self.head_y, 0], fovDeg=dict(l=-54, r=44, u=55, d=-55) if x < 0 else dict(l=-44, r=54, u=55, d=-55)) for x in (-.03, .03)]
        watching = rotate(turned(*hand[3:]), (0, -1, 0))[0] > .7
        quads = [] if self.fault == "gone" or (self.fault != "bold" and not watching) else [dict(type="quad", sizeM=[size, size / 2], pose=[hand[0], hand[1] + .02, hand[2] + .02])]
        record = dict(width=1000, height=1100, layerCount=1, views=views, layers=quads, handL=dict(grip=list(hand)),
                      submittedProjectionViews=[dict(orientation=turned(*self.turned[:2])) for _ in views])
        fingers = rotate(turned(*hand[3:]), (0, -1, 0))
        tilt = -math.degrees(math.asin(fingers[1])) * watching + {"aside": 90, "over": 180}.get(self.fault, 0)
        for eye, side in enumerate(("left", "right")):
            image = Image.new("RGB", (1000, 1100), (60, 64, 70))
            for quad in quads:
                x, y, metre = human_wrist.seen_at(record, eye, quad["pose"])
                draw, half = ImageDraw.Draw(image), size / 2.6 * metre
                along, down = ((math.cos(math.radians(a)), math.sin(math.radians(a))) for a in (tilt, tilt + 90))
                for row, colour, wide, width in ((-.95, (90, 255, 255), 1.4, 2), (-.3, (230, 90, 80), 1, 6), (0, (70, 200, 220), 1, 6),
                                                 (.3, (230, 230, 230), 1, 6)):  # the bright line round the gauges, then the bars
                    cx, cy = (c + d * row * half for c, d in zip((x, y), down))
                    reach = half * wide
                    draw.line([cx - along[0] * reach, cy - along[1] * reach, cx + along[0] * reach, cy + along[1] * reach], fill=colour, width=width)
            image.save(self.stage.folder / f"{name}_{side}.png")
        return record

    def answer(self, *words, patience=20):
        if words == ("gun", "equipment"):
            return dict(ok=True, open=bool(self.tab), **(dict(tab=self.tab, page=0, models=[1]) if self.tab else {}))
        if words == ("path", "marks", "latest"):  # a camera that goes down with the body, and not with a head that nods
            row = super().answer(*words, patience=patience)
            row["frames"][0][4] = 1.2 if self.crouched else 1.72
            return row
        return super().answer(*words, patience=patience)


class RiderPlayer(Followed, BoardReturnPlayer):
    """A board to turn with the thumb and get off. Faults: `aside` keeps the walk where the board pointed until the next turn on
    foot, `back` leaves only the body behind, `stuck` is a place where nobody walks."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.stuck, self.behind = fault, fault == "stuck", 0

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)

    def sense(self):
        before, previous_stick = self.yaw, self.pushed[0]
        super().sense()
        if self.fault == "no-foot-turn" and not self.driving:
            self.yaw = before
        elif self.pushed[0] < -.5 <= previous_stick:
            self.yaw += 45
        turned_by = self.yaw - before
        if self.fault in ("aside", "back"):
            self.behind = self.behind + turned_by if self.driving else 0 if turned_by else self.behind

    def wait(self, seconds):
        aside = self.behind if self.fault == "aside" else 0
        self.yaw -= aside  # the way the game still walks
        super().wait(seconds)
        self.yaw += aside
        self.path(0)

    def path(self, after):
        end = round(self.time * 40)
        now = super().path(0)[0]
        track = self.__dict__.setdefault("track", {})
        for n in range(max(track, default=end - 1) + 1, end + 1):
            row = [n, 25 * n, *now[2:]]
            if self.behind:
                way = math.radians(self.yaw + self.turned[0] - self.behind)
                row[23:25] = [-math.sin(way), math.cos(way)]
            track[n] = row
        self.frame = end
        return [track[n] for n in sorted(track) if n > after][:60]

    def answer(self, *words, patience=20):
        if words == ("path",):
            self.path(0)
            return {"count": self.frame}
        return super().answer(*words, patience=patience)


class DriverPlayer(Followed, TruckPlayer):
    """A truck to drive by its lever. Faults: `once` gives the lever a single time, `lap` refuses it while the left hand is closed,
    `slide` leaves the eyes behind as the cab gains speed, `pivot` keeps them in a cab that leans under gas and brakes, `drift` draws
    the hand at the controller under way, `short` has an arm that does not get there, `tremble` draws it a frame ahead and a frame
    behind, `wall` is a truck that cannot move."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.flaw, self.pace, self.given, self.drawn_wrists = fault, 0, 0, 0

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)

    def turn(self):
        was = self.grip_centre
        refused = (self.flaw == "once" and self.given and was is None) or (self.flaw == "lap" and self.pressed.get(("grip", "l"), 0) > .4)
        value = super().turn()
        if refused:
            self.grip_centre = self.grasp_wrist = None
            return 0
        self.given += was is None and self.grip_centre is not None
        return value

    def wait(self, seconds):
        here = self.where[1]
        super().wait(seconds)
        self.where[1] = here  # this truck gains speed instead of moving at one pace
        gas = 0 if self.flaw == "wall" else self.pressed.get(("trigger", "r"), 0)
        self.pace = min(12, self.pace + 4 * seconds) if gas > .5 else max(0, self.pace - 6 * seconds)
        self.where[1] += self.pace * seconds
        self.receded = min(.09, .02 * self.pace) if self.flaw == "slide" else 0
        self.turn()  # the mod looks at the hands every frame

    def path(self, after):
        """The cab leans under gas and brakes, and the driver's root with it. The eyes are over the lever, level."""
        rows, gas = super().path(after), self.pressed.get(("trigger", "r"), 0) > .5
        lean = math.radians(8 if gas and self.pace else -8 if self.pace else 0)
        forward, up, cap, seat = [0, math.cos(lean), math.sin(lean)], [0, -math.sin(lean), math.cos(lean)], (.316, .304), 1.72
        for row in rows:
            _, y, z = row[20:23]
            if self.flaw == "pivot":
                row[12:14] = y + seat * up[1], z + seat * up[2]
            else:
                row[12:14] = y + cap[0] * forward[1] + cap[1] * up[1] - cap[0] - self.receded, z + cap[0] * forward[2] + cap[1] * up[2] + seat - cap[1]
            row[23:29] = [*forward, *up]
        return rows

    def answer(self, *words, patience=20):
        row = super().answer(*words, patience=patience)
        if words == ("path", "marks", "latest"):
            row["frames"][0][1] = 1000 * self.time
        if words == ("arms",) and self.grasp_wrist:
            # The hand keeps level while the cab pitches up to 18 degrees, so the wrist goes round the cap (S104/003).
            now, turned = row["retarget"]["current"], math.radians(18) * min(1, self.pace / 6)
            away = .01 * self.pace if self.flaw == "drift" else 0
            now["right_grip"] = [.289, .316 - away, .304]
            back = .11 + (.01 * self.pace if self.flaw == "short" else 0)
            now["right"]["wrist"] = [.289, .316 - away - back * math.cos(turned), .304 + back * math.sin(turned)]
        if words == ("arms",) and self.flaw == "tremble" and self.pace:
            self.drawn_wrists += 1
            wrist = row["retarget"]["current"]["right"]["wrist"]
            row["retarget"]["current"]["right"]["wrist"] = [wrist[0], wrist[1] + self.pace * .011 * (-1) ** self.drawn_wrists, wrist[2]]
        return row


class RiflePlayer(Followed, ForeEndPlayer):
    """A rifle that both hands point. Faults: `dot` keeps the dot on the right hand alone, `dark` draws none, `stiff` lets the left
    hand hold without steering, `loose` never takes back a hand the headset lost, `wide` sends the bullet off the barrel."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.stage.context["scene"] = "slope-2"
        self.capacity = self.loaded = 120
        self.flaw, self.fixed_axis, self.lost, self.rays = fault, fault == "stiff", False, []

    def simulate(self, *lines):
        self.head_line(lines)
        for line in lines:
            if line.startswith("hand l valid"):
                self.lost = line.endswith("off")
                self.fore_end = not self.lost and self.flaw != "loose" and self.pressed.get(("grip", "l"), 0) >= .4
            elif line.startswith("grip l"):
                value, was = float(line.split()[2]), self.pressed.get(("grip", "l"), 0)
                self.pressed["grip", "l"] = value
                if value < .4:
                    self.fore_end = False
                elif value >= .6 > was:
                    self.fore_end = self.chosen == 158 and abs(self.hands[0][2] - self.hands[1][2] + .30) < .08
            else:
                super().simulate(line)
                if line.startswith("trigger r"):
                    pulled = float(line.split()[2]) > .5
                    if pulled and not self.pulling:
                        self.leave()
                    self.pulling = pulled

    pulling = False

    def leave(self):
        """The bullet of a pull, with the dot of that moment."""
        axis = self.arms()["retarget"]["current"]["gun_axis"]
        aside = .06 if self.flaw == "wide" else 0
        shown = [0, 0, -1] if self.flaw == "dot" else axis
        ahead = (-math.sin(math.radians(self.yaw)), math.cos(math.radians(self.yaw)), 0)
        right = (ahead[1], -ahead[0], 0)
        world = [600 * ((axis[0] + aside) * r - axis[2] * f + axis[1] * u) for r, f, u in zip(right, ahead, (0, 0, 1))]
        grip = list(self.hands[1][:3])
        self.rays.append(dict(id=158, supported=self.fore_end, input=self.tick(), tick=self.tick(), velocity_world=world,
                              sight=None if self.flaw == "dark" else dict(grip=dict(p=grip), point=[g + 15 * a for g, a in zip(grip, shown)])))

    def arms(self):
        report = super().arms()
        report["retarget"].setdefault("supporting", self.fore_end)
        now = report["retarget"]["current"]
        now["gun_axis"] = now.get("gun_axis") or [0, 0, -1]
        c, s = (f(math.radians(self.turned[0])) for f in (math.cos, math.sin))  # the body turns with the head, not the barrel
        for side, hand in zip(("left", "right"), self.hands):
            now[side + "_grip"] = [hand[0] * c - hand[2] * s, -hand[2] * c - hand[0] * s, hand[1]]
        return report

    def answer(self, *words, patience=20):
        if words[:2] == ("gun", "rays"):
            if words[2:] == ("start",):
                self.rays = []
            return dict(ok=True, records=self.rays)
        return super().answer(*words)


class ThrowerPlayer(Followed, GrenadePlayer):
    """A grenade in the right hand. Faults: `left` wants the left trigger first, `camera` throws where the head looks, `drop` throws
    as the hand opens."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.flaw, self.ready_to_throw, self.pulled_now = fault, False, False
        self.stage.context["scene"] = "slope-2"

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)
        grip, trigger = (self.pressed.get((what, "r"), 0) for what in ("grip", "trigger"))
        was, self.ready_to_throw = self.ready_to_throw, bool(
            self.catalog["selected"] and grip > (.4 if self.ready_to_throw else .6) and self.flaw != "left")
        pulled = trigger > .5
        if (pulled and not self.pulled_now and self.ready_to_throw) or (self.flaw == "drop" and was and not self.ready_to_throw):
            way = math.radians(self.yaw + (self.turned[0] if self.flaw == "camera" else self.hands[1][3]))
            self.native = {"ok": True, "calls": self.native["calls"] + 1, "created": self.native["created"] + 1,
                           "last": {"model": 78, "velocity": [-15 * math.sin(way), 15 * math.cos(way), 3]}}
        self.pulled_now = pulled

    def answer(self, *words, patience=20):
        row = super().answer(*words, patience=patience)
        if words == ("gun",) and row["gun"] and self.ready_to_throw:
            row["gun"]["state"] = 4
        return row


class FlingPlayer(Followed, CargoFlightPlayer):
    """A crate that leaves the opening hand with the arm's fastest speed. Faults: `late` keeps it for an animation, `slow` gives it
    3 m/s at most, `weak` puts it down instead. `skips` is the simulator's: it holds the hand of the first throw for 30 ms on its
    way, and `stalls` does so to every throw."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.flaw, self.back, self.trail, self.given, self.stalled = fault, 9, [], 0, -math.inf
        self.stage.look.side_effect = self.named

    @staticmethod
    def named(name, **_):
        """Refuses the names that the bench refuses, as in the run S102."""
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,40}", name):
            raise ValueError(f"look names are new letters, digits, - and _: {name!r}")
        return mock.DEFAULT

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)
        self.trail = [row for row in self.trail if self.time - row[0] < .15] + [(self.time, self.hands[1][:3])]
        far = math.dist(self.trail[0][1], self.hands[1][:3])
        if self.in_hand and far > .25 and (self.flaw == "stalls" and self.time - self.stalled > 1 or self.flaw == "skips" and self.stalled < 0):
            self.time += .03
            self.stalled = self.time
        steps = [math.dist(b[1], a[1]) / (b[0] - a[0]) for a, b in zip(self.trail, self.trail[1:]) if b[0] - a[0] > .005]
        if self.in_hand:
            self.given = thrown(min(max(steps, default=0), 3 if self.flaw == "slow" else 12))
            self.swing_steps, self.fling_on_open = 0, self.given > 1.5 and self.flaw != "weak" and self.time - self.stalled > .3

    def answer(self, *words, patience=20):
        row = super().answer(*words, patience=patience)
        if words == ("arms",):
            row["cargo"]["right"].update(release_ms=99 if self.flaw == "late" else 17, release_speed=self.given)
        elif words[:3] == ("arms", "cargo", "trace") and "velocity" in row:
            row.update(trajectory(row["piece_id"], speed=self.given), velocity=[0, self.given, 0])
        return row


class RaisedArmsPlayer(Followed, NativeControlPlayer):
    """Guards while both hands are high with the fingers up, and else passes on what the index fingers press, as the mod does. Faults:
    `eager` guards on any hand that is high enough, `sticky` keeps the guard after a step, `deaf` never guards, `rest` lets go of the
    triggers only in part."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.stuck = fault, False
        self.fingers, self.guarded = {"l": 0, "r": 0}, False

    def simulate(self, *lines):
        super().simulate(*lines)
        for side in "lr":
            if "input clear" in lines or any(line.startswith(f"trigger {side} ") for line in lines):
                self.fingers[side] = self.pressed.get(("trigger", side), 0)
        high = [bool(hand) and hand[1] > 1.4 and hand[2] < 0 and (hand[4] > 100 or self.fault == "eager") for hand in self.hands]
        self.stuck |= self.fault == "sticky" and self.choice["state"] == 0x106
        guard = self.fault != "deaf" and (any(high) if self.fault == "eager" else all(high)) or self.stuck
        for side in "lr":
            self.pressed["trigger", side] = .8 if guard else max(self.fingers[side], .1 if self.fault == "rest" and self.guarded else 0)
        self.guarded |= guard


class BreathPlayer(Followed, NativeControlPlayer):
    """Holds the breath while a hand that came open is closed at the mouth, crouched meanwhile. Faults: `deaf` never holds it, as from
    the first test until 2026-12-22, `stick` lets go at a push of the stick, `low` stays crouched afterwards."""

    def __init__(self, fault=""):
        super().__init__()
        self.follow()
        self.fault, self.holds, self.began, self.ready, self.air, self.at = fault, False, 0, False, 100.0, 0.0

    def simulate(self, *lines):
        self.head_line(lines)
        super().simulate(*lines)
        x, y, z = self.hands[1][:3]
        grip, near = self.pressed.get(("grip", "r"), 0), math.dist((x, y, z), (0, self.head_y - .09, -.09)) < .1
        self.air = max(0.0, min(100.0, self.air + (self.time - self.at) * (-8 if self.holds else 15)))
        self.at = self.time
        self.ready = near and (grip < .35 or self.ready)
        holds = self.ready and grip > .5 and self.fault != "deaf" and not (self.fault == "stick" and self.speed)
        self.began += holds and not self.holds
        self.crouched = holds or self.crouched and self.fault == "low"
        self.holds = holds

    def answer(self, *words, patience=20):
        if words == ("vitals",):
            return {"ok": True, "breath": {"current": self.air, "maximum": 100.0}}
        said = super().answer(*words, patience=patience)
        return {**said, "breaths": self.began, "breath_open": True, "running": False} if words == ("vr", "status") else said


class BreathWalkPlayer(BreathPlayer):
    """Physically crouched walks on the same strip. Faults: a cap during the hold or a speed jump on release."""
    def __init__(self, fault=""):
        super().__init__(fault)
        self.release = -math.inf
        self.stage.start = ((*self.where, 0),)
        self.stage.place.side_effect = lambda: ((*self.where, 0),)

    def bend(self, yaw=0, pitch=0, roll=0, x=0, y=1.7, z=0):
        super().bend(yaw, pitch, roll, x, y, z)
        self.crouched = y < 1.5

    def simulate(self, *lines):
        was = self.holds
        super().simulate(*lines)
        self.crouched |= self.head_y < 1.5
        if was and not self.holds:
            self.release = self.time

    def wait(self, seconds):
        before = list(self.where)
        gain = .5
        if self.fault == "cap" and self.holds:
            gain = .2
        if self.fault == "jump" and self.time - self.release < .4:
            gain = .85
        super().wait(seconds)
        self.where = [b + math.copysign(gain, self.speed) * (now - b) for b, now in zip(before, self.where)]

    def answer(self, *words, patience=20):
        said = super().answer(*words, patience=patience)
        if words == ("path", "marks", "latest"):
            said["frames"][-1][1] = round(self.time * 1000)
        return said


class GlovePlayer(QuickPunchPlayer):
    """A lent punch with a displayed effect and a hit. Faults: both effects on the left or different damage by hand."""
    def __init__(self, effect_fault=""):
        super().__init__()
        self.effect_fault = effect_fault
        self.effects, self.hits, self.damage = [0, 0], [0, 0], [0, 0]
        self.patch = mock.patch("glove_punch.capture", side_effect=lambda _stage, _name, punch: punch())

    def tap_b(self, milliseconds):
        super().tap_b(milliseconds)
        side = int(self.hands[1][2] < self.hands[0][2])
        self.effects[0 if self.effect_fault == "left" else side] += 1
        self.hits[side] += 1
        self.damage[side] = -1 if self.effect_fault == "native" else 30 + int(self.effect_fault == "damage" and side == 1)

    def answer(self, *words, patience=20):
        if words == ("fists", "glove"):
            return dict(effects=self.effects.copy(), hits=self.hits.copy(), sphere_damage=self.damage.copy())
        said = super().answer(*words, patience=patience)
        if words == ("fists", "status"):
            said["all"]["lent"] = self.all["blows"]
        return said


class ShoulderPlayer(Player):
    """One whose shoulders hang lower by the setting. Faults: `stiff` leaves them, `drags` takes the hands along."""

    def __init__(self, fault=""):
        super().__init__()
        self.fault, self.panel.fit["shoulders_lower_cm"] = fault, 0.

    def lower(self):
        return self.panel.fit["shoulders_lower_cm"] / 100

    def shoulder(self, out):
        return [.2 * out, 0, 1.4 - self.lower() * (self.fault != "stiff")]

    def wrist(self, hand, out):
        x, ahead, up = super().wrist(hand, out)
        return [x, ahead, up - self.lower() * (self.fault == "drags")]


class LowPlayer(BreathPlayer):
    """One whose head comes up to 1.5 m as he creeps with the breath held, 22 cm under standing. The mod keeps the view at the 1.2 m of his rest.
    Faults: `up` never lowers it, `rises` lets it go to standing as he creeps, and `kept` keeps it down without the rule too."""
    low = True

    def path(self, after):
        rows, creeps = super().path(after), self.holds and self.speed
        lets = self.fault == "rises" or not self.low and self.fault != "kept"
        view = 1.72 if not self.crouched or self.fault == "up" and self.low or creeps and lets else 1.2
        for row in rows:
            row[4], row[13] = 1.5 if creeps else 1.2 if self.crouched else 1.72, view
        return rows

    def answer(self, *words, patience=20):
        if words[:2] == ("set", "breath.low"):
            self.low = words[2] == "1"
            return {"ok": True}
        return super().answer(*words, patience=patience)
