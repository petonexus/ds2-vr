"""Riding the motorcycle as a person does: on foot to its seat, a hand on each handle, bends, gas, brakes and a look aside."""
import math

from human_motion import REST, Person, unit
from human_ride import apart, heading
from menu_trial import Menus

MOTORCYCLE = 181  # the camera set of its rider
ROW = 66          # numbers in a row of `people bars`: src/ds2/bar_hands.cpp


def vec(row, at):
    return row[at:at + 3]


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return [a[j] * b[k] - a[k] * b[j] for j, k in ((1, 2), (2, 0), (0, 1))]


class Frame:
    """One evaluation of the player's body on the motorcycle, all in the axes of the rider's root: right, ahead and up."""
    def __init__(self, row):
        self.number, self.ms, self.root = row[0], row[1], vec(row, 2)
        self.facing = heading(*row[5:7])
        self.bar, self.axes, self.throttle = vec(row, 11), (vec(row, 14), vec(row, 17), vec(row, 20)), vec(row, 23)
        self.angle, self.steering, self.speed = row[35:38]
        self.read = self.angle is not None
        self.palm, self.wrist = [vec(row, 38), vec(row, 49)], [vec(row, 44), vec(row, 55)]
        self.off, self.kept = [row[47], row[58]], [row[48] == 1, row[59] == 1]
        self.eyes, self.back = vec(row, 60), vec(row, 63)
        self.up = [cross(row[5:8], row[8:11])[2], row[7], row[10]]  # the world's, which the eyes keep level

    @property
    def aside(self):
        """Degrees that the view points to the left of where the motorcycle goes. It keeps its own way in a bend."""
        return math.degrees(math.atan2(self.back[0], -self.back[1]))

    @property
    def lean(self):
        """Degrees that the rider's root stands off the way up."""
        return math.degrees(math.acos(max(-1, min(1, self.up[2] / (math.hypot(*self.up) or 1)))))

    def seen(self, at):
        """A place as the neutral eyes have it: right, up and back, as the simulator places a hand."""
        way = [a - e for a, e in zip(at, self.eyes)]
        return [dot(way, axis) for axis in (cross(self.up, self.back), self.up, self.back)]

    def on_bar(self, at):
        """The same in the axes of the bar, so that a hand which goes round with it has one place."""
        way = [a - b for a, b in zip(at, self.bar)]
        return [dot(way, axis) for axis in self.axes]


# Why the game dims "use the vehicle", as read in 0x10079D0. The test of the load is 0x1006AD0.
REFUSED = {0: "locked or not usable", 3: "not usable for a while", **dict.fromkeys((2, 5, 6), "his load does not fit")}


class Ride:
    OFF, SLIDE = .01, .04  # metres that a kept wrist may leave the rider's own, and that a palm may slide on the handle
    SEAT = .15  # metres that the neutral eyes may leave their place over the seat: src/ds2/steady_camera.cpp eases jolts by up to 14 cm
    # Ahead of and to the right of the place where the scene starts: the way round the truck that stands between.
    ROUND = {"slope": [(11, -3.8)], "vehicle": [], "motorcycle": []}

    def __init__(self, stage, seed=13):
        self.scene = stage.context.get("scene")
        if self.scene not in self.ROUND:
            stage.broken(f"a motorcycle stands in the scenes {' and '.join(self.ROUND)}")
        self.stage, self.height = stage, stage.neutral_height()
        self.person = Person(stage, seed, self.height)
        self.rows, self.last, self.laid = {}, 0, None

    # --- on foot ---------------------------------------------------------------------------------------------------

    def body(self):
        for _ in range(20):  # the first frame of a path that has just begun may still be on its way
            rows = self.stage.ask("path", str(max(0, self.stage.ask("path")["count"] - 4)))["frames"]
            rows = [row for row in rows if len(row) > 28]
            if rows:
                return rows[-1]
            self.stage.pause(.1)
        return self.stage.unknown("no frame with the player's body in it")

    def toward(self, target):
        """How far the head has to turn to the left to look at a place on the map, and how far the body is from it."""
        row = self.body()
        gap = [t - p for t, p in zip(target, row[20:22])]
        return apart(heading(*row[14:16]), heading(*gap)), math.hypot(*gap)

    def walk_to(self, target, within=.35, seconds=25):
        """Walks there as somebody does who looks where he goes, and steps aside when something stands in the way."""
        clock, side = self.stage.clock, 1
        end, best, since = clock() + seconds, math.inf, clock()
        while True:
            yaw, far = self.toward(target)
            if far <= within or clock() > end:
                break
            if far < best - .25:
                best, since = far, clock()
            if clock() - since > 1.6:
                self.person.act(.9, head=(0, self.height, 0, yaw + 80 * side, -8, 0), walk=(0, .85))
                side, best, since = -side, math.inf, clock()
                continue
            self.person.act(.2, head=(0, self.height, 0, yaw, -8, 0), walk=(0, .85 if far > 1.5 else .45))
        self.person.act(.25, walk=(0, 0))
        return self.toward(target)[1]

    def parked(self):
        self.stage.ask("people")
        self.stage.pause(.4)
        return self.stage.ask("people").get("motorcycle")

    def on_foot(self):
        held = self.stage.ask("arms").get("held") or {}
        return held.get("action") == 1 and self.stage.ask("vr", "status").get("first_person") is True

    def taken_apart(self):
        """What the game says of taking it apart: its function 158, a held Start. The line is red in any case. One that the
        game refuses, `disabled`, is dimmer and has a warning on its button."""
        return next((row for row in self.stage.ask("arms", "inputs").get("offers") or [] if row["function"] == 158), None)

    def hold_sticks(self, seconds):
        """Both sticks down for so long. What the game got and what he saw meanwhile, with two pictures."""
        stage, rows = self.stage, []
        stage.sim("click l down", "click r down")
        began = stage.clock()
        while stage.clock() - began < seconds:
            vr, buttons = stage.ask("vr", "status"), stage.ask("pad", "status").get("buttons") or 0
            rows.append(dict(after=round(stage.clock() - began, 2), start=bool(buttons & 0x10), state=vr.get("state"),
                             first=vr.get("first_person"), pages=stage.ask("menu").get("pages")))
            if len(rows) in (6, 14):
                stage.picture(f"held-{seconds}-{len(rows)}")
            stage.pause(.1)
        stage.sim("click l up", "click r up")
        stage.note(sticks_down=rows)
        return rows

    def let_go_early(self):
        """Both sticks up after one second of the three. What he saw in the 2.5 seconds after it; a terminal that opened is closed."""
        stage, rows = self.stage, []
        self.hold_sticks(1)
        for _ in range(12):
            vr = stage.ask("vr", "status")
            rows.append(dict(state=vr.get("state"), first=vr.get("first_person"), pages=stage.ask("menu").get("pages")))
            stage.pause(.2)
        stage.note(let_go_early=rows)
        stage.look("let-go-early")
        if rows[-1]["pages"]:
            stage.press("menu")
        stage.until("the world again", lambda: not stage.ask("menu").get("pages") and stage.ask("vr", "status").get("state") == "eyes", 15)
        return rows

    def walk_beside(self, to_ride=True):
        """Walks to the motorcycle that the game says is parked near, up to where the game offers it, or lets him take it apart. That
        it may do also for a player who carries too much to ride."""
        stage = self.stage
        if (stage.ask("arms").get("held") or {}).get("action") == 14:
            stage.press("x", 180)
            stage.until("on foot beside the truck", self.on_foot, 12)
            self.person.act(1)
            for yaw in () if to_ride else (0, 90, 180, -90):  # the truck comes apart too, for one who looks at it
                self.person.act(.6, head=(0, self.height, 0, yaw, -10, 0))
                stage.pause(.3)
                if self.taken_apart():
                    return
        if not self.on_foot():
            stage.broken("the scene does not begin on foot or in the truck")
        start, bike, tried = self.body(), self.parked(), []
        stage.note(start=start[20:26], motorcycle=bike, approach=tried)
        if not bike or bike["m"] > 90:
            stage.picture("moto-none")
            stage.broken(f"no motorcycle near enough to walk to: {bike}")
        ahead = start[23:25]
        for far, right in self.ROUND[self.scene]:
            self.walk_to([start[20] + ahead[0] * far + ahead[1] * right, start[21] + ahead[1] * far - ahead[0] * right], within=.8)
        across = unit((bike["right"][0], bike["right"][1]))
        beside = lambda out, along: [bike["place"][0] + across[0] * out - across[1] * along, bike["place"][1] + across[1] * out + across[0] * along]
        here = self.body()[20:22]
        near = min((1, -1), key=lambda way: math.dist(here, beside(way * 3, 0)))
        self.walk_to(beside(near * 3, 0), within=.8, seconds=60)
        for out, along in ((1.2, 0), (1.0, .4), (1.0, -.4), (1.2, .8), (.8, 0)):
            left = self.walk_to(beside(near * out, along), within=.3, seconds=5)
            yaw, _ = self.toward(bike["place"])
            self.person.act(.5, head=(0, self.height, 0, yaw, -20, 0))
            stage.pause(.3)
            vr = stage.ask("vr", "status")
            tried.append(dict(aim=[near * out, along], short=round(left, 2), offer=vr.get("ride_offer"), code=vr.get("ride_disabled_reason"),
                              at=[round(c, 2) for c in self.body()[20:23]]))
            if tried[-1]["offer"] == "motorcycle" if to_ride else self.taken_apart():
                break
            if to_ride and tried[-1]["offer"] == "disabled" and self.lay_the_board_down():
                break
        else:
            stage.picture("moto-not-offered")
            if codes := {t["code"] for t in tried if t["offer"] == "disabled"}:
                stage.unknown(f"the game refuses the motorcycle: {[REFUSED.get(c, f'code {c}') for c in codes]}: {tried}")
            stage.unknown(f"the game never offered the motorcycle: {tried}")
        stage.look("moto-seat")

    def lay_the_board_down(self):
        """The game refuses his load. Which part of it is not known, and this did not help on 23 December: he does as the player did at 38:38 of the voice in S015:
        B lays it down beside him, and X was held twice after it. Tried once."""
        if self.laid is None:
            self.laid = []
            self.stage.note(laid_down=self.laid)
            for button, ms in (("b", 150), ("x", 1300), ("x", 900)):
                self.stage.press(button, ms)
                self.stage.pause(ms / 1000 + 2)
                vr = self.stage.ask("vr", "status")
                self.laid.append(dict(button=button, offer=vr.get("ride_offer"), code=vr.get("ride_disabled_reason")))
                if self.laid[-1]["offer"] == "motorcycle":
                    return True
        return False

    def mount(self):
        """Gets on the motorcycle from the side."""
        stage = self.stage
        self.walk_beside()
        flat = lambda: stage.ask("vr", "status").get("flat_or_fading") or 0
        before = flat()
        stage.press("x", 185)
        stage.until("the rider's camera", self.riding, 12)
        stage.pause(3.5)  # the game's own cut-in took 3.2 s
        self.flat = flat() - before
        stage.note(mount_flat=self.flat)
        self.person.act(.6, head=(0, self.height, 0, 0, -20, 0))
        stage.pause(1)
        self.face_the_front()

    def face_the_front(self):
        """The view does not come round by itself on the motorcycle: the player turns it with the stick, and the rest with his neck."""
        stage, before = self.stage, []
        stage.note(view_aside=before)
        for _ in range(8):
            self.gap = self.now().aside
            before.append(round(self.gap))
            if abs(self.gap) <= 25:
                break
            self.person.act(.2, turn=(math.copysign(1, self.gap), 0))
            self.person.act(.3, turn=(0, 0))
        else:
            stage.unknown(f"the view never came round to the front: {before}")
        self.person.act(.4, head=(0, self.height, 0, -self.gap, -20, 0))

    def now(self):
        """The newest evaluation of the ride."""
        count = self.stage.ask("people", "bars", str(1 << 40))["count"]
        self.stage.pause(.1)
        rows = self.stage.ask("people", "bars", str(count)).get("frames")
        return Frame(rows[-1]) if rows else self.stage.unknown("the mod sees no ride on a motorcycle")

    def riding(self):
        vr = self.stage.ask("vr", "status")
        driver = (vr.get("vehicle_fade") or {}).get("driver") or {}
        held = self.stage.ask("arms").get("held") or {}
        return vr.get("first_person") is True and driver.get("camera_set") == MOTORCYCLE and held.get("action") == 14

    # --- on the motorcycle -----------------------------------------------------------------------------------------

    def frames(self):
        """The evaluations since the last look, none of them left out."""
        new = []
        while True:
            rows = self.stage.ask("people", "bars", str(self.last)).get("frames") or []
            if self.last and rows and rows[0][0] != self.last + 1:
                self.stage.unknown(f"evaluations {self.last + 1} to {rows[0][0] - 1} were not read")
            if any(len(row) != ROW for row in rows):
                self.stage.broken("this version writes another row for the handlebar")
            new += rows
            if rows:
                self.last = rows[-1][0]
            if len(rows) < 60:
                return [Frame(row) for row in new]

    def sample(self, _=None):
        self.rows.setdefault(self.phase, []).extend(self.frames())

    def go(self, phase, seconds, **to):
        self.phase = phase
        self.person.act(seconds, watch=self.sample, **to)

    def settle(self):
        """Finds both handles as the eyes do, with open hands beside them."""
        self.phase = "sit"
        self.last = max(0, self.stage.ask("people", "bars", str(1 << 40))["count"] - 1)
        self.stage.pause(.3)
        self.sample()
        still = [frame for frame in self.rows["sit"] if None not in (*frame.palm[0], *frame.palm[1])]
        if not still:
            self.stage.unknown("the rider has no hands on the handlebar to read")
        frame = still[-1]
        self.home = [frame.seen(palm) for palm in frame.palm]
        self.stage.note(handles_right_up_back=[[round(c, 3) for c in place] for place in self.home])
        away = self.hands(0, aside=.10)
        self.go("open", .6, l=away[0], r=away[1], fist_l=(.1, 0), fist_r=(.1, 0))

    def look_down(self):
        """What the rider sees of himself, upright and bent over as the driver of the truck was on 23 December at 37:59."""
        for name, head in (("moto-down", (0, self.height, 0, -self.gap, -55, 0)), ("moto-bent", (0, self.height - .14, -.13, -self.gap, -45, 0))):
            self.go("open", .6, head=head)
            self.stage.look(name)
        self.go("open", .6, head=(0, self.height, 0, -self.gap, -20, 0))

    def hands(self, angle, aside=0):
        """Both controllers where a bar turned by that many degrees to the right has its handles, or some metres above them."""
        turn, (left, right) = math.radians(angle), self.home
        middle = [(a + b) / 2 for a, b in zip(left, right)]
        poses = []
        for place in (left, right):
            x, up, back = (p - m for p, m in zip(place, middle))
            x, back = x * math.cos(turn) - back * math.sin(turn), x * math.sin(turn) + back * math.cos(turn)
            poses.append((middle[0] + x, self.height + middle[1] + up + aside, middle[2] + back, -angle, 0, 0))
        return poses

    def turn(self, phase, angle, seconds, **to):
        left, right = self.hands(angle)
        self.go(phase, seconds, l=left, r=right, **to)

    def held(self):
        return self.stage.ask("vr", "status").get("handlebar") or {}

    def grasp(self):
        """Reaches for both handles, a centimetre or two off, and closes the hands as they arrive."""
        left, right = (self.person.miss(pose) for pose in self.hands(0))
        self.go("grasp", .45, l=left, r=right, fist_l=(1, 0), fist_r=(1, 0), late=.25, close=.15)
        self.go("grasp", .4)
        state = self.held()
        self.stage.note(grasp=state)
        self.stage.expect(state.get("left") and state.get("right"), f"both hands take the handlebar: {state}")

    def ride(self):
        stage = self.stage
        self.go("parked", 1)
        stage.look("moto-held")
        self.turn("parked right", 27, .5)
        self.go("parked right", .6)
        stage.look("moto-right")
        self.turn("parked left", -27, .8)
        self.go("parked left", .6)
        stage.look("moto-left")
        self.turn("parked", 0, .5)
        self.go("gas", 1.6, fist_r=(1, .7), close=.3)
        stage.look("moto-gas")
        self.turn("bend right", 20, .4, fist_r=(1, .5))
        self.go("bend right", 1.2)
        stage.look("moto-bend")
        self.turn("bend left", -20, .6)
        self.go("bend left", 1.2)
        self.turn("brake", 0, .4, fist_r=(1, 0), fist_l=(1, 1))
        self.go("brake", 1.6)
        stage.look("moto-brake")
        self.go("rest", .6, fist_l=(1, 0))
        self.go("thumb", .8, walk=(1, 0))
        self.go("thumb", .6, walk=(0, 0))

    def ride_away(self):
        """A bend with no end under a view that stays: how far aside may the bar go before a hand cannot reach it?"""
        self.go("away", .5, fist_r=(1, .6))
        for _ in range(10):
            self.go("away", .5, walk=(1, 0))
            if abs(self.rows["away"][-1].aside) > 100:
                break
        self.go("away", 1, walk=(0, 0), fist_r=(1, 0), fist_l=(1, 1))
        self.stage.look("moto-away")
        self.go("back", .2, fist_l=(1, 0))
        reach = {}
        for frame in self.rows["away"]:
            at = reach.setdefault(15 * int(abs(frame.aside) // 15), [0, 0, 0])
            at[0] += 1
            for side in (0, 1):
                at[1 + side] = max(at[1 + side], round(100 * frame.off[side], 1))
        self.stage.note(off_by_view_aside={f"{at}-{at + 15}": row for at, row in sorted(reach.items())})

    def let_go(self):
        """A hand that the cameras lose for half a second stays, and an open one goes."""
        stage = self.stage
        stage.sim("hand l valid off")
        self.go("unseen", .5)
        stage.sim("hand l valid on")
        self.go("rest", .3)
        self.go("opened", .4, fist_l=(0, 0), fist_r=(0, 0))
        self.sample()
        state = self.held()
        stage.note(opened=state)
        stage.expect(not state.get("left") and not state.get("right"), f"open hands let go: {state}")

    def menu(self):
        """A finger on the watch, as on foot. The bar has no hand by then."""
        menus = Menus(self.stage)
        menus.opens(menus.touched)
        menus.closes()
        self.person.pose.update(REST)

    def over_the_seat(self):
        """The eyes keep their place over the seat as the motorcycle leans, in the axes of the rider's root."""
        rows = [(phase, frame) for phase, frames in self.rows.items() if phase != "sit" for frame in frames]
        middle = [sorted(axis)[len(rows) // 2] for axis in zip(*(frame.eyes for _, frame in rows))]
        far, phase, frame = max(((math.dist(frame.eyes, middle), phase, frame) for phase, frame in rows), key=lambda row: row[0])
        step = max((math.dist(a.eyes, b.eyes) for (_, a), (_, b) in zip(rows, rows[1:]) if b.number == a.number + 1), default=0)
        lean = max(frame.lean for _, frame in rows)
        self.stage.note(eyes_over_seat=dict(place=[round(c, 3) for c in middle], off_cm=round(100 * far, 1), phase=phase, lean_there=round(frame.lean, 1),
                                            step_cm=round(100 * step, 1), lean=round(lean, 1)))
        self.stage.expect(far <= self.SEAT, f"the eyes stay over the seat: {100 * far:.0f} cm off it ({phase}, {frame.lean:.0f} degrees over)")

    def verdict(self):
        stage = self.stage
        self.over_the_seat()
        held = {phase: rows for phase, rows in self.rows.items() if phase not in ("sit", "open", "grasp", "away", "back", "opened")}
        every = [frame for rows in held.values() for frame in rows]
        if len(every) < 200:
            stage.unknown(f"only {len(every)} evaluations with the hands on the handlebar")
        calm = [frame for frame in held["parked"] if frame.read and abs(frame.angle) < .03]
        if len(calm) < 10:
            stage.unknown("the bar was never read at rest")
        middle = lambda rows: [sorted(axis)[len(rows) // 2] for axis in zip(*rows)]
        home = [middle([frame.on_bar(frame.palm[side]) for frame in calm]) for side in (0, 1)]
        speed = lambda rows: max((1000 * math.dist(a.root, b.root) / (b.ms - a.ms) for a, b in zip(rows, rows[4:]) if b.ms > a.ms), default=0)
        table = {}
        for phase, rows in held.items():
            read = [frame for frame in rows if frame.read]
            table[phase] = dict(
                frames=len(rows), read=len(read), mps=round(speed(rows), 1),
                bar_deg=[round(math.degrees(pick(f.angle for f in read)), 1) for pick in (min, max)] if read else None,
                view_aside_deg=[round(pick(frame.aside for frame in rows)) for pick in (min, max)],
                kept=[sum(frame.kept[side] for frame in rows) for side in (0, 1)],
                wrist_off_cm=[round(100 * max(frame.off[side] for frame in rows), 1) for side in (0, 1)],
                palm_on_bar_cm=[round(100 * max((math.dist(f.on_bar(f.palm[side]), home[side]) for f in read), default=-1), 1) for side in (0, 1)])
        stage.note(phases=table, palm_in_bar_axes=[[round(c, 3) for c in place] for place in home],
                   bars=(stage.ask("vr", "status").get("board_return") or {}).get("bars"),
                   track=[[phase, frame.number, frame.ms, *(round(c, 3) for c in (*frame.root, frame.facing, *frame.bar, *frame.palm[0], *frame.palm[1],
                                                                                  frame.angle, frame.steering, *frame.off))]
                          for phase, rows in self.rows.items() for frame in rows if frame.read and None not in (*frame.palm[0], *frame.palm[1])])
        turned = [table[phase]["bar_deg"] for phase in ("parked right", "parked left")]
        stage.expect(all(turned) and turned[0][1] > 15 and turned[1][0] < -15, f"the hands turn the bar both ways: {turned} degrees")
        stage.expect(self.flat < 30, f"both eyes all the way onto the motorcycle, {self.flat} flat pictures")
        lost = {phase: [len(rows) - n for n in table[phase]["kept"]] for phase, rows in held.items()}
        stage.expect(not any(sum(n) for n in lost.values()), f"both hands stay on the handlebar in every frame, not lost in {lost}")
        phase, off = max(((phase, max(row["wrist_off_cm"])) for phase, row in table.items()), key=lambda item: item[1])
        stage.expect(off <= 100 * self.OFF, f"the gloves are where the rider has them: {off} cm off at worst ({phase})")
        phase, slide = max(((phase, max(row["palm_on_bar_cm"])) for phase, row in table.items()), key=lambda item: item[1])
        stage.expect(slide <= 100 * self.SLIDE, f"the hands keep their place on the handles: {slide} cm at worst ({phase})")
        fastest = max(row["mps"] for row in table.values())
        if fastest < 3:
            stage.unknown(f"the motorcycle reached only {fastest} m/s, so nothing is said of a ride")
