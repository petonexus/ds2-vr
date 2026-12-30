"""What the launcher does for its page: show how a session in the headset stands, open one on Marco's click, close it again.

It wraps the vrdev commands and never does their work: `game window`, then `game open --headset` as a process of its own whose
output goes to a file, and `game close`. The click is Marco's approval. When the open command ends, the launcher stops its
recording and returns any unused window.
"""
import datetime as dt
import contextlib
import json
import re
import threading
import time
from pathlib import Path

import gpu_meter
import install
import machine
import ofxr
import run_files
import saves
import scenes
import shaders
from launcher import advice, calls as commands, card_memory, check, fit, image_status, obs, rehearsals, tested

BUILD = 10  # seconds between two looks at which build the next opening would be
CACHE = 1.5  # seconds a look at the game stays good, so that however many pages look, it is asked once
TAIL = 30  # lines of what the open command printed that the page shows
HOURS = 4  # the length of the window a click gives, unless Marco's screen hold ends sooner
SHORT = 30  # minutes of his screen hold below which the page says that little is left
WORDS = "Opened by Marco from the launcher at {:%H:%M}"
RUN = re.compile(r"\d{8}-\d{6}")  # what a run folder is called
LOG = "launcher.log"
MARKER = "launcher-recording.json"  # who a recording of this launcher is for, while it goes on
PAGE = "launcher.json"  # what the page itself keeps between two launches
SHADERS = 30  # seconds between two looks at the kept shaders
MODES = ("mod", "none")
CONFLICT = "OFXR is registered. For Native Framegen, choose Disable in the OFXR tray and exit OFXR. Or choose Native without Framegen."
OCCUPIED = "version.dll is already in the game folder. If DS2 VR Player installed it, close the game and use Remove in that Player. Keep other mods intact"
UNREADABLE = "Cannot verify version.dll. Check access to the game folder and the development installation record"
ADOPT = 1.0  # seconds between two looks at an open command that an earlier launcher started
BY_HAND = "nothing here cleans it up: look at `status`, then remove it by hand"


def now():
    return dt.datetime.now().astimezone()


def read(path):
    """The JSON object in a file, or None."""
    try:
        found = json.loads(Path(path).read_text(encoding="utf-8"))
        return found if isinstance(found, dict) else None
    except (OSError, ValueError):
        return None


def latest_card(lab, run, observed):
    """Read just the latest complete record for this opening. No driver polling by the page."""
    if not isinstance(run, str) or not RUN.fullmatch(run):
        return None
    try:
        with (lab / "evidence" / "game" / run / "headset.jsonl").open("rb") as stream:
            stream.seek(max(0, stream.seek(0, 2) - 65536))
            record = json.loads(stream.read().rsplit(b"\n", 2)[-2])
        if not isinstance(record, dict) or type(record.get("at")) not in (float, int) or not 0 <= observed - record["at"] <= 7:
            return None
        card = record.get("card")
        keys = ("used_mb", "total_mb", "busy_percent")
        if not isinstance(card, dict) or any(type(card.get(key)) is not int for key in keys):
            return None
        if not (0 <= card["busy_percent"] <= 100 and 0 <= card["used_mb"] <= card["total_mb"] and card["total_mb"] > 0):
            return None
        result = {key: card[key] for key in keys}
        if "watts" in card:
            if type(card["watts"]) not in (int, float) or not 0 < card["watts"] < 10000:
                return None
            result["watts"] = card["watts"]
        return result
    except (OSError, ValueError, IndexError, OverflowError, RecursionError):
        return None


def alive(process):
    return process is not None and process.poll() is None


def served(session):
    """Whether the owner that wrote session.json lives: what one left when it died says nothing about a game."""
    owner = (session or {}).get("owner")
    return isinstance(owner, dict) and machine.alive(owner.get("pid"), owner.get("created"))


def current_child(active):
    child = (active or {}).get("child")
    if not isinstance(child, dict) or not all(image_status.positive(child.get(key)) for key in ("pid", "created")):
        return None
    run = child.get("run")
    if not isinstance(run, str) or not RUN.fullmatch(run) or not machine.alive(child["pid"], child["created"]):
        return None
    return {key: child[key] for key in ("pid", "created", "run")}


def plain(problem):
    """An exception told in words. A Problem of OBS is that already."""
    told = isinstance(problem, obs.Problem) and str(problem)
    return str(problem) if told else f"{type(problem).__name__}: {problem}"


def leftover(active):
    """Why an active.json describes no game, or an empty text: the session owner or the game it names is gone, or, naming
    neither, its window is over. Nothing removes it."""
    for key, what in (("owner", "session owner"), ("child", "game")):
        found = active.get(key)
        if isinstance(found, dict):
            if machine.alive(found.get("pid"), found.get("created")):
                return ""
            return f"active.json belongs to a {what} (process {found.get('pid')}) that is gone"
    end = active.get("end")
    if type(end) in (int, float) and end < time.time():
        return f"active.json is from a session whose window ended at {dt.datetime.fromtimestamp(end):%H:%M}"
    return ""


class Adopted:
    """The open command of an earlier launcher that still runs: all that is known of it is when it ends."""

    returncode = None

    def __init__(self, pid, created):
        self.pid, self.created = pid, created

    def poll(self):
        return None if machine.alive(self.pid, self.created) else 0

    def wait(self, timeout=None):
        while self.poll() is None:
            time.sleep(ADOPT)
        return 0


def hold_end(screen_lock):
    """When Marco's screen hold ends, in seconds since the epoch, or None: no hold, one that is not his, or one that cannot be
    read. The file is only ever read."""
    held = machine.lock_holder(screen_lock) if screen_lock else None
    return held[1] if held and held[0] == "MARCO" else None


def window_end(began, screen_lock):
    """When the window of a click ends: HOURS from now, or a minute before Marco's screen hold if that ends sooner."""
    end = began + dt.timedelta(hours=HOURS)
    held = hold_end(screen_lock)
    if held is not None and held - 60 < end.timestamp():
        end = dt.datetime.fromtimestamp(held - 60, began.tzinfo)
    return end


def fail(why):
    return {"ok": False, "why": why}


def joined(*texts):
    return " ".join(text for text in texts if text)


def open_failure(log, code):
    """Read the whole log once on failure. A compiler diagnostic can be far above the page's last 30 lines."""
    reason = detail = ""
    try:
        with log.open(encoding="utf-8", errors="replace") as lines:
            for line in lines:
                if line.startswith("[FAIL] "):
                    reason, detail = line.removeprefix("[FAIL] ").strip(), ""
                elif reason.endswith(" failed:") and not detail and re.search(r"(?:^|\s)error(?:\s|:)", line, re.I):
                    detail = line.strip()
                elif detail.startswith("CMake Error") and detail.endswith(":") and line.strip():
                    detail = joined(detail, line.strip())
    except OSError:
        pass
    if reason.endswith(" failed:"):
        return joined(reason, detail[:320], f"See {log} for details.")
    return reason or f"the open command ended with code {code}"


def external_ofxr():
    """Registration warns of a possible conflict. Only the live game's report can establish generation."""
    return ofxr.registered(ofxr.Tray.layer_values())


def picture_index(value):
    return type(value) is int and 0 <= value <= 2


class Launcher:
    """The launcher owns the opening and its OBS recording. The user owns any external OpenXR layer."""

    def __init__(self, lab, calls, recorder, *, screen_lock=None, retry=2.0, patience=180,
                 default_scene=None, default_half_rate=False, exe=None, build=None):
        self.lab, self.calls, self.recorder, self.retry, self.patience = Path(lab), calls, recorder, retry, patience
        self.exe = Path(exe) if exe else None
        self.loader = machine.game_record()["mod"]["loader"]
        self.hashed = None, ""
        self.compiled = (float("-inf"), None)  # when the page last looked at that cache, and what it saw
        self.default_scene = default_scene
        self.default_half_rate = default_half_rate is True
        self.screen_lock = Path(screen_lock) if screen_lock else None  # Marco's hold on the screen: read, never written
        self.process = None  # the open command this started
        self.window = None  # the exact window of this click, as two clicks in one minute have the same words
        self.notice = ""  # what went wrong last, in plain words
        self.watcher = self.closer = None
        self.lock = threading.Lock()  # one opening or closing at a time
        self.fitting = threading.Lock()  # one change of the settings at a time
        self.asking = threading.Lock()
        self.asked = (float("-inf"), (None, None))
        self.asked_child = None
        self.sessions = advice.Sessions(self.lab, check.learned)
        self.low = None  # what the last finished session said of the card's memory
        self.checking = None  # the thread of a check of the card, and below what it says
        self.checked = ""
        self.build, self.built = build, (float("-inf"), "")  # which build this checkout is now (run_files.sign), and when that was looked at

    # --- what the page shows ------------------------------------------------------------------------------------------

    def state(self):
        active, session = read(self.lab / "active.json"), read(self.lab / "session.json")
        status, vr = self.look(active, session)
        child = (active or {}).get("child") or {}
        loaded = vr.get("frame_generation") if vr and vr.get("state") in ("screen", "eyes") else None
        created = child.get("created")  # publish_child stores the Windows process creation FILETIME
        since = created / 10_000_000 - 11_644_473_600 if type(created) is int else 0
        frames = {"on": external_ofxr(), "loaded": loaded}
        if status and child.get("pid") and loaded:
            if rates := ofxr.rates(pid=child["pid"], since=since):
                frames.update(multiplier=rates["multiplier"], generating=rates["generating"], paused=rates["paused"],
                              latency_ms=rates["latency_ms"], game_fps=rates["app_fps"], headset_fps=rates["output_fps"])
        game = None if status is None else {"running": bool(status.get("running")), "version": status.get("version"),
                                            "faults": status.get("faults"), "why": status.get("why", "")}
        eyes = None if vr is None else {"state": vr.get("state", ""), "pairs_per_second": vr.get("pairs_per_second"),
                                        "pair_limit_hz": vr.get("pair_limit_hz", 0), "why": vr.get("why", "")}
        if eyes and eyes["state"] == "eyes" and vr.get("eye_width") and vr.get("eye_height"):
            eyes.update(eye_width=vr["eye_width"], eye_height=vr["eye_height"])
        if game and game["running"] and eyes and eyes["state"] == "eyes":
            original, generated, submitted = (vr.get(name) for name in ("fps_original", "fps_generated", "fps_submitted"))
            # One interval from the headset. Only the external generator's contribution can be unknown.
            if (all(type(value) is int and 0 <= value <= 9999 for value in (original, submitted))
                    and (generated is None or type(generated) is int and 0 <= generated <= submitted)):
                eyes.update(fps_original=original, fps_generated=generated, fps_submitted=submitted)
                peak = vr.get("fps_pair_peak_ms")
                if type(peak) is int and 0 < peak <= 10000:
                    eyes["fps_pair_peak_ms"] = peak
        card = latest_card(self.lab, child.get("run"), time.time()) if game and game["running"] else None
        names = scenes.names(self.lab)
        defaults = {"scene": self.default_scene if self.default_scene in names else None, "half_rate": self.default_half_rate,
                    **self.choice()}
        running = current_child(active) if game and game["running"] and status.get("ok") is True else None
        if running and running != current_child(read(self.lab / "active.json")):
            running = None
        panel = running if vr and vr.get("ok") is True and vr.get("state") in ("screen", "eyes") else None
        language = self.language(child.get("run") if game and game["running"] else None)
        playing = self.in_headset()
        if not playing:  # the record of an open session grows by the second, and reading it takes the PC most of one
            self.low = card_memory.last_session(self.lab)
        learned = advice.shown(self.sessions.look(playing), self.sessions.checked)
        try:
            preview = rehearsals.preview(self.lab, rehearsals.catalog(), language)
            legacy = rehearsals.loaded(self.lab, panel)
            report = self.panel_state(panel) if panel and (legacy or rehearsals.folder(self.lab).is_dir()) else {}
            selection = rehearsals.choice(report) if report.get("rehearsals") else legacy
            sheet = self.active_rehearsal(selection, language, report)
            rehearsal = {"plans": preview, "run": panel["run"] if panel else None, "editable": self.review_idle(),
                         "loaded": {key: selection.get(key) for key in ("id", "revision", "language")} if sheet else None}
        except (machine.Failed, OSError, ValueError, RecursionError):
            sheet = None
            rehearsal = {"why": "The rehearsal files could not be read."}
        return {"busy": self.refusal(), "scenes": names, "defaults": defaults, "game": game, "vr": eyes, "output": self.output(),
                "card": card, "card_memory": self.low, "advice": learned, "tested": tested.shown(), "check": self.checked, "language": language, "rehearsal": rehearsal,
                "image": image_status.image_status(vr, time.perf_counter_ns()) if running else None,
                "checklist": sheet or self.current_list(active), "recording": bool(self.recorder.ours), "notice": self.notice,
                "hold": self.hold(), "ofxr": frames, "development": self.development(), "shaders": self.shaders(),
                "fit": {"settings": fit.listed(self.fit(child.get("run") if game and game["running"] else None)), "locked": playing}}

    def look(self, active, session):
        """What the game answers to `game status` and `game vr status`: none while no session says there is a game."""
        listed = (active or {}).get("child") and not leftover(active)  # a game that is gone is not asked
        if not (listed or (session or {}).get("state") in ("ready", "busy") and served(session)):
            return None, None
        child = (active or {}).get("child") or {}
        identity = (bool(listed), child.get("pid"), child.get("created"), child.get("run"))
        target = ("--pid", str(child["pid"])) if listed else ()
        with self.asking:
            if identity != self.asked_child or time.monotonic() - self.asked[0] >= CACHE:
                status = self.calls.run("game", "status", *target)
                vr = self.calls.run("game", "vr", "status", *target) if status.get("ok") else None
                self.asked = (time.monotonic(), (status, vr))
                self.asked_child = identity
            return self.asked[1]

    def output(self):
        """The last lines of what the open command printed."""
        try:
            with (self.lab / LOG).open("rb") as log:
                log.seek(max(0, log.seek(0, 2) - 20000))
                data = log.read()
        except OSError:
            return []
        return data.decode("utf-8", "replace").splitlines()[-TAIL:]

    def current_list(self, active):
        """The checklist for this run: the marks the open game keeps in its private profile while there is one, else the list
        that waits for the next opening. Both name their build: that of the open game, or that which would open. The name of the run
        is checked before it becomes part of a path."""
        places = [(self.lab / "checklist.json", False)]
        run = ((active or {}).get("child") or {}).get("run")
        if isinstance(run, str) and RUN.fullmatch(run):
            places.insert(0, (self.lab / "evidence" / "game" / run / "profile/AppData/Local/ds2vr/checklist.json", True))
        for path, marked in places:
            try:
                found = run_files.load(path)
                return {**(found if marked else run_files.signed(found, self.next_build())), "live": marked}
            except machine.Failed:
                continue
        return None

    def next_build(self):
        if self.build and time.monotonic() - self.built[0] >= BUILD:
            self.built = time.monotonic(), self.build()
        return self.built[1]

    def panel_state(self, child):
        return self.calls.run("game", "panel", "--pid", str(child["pid"]))

    def active_rehearsal(self, selection, language, reply):
        """Confirm that the panel still has the selected sheet after a VR restart or an external list change."""
        if not selection:
            return None
        legacy = selection.get("language")
        path = rehearsals.kept_path(self.lab, selection, legacy)
        if not path.is_file():
            return None
        listing = reply.get("list") if reply.get("ok") is True else None
        sheet = rehearsals.display(path, legacy or reply.get("language") or language)
        if (isinstance(listing, dict) and listing.get("title") == sheet["title"]
                and listing.get("items") == len(sheet["items"])):
            return {**rehearsals.reviewed(sheet, selection, reply), "live": True}
        return None

    def review_idle(self):
        return not alive(self.process) and not any((self.lab / name).exists() for name in
                                                   ("active.json", "session.json", "window.json"))

    def mark_review(self, data):
        """Between sessions, change one mark on the same bilingual sheet that VR uses."""
        try:
            with self.lock, machine.exclusive(rehearsals.switch_lock(self.lab), timeout=2):
                if not self.review_idle():
                    return fail("Mark the step in VR while the game is open.")
                if not rehearsals.mark_review(self.lab, data):
                    return fail("The checklist changed. Check the latest result and try again.")
                return {"ok": True}
        except (machine.Failed, OSError, ValueError, RecursionError):
            return fail("The rehearsal files could not be written.")

    def load_rehearsal(self, key, language, run):
        changed = "The headset session changed. Choose the rehearsal again."
        if not isinstance(key, str) or language not in rehearsals.LANGUAGES:
            return fail("Choose a listed rehearsal.")
        try:
            plans = rehearsals.catalog()
            plan = plans.get(key)
            if not plan:
                return fail("Choose a listed rehearsal.")
            if not plan["ready"]:
                return fail("This rehearsal has no verified steps yet.")
            active = read(self.lab / "active.json")
            child = current_child(active)
            if not child or run != child["run"]:
                return fail(changed)
            status, vr = self.look(active, None)
            if not status or status.get("ok") is not True or not status.get("running") or (
                    not vr or vr.get("ok") is not True or vr.get("state") not in ("screen", "eyes")):
                return fail("Wait for the VR panel to be ready.")
            if language != self.language(run):
                return fail("The VR language changed. Choose the rehearsal again.")
            with machine.exclusive(rehearsals.switch_lock(self.lab), timeout=5):
                if child != current_child(read(self.lab / "active.json")):
                    return fail(changed)
                target = ("--pid", str(child["pid"]))
                if self.panel_state(child).get("rehearsals"):
                    reply = self.calls.run("game", "panel", "rehearsal", key, *target)
                else:
                    path = rehearsals.prepare_catalog(self.lab, plans, key)
                    if path is None:
                        return fail("Choose a listed rehearsal.")
                    reply = self.calls.run("game", "panel", "list", "rehearsals", str(path), *target)
                if reply.get("ok") is not True:
                    return fail("The VR panel did not load the rehearsal.")
        except (machine.Failed, OSError, ValueError, RecursionError):
            return fail("The rehearsal files could not be written.")
        return {"ok": True}

    def fit(self, run=None):
        """The player's settings as fit.json has them: those of the open game, falling back to the last kept by the lab."""
        paths = [self.lab / "fit.json"]
        if isinstance(run, str) and RUN.fullmatch(run):
            paths.insert(0, self.lab / "evidence" / "game" / run / "profile/AppData/Local/ds2vr/fit.json")
        for path in paths:
            if (kept := read(path)) is not None:
                return kept
        return None

    def language(self, run=None):
        """The VR panel's current preference."""
        return "pt-BR" if fit.speaks_portuguese(self.fit(run)) else "en"

    def in_headset(self):
        """Whether an opening for the headset goes on. It takes fit.json with it and brings its own back when it ends, so a change
        made here meanwhile would be lost."""
        active = read(self.lab / "active.json")
        return alive(self.process) or bool(active and "owner" not in active and not leftover(active))

    def set_fit(self, key, value):
        """Keep one setting for the next opening."""
        with self.fitting:
            if self.in_headset():
                return fail("Change this in the VR menu while the game is open.")
            path = self.lab / "fit.json"
            try:
                return {"ok": True} if fit.change(path, read(path), key, value) else fail("Choose a listed setting.")
            except OSError:
                return fail("The setting could not be saved.")

    def development(self):
        """Whether the page shows what only the mod's own tests need."""
        return (read(self.lab / PAGE) or {}).get("development") is True

    def set_development(self, on):
        return self.keep(development=on) if isinstance(on, bool) else fail("Choose a listed setting.")

    def choice(self):
        """Keep the development page independent of Player. A previous bridge choice never enables the native generator."""
        kept = read(self.lab / PAGE) or {}
        mode, quality, picture = kept.get("mode"), kept.get("quality"), kept.get("picture")
        hz = kept.get("preferred_hz")
        return {"mode": mode if mode in MODES else "none" if mode == "ofxr" else "mod",
                "quality": quality if isinstance(quality, str) and quality in commands.HEIGHTS else None,
                "picture": picture if picture_index(picture) else 0,
                **({"preferred_hz": hz} if type(hz) is int and hz in fit.RATE_HINTS else {}),
                **({"triple_72": True} if kept.get("triple_72") is True else {}),
                **({"legacy_ofxr": True} if mode == "ofxr" else {})}

    def shaders(self):
        """What the next session has ready of the shaders, or None when this PC keeps none."""
        if not self.exe or not shaders.on():
            return None
        if time.monotonic() - self.compiled[0] >= SHADERS:
            try:
                driver = gpu_meter.version()
                seen = shaders.facts(self.lab, self.program(), driver) if driver else None
            except (OSError, ValueError):
                seen = None
            self.compiled = time.monotonic(), seen
        return self.compiled[1]

    def program(self):
        """The sha256 of the game's program, read again only when the file changed."""
        about = self.exe.stat()
        if self.hashed[0] != (about.st_mtime_ns, about.st_size):
            self.hashed = (about.st_mtime_ns, about.st_size), saves.digest(self.exe)
        return self.hashed[1]

    def prepare_shaders(self):
        """The button: check the kept shaders, and take those of the last session when it left more."""
        if not self.exe or not shaders.on():
            return fail("The shaders could not be prepared.")
        if self.refusal() or served(read(self.lab / "session.json")):
            return fail("Close the game first.")
        try:
            seen = shaders.prepare(self.lab, self.program())
        except shaders.PROBLEMS:
            return fail("The shaders could not be prepared.")
        self.compiled = time.monotonic(), seen
        return {"ok": True, "ready": seen["entries"] is not None}

    def set_choice(self, mode, quality, picture=None, preferred_hz=None, triple_72=None):
        """Keep what he picked on the page, the size alone or with something else, for the launches to come."""
        if (mode is not None and mode not in MODES) or not isinstance(quality, str) or quality not in commands.HEIGHTS:
            return fail("Choose a listed setting.")
        if picture is not None and not picture_index(picture):
            return fail("Choose a listed setting.")
        if preferred_hz is not None and (type(preferred_hz) is not int or preferred_hz not in fit.RATE_HINTS):
            return fail("Choose a listed setting.")
        if triple_72 is not None and not isinstance(triple_72, bool):
            return fail("Choose a listed setting.")
        changes = dict(mode=mode, quality=quality, picture=picture, preferred_hz=preferred_hz, triple_72=triple_72)
        return self.keep(**{key: value for key, value in changes.items() if value is not None})

    def keep(self, **changes):
        """Change what the page keeps, beside everything else that is there."""
        with self.fitting:
            try:
                saves.write_atomic(self.lab / PAGE, json.dumps({**(read(self.lab / PAGE) or {}), **changes}))
            except OSError:
                return fail("The setting could not be saved.")
        return {"ok": True}

    def hold(self):
        """A plain warning while Marco's screen hold leaves less than SHORT minutes, else an empty text."""
        held = hold_end(self.screen_lock)
        if held is None or held - time.time() >= SHORT * 60:
            return ""
        minutes = round((held - time.time()) / 60)
        return (f"Marco's screen hold ends at {dt.datetime.fromtimestamp(held):%H:%M}, in {minutes} "
                f"{'minute' if minutes == 1 else 'minutes'}: a session opened now is that short.")

    def proxy_problem(self, *, verify=False):
        """Only the live bench can have a temporary installation while a headset opening waits for its turn."""
        if self.exe is None:
            return ""
        proxy = self.exe.with_name(self.loader)
        try:
            proxy.lstat()
        except FileNotFoundError:
            return ""
        except OSError:
            return UNREADABLE
        if not served(read(self.lab / "active.json")):
            return OCCUPIED
        try:
            state = install.read_state(self)  # the same lab and receipt used by the development installer
            if state and state.get("status") == "installed" and Path(state["game_dir"]) == proxy.parent:
                hashes = [f["sha256"] for f in state["files"] if f["name"].lower() == proxy.name.lower()]
                # Do not hash a loaded DLL on every poll. Check it on the click and again before starting OBS.
                if len(hashes) == 1 and (not verify or install.digest_of(proxy) == hashes[0]):
                    return ""
        except (OSError, install.Refused, RecursionError):
            return UNREADABLE
        return OCCUPIED

    def refusal(self, *, verify=False):
        """Why nothing may be opened now, or an empty text. A session of the bench is no reason: the open command takes its turn
        after it and closes it."""
        if alive(self.process) or (self.watcher and self.watcher.is_alive()):
            return "the open command of this launcher is still running"
        if (self.lab / "window.json").exists():
            return "a window for a game is already waiting"
        if (self.lab / "active.json").exists():
            active = read(self.lab / "active.json") or {}
            if why := leftover(active):
                return f"{why}: {BY_HAND}"
            if "owner" not in active:
                return "a game session is active"
        return self.proxy_problem(verify=verify)

    def needs_hold(self):
        """Why no window can be asked for, or an empty text: a window for the headset is given against a screen hold of Marco's."""
        need = "opening in the headset needs Marco's screen hold"
        if self.screen_lock is None:
            return f"{need}, and local.toml has no screen_lock to read it from"
        if hold_end(self.screen_lock) is None:
            return f"{need}, and none is held now: the file screen_lock names is missing, over, unreadable or not his"
        return ""

    # --- what a click does --------------------------------------------------------------------------------------------

    def open(self, scene, record, *, quality="standard", half_rate=False, advanced_graphics=False,
             rehearsal=None, own_frames=False, picture=0, measure=False, triple_72=False):
        """Open the confirmed scene and optional recording, undoing any partial start on failure."""
        with self.lock:
            if why := self.refusal(verify=True):
                return fail(why)
            if scene is not None and scene not in scenes.names(self.lab):
                return fail(f"there is no scene named {scene!r}")
            if not isinstance(half_rate, bool) or not isinstance(own_frames, bool) or (own_frames and half_rate):
                return fail("half refresh rate is available without frame generation")
            if not picture_index(picture) or (picture and not own_frames):
                return fail("Choose a listed setting.")
            if not isinstance(triple_72, bool) or (triple_72 and not own_frames):
                return fail("Choose a listed setting.")
            if not isinstance(measure, bool):
                return fail("Choose a listed setting.")
            if not isinstance(advanced_graphics, bool):
                return fail("advanced graphics is yes or no")
            if why := self.needs_hold():
                return fail(why)
            if own_frames and external_ofxr():
                return fail(CONFLICT)
            began = now()
            end = window_end(began, self.screen_lock)
            if end <= began:
                return fail("Marco's screen hold ends in less than a minute: there is no window to give")
            self.notice = ""
            words = WORDS.format(began)
            try:
                plans = rehearsals.catalog()
                if rehearsal is not None and (not isinstance(rehearsal, str) or not plans.get(rehearsal, {}).get("ready")):
                    return fail("Choose a listed rehearsal.")
                with machine.exclusive(rehearsals.switch_lock(self.lab), timeout=5):
                    catalog = rehearsals.prepare_catalog(self.lab, plans, rehearsal)
            except (machine.Failed, OSError, ValueError, RecursionError):
                return fail("The rehearsal files could not be written.")
            try:
                window = self.calls.run("game", "window", end.isoformat(timespec="seconds"), words, "--headset")
                if not window.get("ok"):
                    return fail("the window was refused: " + str(window.get("why")))
                granted = read(self.lab / "window.json")
                if not granted or granted.get("words") != words:
                    return fail("the window changed before the open command started")
                self.window = granted
                if why := self.proxy_problem(verify=True):
                    self.cancel_window()
                    self.window = None
                    return fail(why)
                if record:
                    self.recorder.start()
                self.process = self.calls.start("game", "open", "--headset", *(["--scene", scene] if scene else []),
                                                log=self.lab / LOG, quality=quality, picture=picture,
                                                half_rate=half_rate, advanced_graphics=advanced_graphics,
                                                rehearsal_catalog=catalog, own_frames=own_frames, triple_72=triple_72)
            except BaseException as problem:  # whatever it was, the window and the recording must not outlive it
                why = joined(plain(problem), self.undo())
                if not isinstance(problem, Exception):
                    raise
                return fail(why)
            self.watch_over(self.process)
            self.mark(self.process)
            self.checked = ""
            if measure:
                self.checked = "GPU measurement starts when you enter the world on foot."
                self.checking = threading.Thread(target=self.check, args=(self.process,), daemon=True)
                self.checking.start()
            return {"ok": True}

    def check(self, process):
        """Measure the card in the session that this click opened, once its game is there."""
        child = None
        while alive(process) and not (child := current_child(read(self.lab / "active.json"))):
            time.sleep(self.retry)
        if child:
            ask = lambda *words: self.calls.run("game", *words, "--pid", str(child["pid"]))
            self.checked = check.Check(self.lab, child["run"], ask, lambda: alive(process)).go()

    def watch_over(self, process):
        self.watcher = threading.Thread(target=self.watch, args=(process,), daemon=True)
        self.watcher.start()

    def watch(self, process):
        """When the open command has ended, however it ended: take back what it left unused, and say why it failed."""
        process.wait()
        with self.lock:
            problem = self.undo()
            check.put_back(self.lab)
            reason = open_failure(self.lab / LOG, process.returncode) if process.returncode else ""
            self.notice = joined(reason, problem)

    def cancel_window(self):
        """A close while waiting for the turn can reach the bench instead of the pending headset opening."""
        window = self.lab / "window.json"
        if self.window and read(window) == self.window:
            with contextlib.suppress(OSError):
                window.unlink(missing_ok=True)

    def undo(self):
        """Take back what an opening did that nothing used: its window, when the runner never took it, and the recording it
        started. Why the recording could not be stopped, or an empty text."""
        self.cancel_window()
        self.window = None
        problem = ""
        try:
            if self.recorder.ours:
                self.recorder.stop()
        except obs.Problem as error:
            problem = str(error)
        except Exception as error:  # an answer nobody planned for must not end the watch: the recording is the one thing left
            problem = f"OBS keeps recording: stop it in OBS ({plain(error)})"
        self.mark(self.process)
        return problem

    def mark(self, process=None):
        """Keep the owner of our recording so a later launcher can finish it after the original process ends."""
        marker = self.lab / MARKER
        try:
            if self.recorder.ours:
                pid = getattr(process, "pid", None)
                opened = {"pid": pid, "created": machine.process_created(pid) if pid else None, "at": time.time()}
                saves.write_atomic(marker, json.dumps(opened))
            else:
                marker.unlink(missing_ok=True)
        except OSError as problem:
            self.notice = joined(self.notice, f"could not keep a note of the recording ({problem}): keep this launcher open until "
                                              "the game has closed")

    def recover(self):
        """Resume responsibility for an OBS recording left by an earlier launcher."""
        marker = read(self.lab / MARKER)
        if not self.in_headset():
            check.put_back(self.lab)
        if marker is None:
            return
        self.recorder.ours = True
        pid, created = marker.get("pid"), marker.get("created")
        if machine.alive(pid, created):
            self.process = Adopted(pid, created)
            self.watch_over(self.process)
        else:
            self.notice = self.undo()

    def close(self):
        """Ask the session to end, and go on asking while the open command lives and says there is nothing to close yet. The
        end of the open command is what `watch` waits for. Always {"ok": True}: the answer comes in the notice."""
        with self.lock:
            if not (self.closer and self.closer.is_alive()):
                self.notice = ""
                self.closer = threading.Thread(target=self.end, daemon=True)
                self.closer.start()
        return {"ok": True}

    def end(self):
        with self.lock:  # a recording that the end of the open command could not stop is tried again
            self.cancel_window()
            problem = self.undo() if self.recorder.ours and not alive(self.process) else ""
        limit = time.monotonic() + self.patience
        while True:
            reply = self.calls.run("game", "close")
            if reply.get("ok"):
                self.notice = problem
                return
            if not alive(self.process) or time.monotonic() >= limit:
                self.notice = joined(f"the game was not closed: {reply.get('why')}", problem)
                return
            time.sleep(self.retry)
