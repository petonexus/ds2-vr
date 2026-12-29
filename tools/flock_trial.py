"""The ride to the place where a headset session fell from 30 to 8 pairs a second with the card busy and drawing little power, and what the
card, its memory and the bus do on the way, there, in one flat view, and with the card filled up in steps. A pace that fell there is
hunted down to the one particle effect of the game that holds it."""
import ctypes
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

import card_memory
import gpu_meter
import human_bike
import motion_log
import saves
import scenes

GAS, STEP, STEPS, SLOW = 32, 512, 9, 22  # seconds; megabytes a filler and how many at most; pairs a second that count as fallen
BOARD = 15000  # megabytes of the 16,376 that the headset session of 24 December had in use at its fullest
SCALE = "render_scale_percent"


class Bike(human_bike.Ride):
    """The motorcycle beside the vehicle that this scene begins in."""
    ROUND = human_bike.Ride.ROUND | {"flock": []}


class Flock:
    def __init__(self, stage):
        self.stage, self.rows, self.fillers = stage, [], []
        self.memory = card_memory.Reader(getattr(stage, "pid", 0))
        self.last = None

    def now(self):
        vr = self.stage.ask("vr", "status")
        return time.perf_counter(), vr.get("pairs", 0), self.stage.ask("status").get("frames", 0), vr.get("game_memory") or {}

    def part(self, name, seconds, each=1.0):
        """One row about every second. Returns the pairs a second of the whole part, without its first second."""
        first, last = None, self.now()
        for step in range(max(2, round(seconds / each))):
            self.stage.pause(each)
            last = self.row(name, last)
            first = first or last
        return (last[1] - first[1]) / max(1e-3, last[0] - first[0])

    def row(self, name, last):
        now = self.now()
        span = max(1e-3, now[0] - last[0])
        row = {"part": name, "pairs": round((now[1] - last[1]) / span, 1), "frames": round((now[2] - last[2]) / span, 1),
               "game_mb": now[3].get("used_mb"), "outside_mb": now[3].get("outside_mb"), "fillers": len(self.fillers)}
        self.rows.append(row | (gpu_meter.meter.read() or {}) | self.memory.read())
        self.stage.note(rows=self.rows)
        return now

    def moves(self, path, each=2.0):
        """What the player did there in the headset, from an export of the motion log, with a row every two seconds."""
        steps, last = motion_log.exported(path), self.now()
        while steps:
            end = steps[0][0] + each
            now, steps = [step for step in steps if step[0] < end], [step for step in steps if step[0] >= end]
            motion_log.replay(self.stage, [(at - now[0][0], lines) for at, lines in now])
            last = self.row(f"his moves to {end:.0f} s", last)
        self.stage.sim("input clear")

    def ride(self):
        try:
            self.stage.sim("trigger r 1")
            self.part("ride", GAS)
        finally:
            self.stage.sim("trigger r 0")

    def drive(self, path):
        """The motorcycle that the player changed to, and off with the gas and the steering of their session, as the pad gets them: the walk to
        its seat goes by what the game says of it, since recorded steps on foot missed it (S115)."""
        self.stage.ask("path", "start")
        try:
            Bike(self.stage).mount()
        finally:
            self.stage.ask("path", "stop")
        self.moves(path)

    def larger(self, name):
        """The same with half as many pixels again: a pace that pixels hold falls by as much, one that memory or objects hold does not."""
        before = self.stage.ask("panel").get("fit", {}).get(SCALE)
        try:
            self.stage.ask("panel", "set", SCALE, "100")
            self.stage.pause(1)
            self.part(name, 6)
        finally:
            self.stage.ask("panel", "set", SCALE, str(before))
            self.stage.pause(1)

    def visit(self, save):
        """Into a save that a headset session made on its way. The game lists no manual save beyond its own 24 places, so for a moment it
        takes the place of the newest one in this session's private copy."""
        stage = self.stage
        copy = next((stage.folder.parents[1] / "profile/Documents").iterdir())
        place = max((path for path in copy.glob("*/manualsave*.dat") if path.parent.name.isdigit()), key=lambda path: path.stat().st_mtime_ns)
        kept, was, name = place.read_bytes(), place.stat(), place.relative_to(copy).as_posix()
        try:
            shutil.copyfile(save, place)
            info = place.stat()
            scene = scenes.Scene("visit", (name,), "a save of a headset session", (scenes.Stored(name, saves.digest(place), info.st_size, info.st_mtime_ns),), store=copy)
            stage.ask("vr", "off", patience=30)
            stage.until("VR to be off", lambda: stage.ask("vr", "status")["state"] in ("off", "failed"), 5)
            stage.pause(1)
            stage.note(visit=scenes.switch(scene, copy, stage.ask, lambda text: None, time.monotonic() + 120))
            stage.eyes()
            stage.neutral()
            stage.look("arrived")
        finally:
            place.write_bytes(kept)
            os.utime(place, ns=(was.st_atime_ns, was.st_mtime_ns))

    def reduced(self, name):
        """How many translucent things and particles the game draws here in passes of their own, and by which technique."""
        self.stage.ask("tech29", "start")
        self.stage.pause(1)
        self.stage.note(**{f"reduced {name}": self.stage.ask("tech29")})
        self.stage.ask("tech29", "stop")

    def flat(self, name):
        """The same place in one view: VR off, the mod still loaded."""
        self.stage.ask("vr", "off", patience=30)
        self.stage.pause(2)
        self.part(name, 6)
        self.stage.eyes()
        self.stage.pause(2)

    def filler(self, program, seconds):
        return subprocess.Popen([program, str(STEP), str(seconds)], stdout=subprocess.DEVNULL)

    def fill(self, program):
        """Another program takes card memory until the board is as full as it was in the headset session, with its recorder and the headset's
        own programs, or until the pace falls. Never fuller than that session was. Returns the last pace; `empty` gives it back."""
        pace, before = None, 0
        for number in range(1, STEPS + 1):
            used = (gpu_meter.meter.read() or {}).get("used_mb", BOARD)
            if used + STEP > BOARD or used < before + STEP // 4:  # as full as his, or Windows gives this program no more of it
                break
            before = used
            self.fillers.append(self.filler(program, 540))
            self.stage.pause(1.5)
            pace = self.part(f"filled {number * STEP}", 4)
            if pace < SLOW:
                break
        return self.part("as full as his", 12) if pace else pace

    def without(self, names, name):
        """The pace with these particle effects of the game out, and no others."""
        self.stage.ask("effects", "on")
        for one in names:
            self.stage.ask("effects", "off", one)
        self.stage.pause(1.5)  # their particles die out
        return self.part(name, 2)

    def hunt(self):
        """Which one effect holds the pace down: all out, then half of the rest each time, and at last the one out, in and out again."""
        self.stage.ask("effects", "start")
        try:
            self.stage.pause(1)
            left = [row[0] for row in self.stage.ask("effects").get("effects") or []]
            self.stage.note(effects=left)
            if not left or self.without(left, "no effects") < SLOW:
                return self.stage.note(culprit="no particle effect")
            while len(left) > 1:
                half = left[:len(left) // 2]
                left = half if self.without(half, f"{len(half)} of {len(left)} out") >= SLOW else left[len(half):]
            paces = [round(self.without(names, name), 1) for names, name in ((left, "one out"), ([], "all in"), (left, "one out again"))]
            self.stage.note(culprit=left[0], paces=paces)
            self.stage.look("without")
        finally:
            self.stage.ask("effects", "stop")

    def field(self, address, width, value=None):
        words = ("read", hex(address)) if value is None else ("write", hex(address), str(value))
        said = self.stage.ask(*words, str(width))
        if not said.get("ok"):
            raise RuntimeError(f"{' '.join(words)}: {said.get('why')}")
        return said["value"]

    def options(self, places, base):
        """The game's own graphics options, one lowered at a time and then all, to see which part of the picture holds the pace. The place of
        each comes from a file of the lab. Every one gets its value back. Only a diagnosis: a lower option is never the repair."""
        service = self.field(base + places["service"], 8)
        rows = [(name, service + places["block"] + at, width, less) for name, at, width, less in places["options"]]
        was = {name: self.field(address, width) for name, address, width, _ in rows}
        self.stage.note(options=was)
        if any(value > places["most"] for value in was.values()):  # not the block it is taken for: nothing is written
            return self.stage.note(options_refused="the values are not those of options")

        def lowered(names, name):
            for one, address, width, less in rows:
                self.field(address, width, less if one in names else was[one])
            self.field(base + places["apply"], 1, 1)
            self.stage.pause(1.5)
            return round(self.part(name, 3), 1)

        try:
            self.stage.note(option_paces={name: lowered([name], f"{name} lowered") for name in was} | {"all": lowered(list(was), "all lowered")})
        finally:
            self.stage.note(options_back=lowered([], "options back"))

    def empty(self):
        while self.fillers:
            self.fillers.pop().kill()


def image_base(pid):
    """Where Windows loaded the program of that process."""
    kernel, module, needed = ctypes.WinDLL("kernel32.dll"), ctypes.c_void_p(), ctypes.c_uint()
    kernel.OpenProcess.restype, kernel.CloseHandle.argtypes = ctypes.c_void_p, [ctypes.c_void_p]
    kernel.K32EnumProcessModules.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint, ctypes.c_void_p]
    handle = kernel.OpenProcess(0x410, False, pid)
    try:
        return module.value if handle and kernel.K32EnumProcessModules(handle, ctypes.byref(module), 8, ctypes.byref(needed)) else None
    finally:
        if handle:
            kernel.CloseHandle(handle)


def run(stage):
    flock = Flock(stage)
    try:
        if save := os.environ.get("DS2VR_TRIAL_SAVE"):
            flock.visit(Path(save))
        program = os.environ.get("DS2VR_TRIAL_FILL")
        if program and os.environ.get("DS2VR_TRIAL_FULL") == "first":
            flock.fill(program)
        moves = os.environ.get("DS2VR_TRIAL_MOVES")
        if save or not moves:  # moves from the scene itself begin at once: the parked vehicle and what comes flying are where the player had them
            flock.part("start", 6)
            flock.reduced("at the start")
            flock.larger("start 100 %")
            flock.flat("start flat")
        if moves:
            (flock.drive if os.environ.get("DS2VR_TRIAL_BIKE") else flock.moves)(moves)
            stage.look("after-his-moves", full=True)
        elif not save:
            flock.ride()
        there = flock.part("there", 12)
        if program and there >= SLOW and not flock.fillers:
            there = flock.fill(program) or there
        flock.reduced("there")
        flock.larger("there 100 %")
        for name, yaw in (("ahead", 0), ("left", 75), ("behind", 150), ("right", -75)):
            stage.head(yaw=yaw, pitch=10)
            stage.look(name, full=name == "ahead")
        stage.sim(f"head pose 0 1.7 0 {20 if save else -40} 10 0", "head orbit -30 3000")  # do far figures turn with the world, in both eyes, in every kind of picture?
        stage.pause(.4)
        stage.burst(16)
        stage.head()
        if there < SLOW:
            flock.hunt()
            if options := os.environ.get("DS2VR_TRIAL_OPTIONS"):
                flock.options(json.loads(Path(options).read_text(encoding="utf-8")), image_base(stage.pid))
        flock.flat("there flat")
        if flock.fillers:
            flock.empty()
            flock.part("given back", 10)
    finally:
        flock.empty()
        flock.memory.close()
        stage.neutral()
