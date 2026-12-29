"""Private images and telemetry for one attended first-person camera trial."""
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import time

import game
import machine
import runner
import saves


def owner(settings, pid, *, steam=True):
    """Only first/open publish their child, after preparing a fresh private profile."""
    lab = Path(settings["lab_dir"])
    try:
        active = json.loads((lab / "active.json").read_text(encoding="utf-8"))
        child = active["child"]
        if (pid is None or child["pid"] != pid or type(child["first"]) is not bool
                or type(child["created"]) is not int or child["created"] <= 0
                or not re.fullmatch(r"[0-9]{8}-[0-9]{6}", child["run"])
                or not math.isfinite(child["until"]) or time.monotonic() >= child["until"]
                or (lab / "close").exists()):
            raise machine.Failed("no matching attended session for camera evidence")
        standing = active.get("standing") is True  # the owner's session, opened on Marco's standing permission
        runner.allowed(settings, active, first=child["first"], interactive=not (child["first"] or standing),
                       serve=standing)
    except (OSError, ValueError, KeyError, TypeError) as problem:
        raise machine.Failed("camera evidence needs a running first or open session") from problem
    run = lab / "evidence/game" / child["run"]
    if steam:
        profile = {"USERPROFILE": str(run / "profile")}
        runner.verify_steam(runner.private_log(profile, machine.game_record()))
    return run, child


def image_info(path):
    """The native encoder publishes a complete file by rename. Reject missing or truncated output."""
    with path.open("rb") as image:
        header = image.read(24)
        if not header.startswith(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR") or len(header) != 24:
            raise game.NoGame("invalid PNG header")
        width, height = struct.unpack(">II", header[16:])
        image.seek(-12, 2)
        if not width or not height or image.read() != b"\0\0\0\0IEND\xaeB\x60\x82":
            raise game.NoGame("incomplete PNG")
    return dict(file=path.name, width=width, height=height)


def collect(trial, pid, seconds, run, capture, guard=None):
    """Keep the technical result separate from the visual judgement, even after a partial trial."""
    folder = Path(tempfile.mkdtemp(prefix="camera-", dir=run))
    images = {}

    def take(phase):
        path = folder / (phase + ".png")
        try:
            identity = capture(path)
            images[phase] = {**image_info(path), **(identity or {})}
        except subprocess.TimeoutExpired:
            raise game.NoGame("window capture timed out") from None
        except (OSError, machine.Failed) as problem:
            raise game.NoGame(str(problem)) from None

    def save(result):
        result.update(evidence=str(folder), images=images, seconds=int(seconds), visual="requires observation")
        # A worker can finish after the force flag was cleared. Never present that as an active view.
        middle = folder / "during.png"
        if not result.get("during_confirmed") and middle.is_file():
            images.pop("during", None)
            result["unconfirmed"] = middle.rename(folder / "during-unconfirmed.png").name
        if result["ok"] and list(images) != ["before", "during", "after"]:
            result.update(ok=False, why="incomplete camera evidence")
        # Hash only after the trial, outside the interval with the camera on.
        for item in images.values():
            item["sha256"] = saves.digest(folder / item["file"])
        if len(images) == 3:
            result["same_size"] = len({(v["width"], v["height"]) for v in images.values()}) == 1
            result["identical"] = len({v["sha256"] for v in images.values()}) == 1
        saves.write_atomic(folder / "camera.json", json.dumps(result, indent=2))
        return result

    try:
        result = trial(pid, seconds, capture=take, guard=guard)
    except KeyboardInterrupt as interrupt:
        save(getattr(interrupt, "camera_result", dict(ok=False, pid=pid, why="interrupted")))
        raise
    except game.NoGame as problem:
        result = dict(ok=False, pid=pid, why=str(problem))
    return save(result)


def record(trial, pid, seconds):
    if seconds not in {str(i) for i in range(1, 11)} or pid is None:
        raise machine.Failed("camera evidence needs 1 to 10 seconds and an explicit --pid")
    settings = machine.local_settings()
    if not settings.get("lab_dir"):
        raise machine.Failed("set lab_dir first")
    helper = machine.build_dir(machine.ROOT, settings) / "dev/camera_window.exe"
    if not helper.is_file():
        raise machine.Failed("build the camera window helper before the session")
    run, child = owner(settings, pid)

    def check_time():
        if child["until"] - time.monotonic() <= int(seconds):
            raise machine.Failed("not enough session time left for the requested walk")

    check_time()
    window, last_frame = 0, 0
    enabling = True

    def guard():
        nonlocal enabling
        try:
            if owner(settings, pid, steam=enabling) != (run, child):
                raise game.NoGame("the camera session changed")
            if enabling:
                check_time()
                enabling = False
        except (machine.Failed, OSError) as problem:
            raise game.NoGame(str(problem)) from None

    def capture(path):
        nonlocal window, last_frame
        if owner(settings, pid) != (run, child):
            raise game.NoGame("the camera session changed")
        args = [helper, str(pid), str(child["created"]), str(window), path]
        answer = subprocess.run(args, capture_output=True,
                                text=True, errors="replace", timeout=4, creationflags=subprocess.CREATE_NO_WINDOW)
        if answer.returncode:
            raise game.NoGame(answer.stderr.strip() or "window capture failed")
        if owner(settings, pid) != (run, child):
            raise game.NoGame("the camera session ended during capture")
        try:
            meta = json.loads(answer.stdout)
            hwnd, frame = meta["hwnd"], meta["frame_100ns"]
        except (ValueError, KeyError, TypeError):
            raise game.NoGame("missing capture identity") from None
        if type(hwnd) is not int or hwnd <= 0 or window and hwnd != window:
            raise game.NoGame("the target window changed")
        if type(frame) is not int or frame <= last_frame:
            raise game.NoGame("capture is not a fresh frame")
        window, last_frame = hwnd, frame
        return dict(hwnd=hwnd, frame_100ns=frame)

    try:
        with machine.exclusive(run / "camera.lock", timeout=0):
            return collect(trial, pid, seconds, run, capture, guard)
    except OSError as problem:
        raise machine.Failed(f"cannot save camera evidence: {problem}") from problem
