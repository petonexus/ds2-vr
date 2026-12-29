"""Compare the view ahead, away and back at the same stop. Keep the player's picture throughout the first ride.
The scene can change during a turn. Check the three pictures before interpreting a difference in pace."""
import ctypes
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

import card_memory
import card_window
import gpu_meter
import human_bike
import motion_log
from pair_arrivals import portion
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
        self.parts, self.began = [], stage.clock()
        self.samples = []

    def now(self):
        vr = self.stage.ask("vr", "status")
        return self.stage.clock() - self.began, vr, self.stage.ask("status").get("frames")

    def part(self, name, seconds, each=1.0, *, settled=False):
        """Settle after a movement or a capture. At a steady pose use the entire instrumented window."""
        samples, last = [], self.now()
        if settled:
            samples.append(last)
        for _ in range(max(2, round(seconds / each))):
            self.stage.pause(each)
            last = self.row(name, last)
            samples.append(last)
        data = portion(samples)
        self.samples = samples
        self.parts.append(dict(part=name, start=round(samples[0][0], 3), **data))
        self.stage.note(parts=self.parts)
        return data["pairs_hz"]

    def changes(self, first):
        """A profile can switch between two windows that are each stable on their own."""
        parts = self.parts[first:]
        if first < 0 or len(parts) < 3:
            return ["incomplete comparison"]
        settings = parts[0]["settings"]
        why = {key for key, value in settings.items() if any(part["settings"].get(key) != value for part in parts)}
        for part in parts:
            why.update(part["interruptions"])
            if part["pairs_hz"] is None:
                why.add("missing rate")
        return sorted(why)

    def row(self, name, last):
        now = self.now()
        data = portion([last, now])
        memory = now[1].get("game_memory") or {}
        budget, used = memory.get("budget_mb"), memory.get("used_mb")
        row = {"part": name, "at": round(now[0], 3), "pairs": data["pairs_hz"], "frames": data["game_hz"],
               "views_sent": now[1].get("views_sent"), "one_eye_why": now[1].get("one_eye_why"),
               "camera_cpu_ms": data["camera_cpu_ms"], "present_to_camera_ms": data["present_to_camera_ms"],
               "game_mb": used, "outside_mb": memory.get("outside_mb"), "demoted_mb": memory.get("demoted_mb"),
               "free_mb": budget - used if budget and used is not None else None, "fillers": len(self.fillers),
               "paging_percent": memory.get("paging_percent"), "others_draw_percent": memory.get("others_draw_percent")}
        self.rows.append(row | (gpu_meter.meter.read() or {}) | self.memory.read())
        self.stage.note(rows=self.rows)
        return now

    def moves(self, path, each=2.0):
        """What the player did there in the headset, from an export of the motion log, with a row every two seconds."""
        steps = motion_log.exported(path)
        if not steps:
            self.stage.broken("no recorded moves for this ride")
        samples = [self.now()]
        began = self.stage.clock() - steps[0][0]
        try:
            start = 0
            while start < len(steps):
                end = start + 1
                while end < len(steps) and steps[end][0] - steps[start][0] < each:
                    end += 1
                # One clock for the whole route. Polling time and sparse exports must not change how long the throttle is held.
                motion_log.replay(self.stage, steps[start:end], began=began)
                samples.append(self.row(f"moves to {steps[end - 1][0] - steps[0][0]:.1f} s", samples[-1]))
                start = end
        finally:
            self.stage.sim("input clear")
        self.parts.append(dict(part="moves", start=round(samples[0][0], 3), **portion(samples)))
        self.stage.note(parts=self.parts)

    def ride(self):
        try:
            self.stage.sim("trigger r 1")
            self.part("ride", GAS)
        finally:
            self.stage.sim("trigger r 0")

    def drive(self, path):
        """The motorcycle that the player changed to, and off with the gas and the steering of their session, as the pad gets them: the walk to
        its seat goes by what the game says of it, since recorded steps on foot missed it (S115)."""
        bike = Bike(self.stage)  # neutral_height reads and closes its own short path
        self.stage.ask("path", "start")
        try:
            bike.mount()
        finally:
            self.stage.ask("path", "stop")
        self.moves(path)

    def larger(self, name):
        """The same with half as many pixels again: a pace that pixels hold falls by as much, one that memory or objects hold does not."""
        before = self.stage.ask("panel").get("fit", {}).get(SCALE)
        if not isinstance(before, (int, float)) or before <= 0:
            self.stage.unknown("the current scale is unknown, leave it untouched")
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

    def card(self, name, before):
        """Only the already marked DLSS and headset lists. No extra work on the GPU or wait for its queue."""
        first = len(self.parts) - 1
        with card_window.Capture(self.stage) as capture:
            if not capture.run:
                self.stage.note(**{f"card {name}": dict(before=before, unavailable=capture.error)})
                return before
            during = self.part(f"{name} GPU", 7, settled=True)
            samples = self.samples
        after = self.part(f"{name} GPU off", 8)
        gpu, why = capture.read(samples)
        self.stage.note(**{f"card {name}": dict(before=before, during=during, after=after, gpu=gpu,
                                              interruptions=self.changes(first) + why)})
        return after

    def reduced(self, name, before):
        """Time the game's draw jobs in a separate window, between two measurements without the item reader."""
        first = len(self.parts) - 1
        during = after = None
        try:
            armed = self.stage.ask("tech29", "start").get("armed")
            if armed:
                during = self.part(f"{name} draw probe", 7, settled=True)
        finally:
            report = self.stage.ask("tech29", "stop")
        if armed:
            after = self.part(f"{name} probe off", 8)
        self.stage.note(**{f"reduced {name}": dict(before=before, during=during, after=after, draws=report,
                                                 interruptions=self.changes(first))})
        return after if armed else before

    def survey(self, name, before):
        """Count the original particle jobs without names or filters. Only stop a survey we started."""
        first = len(self.parts) - 1
        start = self.stage.ask("effects", "survey")
        if not start.get("survey"):
            self.stage.note(**{f"survey {name}": dict(before=before, unavailable=start.get("why", "no survey"))})
            return before
        try:
            during = self.part(f"{name} particle survey", 7, settled=True)
        finally:
            report = self.stage.ask("effects", "stop")
        after = self.part(f"{name} survey off", 8)
        self.stage.note(**{f"survey {name}": dict(before=before, during=during, after=after, jobs=report,
                                                interruptions=self.changes(first))})
        return after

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
            if pace is None or pace < SLOW:
                break
        return self.part("as full as his", 12) if pace else pace

    def without(self, names, name):
        """The pace with these particle effects of the game out, and no others."""
        self.stage.ask("effects", "on")
        for one in names:
            self.stage.ask("effects", "off", one)
        self.stage.pause(1.5)
        return self.part(name, 5)

    def hunt(self):
        """Opt-in screening only. Logging locks the jobs and removing an effect can change what happens next.
        Reject drift and interrupted runs. A repeatable candidate still needs independent timing and a visual check."""
        first = len(self.parts)
        before = self.part("before logging", 5)
        try:
            self.stage.ask("effects", "start")
            baseline = self.without([], "logging only")
            candidate = self.screen(baseline) if self.similar(before, baseline) else None
        finally:
            self.stage.ask("effects", "stop")
        self.stage.pause(1.5)
        after = self.part("after logging", 5)
        changes = self.changes(first)
        self.stage.note(logger_paces=[before, baseline, after], logger_interruptions=changes,
                        candidate=candidate if not changes and self.similar(before, after) else None)

    @staticmethod
    def similar(reference, value):
        return bool(reference and value and abs(value - reference) <= max(1, reference * .1))

    def screen(self, baseline):
        def faster(value):
            return value is not None and value - baseline >= max(2, baseline * .2)

        left = [row[0] for row in self.stage.ask("effects").get("effects") or [] if row[2] <= 1000]
        self.stage.note(effects=left)
        if not left or not faster(self.without(left, "recent effects out")):
            return None
        while len(left) > 1:
            half = left[:len(left) // 2]
            rate = self.without(half, f"{len(half)} of {len(left)} out")
            if rate is None:
                return None
            left = half if faster(rate) else left[len(half):]
        paces = [self.without(names, name) for names, name in
                 ((left, "one out"), ([], "all in"), (left, "one out again"), ([], "restored"))]
        self.stage.note(paces=paces)
        if all(map(faster, paces[::2])) and all(self.similar(baseline, pace) for pace in paces[1::2]):
            return left[0]
        return None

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
        if moves:
            (flock.drive if os.environ.get("DS2VR_TRIAL_BIKE") else flock.moves)(moves)
            stage.look("after-his-moves", full=True)
        elif not save:
            flock.ride()
        for name, yaw in (("ahead", 0), ("aside", 90), ("back", 0)):
            stage.head(yaw=yaw, pitch=10)
            stage.pause(1)
            stage.look(name, full=True)
            there = flock.part(name, 8)  # the first second after each picture stays out
            if os.environ.get("DS2VR_TRIAL_CARD") == "1":
                there = flock.card(name, there)
            if os.environ.get("DS2VR_TRIAL_TECH29") == "1":
                there = flock.reduced(name, there)
            if os.environ.get("DS2VR_TRIAL_SURVEY") == "1":
                there = flock.survey(name, there)
        if program and there is not None and there >= SLOW and not flock.fillers:
            flock.fill(program)
        if os.environ.get("DS2VR_TRIAL_EFFECTS") == "1":
            flock.hunt()
        if there is not None and there < SLOW and (options := os.environ.get("DS2VR_TRIAL_OPTIONS")):
            flock.options(json.loads(Path(options).read_text(encoding="utf-8")), image_base(stage.pid))
        if os.environ.get("DS2VR_TRIAL_LARGER") == "1":
            flock.larger("there 100 %")
        if os.environ.get("DS2VR_TRIAL_FLAT") == "1":
            flock.flat("there flat")
        if flock.fillers:
            flock.empty()
            flock.part("given back", 10)
    finally:
        flock.empty()
        flock.memory.close()
        stage.neutral()
