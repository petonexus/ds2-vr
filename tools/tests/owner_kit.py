"""What the owner tests share: a temporary lab, a fake desktop, and the game's process as the owner holds it."""
import os
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import machine
import owner
import runner

APP = 3280350


class FakeWindows:
    def __init__(self):
        self.front_now, self.owners, self.gone, self.given, self.quiet_for = 0, {}, set(), [], 10**6

    def idle(self):
        return self.quiet_for  # milliseconds since the mouse last moved

    def front(self):
        return self.front_now

    def owner(self, hwnd):
        return self.owners[hwnd]

    def exists(self, hwnd):
        return hwnd not in self.gone

    def give(self, hwnd):
        self.given.append(hwnd)
        self.front_now = hwnd


class Child:
    """The game's process as the owner holds it: still running until it is given an exit code."""

    def __init__(self, pid=42, code=None):
        self.pid, self.returncode, self.ended = pid, code, False

    def poll(self):
        return self.returncode

    def terminate(self):
        self.ended, self.returncode = True, 1

    def wait(self, timeout=None):
        return self.returncode


class Fixture(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        base = Path(temp.name).resolve()
        self.lab, self.lock = base / "lab", base / "screen"
        self.lab.mkdir()
        self.settings = {"lab_dir": str(self.lab), "screen_lock": str(self.lock), "game_dir": str(base / "game")}
        runner.standing(self.lab, "Marco's words")
        self.app, self.programs, self.said, self.windows = 0, [], [], FakeWindows()
        self.files = {}  # {number: the program's file}, for the ones Windows lets us read
        for name, value in (("steam_app", lambda: self.app), ("pids", lambda names: list(self.programs)),
                            ("program", self.files.get)):
            patcher = patch.object(machine, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        patcher = patch.object(owner, "say", self.said.append)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.where = {"commit": "abc1234", "checkout": str(machine.ROOT)}
        patcher = patch.object(owner, "source_of", lambda root: dict(self.where))
        patcher.start()
        self.addCleanup(patcher.stop)

    def make(self, scene=None):
        made = owner.Owner(self.settings, scene)
        made.focus = owner.Focus(self.windows)
        made.source = dict(self.where)
        made.marker = {**machine.standing(self.lab), "standing": True, "owner": {"pid": os.getpid(), "created": 1}}
        (self.lab / "session.used").touch()
        return made

    def ago(self, name, seconds):
        old = time.time() - seconds
        os.utime(self.lab / name, (old, old))
