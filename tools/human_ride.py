"""Riding as a person does: getting off a board that was turned with the thumb, and driving a truck by its lever."""
import math

from board_return_trial import BoardReturn
from body_measure import camera, point
from human_motion import Person
from truck_measure import CAP, STICK, Truck, before, on_root


def heading(x, y):
    return math.degrees(math.atan2(y, x))


def apart(a, b):
    """The signed degrees from one heading to another."""
    return (b - a + 180) % 360 - 180


class Dismount:
    def __init__(self, stage, seed=11):
        self.stage, self.person, self.rows = stage, Person(stage, seed), []
        self.board = BoardReturn(stage)
        stage.note(walks=self.rows)

    def frames(self, action):
        """The frames of `path` that an action takes, read while it goes on."""
        stage, kept = self.stage, []
        last = stage.ask("path")["count"]
        action()
        while new := stage.ask("path", str(last))["frames"]:
            kept, last = kept + new, new[-1][0]
            if len(new) < 60:
                break
        return [row for row in kept if len(row) > 28]

    def ride(self, turns):
        """Some seconds of throttle with the thumb turning the view on the way, and a stop."""
        person = self.person
        person.act(1.2, fist_l=(.4, 0), fist_r=(.5, .6))
        for push in turns:
            person.act(.15, turn=(push, .1))
            person.act(.45, turn=(0, 0))
        person.act(.8)
        person.act(2.2, fist_r=(.3, 0))

    def leave(self, before):
        self.stage.press("x", 180)
        self.board.settle(1, "on_foot", previous=before["visit"])

    def walk(self, name, seconds=1.7):
        """Pushes forward: where the body went, against where the view looks with the head in it, and where the body faces."""
        stage, person = self.stage, self.person
        rows = self.frames(lambda: person.act(seconds, walk=(person.rng.uniform(-.06, .06), .85)))
        person.act(.6, walk=(0, 0))
        rows = [row for row in rows if row[1] - rows[0][1] > 500]
        if len(rows) < 10:
            stage.unknown(f"{name}: only {len(rows)} frames with the body in them")
        first, last, middle = rows[0], rows[-1], rows[len(rows) // 2]
        gone = [b - a for a, b in zip(first[20:22], last[20:22])]
        look = heading(*middle[14:16]) + person.pose["head"][3]
        travel, body, native = heading(*gone), heading(*middle[23:25]), heading(*middle[5:7])
        row = dict(walk=name, metres=round(math.hypot(*gone), 2), view_yaw=round(apart(0, look)),
                   travel_yaw=round(travel), body_yaw=round(body), camera_yaw=round(native),
                   travel_off_view=round(apart(look, travel)), body_off_view=round(apart(look, body)),
                   camera_off_view=round(apart(look, native)))
        self.rows.append(row)
        return row

    def verdict(self):
        stage = self.stage
        first, after_turn = self.rows
        turned = apart(first["view_yaw"], after_turn["view_yaw"])
        stage.note(foot_turn_deg=turned)
        if short := [row for row in self.rows if row["metres"] < .4]:
            stage.unknown(f"the player hardly moved, so there is no direction to judge: {short}")
        for row in self.rows:
            stage.expect(abs(row["travel_off_view"]) <= 15, f"{row['walk']}: forward goes where the view looks, not {row['travel_off_view']} "
                                                            f"degrees aside: {self.rows}")
            stage.expect(abs(row["body_off_view"]) <= 30, f"{row['walk']}: the body faces that way too: {self.rows}")
        if abs(turned) < 25:
            stage.unknown("the second walk needs a confirmed turn on foot")


class Drive:
    """The right hand on the lever, the left one on the lap with its controller held loosely, and the index finger on the gas."""
    LAP = (-.30, .62, -.22, 10, 10, 0)  # from the eyes down
    LEVER, WRIST = .03, .035  # metres the lever may go before the eyes, and the wrist between two looks 50 to 100 ms apart
    ARM = .01  # metres the solved wrist may end from where the palm needs it

    def __init__(self, stage, seed=9):
        self.cab = Truck(stage, "truck")
        self.stage, self.height = stage, stage.neutral_height()
        self.person = Person(stage, seed, self.height)
        self.grasps, self.rows, self.home = [], [], None
        self.seen, self.phase, self.last = {}, "", 0  # the lever before the eyes in every frame of a phase
        stage.note(grasps=self.grasps)

    def settle(self):
        """Finds the lever with an open hand, as the eyes do, and puts the left hand on the lap."""
        self.home = (*self.cab.approach(self.height), 0, 0, 0)
        x, y, z, *turn = self.LAP
        self.person.act(.5, head=(0, self.height, 0, -12, -28, 0), l=(x, self.height - y, z, *turn), r=self.off())

    def off(self):
        x, y, z, *turn = self.home
        return x + .06, y + .10, z + .14, *turn

    def steer(self):
        pad = self.stage.ask("pad", "status")
        return pad.get("lx", 0)

    def grasp(self, lap, keep=False):
        """Reaches for the lever and closes the hand as it arrives, pushes it to the right, and lets go."""
        person, (x, y, z, *turn) = self.person, self.home
        person.act(.35, r=person.miss(self.home), fist_r=(1, .08), late=.18, close=.16, fist_l=(lap, 0))
        person.act(.35)
        at = person.pose["r"]
        person.act(.3, r=(at[0] + .08, *at[1:]))
        person.act(.3)
        pushed = self.steer()
        person.act(.3, r=at)
        person.act(.3)
        self.grasps.append(dict(left_grip=lap, pushed=pushed, back=self.steer()))
        if not keep:
            person.act(.15, fist_r=(0, 0))
            person.act(.35, r=self.off())

    def cap(self):
        return [joint + cap for joint, cap in zip(STICK, CAP)]

    def tilted(self, place, angle):
        """Where a place on the lever goes, in the axes of the driver's root, when it tilts to the right by that many radians."""
        (x, y, z), (right, ahead, up) = STICK, [at - joint for at, joint in zip(place, STICK)]
        c, s = math.cos(angle), math.sin(angle)
        return [x + right * c + up * s, y + ahead, z - right * s + up * c]

    def sample(self, _):
        """The lever before the neutral eyes in every new frame, and the palm and the wrist in the axes of the driver, who rides with
        the cab. Both ends of each come from one frame, so the speed does not count."""
        stage, now = self.stage, self.stage.clock()
        if self.rows and now - self.rows[-1]["at"] < .05:
            return
        latest = camera(stage)["frame"]
        for row in stage.ask("path", str(self.last))["frames"] if self.last else []:
            if len(row) > 28:
                pitch = math.degrees(math.asin(max(-1, min(1, row[25]))))
                self.seen.setdefault(self.phase, []).append([row[1], *before(row[11:14], row, on_root(row, self.cap())), pitch])
        self.last = latest[0]
        drawn = (stage.ask("arms").get("retarget") or {}).get("current") or {}
        self.rows.append(dict(at=now, ms=latest[1], root=latest[20:23], phase=self.phase, palm=point(stage, drawn.get("right_grip"), "right palm"),
                              wrist=point(stage, (drawn.get("right") or {}).get("wrist"), "solved right wrist")))

    def go(self, phase, seconds, **to):
        self.phase = phase
        self.person.act(seconds, watch=self.sample, **to)

    def accelerate(self):
        """Eyes on the road, a second at rest, the gas down for five seconds, the brake and some seconds in reverse, the hand still on
        the lever."""
        stage = self.stage
        self.person.act(.4, head=(0, self.height, 0, 0, -8, 0))
        self.go("parked", 1)
        stage.look("cab-parked")
        self.go("gas", 2.5, fist_r=(1, 1), close=.4)
        stage.look("cab-gaining")
        self.go("gas", 2.5)
        stage.look("cab-fast")
        self.go("brake", 2.5, fist_r=(1, 0), fist_l=(.25, 1))
        stage.look("cab-braking")
        self.go("reverse", 2.5)
        stage.look("cab-reverse")
        self.go("rest", 1.5, fist_l=(.25, 0))

    def verdict(self):
        stage = self.stage
        rest, moving = ([row for row in self.rows if (row["phase"] == "parked") is parked] for parked in (True, False))
        still = self.seen.get("parked", [])
        if len(rest) < 5 or len(moving) < 20 or len(still) < 20:
            stage.unknown(f"only {len(rest)} looks at rest, {len(moving)} on the way and {len(still)} frames at rest")
        middle = lambda rows: [sorted(axis)[len(rows) // 2] for axis in zip(*rows)]
        home, palm = middle([row[1:4] for row in still]), middle([row["palm"] for row in rest])
        speed = max(1000 * math.dist(a["root"], b["root"]) / (b["ms"] - a["ms"]) for a, b in zip(moving, moving[1:]) if b["ms"] > a["ms"])
        strays = {phase: max(([n - h for n, h in zip(row[1:4], home)] for row in rows), key=lambda off: math.hypot(*off))
                  for phase, rows in self.seen.items()}
        # The palm keeps its place on the lever, wherever the steering tilts it. The distance of the wrist from the palm says
        # whether the arm got there.
        arc = [self.tilted(palm, n / 100) for n in range(-53, 54)]
        reach = middle([[math.dist(row["wrist"], row["palm"])] for row in rest])[0]
        off, short = {}, {}
        for row in self.rows:
            off[row["phase"]] = max(off.get(row["phase"], 0), min(math.dist(row["palm"], at) for at in arc))
            short[row["phase"]] = max(short.get(row["phase"], 0), abs(math.dist(row["wrist"], row["palm"]) - reach))
        jumps = [math.dist(a["wrist"], b["wrist"]) for a, b in zip(moving, moving[1:])]
        report = stage.ask("vr", "status").get("board_return") or {}
        stage.note(top_speed_mps=round(speed, 1), frames={phase: len(rows) for phase, rows in self.seen.items()},
                   lever_off_right_ahead_up={phase: [round(c, 3) for c in stray] for phase, stray in strays.items()},
                   cab_pitch_deg={phase: [round(pick(row[4] for row in rows), 1) for pick in (min, max)] for phase, rows in self.seen.items()},
                   wrist_jump_m=round(max(jumps), 3), palm_off_lever_m={phase: round(m, 3) for phase, m in off.items()},
                   arm_short_m={phase: round(m, 3) for phase, m in short.items()},
                   cab=report.get("cab"), lever=report.get("lever"),
                   track=[[phase, round(row[0] - still[0][0]), *(round(c, 3) for c in row[1:])] for phase, rows in self.seen.items() for row in rows])
        for n, row in enumerate(self.grasps, 1):
            stage.expect(row["pushed"] > 12000, f"grasp {n} of {len(self.grasps)} takes the lever: {self.grasps}")
            stage.expect(abs(row["back"]) < 6000, f"grasp {n}: the lever comes back with the hand: {self.grasps}")
        if speed < 2:
            stage.unknown(f"the truck reached only {speed:.1f} m/s, so nothing is said of a cab under way")
        phase, worst = max(strays.items(), key=lambda item: math.hypot(*item[1]))
        stage.expect(math.hypot(*worst) <= self.LEVER, f"the lever stays before the eyes within {100 * self.LEVER:.0f} cm under gas, brakes and in "
                                                       f"reverse: right, ahead, up {[round(100 * c, 1) for c in worst]} cm at worst ({phase})")
        stage.expect(max(jumps) <= self.WRIST, f"the hand stays on the lever without a jump: {100 * max(jumps):.1f} cm between two looks")
        phase, worst = max(off.items(), key=lambda item: item[1])
        stage.expect(worst <= self.LEVER, f"the hand stays at the lever: {100 * worst:.1f} cm off at worst ({phase})")
        phase, worst = max(short.items(), key=lambda item: item[1])
        stage.expect(worst <= self.ARM, f"the arm reaches the lever: {100 * worst:.1f} cm short at worst ({phase})")
