"""A game and a simulator that answer the way the real ones do, so that the stage and the trials run without either."""
import json
import os
import threading
import time
from pathlib import Path

import game

PNG = bytes.fromhex("89504e470d0a1a0a0000000d49484452000000010000000108000000003a7e9b550000000a49444154789c63000100000500010d0a2db40000000049454e44ae426082")


class Sim(threading.Thread):
    """Reads command.txt like xr-sim, keeps state.json, and saves pictures when asked."""

    def __init__(self, folder, pid, width=516, height=552):
        super().__init__(daemon=True)
        self.folder, self.stop, self.lines, self.batches = Path(folder), threading.Event(), [], []
        self.silent, self.refuse, self.empty, self.cannot_save, self.discarded = False, None, 0, False, 0
        self.fresh = 1  # the frame of a burst from which the left eye shows something new
        self.runtime, self.pid, self.size = "xr-sim", pid, (width, height)
        self.state = {"cmdSeq": 0, "lastCmdError": "", "frame": 1, "captureFailures": 0, "captureFiniteOutstanding": 0}
        self.writing = threading.Lock()
        (self.folder / "capture").mkdir(parents=True, exist_ok=True)
        self.publish()

    def change(self, **fields):
        """Sets what state.json says and has it said before this returns."""
        with self.writing:
            for name, value in fields.items():
                setattr(self, name, value)
            self.write()

    def publish(self):
        with self.writing:
            self.write()

    def write(self):
        view = {"width": self.size[0], "height": self.size[1]}
        body = {**self.state, "pid": self.pid, "runtime": self.runtime, "recommendedViews": [view, view],
                "framesDiscarded": self.discarded}
        temporary = self.folder / "state.json.tmp"
        temporary.write_text(json.dumps(body), encoding="utf-8")
        try:
            os.replace(temporary, self.folder / "state.json")
        except PermissionError:  # a reader has it open right now; the next tick tries again
            pass

    def apply(self, lines):
        tag = None
        for line in lines:
            if self.refuse and line.startswith(self.refuse):
                self.state["lastCmdError"] = f"unknown command: {line}"
            if line.startswith("capture tag "):
                tag = line.split(" ", 2)[2]
        self.state["cmdSeq"] += len(lines)
        if tag and any(line.startswith("capture next") for line in lines):
            if self.cannot_save:
                self.state["captureFailures"] += 1
            else:
                count = next(int(line.split()[2]) for line in lines if line.startswith("capture next"))
                stems = [tag] if count == 1 else [f"{tag}_f{number:06}" for number in range(7, 7 + count)]
                for number, stem in enumerate(stems):
                    (self.folder / "capture" / f"{stem}_left.png").write_bytes(PNG + (b"new" if number >= self.fresh else b""))
                    (self.folder / "capture" / f"{stem}_right.png").write_bytes(PNG)
                layers = 0 if self.empty else 1
                self.empty = max(0, self.empty - 1)
                record = {"layerCount": layers, "width": self.size[0] // 2, "height": self.size[1] // 2,
                          "head": {"pos": [0, 1.7, 0], "ypr": [0, 0, 0]}, "controls": {"a": False, "stickL": [0.0, 0.0]},
                          "views": [{"fovDeg": {"l": -54, "r": 44}}, {"fovDeg": {"l": -44, "r": 54}}]}
                for stem in stems:
                    (self.folder / "capture" / f"{stem}.json").write_text(json.dumps(record), encoding="utf-8")

    def run(self):
        seen = None
        while not self.stop.is_set():
            command = self.folder / "command.txt"
            stamp = command.stat().st_mtime_ns if command.exists() else None
            if not self.silent and stamp not in (None, seen):
                try:
                    lines = [line for line in command.read_text(encoding="ascii").split("\n") if line]
                except OSError:  # being replaced right now: the next tick reads it
                    time.sleep(0.005)
                    continue
                seen = stamp
                self.state["lastCmdError"] = ""
                self.batches.append((seen, lines))
                self.lines += lines
                self.apply(lines)
            self.state["frame"] += 5
            self.publish()
            time.sleep(0.01)


class Game:
    """The pipe's answers, in the shapes of the real host and mod. `hook(words)` runs before each answer."""

    def __init__(self, dll, pid=4242, ready="eyes"):
        self.pid, self.dll, self.ready, self.version, self.frames = pid, str(dll), ready, 1, 100
        self.state, self.asks_to_ready, self.on, self.values = "off", 2, False, {"eyes.separation": 1}
        self.asked, self.dead, self.faults, self.hook, self.menu_clear = [], False, 0, None, True
        self.pairs_stuck, self.refuse_job = False, 0  # refuse_job: how many times `job` answers "another host"
        self.pairs, self.pictures, self.stuck, self.pokes = 0, 0, False, {}  # pokes: what a script can make happen by asking `poke <name>`
        self.camera = None  # where the game's camera is and where it looks: (position, forward), Z up; None says nothing
        self.weapon_out, self.draws, self.holsters, self.lost, self.hidden, self.stuck_hand = False, True, True, 0, False, False  # the D-pad, a body the view path loses, a hand that holds on
        self.looks_left, self.look_ends = None, "refused"  # observations of the hands that the game still grants, None for all, and how it is after them
        self.arms_late = 0  # answers with VR on before VR has the arms: the old observation, which has the gun the other way round
        self.lock = threading.Lock()

    def ask(self, words, pid=None, patience=5, *, before_write=None):
        if self.dead:
            raise game.NoGame("the game is gone")
        with self.lock:
            line = " ".join(words)
            self.asked.append(line)
            if self.hook:
                self.hook(words)
            return self.answer(words)

    def vr(self):
        frames = self.frames - getattr(self, "vr_began", 0) if self.on else 0  # a session counts its own frames
        return {"ok": True, "why": "", "on": self.on, "state": self.state, "pair": "waiting for exploration in first person",
                "first_person": False, "pairs": self.pairs, "pairs_per_second": 60, "frames": frames, "pictures": self.pictures, "skipped": 0,
                "eye_width": 516, "eye_height": 552, "separation_mm": 63, "eyes_after_ms": 800}

    def answer(self, words):
        word, rest = words[0], words[1:]
        self.frames += 12
        if self.on:  # pictures come as the game presents them; pairs only while it draws both eyes
            self.pictures += 4
            self.pairs += 4 if self.state == "eyes" and not self.pairs_stuck else 0
        if word == "status":
            return {"ok": True, "running": True, "version": self.version, "frames": self.frames, "fps": 60, "hooks": 3,
                    "faults": self.faults, "last_fault": "access violation" if self.faults else "", "dll": self.dll}
        if word == "job" and self.refuse_job:
            self.refuse_job -= 1
            return {"ok": False, "why": f"{rest[0]} was built for another host: close the game, install again and open it",
                    "version": self.version}
        if word in ("job", "reload"):
            self.version += 1
            if word == "job":
                self.dll, self.values, self.on, self.state = rest[0], {"eyes.separation": 1}, False, "off"
            return {"ok": True, "why": "", "version": self.version}
        if word == "vr":
            if rest == ["on"]:
                self.on, self.state, self.asks_to_ready, self.vr_began = True, "waiting", 2, self.frames
            elif rest == ["off"]:
                if self.stuck:
                    return {"ok": False, "why": "the session is still letting go of the game"}
                self.on, self.state = False, "off"
            elif self.on and self.state == "waiting":
                self.asks_to_ready -= 1
                if self.asks_to_ready <= 0:
                    self.state = self.ready
            return self.vr()
        if word == "get":
            return {"ok": True, "values": dict(self.values)}
        if word == "set":
            self.values[rest[0]] = float(rest[1])
            return {"ok": True}
        if word == "poke":
            self.pokes[rest[0]]()
            return {"ok": True}
        if word == "pad" and rest == ["status"]:
            samples = getattr(self, "pad_samples", [])
            count, connected, fresh = samples.pop(0) if samples else (len(self.asked), True, True)
            return {"ok": True, "polls": count, "connected": connected, "xr": True, "fresh": fresh}
        if word == "pad" and rest[:1] == ["right"]:  # the game's D-pad right draws a weapon, and puts it away
            if self.lost:
                self.lost -= 1
            else:
                self.weapon_out ^= self.holsters if self.weapon_out else self.draws
            return {"ok": True}
        if word == "arms" and self.looks_left is not None and not self.on:  # as the mod: what the last observation saw is still told, unarmed
            self.looks_left -= rest == ["start"]
            if self.looks_left < 0 and rest != ["stop"]:
                old = {"action": 1, "right": None, "flags": " ".join(["00000000"] * 12)}
                return {"refused": ({"ok": False, "why": "enter exploration before sampling arms"}, {"ok": True, "armed": False, "held": old}),
                        "lost": ({"ok": True}, {"ok": True, "armed": False, "context_lost": True, "held": old}),
                        "blind": ({"ok": True}, {"ok": True, "armed": True, "sampled": 0, "held": None})}[self.look_ends][not rest]
        if word == "arms":
            old = not rest and self.on and self.arms_late > 0
            self.arms_late -= old
            flags = ["00000000"] * 3 + ["00000004" if self.weapon_out != old else "00000000"] + ["00000000"] * 8
            if old:
                return {"ok": True, "armed": False, "held": {"action": 1, "right": None, "flags": " ".join(flags)}}
            return {"ok": True} if rest else {"ok": True, "held": {"action": 1, "right": self.weapon_out or self.stuck_hand, "flags": " ".join(flags)}}
        if word == "path":  # a weapon left out takes the body's columns from the frames
            return {"ok": True, "count": 10} if not rest else {"ok": True, "frames": [[0.0] * (20 if self.hidden else 29)]}
        if word == "viewpoint":
            return {"ok": True, "menu_clear": self.menu_clear}
        if word == "view" and self.camera:
            position, forward = self.camera
            return {"ok": True, "last": {"record": {"position": list(position), "basis": {"forward": list(forward)}}}}
        return {"ok": False, "why": f"no command {word}"}
