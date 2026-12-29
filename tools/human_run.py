"""Arms that swing as in a run, as Marco showed it in the session of 2026-12-21, and how fast the body goes meanwhile."""
import math

from human_motion import REST, Person, between

SWING = dict(period=.7, high=-.34, low=-.72, out=.17, back=-.07)
LIGHT = dict(period=.7, high=-.45, low=-.63, out=.09, back=-.03)
SETTLE = .3  # seconds that a hand takes to hang, or to reach where its swing begins
RUN, JUMP = 0x40, 0x1000  # the buttons of the left stick, with which the game runs, and of its jump
SLOW, LOW = .35, .25  # core::SteadyEye calls eyes crouched when they are so far below standing, smoothed over so many seconds


def swing(side, *, period, high, low, out, back, eyes=1.7):
    """A hand that goes from the hip to the chest and back, elbow bent, inwards on its way up, against the other one."""
    sign = 1 if side == "r" else -1

    def at(t):
        up = .5 + .5 * sign * math.sin(math.tau * t / period) * min(1, t / .15)
        return (sign * (.27 - .18 * up), eyes + low + (high - low) * up, -(back + (out - back) * up), -8 * sign, 25, 0)
    return at


def hop(body):
    """How far the body rose over the straight line from where it began to where it ended, so that a slope is no jump."""
    if len(body) < 3:
        return 0
    (began, _, low), (ended, _, high) = body[0], body[-1]
    return max(z - low - (high - low) * (t - began) / (ended - began) for t, _, z in body)


class Runner:
    def __init__(self, stage, seed=24):
        self.stage, self.person, self.rows, self.track, self.seen, self.eyes, self.standing = stage, Person(stage, seed), [], [], 0, None, 0
        stage.note(run=self.rows)
        stage.ask("path", "start")

    def pull(self):
        for frame in self.stage.ask("path", str(self.seen))["frames"]:
            self.seen = frame[0]
            if len(frame) > 22:
                high, passed = frame[4] - frame[22], (frame[1] - self.track[-1][0]) / 1000 if self.track else 1
                self.eyes = high if self.eyes is None or passed > .25 else self.eyes + (1 - math.exp(-passed / SLOW)) * (high - self.eyes)
                self.standing = self.standing or high
                self.track.append((frame[1], frame[20:22], frame[22]))

    def catch_up(self):
        """Reads the path to its end, as one answer holds at most 150 frames, and gives the time of the last one."""
        while True:
            before = self.seen
            self.pull()
            if self.seen - before < 100:
                return self.track[-1][0] if self.track else 0

    def rise(self, since):
        """How far the ground went up or down from that moment to the last one read."""
        before = [row for row in self.track if row[0] <= since]
        return round(self.track[-1][2] - before[-1][2], 2) if before else 0

    def speeds(self, since, step=50, count=7):
        """Metres a second over the ground in each `step` milliseconds, the first of them before `since`."""
        def at(when):
            return next((row for row in self.track if row[0] >= when), None)
        places = [at(since + step * n) for n in range(-1, count)]
        return [round(1000 * math.dist(a[1], b[1]) / (b[0] - a[0]), 2) for a, b in zip(places, places[1:]) if a and b and b[0] > a[0]]

    def act(self, label, seconds, **to):
        """One movement: how fast the body went at its end and at most, when the game began or ended its run, the presses, how far
        the ground rose, and side by side the height of the animation's eyes over it and the game's own stance (1 is the crouch)."""
        states, stances, last, first, pace, jump = [], [], -1.0, len(self.track), 100, 0

        def watch(t):
            nonlocal last, pace, jump
            if t - last < .08 and t < seconds:
                return
            last = t
            status, buttons = self.stage.ask("vr", "status"), self.stage.ask("pad", "status")["buttons"]
            pace, jump = max(pace, status.get("arm_pace") or 0), jump or buttons & JUMP
            states.append((round(t, 2), bool(status["running"]), bool(buttons & RUN)))
            stance = self.stage.ask("arms", "stance").get("stance") if len(states) % 2 else None  # every other time, to keep the hands fluent
            self.pull()
            if stance is not None and self.eyes is not None:
                stances.append((round(t, 2), round(self.eyes, 2), stance))
        self.person.act(seconds, watch=watch, **to)
        body, speeds, end = self.track[first:], [], 0
        for start, (began, here, _) in enumerate(body):
            end = max(end, start)
            while end < len(body) and body[end][0] - began < 500:
                end += 1
            if end == len(body):
                break
            speeds.append(1000 * math.dist(here, body[end][1]) / (body[end][0] - began))
        pairs = list(zip(states, states[1:]))
        row = dict(what=label, mps=round(speeds[-1], 2) if speeds else 0, top=round(max(speeds, default=0), 2),
                   began=states[0][1], ended=states[-1][1], changes=[(b[0], b[1]) for a, b in pairs if a[1] != b[1]],
                   presses=sum(b[2] and not a[2] for a, b in pairs), gap_ms=round(1000 * self.person.gap),
                   pace=pace, jump=bool(jump), hop=round(hop(body), 2), rise=round(body[-1][2] - body[0][2], 2) if body else 0,
                   low=sum(eyes < self.standing - LOW for _, eyes, _ in stances), crouched=sum(stance for *_, stance in stances), stances=stances)
        self.rows.append(row)
        return row

    def rest(self, label, seconds, **to):
        """Both hands drop at once and hang from then on."""
        def hang(side):
            start = self.person.pose[side]
            return lambda t: between(start, REST[side], t / SETTLE)
        return self.act(label, seconds, l=hang("l"), r=hang("r"), **to)

    def swing(self, label, seconds, how=SWING, **to):
        self.person.act(SETTLE, l=swing("l", **how)(0), r=swing("r", **how)(0), **to)
        return self.act(label, seconds, l=swing("l", **how), r=swing("r", **how))

    def throw_up(self, label):
        """Both hands behind the hips and at once up over the eyes, as he showed it on 2026-12-22, and down again."""
        self.act("wind up", .4, l=(-.26, .98, .12, 0, 0, 0), r=(.26, .98, .12, 0, 0, 0))
        self.act("throw", .26, l=(-.24, 1.96, -.30, 0, 60, 0), r=(.24, 1.96, -.30, 0, 60, 0))
        def down(side):
            up = (.24 if side == "r" else -.24, 1.99, -.28, 0, 60, 0)
            return lambda t: between(up, REST[side], (t - .3) / .7)
        row = self.act(label, 1, l=down("l"), r=down("r"))
        self.stage.note(way=[[at, *map(lambda x: round(x, 2), (*here, up))] for at, here, up in self.track[-300::10]])
        return row

    def click(self, label):
        self.stage.sim("click l down")
        self.rest(label, .13)
        self.stage.sim("click l up")

    def about(self):
        """Stops and turns half around, to stay on the same ground."""
        self.rest("stop", 1, walk=(0, 0))
        for push in (1, 0) * 4:
            self.stage.stick(push, 0, side="r")
            self.stage.pause(.25)
        self.stage.pause(.5)

    def verdict(self):
        """The game's own word on its run decides. A speed counts only for the first swing, against the walk on the same ground."""
        row, expect = {row["what"]: row for row in self.rows}, self.stage.expect
        walk, first, alone = row["walk"], row["swing"], row["arms alone"]
        walk["top"] > 1 or self.stage.broken(f"the player does not walk here: {walk}")
        expect(not alone["ended"] and not alone["presses"] and alone["top"] < .5, f"arms alone do nothing: {alone}")
        expect(not walk["ended"], f"the stick alone walks: {walk}")
        for name in ("swing", "light swing", "closed fists"):
            begun = row[name]["changes"]
            expect(begun and begun[0][0] < 1.2, f"arms that swing run, within about a stride: {row[name]}")
            expect(len(begun) == 1 and row[name]["ended"], f"and the run holds between the strokes: {row[name]}")
            ended = row[f"rest after {name}"]
            expect(not ended["ended"] and ended["changes"] and ended["changes"][0][0] < 1.2, f"arms at rest walk again: {ended}")
        expect(first["top"] > 1.25 * walk["top"], f"the run is faster than a walk of {walk['top']} m/s: {first}")
        expect(first["pace"] == 120 and not walk["jump"] and not first["jump"], f"a fifth faster than the game's run, on the ground: {first}")
        self.stage.note(tops={name: row[name]["top"] for name in ("walk", "swing", "light swing", "closed fists", "swing during it")})
        leap = row["arms thrown up"]
        expect(leap["hop"] > .15, f"both arms thrown up in a run jump: {leap}")
        wind, after = row["wind up"], row["run after the jump"]
        expect(wind["ended"] and not wind["changes"], f"the run goes on while the arms wind up: {wind}")
        expect(after["ended"] and not after["presses"], f"and after the jump, with nothing pressed: {after}")
        click, swung = row["run by the click"], row["swing during it"]
        expect(click["pace"] == 100, f"the run of a click has the game's speed: {click}")
        expect(swung["pace"] == 120, f"and that of the arms once they swing during it: {swung}")
        for name in ("run by the click", "swing during it", "arms at rest after it"):
            expect(row[name]["ended"] and not (name != "run by the click" and row[name]["changes"]), f"the run of a click is its own: {row[name]}")
        expect(not row["walk after the click"]["ended"], f"and ends with the click: {row['walk after the click']}")
