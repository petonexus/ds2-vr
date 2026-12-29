"""Checks for the players' DLL, using its own files and the simulator in one prepared copy."""
import ctypes
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import tempfile
import time
import zipfile

import machine
import saves
from new_game import observation
from scenes import SAVE

PICTURES = {"picture-one": (2, "one_eye"), "picture-whole": (1, "whole")}
MODES = {*PICTURES, "measure-panel", "measure-close", "measure-page", "measure-complete", "record-off", "record-on", "record-again"}
HOME = Path("profile/AppData/Local/ds2vr")
PART = re.compile(r"headset-\d{8}-\d{6}-\d{7}-\d{10}-\d{6}\.jsonl", re.ASCII)
REPORT = re.compile(r"DS2-VR-\d{8}-\d{6}-\d{3}-\d+-\d+\.zip", re.ASCII)
FRAMES = re.compile(r"^\[([^\]]+)\] generated frames: pairs (\d+), made (\d+), plain (\d+)\s*$", re.M)
MAX_PART = 200_000_000
BASE = 90
VISITS = (80, 100, 100, 80)
PAGE_INTERVAL = 5
PAGE_MS = 15_000


def ordinary(path, limit):
    info = path.lstat()
    return (stat.S_ISREG(info.st_mode) and info.st_nlink == 1 and info.st_size <= limit
            and not getattr(info, "st_file_attributes", 0) & saves.REPARSE)


def private_home(run, home):
    run, home = Path(run).absolute(), Path(home)
    if run.resolve(strict=True) != run:
        raise machine.Failed("the evidence run is not an ordinary private copy")
    expected = run / HOME
    if home.resolve(strict=True) != expected:
        raise machine.Failed("the player check requires its own temporary AppData")
    for directory in (expected, *expected.relative_to(run).parents):
        path = directory if directory.is_absolute() else run / directory
        if not path.is_dir() or getattr(path.lstat(), "st_file_attributes", 0) & saves.REPARSE or path.is_symlink():
            raise machine.Failed("the private profile contains a link")
    return expected


def save_fingerprint(saved):
    files, _ = saves.scan(saved)
    slots = [saved / name for name in files if SAVE.fullmatch(Path(name).name)]
    if not slots:
        raise machine.Failed("no saved checkpoint in the private copy")
    values = sorted(saves.digest(path) for path in slots)
    return hashlib.sha256("".join(values).encode("ascii")).hexdigest()


def history_files(home):
    files = sorted(path for path in home.glob("headset-*.jsonl") if PART.fullmatch(path.name))
    if any(not ordinary(path, MAX_PART) for path in files):
        raise machine.Failed("a history part is not a regular, bounded file")
    return files


def ticket():
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.GetCurrentProcess.restype = ctypes.c_void_p
    kernel.GetTickCount64.restype = ctypes.c_uint64
    kernel.GetProcessTimes.argtypes = [ctypes.c_void_p, *([ctypes.POINTER(ctypes.c_uint64)] * 4)]
    stamps = [ctypes.c_uint64() for _ in range(4)]
    if not kernel.GetProcessTimes(kernel.GetCurrentProcess(), *(ctypes.byref(stamp) for stamp in stamps)) or not stamps[0].value:
        raise machine.Failed("could not identify the player-check process to the measurement")
    return f"{os.getpid()} {stamps[0].value} {kernel.GetTickCount64()}"


def frame_intervals(text):
    before, result = None, []
    for stamp, *values in FRAMES.findall(text):
        try:
            now = datetime.fromisoformat(stamp)
        except ValueError:
            continue
        counts = tuple(map(int, values))
        if before:
            seconds = (now - before[0]).total_seconds()
            pairs, made, plain = (new - old for new, old in zip(counts, before[1]))
            if 23 <= seconds <= 38 and pairs > 0 and made >= 0 and plain >= 0:
                result.append(dict(seconds=round(seconds, 2), pairs=pairs, made=made, plain=plain,
                                   pairs_per_second=round(pairs / seconds, 2), made_per_pair=round(made / pairs, 3)))
        before = now, counts
    return result


def period_is_90(text):
    found = re.findall(r"\] display Hz (\d+)\s*$", text, re.M)
    return bool(found) and all(int(rate) == 90 for rate in found)


def tail_record(path):
    try:
        with path.open("rb") as stream:
            size = stream.seek(0, 2)
            stream.seek(max(0, size - (512 << 10)))
            lines = stream.read(512 << 10).split(b"\n")
        for line in reversed(lines[:-1]):
            try:
                row = json.loads(line)
            except (UnicodeError, ValueError):
                continue
            if isinstance(row, dict) and type(row.get("sample_tick_ms")) is int:
                return row
    except OSError:
        pass
    return {}


def percentage(row, name):
    value = row.get(name)
    return round(value) if type(value) in (int, float) and 50 <= value <= 101 else None


def mark_count(text):
    counts = re.findall(r"\] problem marked (\d+) at tick \d+\s*$", text, re.M)
    return int(counts[-1]) if counts else 0


def zip_reports(home):
    return {path for path in home.glob("DS2-VR-*.zip") if REPORT.fullmatch(path.name)
            and ordinary(path, 30 << 20) and zipfile.is_zipfile(path)}


def panel_answer(path, sequence):
    try:
        if not ordinary(path, 100):
            raise machine.Failed("invalid panel response file")
        number, action, *args = path.read_text(encoding="ascii").split()
    except FileNotFoundError:
        return None
    except (UnicodeError, ValueError):
        raise machine.Failed("invalid panel response") from None
    if number != str(sequence):
        return None
    try:
        if action == "aim" and len(args) == 2:
            yaw, pitch = map(float, args)
            if -75 <= yaw <= 75 and -55 <= pitch <= 55:
                return action, (yaw, pitch)
        if action in ("up", "down") and len(args) == 1 and 1 <= int(args[0]) <= 4:
            return action, (int(args[0]),)
        if action in ("click", "accept", "done", "stop") and not args:
            return action, ()
    except ValueError:
        pass
    raise machine.Failed("panel response must be aim yaw pitch, up/down 1–4, click, accept, done or stop")


class PlayerCheck:
    def __init__(self, mode):
        if mode not in MODES:
            raise machine.Failed("unknown player check: use " + ", ".join(sorted(MODES)))
        self.mode = mode
        self.measurement = mode.startswith("measure-")
        self.page_live = False
        self.prior = {}
        self.evidence = {"mode": mode}

    def prepare(self, run, home, prior, saved=None):
        self.home = private_home(run, home)
        self.fit = self.home / "fit.json"
        if not ordinary(self.fit, 1 << 20):
            raise machine.Failed("the copied fit is not a regular file")
        fit = json.loads(self.fit.read_text(encoding="utf-8"))
        if not isinstance(fit, dict) or fit.get("player_frames", 0) != 0:
            raise machine.Failed("choose a source run using the mod's generated frames")
        if self.measurement:
            if fit.get("player_picture", 0) == 2:
                raise machine.Failed("the measurement needs a source run with two-eye pictures")
            reused = all(fit.get(key) == BASE for key in ("own_render_scale_percent", "render_scale_percent"))
            self.evidence["reused_scale"] = reused
            if not reused:
                fit.update(own_render_scale_percent=BASE, render_scale_percent=BASE)
                saves.write_atomic(self.fit, json.dumps(fit, indent=2))
            self.request = ticket()
            self.page = self.home / "player-measure-page.txt"
            self.pending = self.home / "player-measure-request.txt"
            self.active = self.home / "player-measure-active.txt"
            if any(os.path.lexists(path) for path in (self.page, self.pending, self.active)):
                raise machine.Failed("the measurement needs an unused private profile")
            self.page_live = True
            self.page_at = time.monotonic()
            self.page_tick = int(self.request.rsplit(" ", 1)[1])
            self.page.write_text(f"{self.request} {self.page_tick}", encoding="ascii")
            self.pending.write_text(self.request, encoding="ascii")
            self.evidence["page_signals"] = 1

        if self.mode in PICTURES:
            fit.update(player_picture=PICTURES[self.mode][0], own_render_scale_percent=80)
            saves.write_atomic(self.fit, json.dumps(fit, indent=2))

        self.marker = self.home / "record-next"
        if self.mode == "record-again":
            source = private_home(prior.parents[len(HOME.parts) - 1], prior)
            source_run = source.parents[len(HOME.parts) - 1]
            if source_run == Path(run).resolve() or source_run.parent != Path(run).resolve().parent:
                raise machine.Failed("record-again requires a different completed copy in this lab")
            marker = source / self.marker.name
            if not ordinary(marker, 1) or marker.read_bytes() != b"2":
                raise machine.Failed("record-again requires the previous copy's persistent recording request")
            for previous in history_files(source):
                destination = self.home / previous.name
                if destination.exists():
                    raise machine.Failed("the new private profile already has a recording with that name")
                self.prior[previous.name] = saves.copy_hashed(previous, destination)
                if saves.digest(previous) != self.prior[previous.name]:
                    raise machine.Failed("a previous recording changed while being copied")
            if not self.prior:
                raise machine.Failed("the previous copy did not record any history")
            saves.write_atomic(self.marker, "2")
        elif self.mode == "record-on" or self.measurement or self.mode in PICTURES:
            saves.write_atomic(self.marker, "2" if self.mode == "record-on" else "1")
        elif self.marker.exists():
            raise machine.Failed("record-off needs an unused copy without a recording request")
        self.fit_digest = saves.digest(self.fit)
        if self.mode in ("record-off", "record-on") and saved is not None:
            self.evidence.update(copied_slots_sha256=save_fingerprint(saved), copied_fit_sha256=self.fit_digest)

    def pulse(self, now):
        """Run after the usual visit guard, also while waiting at the title. No worker survives the visit."""
        if not self.page_live or now - self.page_at < PAGE_INTERVAL:
            return
        owner, tick = ticket().rsplit(" ", 1)
        if owner != self.request.rsplit(" ", 1)[0] or not 0 <= int(tick) - self.page_tick < PAGE_MS:
            raise machine.Failed("the simulator cannot renew a stale measurement page")
        if not any(path.is_file() and ordinary(path, 128) and path.read_bytes() == self.request.encode("ascii")
                   for path in (self.pending, self.active)):
            self.page_live = False  # completed or cancelled, never re-arm another request
            return
        if not ordinary(self.page, 128) or self.page.read_bytes() != f"{self.request} {self.page_tick}".encode("ascii"):
            raise machine.Failed("the private page signal changed")
        with tempfile.NamedTemporaryFile(dir=self.home, delete=False) as temporary:
            temporary.write(f"{self.request} {tick}".encode("ascii"))
        try:
            os.replace(temporary.name, self.page)
        finally:
            Path(temporary.name).unlink(missing_ok=True)
        self.page_at, self.page_tick = now, int(tick)
        self.evidence["page_signals"] += 1

    def sample(self):
        files = [path for path in history_files(self.home) if path.name not in self.prior]
        return tail_record(files[-1]) if files else {}

    def visit(self, seen, again, smoother=False):
        if not again or smoother:
            raise machine.Failed("player checks require --again RUN")
        seen.start(True)
        seen.enter()
        if self.measurement:
            self.measure(seen)
        elif self.mode in PICTURES:
            self.picture(seen)
        elif self.mode == "record-again":
            self.record_again(seen)
        else:
            self.cadence(seen)
        seen.end()

    def picture(self, seen):
        """Judge the captured eyes first. Then use only fresh samples from a separate turn in each direction."""
        wanted = PICTURES[self.mode][1]
        seen.world()
        previous = self.sample().get("sample_tick_ms", 0)

        def fresh():
            now = self.sample()
            return now if now.get("sample_tick_ms", 0) > previous else None

        def yaw():
            head = seen.simulated().get("head") or {}
            angles = head.get("ypr") or []
            if not head.get("valid") or len(angles) != 3 or type(angles[0]) not in (int, float):
                raise machine.Failed("no tracked simulator head during the turn")
            return angles[0]

        rows = [seen.until("a fresh sample after the photographs", fresh, 10)]
        angles = [yaw()]
        for speed in (-15, 15):
            seen.sim(f"head orbit {speed} 6000")
            for _ in range(3):
                seen.beat(2.12)
                angles.append(yaw())
                rows.append(self.sample())
        fields = ("sample_tick_ms", "picture_form", "state", "first_person", "pairs", "views_sent", "two_view_pairs",
                  "one_eye", "one_eye_single",
                  "one_eye_both", "one_eye_skipped", "one_eye_made", "own_frames", "eye_percent", "display_period_ns",
                  "faults", "picture_whole", "eye_width", "eye_height", "own_middle", "own_middles")
        self.evidence["views"] = [{key: row.get(key) for key in fields} for row in rows]
        self.evidence["turn_yaw"] = angles
        first, last = rows[0], rows[-1]
        steps = [b - a for a, b in zip(angles, angles[1:])]
        # Two six-second orbits at -15 and +15 degrees per second. Check the observed legs independently.
        seen.expect("continuous motion in opposite directions",
                    all(-48 <= step <= -12 for step in steps[:3]) and all(12 <= step <= 48 for step in steps[3:])
                    and 70 <= angles[0] - angles[3] <= 110 and 70 <= angles[6] - angles[3] <= 110
                    and abs(angles[6] - angles[0]) < 15)
        seen.expect("the selected picture survived renderer startup and both turns",
                    all(row.get("picture_form") == wanted and row.get("first_person") and row.get("state") == "eyes" and
                        row.get("own_frames") and row.get("faults") == 0 for row in rows))
        seen.expect("the display kept receiving fresh pairs",
                    all(b.get("sample_tick_ms", 0) > a.get("sample_tick_ms", 0) and
                        b.get("pairs", 0) > a.get("pairs", 0) + 30 and b.get("own_middles", 0) > a.get("own_middles", 0)
                        for a, b in zip(rows, rows[1:])))
        seen.expect("the chosen scale was used in the game", all(row.get("eye_percent") == 80 for row in rows))
        # The last submission alone cannot exclude sporadic two-view frames between the two-second samples.
        one = wanted == "one_eye"
        used, unused = ("one_eye_single", "two_view_pairs") if one else ("two_view_pairs", "one_eye_single")
        seen.expect("the renderer kept submitting the requested number of views",
                    all(type(row.get(k)) is int and row[k] >= 0 for row in rows for k in ("views_sent", "pairs", used, unused))
                    and all(row["views_sent"] == (1 if one else 2) and row[unused] == first[unused] for row in rows)
                    and all(b[used] - a[used] >= .95 * (b["pairs"] - a["pairs"]) for a, b in zip(rows, rows[1:])))
        passes = [row.get("picture_whole") or {} for row in rows]
        seen.expect("the full-resolution pass stayed active without a restart",
                    all(p.get("asked") is True and p.get("on") is True and p.get("refused") is False and
                        all(p.get(k) is not None and p[k] == passes[0].get(k) for k in ("begun", "ended_full")) for p in passes))
        label = "what each eye is shown" if wanted == "one_eye" else "the whole eye"

        def detail(row):
            size = re.fullmatch(rf"made: {label}, (\d+) x (\d+)", row.get("own_middle") or "")
            return size and all(0 < row.get(key, 0) == first.get(key) < int(d) for key, d in
                                zip(("eye_width", "eye_height"), size.groups())) and row["own_middle"] == first.get("own_middle")

        seen.expect("each sample confirms the larger image", all(detail(row) for row in rows))
        if wanted == "one_eye":
            # Cold starting pairs may need both eyes. Count only the observed steady portion.
            # Submission and reconstruction counters can be sampled on opposite sides of a pair.
            valid = all(type(row.get(k)) is int and row[k] >= 0 for row in rows for k in ("pairs", "one_eye_single", "one_eye_made"))
            built = min(last[k] - first[k] for k in ("one_eye_single", "one_eye_made")) if valid else 0
            seen.expect("the other eye was actually built", valid and built >= .95 * (last["pairs"] - first["pairs"])
                        and all(b["one_eye_made"] - a["one_eye_made"] >= .95 * (b["pairs"] - a["pairs"])
                                and abs((b["one_eye_made"] - a["one_eye_made"]) - (b["pairs"] - a["pairs"])) <= 2
                                for a, b in zip(rows, rows[1:])))
            seen.expect("no switches or skipped eyes during the turns",
                        all(row.get("one_eye") and all(first.get(k) is not None and row.get(k) == first[k]
                            for k in ("one_eye_both", "one_eye_skipped")) for row in rows))
        else:
            seen.expect("no single-eye pairs", all(not row.get("one_eye") and row.get("one_eye_single") == 0 for row in rows))
        seen.back()

    def measure(self, seen):
        status = self.home / "player-measure-result.json"
        seen.until("a real claim of the measurement request", lambda: self.active.is_file() and ordinary(self.active, 128)
                   and self.active.read_bytes() == self.request.encode("ascii") and not self.pending.exists(), 15)
        began = time.monotonic()
        visits = {}
        self.evidence.update(base_percent=BASE, observed_visits=visits)

        def observe():
            result, row = observation(status) or {}, self.sample()
            seconds = result.get("seconds", 0)
            active = percentage(row, "eye_percent")
            stored = percentage(row, "render_scale_percent")
            if stored is not None and stored != BASE:
                raise machine.Failed("the permanent scale changed during measurement")
            if result.get("phase") == "warming" and row.get("state") == "eyes" and active == BASE and stored == BASE:
                self.evidence["opened_at_percent"] = active
            if result.get("phase") == "measuring" and type(seconds) is int and 30 <= seconds < 170:
                visit, offset = divmod(seconds - 30, 35)
                if offset >= 5 and active == VISITS[visit] and row.get("state") == "eyes" and row.get("panel") is False:
                    visits[str(visit + 1)] = active
            return result, row, active

        if self.mode != "measure-complete":
            def first_high():
                status_row, row, effective = observe()
                if status_row.get("phase") in ("stopped", "complete"):
                    self.evidence["ended"] = {key: status_row.get(key) for key in ("phase", "why", "seconds")}
                    raise machine.Failed("the measurement ended before the 100% interruption")
                return (status_row, row) if (status_row.get("phase") == "measuring" and
                    70 <= status_row.get("seconds", 0) < 100 and effective == 100 and row.get("panel") is False) else None

            high, row = seen.until("the first 100% visit after second 70", first_high, 110)
            self.evidence.update(interrupted_at_s=high["seconds"], before_interrupt_percent=100)
            if self.mode == "measure-close":
                self.evidence["restore_in_memory"] = "process closed while the temporary scale was active"
                seen.expect("normal close requested during the first 100% measurement visit", True)
                return
            if self.mode == "measure-page":
                self.page_live = False  # lose contact; leave both files and the host process alone
                if row.get("state") != "eyes" or not row.get("first_person") or percentage(row, "render_scale_percent") != BASE:
                    raise machine.Failed("losing the page requires the measured first-person view")

                def after_loss():
                    result, current, effective = observe()
                    if result.get("phase") == "complete" or result.get("phase") == "stopped" and result.get("why") != "page-closed":
                        raise machine.Failed("the measurement did not stop because the page expired")
                    return current if (result.get("phase") == "stopped" and not self.active.exists() and
                        current.get("state") == "eyes" and current.get("first_person") and current.get("panel") is False and
                        current.get("sample_tick_ms", 0) > row["sample_tick_ms"] and current.get("pairs", 0) > row.get("pairs", 0) and
                        effective == BASE and percentage(current, "render_scale_percent") == BASE) else None

                fresh = seen.until("loss of the launcher page to release 100% with the game still in VR", after_loss, 25)
                gap = fresh["sample_tick_ms"] - self.page_tick
                self.evidence.update(restore_in_memory=BASE, ended=dict(phase="stopped", why="page-closed"),
                                     restored_after_last_signal_ms=gap)
                seen.expect("the page expired during 100% and the original scale returned without a menu",
                            self.evidence["page_signals"] > 1 and PAGE_MS <= gap <= PAGE_MS + 10_000)
                return
            seen.sim("btn menu press 140")

            def restored():
                result, current, effective = observe()
                return (result, current) if (result.get("phase") == "stopped" and current.get("panel") is True and
                    current.get("sample_tick_ms", 0) > row["sample_tick_ms"] and effective == BASE) else None

            stopped, _ = seen.until("the panel to stop measurement and expose the original scale", restored, 15)
            self.evidence.update(restore_in_memory=BASE, ended=dict(phase=stopped.get("phase"), why=stopped.get("why")))
            seen.expect("opening the panel restored the original effective scale", stopped.get("why") == "view-changed")
            seen.sim("btn b press 180")
            return

        def whole():
            result, row, effective = observe()
            if result.get("phase") == "stopped":
                self.evidence["ended"] = {key: result.get(key) for key in ("phase", "why", "seconds")}
                raise machine.Failed("measurement stopped before all four visits")
            return result if result.get("phase") == "complete" and row.get("state") == "eyes" and effective == BASE else None

        final = seen.until("all four measurement visits and scale restoration", whole, 220)
        numbers = final.get("result") or {}
        self.evidence.update(ended={key: numbers.get(key) for key in ("comparable", "hz", "low_pairs", "high_pairs", "scale", "triple72")},
                             simulator=final.get("simulator"), restore_in_memory=BASE, seconds_elapsed=round(time.monotonic() - began, 1))
        seen.expect("the original scale was visible before the first temporary visit", self.evidence.get("opened_at_percent") == BASE)
        seen.expect("all four effective scales were observed in ABBA order", tuple(visits.get(str(i)) for i in range(1, 5)) == VISITS)
        seen.expect("the simulator produced no headset recommendation", final.get("simulator") is True and
                    numbers.get("scale") == 0 and numbers.get("triple72") is False)

    def cadence(self, seen):
        seen.until("the 90 Hz display in the player log", lambda: period_is_90(seen.said()), 20)
        first = len(FRAMES.findall(seen.said()))
        began = time.monotonic()
        seen.sim("stick l 0 0", "head rot 0 0 0")
        rows = []
        yaw = 15
        while len(rows) < 2 and time.monotonic() - began < 125:
            seen.sim(f"head orbit {yaw} 6000")
            yaw = -yaw
            seen.beat(6)
            rows = frame_intervals("\n".join(match.group(0) for match in list(FRAMES.finditer(seen.said()))[first:]))
        self.evidence.update(hz=90, route="same saved point; 15 degrees per second, alternating every six seconds", frame_intervals=rows)
        seen.expect("two comparable frame intervals at 90 Hz", len(rows) >= 2 and period_is_90(seen.said()) and seen.state() == "eyes")
        seen.expect("the logged intervals contain native and generated frames", len(rows) >= 2 and all(row["made"] and row["plain"] for row in rows))

    def record_again(self, seen):
        def controllers(count, later=0):
            row = self.sample()
            return row if row.get("state") == "eyes" and row.get("tracked_controllers") == count and row.get("sample_tick_ms", 0) > later else None

        first = seen.until("two tracked controllers in the new recording", lambda: controllers(2), 18)
        lost = None
        seen.sim("hand l valid off")
        try:
            start = time.monotonic()
            while time.monotonic() - start < 6:
                lost = controllers(1, first["sample_tick_ms"]) or lost
                seen.beat(.25)
        finally:
            seen.sim("hand l valid on")
        seen.expect("six seconds without the left grip were recorded", lost is not None)
        last = seen.until("the left grip to be tracked again in the new recording",
                          lambda: controllers(2, lost["sample_tick_ms"] if lost else first["sample_tick_ms"]), 12)
        trace = [first, lost, last] if lost else [first, last]
        self.evidence["tracked_controllers"] = [{"count": row["tracked_controllers"],
            "elapsed_s": round((row["sample_tick_ms"] - first["sample_tick_ms"]) / 1000, 2)} for row in trace]
        self.review_panel(seen)

    def review_panel(self, seen):
        marks, existing = mark_count(seen.said()), zip_reports(self.home)
        seen.sim("btn menu press 140")
        seen.until("the players' panel to open", lambda: self.sample().get("panel") is True, 12)
        deadline = min(time.monotonic() + 130, seen.deadline - 20)
        request, reply = seen.run / "player-panel-review.json", seen.run / "player-panel-review.answer"
        marked = made = False
        for sequence in range(1, 17):
            if time.monotonic() >= deadline:
                break
            picture, _, _ = seen.picture(f"player-panel-{sequence:02d}")
            remaining = max(0, int(deadline - time.monotonic()))
            saves.write_atomic(request, json.dumps(dict(sequence=sequence, image=f"capture/{picture.name}", remaining_s=remaining,
                               marked=marked, zip_created=made, actions="aim YAW PITCH | up/down 1–4 | click | accept | done | stop")))
            print(f"review player-panel sequence {sequence}, {remaining}s remaining", flush=True)
            action = None
            while time.monotonic() < deadline and not action:
                marked, made = mark_count(seen.said()) > marks, bool(zip_reports(self.home) - existing)
                if marked and made:
                    break
                action = panel_answer(reply, sequence)
                if not action:
                    seen.beat(.25)
            if not action or action[0] in ("done", "stop"):
                break
            if self.sample().get("panel") is not True:
                raise machine.Failed("the approved panel action no longer has an open panel")
            command, args = action
            if command == "aim":
                yaw, pitch = args
                seen.sim(f"hand r grip pose .25 1.35 -.30 {yaw} {pitch + 40} 0")
            elif command in ("up", "down"):
                for _ in range(args[0]):
                    seen.sim(f"stick r 0 {1 if command == 'up' else -1}")
                    seen.beat(.16)
                    seen.sim("stick r 0 0")
                    seen.beat(.18)
            elif command == "click":
                try:
                    seen.sim("trigger r 1")
                    seen.beat(.18)
                finally:
                    seen.sim("trigger r 0")
            elif command == "accept":
                seen.sim("btn a press 150")
            seen.beat(.4)
        self.evidence.update(problem_marked=mark_count(seen.said()) > marks, report_created=bool(zip_reports(self.home) - existing))
        saves.write_atomic(request, json.dumps(dict(finished=True, marked=self.evidence["problem_marked"],
                           zip_created=self.evidence["report_created"])))
        seen.expect("the players' panel marked a problem", self.evidence["problem_marked"])
        seen.expect("the players' panel saved a local ZIP", self.evidence["report_created"])

    def finish(self, seen, closed):
        self.evidence.update(fit_unchanged=ordinary(self.fit, 1 << 20) and saves.digest(self.fit) == self.fit_digest,
                             game_closed_normally=closed == "exited after close request" and seen.child.returncode == 0)
        seen.expect("the copied fit stayed unchanged", self.evidence["fit_unchanged"])
        if self.mode == "measure-close":
            seen.expect("the game closed normally while showing 100%", self.evidence["game_closed_normally"] and
                        self.evidence.get("before_interrupt_percent") == 100)
            last = self.sample()
            self.evidence["last_history_percent"] = percentage(last, "eye_percent")
            self.evidence["last_history_permanent_percent"] = percentage(last, "render_scale_percent")
        try:
            if not ordinary(self.marker, 1):
                raise machine.Failed("the recording request does not have the expected file shape")
            marker = self.marker.read_bytes()
        except FileNotFoundError:
            marker = None
        expected_marker = b"2" if self.mode in ("record-on", "record-again") else None
        seen.expect("the copy retained only the expected recording request", marker == expected_marker)
        files = history_files(self.home)
        new = [path for path in files if path.name not in self.prior]
        self.evidence.update(new_parts=len(new), old_sha256=sorted(self.prior.values()))
        seen.expect("the recording wrote the expected number of new parts", not new if self.mode == "record-off" else bool(new))
        if self.prior:
            preserved = all((self.home / name).is_file() and saves.digest(self.home / name) == digest for name, digest in self.prior.items())
            self.evidence["old_parts_unchanged"] = preserved
            seen.expect("the prior recording parts kept their hashes", preserved)

    def write_evidence(self, seen):
        saves.write_atomic(seen.run / "player-check.json", json.dumps(self.evidence, indent=2))
