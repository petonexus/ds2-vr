"""The one library of the trials: the game, its simulated headset and the evidence of one trial, behind a few words.

A trial is `def trial(stage)` in lab/trials. It moves the simulated player (head, hands, sticks, buttons), asks the game,
takes pictures of both eyes with `look` and says what it expects. Three things end a trial early, each with its reason:
Failed (the mod did something wrong), Unknown (the evidence cannot be had) and Broken (the bench, the scene or the script).
"""
import json
import math
import os
import queue
import re
import shutil
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path

import game
import body_measure

REST = {"l": (-0.17, 1.5, -0.42, 0, 70, 0), "r": (0.17, 1.5, -0.42, 0, 70, 0)}  # x y z yaw pitch roll of each grip
SETTLE = 4  # pairs (or, on a screen, pictures) the game draws after a move before a picture is taken
RETRIES = 4  # tries for a picture with something in it
BURST = 4  # frames in a row that surely hold a second one of the game: the simulator is faster than the game
AWAY = 0.5, 20  # metres and degrees around that a trial may leave the player from where it began, before the scene is loaded again
SCENE = "the scene"  # what `leave` calls the way back into the scene: a failure there is said, and does not spoil the trial
AIM_PITCH = -40  # degrees that the simulator turns every aim pose down from its grip, by default (xrsim_log.cpp): a Touch controller points below its handle


class Outcome(Exception):
    outcome = ""


class Failed(Outcome):
    """The mod did something wrong."""
    outcome = "failed"


class Unknown(Outcome):
    """The evidence cannot be had, so nothing is proved either way."""
    outcome = "unknown"


class Broken(Outcome):
    """The bench, the scene or the script failed."""
    outcome = "broken"


@dataclass
class Look:
    """The pictures of both eyes at one moment, the numbers of that moment, and what the judge is asked about them."""
    name: str
    left: Path
    right: Path
    numbers: dict
    lens: tuple = None
    moved: "Look" = None
    same: bool = False
    next: Path = None  # for same: the left eye a frame later, which shows what the scene does by itself
    turned: float = None  # degrees the head turned to the left since `moved`: far things must turn as much
    rise: tuple = None  # tangents of the half angles up and down, for a turn
    verdict: dict = field(default=None)

    def words(self):
        """What judge.exe is told about this look."""
        mine = [str(self.left), str(self.right)]
        if self.same:  # the left eye at two moments, so that a defect between the eyes is not part of the noise
            return ["same", *mine, "--control", mine[0], str(self.next)]
        before = ["--previous", str(self.moved.left), str(self.moved.right)] if self.moved else []
        lens = ["--lens", *map(str, self.lens)] if self.lens else []
        if self.turned is not None:
            return ["turned", *mine, *before, *lens, "--yaw", str(self.turned), *(["--up", *map(str, self.rise)] if self.rise else [])]
        return ["pair", *mine, *before, *lens]


def lens_of(record):
    """The tangents of the headset's four half angles, left eye then right eye, as judge.exe wants them."""
    try:
        left, right = (view["fovDeg"] for view in record["views"][:2])
        return tuple(round(math.tan(math.radians(abs(view[side]))), 5)
                     for view in (left, right) for side in ("l", "r"))
    except (KeyError, TypeError, ValueError):
        return None


def rise_of(record):
    """The tangents of the half angles up and down, which the headset gives both eyes alike."""
    try:
        return tuple(round(math.tan(math.radians(abs(record["views"][0]["fovDeg"][side]))), 5) for side in ("u", "d"))
    except (KeyError, IndexError, TypeError, ValueError):
        return None


def moved_of(record):
    """What the simulated player was doing at the moment of a picture."""
    held = {key: value for key, value in record.get("controls", {}).items() if value not in (False, 0, 0.0, [0.0, 0.0])}
    return {"head": record.get("head", {}).get("ypr"), "head_at": record.get("head", {}).get("pos"),
            "left": record.get("handL"), "right": record.get("handR"), "held": held}


class Stage:
    sim_patience = 10  # seconds the simulator has to take a batch
    picture_patience = 20  # seconds it has to save a picture

    def __init__(self, pid, sim, folder, dll, *, ready="eyes", full=False, used=lambda: None, clock=time.monotonic,
                 sleep=time.sleep, reload=None):
        self.pid, self.sim_folder, self.folder, self.dll = pid, Path(sim), Path(folder), Path(dll)
        self.ready, self.full, self.used, self.clock, self.sleep = ready, full, used, clock, sleep
        self.reload, self.start = reload, None  # reload(ask, say) takes the game back into its scene; start: place()
        self.version = None  # the one this trial loaded; any other is someone else's
        self.facts, self.expectations, self.looks = {}, [], {}
        self.first, self.baseline = None, {}
        self.context = {}
        self.right_before = None  # whether the right hand held something before a weapon was drawn; None before any draw
        self.began = clock()
        self._stamp = None
        self._drawn = None  # pairs and pictures when the simulated player last moved

    # --- the game --------------------------------------------------------------------------------------------------

    def ask(self, *words, patience=20):
        """One command to the game and its reply as it came, `ok: false` included. A game that does not answer breaks the trial."""
        box = queue.Queue()

        def send():
            try:
                box.put(game.ask(list(words), self.pid))
            except Exception as problem:  # handed to the thread that asked
                box.put(problem)

        threading.Thread(target=send, daemon=True).start()
        try:
            reply = box.get(timeout=patience)
        except queue.Empty:
            raise Broken(f"the game did not answer `{' '.join(words)}` in {patience} s") from None
        if isinstance(reply, game.NoGame):
            raise Broken(f"the game stopped answering: {reply}")
        if isinstance(reply, Exception):
            raise reply
        return reply

    def until(self, what, test, seconds):
        """Waits for test() to give something true, and returns it. Too late is the mod's doing, unless it faulted: then that is why."""
        end = self.clock() + seconds
        while not (value := test()):
            if self.clock() > end:
                status = self.ask("status")
                if not status.get("running") or status.get("faults"):
                    raise Failed(f"{what}: the mod faulted: {status.get('last_fault') or 'it is not running'}")
                raise Failed(f"{what}: not after {seconds} s")
            self.sleep(0.05)
        return value

    def pause(self, seconds):
        """Lets the game and the simulated player go on for a while."""
        self.used()
        self.sleep(seconds)

    def expect(self, condition, text):
        """Writes down what the trial expects. When it is not so the mod is wrong, and the trial ends here."""
        self.expectations.append({"text": text, "ok": bool(condition)})
        if not condition:
            raise Failed(text)

    def note(self, **facts):
        """Numbers worth keeping with the evidence."""
        self.facts.update(facts)

    def unknown(self, why):
        """The trial cannot tell: that ends it, as neither a pass nor the mod's fault."""
        raise Unknown(why)

    def broken(self, why):
        """The scene or the bench is not what the trial needs: that ends it, and the mod is not to blame."""
        raise Broken(why)

    # --- the simulator ---------------------------------------------------------------------------------------------

    def state(self):
        """What the simulator says about itself: its state.json."""
        path = self.sim_folder / "state.json"
        for _ in range(100):  # it is replaced now and then
            try:
                return json.loads(path.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                self.sleep(0.01)
        raise Broken(f"no state.json in {self.sim_folder}: the simulator is not running")

    def sim(self, *lines):
        """One batch of simulator commands, one per line. Returns when they are applied, and fails when the simulator refuses them."""
        now = self._send_commands(lines, .02)
        vr = self.ask("vr", "status")
        self._drawn = {key: vr.get(key, 0) for key in ("pairs", "pictures")}
        return now

    def sim_sample(self, *lines):
        """Acknowledge an intermediate stroke sample. End each stroke with sim() to mark the last frame before a picture."""
        return self._send_commands(lines, .002)

    def sim_forget(self, *lines):
        """The same without waiting for the answer, which would read the state file and so hold the headset's own thread up while
        something is counted. The simulator takes a batch every refresh: leave 25 ms before the next, and end with sim()."""
        self._write_commands(lines)

    def _send_commands(self, lines, poll):
        before = self.state()["cmdSeq"]
        self._write_commands(lines)
        end = self.clock() + self.sim_patience
        while (now := self.state())["cmdSeq"] <= before:
            if self.clock() > end:
                raise Broken(f"the simulator did not take `{lines[0]}` in {self.sim_patience} s")
            self.sleep(poll)
        if now["lastCmdError"]:
            raise Broken(f"the simulator refused `{'; '.join(lines)}`: {now['lastCmdError']}")
        return now

    def _write_commands(self, lines):
        if not lines:
            raise ValueError("sim needs a command")
        command, temporary = self.sim_folder / "command.txt", self.sim_folder / "next.txt"
        if self._stamp is None:
            self._stamp = command.stat().st_mtime if command.exists() else 0
        self._stamp = max(time.time(), self._stamp + 1)  # newer than the last batch by at least a second
        temporary.write_bytes(("\n".join(lines) + "\n").encode("ascii"))
        os.utime(temporary, (self._stamp, self._stamp))
        for _ in range(100):
            try:
                os.replace(temporary, command)
                break
            except PermissionError:
                self.sleep(0.01)
        else:
            raise Broken("the simulator keeps its command file busy")

    def head(self, yaw=0, pitch=0, roll=0, x=0, y=1.7, z=0):
        """The headset at x y z (metres, y up) turned by yaw pitch roll (degrees)."""
        self.sim(f"head pose {x} {y} {z} {yaw} {pitch} {roll}")

    def neutral_height(self):
        """Centre the head for an arm measurement. A session may have centred before the stage set its standing pose."""
        self.ask("path", "start")
        try:
            self.head()
            self.pause(0.4)
            mark = body_measure.camera(self)
            frame = mark["frame"]
            lift = mark["height"] - (frame[13] - frame[22])
        finally:
            self.ask("path", "stop")
        neutral = 1.7 - lift
        self.head(y=neutral)
        self.note(neutral=round(neutral, 3))
        return neutral

    def hands(self, left=REST["l"], right=REST["r"]):
        """Both grips at x y z yaw pitch roll; a hand left out is at rest, and None is a hand the headset lost."""
        lines = []
        for side, pose in (("l", left), ("r", right)):
            lines += [f"hand {side} valid off"] if pose is None else [
                f"hand {side} grip pose {' '.join(map(str, pose))}", f"hand {side} valid on"]
        self.sim(*lines)

    def point(self, at, side="r", hand=(0.25, 1.35, -0.3)):
        """A controller's aim pose turned toward `at` (x y z in metres, the simulator's space), its grip held at `hand` in front of
        the chest, mirrored for the left; the other hand goes to rest. xr-sim turns yaw about +Y to the left and pitch about +X up,
        so -Z is (-cos p sin y, sin p, -cos p cos y), and the aim pose is the grip's turned on by AIM_PITCH (xrsim_frame.cpp)."""
        if side not in ("l", "r"):
            raise ValueError(f"point needs l or r, not {side!r}")
        hand = hand if side == "r" else (-hand[0], *hand[1:])
        x, y, z = (a - b for a, b in zip(at, hand))
        self.hands(**{"left" if side == "l" else "right": (*hand, math.degrees(math.atan2(-x, -z)),
                                                           math.degrees(math.atan2(y, math.hypot(x, z))) - AIM_PITCH, 0)})

    def stick(self, x, y, side="l"):
        """A thumbstick held at x y, each from -1 to 1."""
        self.sim(f"stick {side} {x} {y}")

    def press(self, button, ms=250):
        """A button (a, b, x, y or menu) pressed for ms milliseconds."""
        self.sim(f"btn {button} press {ms}")

    def game_menu(self):
        """The game's menu from the world: the menu button held for its second. A short press there is the mod's panel. In a menu
        it is the other way round, and `press("menu")` closes it, and at a place of the player's room, where it opens the terminal."""
        self.press("menu", 1300)

    def neutral(self):
        """The simulated player as it stands when nothing happens: the headset's own lenses, head and hands at rest and tracked,
        nothing pressed."""
        self.sim("input clear", "fov profile", "head valid on", "head pose 0 1.7 0 0 0 0", *(
            f"hand {side} {line}" for side, pose in REST.items()
            for line in (f"grip pose {' '.join(map(str, pose))}", "valid on")))

    # --- VR --------------------------------------------------------------------------------------------------------

    def eyes(self, seconds=30):
        """Turns VR on and waits for both eyes. Returns the VR status. A scene that is not in free movement is the bench's."""
        if "state" not in (reply := self.ask("vr", "on")):
            raise Broken(f"VR cannot start: {reply.get('why')}")
        import scenes
        began = self.clock()
        asked = self.context.get("scene") != "private-room"  # the flat screen has the room while the player's setting is off, as a trial may leave it (issue 106)
        while True:
            now = self.ask("vr", "status")
            asked = asked or self.ask("panel", "set", "room_first_person", "1").get("ok")  # refused until the session has its panel
            if now["state"] in ("failed", "off"):
                raise Failed(f"VR is {now['state']}: {now.get('why') or 'nothing said why'}")
            if now["state"] == self.ready:
                return now
            late = self.clock() - began
            if late > min(seconds, 6):  # taking long: is the scene the trouble?
                free = scenes.free_of_menus(self.ask, menu := self.ask("menu"))
                if free is False or late > seconds:  # once, as the wait ends either way: a retry that passes says nothing of this one
                    self.note(no_eyes={"after_s": round(late, 1), "screen": now.get("screen_reason"), "room": now.get("room"), "menu": menu})
                if free is False or (late > seconds and free is not True):
                    raise Broken(f"the scene is not in free movement (menu_clear {free}); the mod says: {now['pair']}")
                if late > seconds:
                    raise Failed(f"no {self.ready} after {seconds} s; the mod says: {now['pair']}")
            self.sleep(0.05)

    def weapon(self, out):
        """A weapon out (True) or away (False), by the game's D-pad right, which only the host's pad can press: VR is off while
        it is tried, and a press that is lost is pressed again, up to three times. Says whether it is as asked. Away also means
        the game is as it was, because a weapon left out hides the body from the view path: the weapon flag down, the right hand
        as it was before the draw, on foot, and the body's columns in `path`. If not, the trial is broken."""
        presses = []

        def flags(observe):
            refused = None

            def hands():
                nonlocal refused
                now = self.ask("arms")
                if now.get("armed") is False or now.get("context_lost"):  # refused, or ended: it still tells what it saw before that, which is not now
                    if observe:  # with VR on only VR takes the arms, a moment after it shows both eyes
                        refused = self.ask("arms", "start").get("why")
                    return None
                return now.get("held")

            if observe:  # with VR off nothing feeds the arms, so an observation of their own reads the hands, from nothing at each look
                self.ask("arms", "stop")
                refused = self.ask("arms", "start").get("why")
            try:
                held = self.until("the hands", hands, 3)
            except Failed as silent:
                seen = self.ask("arms")
                raise Broken(f"the game says nothing about the hands: {silent}, VR {'off' if observe else 'on'}, D-pad right pressed for {presses} ms; "
                             f"the observation: {refused or {key: seen.get(key) for key in ('armed', 'sampled', 'invalid', 'unmapped', 'context_lost')}}, "
                             f"menu clear {self.ask('viewpoint', 'status').get('menu_clear')}") from None
            return bool(int(held["flags"].split()[3], 16) & 4), held["action"], held["right"]  # flag 98 is ATTACK_MODE; action 1 is on foot

        self.ask("vr", "off", patience=30)
        self.until("VR to be off", lambda: self.ask("vr", "status").get("state") == "off", 10)
        drawn, _, right = flags(True)
        if out and not drawn:
            self.right_before = right  # the weapon itself fills the right hand, so only before it counts
        for ms in ("150", "150", "700"):
            if drawn == out:
                break
            self.until("the controls back", lambda: self.ask("pad", "right", ms).get("ok"), 5)
            presses.append(int(ms))
            self.pause(2)
            drawn = flags(True)[0]
        self.ask("arms", "stop")  # its own observation would keep VR from taking the arms back
        self.eyes()
        self.first = self.snapshot()  # a new session counts its frames from nothing
        self.ask("path", "start")
        self.pause(0.5)
        got, action, right = flags(False)
        if not out:
            columns = len(self.ask("path", str(self.ask("path")["count"] - 1))["frames"][-1])
            changed = self.right_before is not None and right != self.right_before
            if got or action != 1 or changed or columns < 29:
                raise Broken(f"the weapon stayed out, or the game is not as it was (weapon {got}, action {action}, right hand {right}, "
                             f"{columns} columns in the view path): the next trial would inherit it")
        return got == out

    def swap(self):
        """Touches the mod's DLL as a build does, with VR on. Returns the seconds until the game runs it and VR is back."""
        def back():
            return self.ask("vr", "status")["state"] == self.ready

        def newer():
            now = self.ask("status")
            return now["running"] and now["version"] != self.version and now["version"]

        self.version = self.ask("reload", str(self.dll), patience=60)["version"]  # from here the game watches the file
        self.until("VR back after the reload", back, 30)
        began = self.clock()
        os.utime(self.dll)
        self.version = self.until("the touched DLL to run", newer, 30)
        self.until("VR back in the new version", back, 30)
        seconds = round(self.clock() - began, 2)
        self.first = self.snapshot()  # a new session counts its frames from nothing
        return seconds

    # --- pictures --------------------------------------------------------------------------------------------------

    def look(self, name, *, moved=None, same=False, turned=None, full=False):
        """A picture of each eye now, with the numbers of the same moment. The judge reads it after the trial: by default as
        a pair of eyes that must show depth. moved="A": it must have changed since look A. same=True: its two eyes must
        match (equal lenses, no distance), as closely as the left eye matches itself one frame later. turned="A": the sky
        and the far ground of each eye must have turned with the world since look A, by as much as the head did. full=True:
        this look at the size of the headset (the others at half), as a trial that measures the picture itself needs it."""
        if not re.fullmatch(r"[A-Za-z0-9_-]{1,40}", name) or name in self.looks:
            raise ValueError(f"look names are new letters, digits, - and _: {name!r}")
        if moved and turned:
            raise ValueError("a look is judged as moved or as turned, not both")
        ref = self.looks.__getitem__
        self.used()
        self.until("the game to show the last move", self.shown, 10)
        before = self.ask("status")
        self.check_version(before)
        record = self.picture(name, BURST if same else 1, full)
        after, vr = self.ask("status"), self.ask("vr", "status")
        self.check_version(after)
        numbers = {"t": round(self.clock() - self.began, 2), "version": after["version"], "frames": after["frames"],
                   "frames_before": before["frames"], "pairs": vr["pairs"], "vr": vr["state"],
                   "size": [record["width"], record["height"]], "moved": moved_of(record)}
        turn = None
        if turned:
            heads = numbers["moved"]["head"], ref(turned).numbers["moved"]["head"]
            if not all(heads):
                raise Broken("the simulator gave no angle of the head, so a turn cannot be judged")
            turn = round(heads[0][0] - heads[1][0], 3)
        found = Look(name, self.folder / f"{name}_left.png", self.folder / f"{name}_right.png", numbers,
                     lens=lens_of(record), moved=ref(moved or turned) if moved or turned else None, same=same,
                     next=self.folder / f"{name}_next.png" if same else None, turned=turn, rise=rise_of(record))
        self.looks[name] = found
        return found

    def shown(self):
        """Whether the game has drawn enough since the last move: pairs while both eyes are up, pictures on a screen."""
        now = self.ask("vr", "status")
        key = "pairs" if now["state"] == "eyes" else "pictures"
        return not self._drawn or now[key] >= self._drawn[key] + SETTLE

    def picture(self, name, count=1, full=False):
        """Asks for one picture of each eye, up to four times while nothing was shown, and keeps it in the evidence. With a
        count, for that many frames in a row: the first is the picture, and the left eye of the first later frame that shows
        anything new is kept beside it as <name>_next.png. Half the size of the headset's view, unless full or the stage is."""
        view = self.state()["recommendedViews"][0]
        width, height = (view["width"], view["height"]) if full or self.full else (view["width"] // 2, view["height"] // 2)
        capture = self.sim_folder / "capture"
        for attempt in range(RETRIES):
            tag = f"{self.folder.name}-{name}-{attempt}"
            failures = self.state()["captureFailures"]
            self.sim(f"capture size {width} {height}", f"capture tag {tag}", f"capture next {count}")
            stems, record = self.arrived(capture, tag, failures, count)
            if record.get("layerCount"):
                for eye in ("left", "right"):
                    shutil.move(capture / f"{stems[0]}_{eye}.png", self.folder / f"{name}_{eye}.png")
                if count > 1:
                    mine = (self.folder / f"{name}_left.png").read_bytes()
                    later = [capture / f"{stem}_left.png" for stem in stems[1:]]
                    shutil.move(next((path for path in later if path.read_bytes() != mine), later[-1]), self.folder / f"{name}_next.png")
                (self.folder / f"{name}.json").write_text(json.dumps(record, indent=1), encoding="utf-8")
            for left_over in capture.glob(f"{tag}[._]*"):
                left_over.unlink(missing_ok=True)
            if record.get("layerCount"):
                return record
        raise Unknown(f"look {name}: the compositor showed nothing in {RETRIES} tries (layerCount 0)")

    def burst(self, count):
        """Retain a short half-size sequence separately from the smoke look. No combined view is needed."""
        self.used()
        view = self.state()["recommendedViews"][0]
        capture = self.sim_folder / "capture"
        tag = f"{self.folder.name}-rest"
        failures = self.state()["captureFailures"]
        self.sim(f"capture size {view['width'] // 2} {view['height'] // 2}", f"capture tag {tag}", f"capture next {count}")
        stems, _ = self.arrived(capture, tag, failures, count)
        for stem in stems:
            frame = re.fullmatch(re.escape(tag) + r"_f([0-9]+)", stem)
            if not frame:
                raise Broken("the simulator returned an unnumbered burst")
            for suffix in ("_left.png", "_right.png", ".json"):
                shutil.move(capture / (stem + suffix), self.folder / f"rest_f{frame[1]}{suffix}")
            (capture / (stem + "_sbs.png")).unlink(missing_ok=True)

    def arrived(self, capture, tag, failures, count):
        """Waits for the two pictures of every frame and the compositor's records of them. Returns the names they share, in
        order, and the first record. A picture that cannot come is said at once."""
        end = self.clock() + self.picture_patience
        while True:
            now = self.state()
            if now["captureFailures"] > failures:
                raise Broken(f"the simulator could not save the picture (captureFailures {failures} to {now['captureFailures']})")
            stems = sorted(path.stem for path in capture.glob(f"{tag}[._]*json"))  # a burst adds the number of each frame
            if now["captureFiniteOutstanding"] == 0 and len(stems) == count and all(
                    (capture / f"{stem}_{eye}.png").exists() for stem in stems for eye in ("left", "right")):
                try:
                    return stems, json.loads((capture / f"{stems[0]}.json").read_text(encoding="utf-8"))
                except (OSError, ValueError):
                    pass  # still being written
            if self.clock() > end:
                raise Broken(f"no picture from the simulator in {self.picture_patience} s")
            self.sleep(0.02)

    # --- what every trial is held to ---------------------------------------------------------------------------------

    def check_version(self, status):
        if status.get("faults"):  # a job starts the count from nothing, so it was this build
            raise Failed(f"the mod faulted: {status.get('last_fault') or 'nothing said how'}")
        if self.version is not None and status["version"] != self.version:
            raise Broken(f"the version changed from {self.version} to {status['version']} during the trial: someone loaded a build")

    def snapshot(self):
        """The game, VR and the simulator at one moment."""
        status, vr, sim = self.ask("status"), self.ask("vr", "status"), self.state()
        if "views" not in self.context:
            self.context.update(views=sim.get("recommendedViews"),
                                profile=Path(sim.get("headsetConfig") or "default").name)
        return {"version": status["version"], "running": status["running"], "faults": status["faults"],
                "last_fault": status.get("last_fault"), "dll": status.get("dll"), "frames": status["frames"],
                "vr_frames": vr["frames"], "pairs": vr["pairs"], "vr": vr["state"], "sim_frame": sim["frame"],
                "runtime": sim["runtime"], "sim_pid": sim["pid"], "discarded": sim["framesDiscarded"]}

    def begin(self):
        """The start of the trial proper: VR is up, so the simulator is the one running, and what is to change is written down."""
        self.first = now = self.snapshot()
        self.baseline = self.ask("get").get("values", {})
        self.start = self.place()
        if now["runtime"] != "xr-sim" or now["sim_pid"] != self.pid:
            raise Broken(f"not the simulator of this game: runtime {now['runtime']}, process {now['sim_pid']} not {self.pid}")
        self.check_version(now)
        self.wait_for_controller()
        if self.context.get("scene") != "private-room":  # the body sits there, and the stick would choose something
            self.stand()
        return now

    def stand(self, tries=3):
        """A trial that ended with the head down leaves the game's crouch behind, and the new session does not take it for its own.
        The stick that toggles it brings the player up again."""
        crouched = lambda: self.ask("arms", "stance").get("stance") == 1  # it answers only on foot
        for _ in range(tries):
            if not crouched():
                return
            self.stick(0, -1, "r")
            self.pause(.3)
            self.stick(0, 0, "r")
            self.pause(1.2)
        if crouched():
            raise Broken("the player is still crouched from before the trial")

    def wait_for_controller(self, seconds=4):
        """The game may not poll again for three seconds after a host swap. Never replay an old button."""
        end = self.clock() + seconds
        initial = self.ask("pad", "status").get("polls")
        while initial is not None:
            self.sleep(.05)
            pad = self.ask("pad", "status")
            if pad.get("polls", 0) > initial and all(pad.get(k) for k in ("connected", "xr", "fresh")):
                return
            if self.clock() >= end:
                break
        raise Broken("the game did not poll the live XR controller after the swap")

    def place(self):
        """Where the game's camera stands and the way it looks around, in degrees, or None when the game does not say."""
        try:
            record = (self.ask("view").get("last") or {}).get("record") or {}
            x, y, _ = record["basis"]["forward"]
            return record["position"][:2], math.degrees(math.atan2(y, x))
        except (KeyError, TypeError, ValueError):
            return None

    def moved_away(self):
        """Whether the player stands or looks elsewhere than when the trial began: the next one would inherit it."""
        now = self.place()
        if not (self.start and now):
            return False
        (was, around), (here, turned) = self.start, now
        return math.dist(was, here) > AWAY[0] or abs((turned - around + 180) % 360 - 180) > AWAY[1]

    def verify(self):
        """Held to after every trial: the same version, no fault, frames going on, and no frame lost by the simulator since it began."""
        end = self.clock() + 3
        while True:
            now = self.snapshot()
            self.check_version(now)
            if now["runtime"] != "xr-sim" or now["sim_pid"] != self.pid:
                raise Broken(f"not the simulator of this game: runtime {now['runtime']}, process {now['sim_pid']}")
            if not now["running"] or now["faults"]:
                raise Failed(f"the mod faulted: {now['last_fault'] or 'it is not running'}")
            if all(now[key] > self.first[key] for key in ("frames", "vr_frames", "sim_frame")):
                break
            if self.clock() > end:
                raise Failed(f"frames stopped: game {self.first['frames']} to {now['frames']}, VR {self.first['vr_frames']} to "
                             f"{now['vr_frames']}, simulator {self.first['sim_frame']} to {now['sim_frame']}")
            self.sleep(0.05)
        if now["discarded"] > self.first["discarded"]:  # the count is of the whole opening, not of this trial
            raise Failed(f"the simulator discarded {now['discarded'] - self.first['discarded']} frames")
        return now

    def leave(self):
        """Gives the game back: the simulated player neutral, VR off, no menu open, values as the job left them, and the
        player where the scene starts when the trial left it elsewhere. Returns what did not work."""
        problems, moved = [], []
        system_seen = False

        def attempt(what, action):
            try:
                action()
            except Exception as problem:
                problems.append(f"{what}: {problem}")
                return problem

        def vr_off():
            if "state" not in (reply := self.ask("vr", "off", patience=30)):
                raise Broken(f"VR did not go off: {reply.get('why')}")
            self.until("VR to be off", lambda: self.ask("vr", "status")["state"] in ("off", "failed"), 5)

        def values_back():
            for name, value in self.ask("get").get("values", {}).items():
                if name in self.baseline and value != self.baseline[name]:
                    self.ask("set", name, str(self.baseline[name]))

        def menus_closed():
            import scenes

            def watch(*words):
                nonlocal system_seen
                reply = self.ask(*words)
                if words == ("menu",) and scenes.pages_of(reply) == scenes.SYSTEM_ALONE:
                    system_seen = True
                return reply

            if watch("menu").get("pages"):
                if system_seen:
                    scenes.leave(watch, lambda text: None, time.monotonic() + 30, system_only=True)
                else:
                    scenes.leave(watch, lambda text: None, time.monotonic() + 30)

        def player_neutral():
            if self.ask("vr", "status").get("on"):
                self.sim_patience, patience = 2, self.sim_patience  # a simulator that is gone is not waited for long
                try:
                    self.neutral()
                finally:
                    self.sim_patience = patience
                moved.append(self.moved_away())  # with the head at rest, what is left is where the body went

        attempt("the simulated player", player_neutral)
        attempt("VR off", vr_off)
        menu_error = attempt("the menus", menus_closed)  # after VR: until then the session owns the controller
        attempt("values", values_back)
        restore = self.context.get("restore_private_scene", False)
        if restore and not self.reload:
            problems.append("the private scene restore: no named private scene can be reloaded")
            self.note(private_scene_restored=False)
        # An unresolved System page makes the scene unusable even when the player stood still.
        if self.reload and (restore or any(moved) or (system_seen and menu_error is not None)):
            import scenes
            label = "the private scene restore" if restore else SCENE
            if system_seen:  # cleanup already had its one chance to back out
                problem = attempt(label, lambda: self.reload(self.ask, lambda text: None, system_seen=True))
                if restore:
                    self.note(private_scene_restored=problem is None)
                return problems
            problem = attempt(label, lambda: self.reload(self.ask, lambda text: None))
            if restore:
                self.note(private_scene_restored=problem is None)
            if isinstance(problem, scenes.NoMap):
                attempt("the menus again", lambda: scenes.leave(self.ask, lambda text: None, time.monotonic() + 30, system_only=True))
            elif problem is not None:
                attempt("the menus again", menus_closed)  # the way back stops on whatever page it lost its way in
        return problems


class AimedShots:
    """Check the weapon and firing counters on both sides of a reload. The trial owns the gesture and cleanup."""

    def __init__(self, stage, *, draw=True, **hands):
        self.stage = stage
        if draw and not stage.weapon(True):
            stage.unknown("the game drew no weapon")
        self.baseline = stage.ask("gun")["shots"]
        stage.hands(**hands)
        stage.sim("trigger l 1")
        self.weapon = stage.until("a weapon", lambda: stage.ask("gun").get("gun"), 3)["id"]
        stage.note(weapon=self.weapon)
        self.wait(4, "on aim", 4)

    def read(self, shots=None):
        status = self.stage.ask("gun")
        gun = status.get("gun") or {}
        self.stage.expect(gun.get("id") == self.weapon, "the same weapon stays out")
        if shots is not None:
            self.stage.expect(status["shots"] == shots, "unchanged shot count without the trigger")
        return status

    def wait(self, state, what, seconds, shots=None):
        self.stage.until(what, lambda: self.read(shots)["gun"].get("state") == state, seconds)

    def fire(self, shots=None, *, pulse_ms=None):
        stage = self.stage
        stage.pause(1)  # the aiming state starts before a new trigger press can fire
        before = self.read(self.baseline if shots is None else shots)
        stage.expect(before["gun"]["state"] == 4, "still on aim before the pull")
        stage.sim("trigger r 1" if pulse_ms is None else f"trigger r pull {pulse_ms}")
        try:
            stage.until("an aimed shot", lambda: self.read()["own"] > before["own"], 2)
        finally:
            stage.sim("trigger r 0")
        stage.pause(0.7)
        self.wait(4, "back on aim", 4)
        after = self.read()["shots"]
        stage.expect(after == before["shots"] + 1, "the shot count increased by exactly one on a pull")
        return after
