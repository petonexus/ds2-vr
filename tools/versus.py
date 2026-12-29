"""The same moves whatever makes the frames of the headset: what `lab/trials/versus.py` does and writes down.

First the moves with no picture taken, for speed, pauses, the card and memory. Then bursts of pictures in a row, which
tools/versus_read.py reads: what repeats, how even it is, how old the head and the hand are in it, what stays black. Then the
stick and a walk, last, because the player does not come back to the same place.

Two openings of one build differ more than most changes do: 0.7 and 5.4 % old pictures on 23 December. So two builds are compared
in one opening, there and back again (A B B A): DS2VR_VERSUS="old=<ds2vr_mod.dll>;new=<ds2vr_mod.dll>"."""
import hashlib
import json
import math
import os
import re
import shutil
import threading
import time
from pathlib import Path

import gpu_meter
import machine
import trial as trials

SMALL, FULL = (774, 828), (2064, 2208)  # of an eye in a picture: full ones hold the game up for 140 ms, small ones do not
WARM = 60  # seconds: OFXR Hybrid builds its shaders for about 20 and makes nothing until then
BURST, FEW = 32, 8
PLACES = 5  # of a full burst, taken again with the head still
BUILDERS = ("cl.exe", "link.exe", "ctest.exe", "fxc.exe")
OTHERS = (*BUILDERS, "replay.exe", "replay_host.exe")  # what else of ours loads the computer
STOP = 500  # ms without a picture: not a pause of the frame rate, the headset stood still
# The simulator writes its state file on the headset's own thread and has to wait while somebody reads it. Read every 3 ms, as this
# did at first, 7 of 5,200 writes took over 25 ms, the longest 131 ms; with nobody reading, none. So: seldom, and few commands.
SELDOM = .25  # seconds
SCALE = "render_scale_percent"
# Five synthetic left-right sweeps at 30 Hz, in tenths of a degree. The second harmonic
# changes the speed on alternate passes through center. Peak speed is about 375 degrees/s.
LOOKS = tuple(round(560 * math.sin(math.tau * i / 30) + 20 * math.sin(2 * math.tau * i / 30)) for i in range(151))


class Watch:
    """Beside the moves, four times a second: the count of finished frames, and how busy the card was."""

    def __init__(self, folder):
        self.path, self.ends, self.card, self.layer, self.going = folder / "state.json", [], [], [], True
        self.status = folder / "ofxr" / "status.json"
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()

    def run(self):
        last = None
        while self.going:
            now = time.perf_counter()
            try:
                text = self.path.read_text(encoding="utf-8")
                count = int(text.split('"endFrames":', 1)[1].split(",", 1)[0])
                if count != last:
                    self.ends.append((now, count))
                    last = count
            except (OSError, ValueError, IndexError):
                pass
            if (card := gpu_meter.meter.read()) is not None:
                self.card.append((now, card))
            try:
                said = json.loads(self.status.read_text(encoding="utf-8"))
                self.layer.append((now, {key: said.get(key) for key in ("app_fps", "output_fps", "latency_ms", "multiplier", "generating")}))
            except (OSError, ValueError):
                pass
            time.sleep(SELDOM)

    def stop(self):
        self.going = False
        self.thread.join(2)


def mean(values):
    values = [value for value in values if isinstance(value, (int, float))]
    return round(sum(values) / len(values), 2) if values else None


def longest_wait(ends, rate=90):
    """Ms of the longest stop that the count of frames shows, read seldom: what is missing to `rate` over two readings in a row, for
    a stop may lie across one. A single late frame does not show, and a rate below `rate` all the time looks like a small stop."""
    short = [(c[0] - a[0]) - (c[1] - a[1]) / rate for a, c in zip(ends, ends[2:])]
    return round(1000 * (max([0, *short]) + 1 / rate), 1) if short else None


def summary(watch, first, last, began, ended):
    """Of one move: rates by the simulator's own count, the longest stop, the card, the mod's counters, and the stops that the mod noted
    itself: `step` is where the headset's loop stood. Its list starts anew at a change of quality, so it is read after each move."""
    ends = [end for end in watch.ends if began <= end[0] <= ended]
    took = ends[-1][0] - ends[0][0] if len(ends) > 1 else 0
    changed = {key: last[key] - first[key] for key in last if type(last[key]) in (int, float) and type(first.get(key)) in (int, float)
               and last[key] != first[key]}
    cards = [card for at, card in watch.card if began <= at <= ended]
    layer = [said for at, said in watch.layer if began <= at <= ended]
    return {"seconds": round(ended - began, 2), "submitted_per_s": round((ends[-1][1] - ends[0][1]) / took, 1) if took else None,
            "pairs_per_s": round(changed.get("pairs", 0) / (ended - began), 1), "longest_ms": longest_wait(ends),
            "watched": len(ends),
            "card_percent": mean(card.get("busy_percent") for card in cards), "card_mb": mean(card.get("used_mb") for card in cards),
            "card_watts": mean(card.get("watts") for card in cards),
            "layer": {key: mean(said.get(key) for said in layer) for key in ("app_fps", "output_fps", "latency_ms", "multiplier")} if layer else None,
            "eye": [last.get("eye_width"), last.get("eye_height")], "scale": last.get(SCALE),
            "own": last.get("own_frames"), "changed": changed,
            "hitches": [stop for stop in last.get("hitches") or () if stop["tick_ms"] > first["sample_tick_ms"]]}


def legs(*rows):
    """Commands that are sent once each, at their time: [(seconds, commands)], in order."""
    rows = list(rows)

    def pose(t):
        return rows.pop(0)[1] if rows and t >= rows[0][0] else ()
    return pose


def turning(speed, reach, seconds=20):
    """Back and forth without a stop at the ends, in the simulator's own even turns: `speed` degrees a second, `reach` to each side."""
    way = 2 * reach / speed
    return legs((0, (f"head pose 0 1.7 0 {-reach} 0 0", f"head orbit {speed} 9000")),
                *((way * leg, (f"head orbit {-speed if leg % 2 else speed} 9000",)) for leg in range(1, int(seconds / way) + 1)))


def orbit(speed, start, turn_back=9.0):
    """The simulator's own even turn, which it works out for each display time, from `start` degrees. Poses sent one by one come
    in steps, and OFXR's guess of where the head will be then swings by many degrees. After `turn_back` seconds it goes back."""
    return legs((0, (f"head pose 0 1.7 0 {start} 0 0", f"head orbit {speed} 9000")), (turn_back, (f"head orbit {-speed} 9000",)))


def looks(since=0.0):
    """Replay the synthetic yaw curve from `since` seconds, interpolating between 30 Hz samples."""
    def at(t):
        whole, part = divmod(min(t * 30, len(LOOKS) - 1.001), 1)
        return (LOOKS[int(whole)] * (1 - part) + LOOKS[int(whole) + 1] * part) / 10

    last = [-1.0, at(since), 0.0]  # when the last turn was sent, where the head was then, its speed

    def pose(t):
        if t - last[0] < 1 / 30 - .002:
            return ()
        first = last[0] < 0
        here = last[1] + (0 if first else last[2] * (t - last[0]))
        last[:] = t, here, (at(since + t + 1 / 30) - here) * 30
        return ((f"head pose 0 1.7 0 {here} 0 0",) if first else ()) + (f"head orbit {last[2]:.2f} 200",)
    return pose


def arms(seconds=20):
    """Both hands to and fro in front of the head, 25 cm to each side, in the simulator's own smooth sweeps of .83 s."""
    def to(side, ms):
        return (f"hand l to grip {side * .25 - .12:.3f} 1.45 -0.42 10 20 0 {ms}", f"hand r to grip {.12 - side * .25:.3f} 1.4 -0.38 -10 20 0 {ms}")
    return legs((0, to(-1, 200)), *((.2 + leg / 1.2, to(-1 if leg % 2 else 1, 833)) for leg in range(int(seconds * 1.2))))


def lean(seconds=20):
    """The head from side to side by 15 cm, a second each way."""
    return legs((0, ("head pose -0.15 1.7 0 0 0 0",)), *((leg + .05, (f"head to {-.15 if leg % 2 else .15} 1.7 0 0 0 0 1000",)) for leg in range(int(seconds))))


def still():
    return legs((0, ("head pose 0 1.7 0 0 0 0",)))


def visits(said):
    """[(name of the build, its DLL or None, whether pictures are taken, whether it walks)] in the order they are measured."""
    if not said:
        return [("", None, True, True)]
    (a, old), (b, new) = (one.split("=", 1) for one in said.split(";"))
    return [(a, old, True, False), (b, new, True, False), (b, new, False, True), (a, old, False, True)]


class Versus:
    def __init__(self, stage):
        self.stage, self.rows, self.shots, self.late, self.label = stage, {}, {}, {}, ""
        self.tag = ""
        self.watch = Watch(stage.sim_folder)

    def everything(self, wanted):
        """All visits. `wanted`: whether the mod's own frames and whether OFXR should be there."""
        said, scale = os.environ.get("DS2VR_VERSUS"), os.environ.get("DS2VR_VERSUS_SCALE")
        if not scale:
            return self.each(visits(said), wanted)
        before = self.stage.ask("panel").get("fit", {}).get(SCALE)
        try:
            self.each(visits(said), wanted, scale)
        finally:
            self.stage.ask("panel", "set", SCALE, str(before))

    def each(self, rounds, wanted, scale=None):
        for number, (name, dll, pictures, walks) in enumerate(rounds, 1):
            if dll:
                self.load(dll)
            if scale:  # in each build: one may keep the scale of the mod's own frames where another does not look
                self.stage.ask("panel", "set", SCALE, scale)
            now = self.stage.ask("vr", "status")
            if (bool(now.get("own_frames")), bool(now.get("frame_generation"))) != wanted:
                self.stage.unknown("this opening has another way of making frames")
            self.label = f"{name}-" if name else ""
            self.stage.neutral()
            self.quiet()
            self.warm()
            self.tag = f"{name}{number} " if name else ""
            self.steady_speeds()
            if pictures:
                self.pictures()
            if walks:
                self.walks()

    def load(self, dll):
        """Another build in the same opening, from nothing, with VR on again."""
        stage = self.stage
        stage.dll = Path(dll)
        stage.context["dll_sha256"] = hashlib.sha256(stage.dll.read_bytes()).hexdigest()
        trials.swap(stage)
        stage.eyes()
        stage.neutral()
        stage.begin()

    def steady_speeds(self):
        """The moves for speed. A headset that stood still beside other programs is measured once more. With nothing beside it, or
        a second time, the comparison ends: that is a fault to look at, and no number of it counts."""
        tag = self.tag
        for again in ("", "again "):
            self.tag, before = tag + again, set(self.rows)
            self.speeds()
            self.tag = tag
            longest = max(self.rows[name]["longest_ms"] or 0 for name in set(self.rows) - before)
            if longest < STOP:
                return
            beside = len(machine.pids(OTHERS))
            self.stage.note(**{f"stood still {tag}{again}".strip(): {"longest_ms": longest, "beside": beside, "until": time.strftime("%T")}})
            if again or not beside:
                self.stage.unknown(f"the headset stood still for {longest:.0f} ms with {beside} other programs running")
            self.quiet()

    def speeds(self):
        self.move("still", 4, still())
        self.move("turn", 5, turning(60, 35))
        self.move("fast", 4, turning(180, 45))
        self.move("looks", 4, looks())
        self.stage.head()
        self.move("hands", 5, arms())
        self.stage.neutral()

    def pictures(self):
        for name, pose, at in (("turn", orbit(60, -50), .6), ("fast", orbit(180, -80), .4), ("reverse", orbit(120, -60, .55), .4),
                               ("looks", looks(3), .4)):
            self.burst(name, BURST, SMALL, pose, at)
        self.stage.head()
        self.burst("arms", BURST, SMALL, arms())
        for number in (1, 2):  # the hand is somewhere else at once: how long until the picture says so
            self.burst(f"step{number}", BURST, SMALL, still(), at=.5, act=[
                (.06, ["hand r grip pose 0.30 1.5 -0.42 0 20 0"]), (.2, ["hand r grip pose 0.05 1.5 -0.42 0 20 0"])])
        self.truth("turnfull", orbit(60, -50), at=.8)
        self.truth("leanfull", lean(), at=2.5)
        self.stage.neutral()

    def walks(self):
        for name, turn, way in (("stick right", 1, 0), ("stick left", -1, 0), ("walk", 0, 1), ("back", 0, -1)):
            self.stage.stick(turn, 0, side="r")
            self.stage.stick(0, way)
            self.move(name, 2.5, still())
        self.stage.stick(0, 0)
        self.stage.stick(0, 0, side="r")

    def quiet(self, patience=60):
        """Waits for the compilers and replays of others to end, and writes down how many are left."""
        start = self.stage.clock()
        while (busy := len(machine.pids(OTHERS))) and self.stage.clock() - start < patience:
            self.stage.pause(1)
        self.stage.note(**{f"quiet {self.tag}".strip(): {"waited": round(self.stage.clock() - start, 1), "programs_left": busy}})

    def warm(self):
        """Waits until frames are really made, three seconds in a row, and says how long that took."""
        stage, start, good = self.stage, self.stage.clock(), 0
        before = stage.state()["endFrames"], stage.ask("vr", "status")
        while good < 3 and stage.clock() - start < WARM:
            began, pose = stage.clock(), turning(30, 10)
            while (t := stage.clock() - began) < 1:
                if lines := pose(t):
                    self.send(*lines)
                stage.pause(.02)
            now = stage.state()["endFrames"], stage.ask("vr", "status")
            pairs = now[1]["pairs"] - before[1]["pairs"]
            made = now[1].get("own_made", 0) - before[1].get("own_made", 0) if now[1].get("own_frames") else now[0] - before[0] - pairs
            good = good + 1 if made > 1.2 * pairs or not (now[1].get("own_frames") or now[1].get("frame_generation")) else 0
            before = now
        stage.note(**{f"warm {self.label}".strip(): {"seconds": round(stage.clock() - start, 1), "making": good >= 3, "own": before[1].get("own_frames"), "ofxr": before[1].get("frame_generation")}})
        if good < 3:
            stage.unknown("no frames are made")

    def send(self, *lines):
        """One batch without waiting for its answer, since that would read the state file. The next one has to come 25 ms later or more."""
        self.stage.sim_forget(*lines)

    def move(self, name, seconds, pose):
        """One move, measured from half a second after it began."""
        stage, first = self.stage, None
        start = stage.clock()
        while (t := stage.clock() - start) < seconds + .5:
            if lines := pose(t):
                self.send(*lines)
            if first is None and t >= .5:
                first, began = stage.ask("vr", "status"), time.perf_counter()
            stage.pause(.004)
        ended, last = time.perf_counter(), stage.ask("vr", "status")
        self.rows[self.tag + name] = summary(self.watch, first, last, began, ended) | {"compilers": len(machine.pids(BUILDERS)), "replays": len(machine.pids(OTHERS[len(BUILDERS):])), "ended": time.strftime("%T")}
        stage.note(rows=self.rows)

    def truth(self, name, pose, at=1.5):
        """Full pictures from the middle of a move, and then what the game itself draws from each of those places with the head
        held still: the picture that should have been there. The first place is taken once more at the end, for the noise.
        The arms hang down, since a body breathes and is never twice the same."""
        self.stage.hands((-.3, .8, .1, 0, 0, 0), (.3, .8, .1, 0, 0, 0))
        self.stage.pause(.5)
        shots = self.burst(name, FEW, FULL, pose, at)
        for number, record in enumerate([*shots[:PLACES], shots[0]]):
            eyes = [view["position"] for view in record["submittedProjectionViews"]]
            place = [(a + b) / 2 for a, b in zip(*eyes[:2])]
            self.stage.sim(f"head pose {' '.join(f'{value:.6f}' for value in (*place, *record['head']['ypr']))}")
            self.stage.pause(.7)
            self.take(f"{name}-true{number}", 1, FULL)
        self.stage.hands()

    def take(self, name, count, size):
        capture, failures = self.stage.sim_folder / "capture", self.stage.state()["captureFailures"]
        self.stage.sim_sample(f"capture size {size[0]} {size[1]}", f"capture tag vs-{self.label}{name}", f"capture next {count}")
        return self.keep(name, count, capture, failures)

    def keep(self, name, count, capture, failures):
        """The pictures move to the trial's folder; their records in the order they were shown."""
        stems, _ = self.stage.arrived(capture, f"vs-{self.label}{name}", failures, count)
        records = []
        for index, stem in enumerate(stems):
            number = (re.search(r"_f([0-9]+)$", stem) or [0, f"{index:06}"])[1]
            records.append((int(number), json.loads((capture / f"{stem}.json").read_text(encoding="utf-8"))))
            for suffix in ("_left.png", "_right.png", ".json"):
                shutil.move(capture / (stem + suffix), self.stage.folder / f"vs-{self.label}{name}_{number}{suffix}")
            (capture / (stem + "_sbs.png")).unlink(missing_ok=True)
        self.shots[self.label + name] = len(stems)
        self.stage.note(shots=self.shots)
        return [record for _, record in sorted(records, key=lambda one: one[0])]

    def burst(self, name, count, size, pose, at=1.5, act=()):
        """Pictures in a row from the middle of a move. `act`: (seconds after the first picture was asked for, commands)."""
        stage, capture, asked, act = self.stage, self.stage.sim_folder / "capture", None, list(act)
        start = stage.clock()
        while (t := stage.clock() - start) < at + .6 or asked is None:
            if lines := pose(t):
                self.send(*lines)
            if asked is None and t >= at:
                failures, asked = stage.state()["captureFailures"], stage.clock()
                if t > at + .3:  # the game stood still: these pictures are from another part of the move
                    self.late[self.label + name] = round(t - at, 2)
                    stage.note(late=self.late)
                stage.sim_sample(f"capture size {size[0]} {size[1]}", f"capture tag vs-{self.label}{name}", f"capture next {count}")
            while asked is not None and act and stage.clock() - asked >= act[0][0]:
                stage.sim_sample(*act.pop(0)[1])
            stage.pause(.002)
        return self.keep(name, count, capture, failures)

    def close(self):
        self.watch.stop()
        self.stage.stick(0, 0)
        self.stage.stick(0, 0, side="r")
        self.stage.neutral()
        (self.stage.folder / "ends.json").write_text(json.dumps({"ends": self.watch.ends, "layer": self.watch.layer}))
