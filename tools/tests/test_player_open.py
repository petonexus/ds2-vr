"""What the opening with the players' DLL concludes from the log and the simulated headset, without a game."""
import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import player_open


class Child:
    returncode = None

    def poll(self):
        return self.returncode


class Clock:
    """Time that only passes while the visit waits; `events` write to the log at their second."""

    def __init__(self, log, events):
        self.now, self.log, self.events = 0.0, log, sorted(events)

    def sleep(self, seconds):
        self.now += seconds
        while self.events and self.events[0][0] <= self.now:
            with self.log.open("a", encoding="utf-8") as out:
                out.write(self.events.pop(0)[1] + "\n")


class PlayerOpen(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)

    def test_trim_only_shader_caches_after_a_verified_player_close(self):
        def fixture(root):
            for name in ("D3DSCache/part.dd", "NVIDIA/DXCache/part.dd", "NVIDIA/other.dd", "ds2vr/headset.jsonl", "ds2vr/fit.json"):
                path = root / "profile/AppData/Local" / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"evidence")
            return root / "profile/AppData/Local"

        run = self.root / "evidence/game/20261226-110011"
        home = fixture(run)
        outside = self.root / "20261226-110011"
        other = fixture(outside)
        good = dict(installation="same", graphics="same", saves="same")
        (outside / "audit.json").write_text(json.dumps(good))
        player_open.trim_caches(self.root, outside)
        self.assertTrue((other / "D3DSCache/part.dd").exists())
        player_open.trim_caches(self.root, run)
        (run / "audit.json").write_text(json.dumps(good | {"installation": "different"}))
        player_open.trim_caches(self.root, run)
        self.assertTrue((home / "D3DSCache/part.dd").exists())
        (run / "audit.json").write_text(json.dumps(good))
        player_open.trim_caches(self.root, run)
        self.assertEqual(sorted(p.relative_to(home).as_posix() for p in home.rglob("*") if p.is_file()),
                         ["NVIDIA/other.dd", "ds2vr/fit.json", "ds2vr/headset.jsonl"])

    @contextlib.contextmanager
    def visit(self, *events):
        log = self.root / "ds2vr.log"
        clock = Clock(log, events)
        seen = player_open.Visit(Child(), self.root, log, lambda: None, None, clock.sleep)
        seen.sent = []
        seen.sim = lambda *lines: seen.sent.append((clock.now, lines))
        with mock.patch.object(player_open.time, "monotonic", lambda: clock.now), contextlib.redirect_stdout(io.StringIO()):
            yield seen

    def test_a_guide_that_comes_back_in_the_second_start_fails(self):
        for guide, ok in (((9, "VR: panel opened"),), False), ((), True):
            with self.subTest(ok=ok), self.visit((3, "VR is screen"), *guide) as seen:
                seen.start(True)
                self.assertEqual(seen.checks[-1]["ok"], ok, seen.checks)
            (self.root / "ds2vr.log").unlink()

    def test_the_world_counts_only_when_the_eyes_stay(self):
        with self.visit((20, "VR is eyes"), (26, "VR is screen"), (60, "VR is eyes")) as seen:
            seen.enter()
        self.assertTrue(seen.checks[-1]["ok"])
        self.assertIn("72 s", seen.checks[-1]["detail"], "not the first time, which a notice of the game ended")
        buttons = [(at, lines[0].split()[1]) for at, lines in seen.sent]
        self.assertEqual({button for at, button in buttons if at < player_open.TITLE}, {"a"}, "the title gets nothing else")
        self.assertIn("b", {button for _, button in buttons})
        self.assertFalse([at for at, _ in buttons if 20.5 < at < 26 or at > 60.5], "nothing is pressed in the world")

    def test_a_world_that_never_comes_is_said(self):
        with self.visit((3, "VR is screen")) as seen, self.assertRaisesRegex(machine.Failed, "was not reached.*screen"):
            seen.enter()

    def test_a_game_that_ends_is_said_at_once(self):
        with self.visit() as seen, self.assertRaisesRegex(machine.Failed, "the game ended with 3"):
            seen.child.returncode = 3
            seen.start(False)

    def test_an_eye_without_a_picture_fails(self):
        record = {"layers": [{"type": "projection"}], "layerCount": 1}
        for verdict, layers, ok in (("passed", record, [True, True]), ("failed", record, [True, False]),
                                    ("passed", {"layers": [{"type": "quad"}]}, [False, True])):
            with self.subTest(verdict=verdict, ok=ok), self.visit() as seen, \
                    mock.patch.object(player_open.trial, "judge_one", return_value={"verdict": verdict, "why": "x"}):
                seen.picture = lambda name: (Path("l"), Path("r"), layers)
                seen.world()
                self.assertEqual([row["ok"] for row in seen.checks], ok * 2)

    def test_the_made_pictures_are_counted_between_two_lines(self):
        line = "generated frames: pairs {}, made {}, plain {}"
        slow = [(30, line.format(900, 100, 900)), (60, line.format(1800, 1000, 1800))]  # the card makes ready
        for last, ok in (((2700, 2800, 2700), True), ((2700, 1900, 3600), False), ((1800, 1000, 1800), False)):
            with self.subTest(last=last), self.visit(*slow, (90, line.format(*last))) as seen:
                seen.log.write_text("Native Framegen requested\n")
                seen.made()
                self.assertEqual([row["ok"] for row in seen.checks], [True, ok], seen.checks)
                self.assertGreater(len({lines for _, lines in seen.sent}), 1, "the head turns back and forth")
            (self.root / "ds2vr.log").unlink()
        with self.visit() as seen, self.assertRaisesRegex(machine.Failed, "did not count"):
            seen.log.write_text("")
            seen.made()
        self.assertFalse(seen.checks[0]["ok"], "a start without them is said")

    def test_a_fault_in_the_log_fails(self):
        for line, ok in (("DS2VR is running", True), ("DS2VR is running\nthe mod faulted", False), ("", False),
                         ("DS2VR is running\nVR is failed: x\nVR is screen", False)):
            with self.subTest(line=line), self.visit() as seen:
                (self.root / "ds2vr.log").write_text(line, encoding="utf-8")
                seen.end()
                self.assertEqual(all(row["ok"] for row in seen.checks), ok)

    def test_a_game_of_marcos_ends_the_visit(self):
        record = {"game": {"steam_app": 321, "processes": ["DS2.exe"]}}
        child = mock.Mock(pid=7)
        for app, pids, says in ((0, [7], None), (321, [7], None), (570, [7], "another game"), (321, [7, 8], "not ours")):
            with self.subTest(app=app, pids=pids), mock.patch.object(machine, "steam_app", return_value=app), \
                    mock.patch.object(machine, "pids", return_value=pids):
                if says:
                    self.assertRaisesRegex(machine.Failed, says, player_open.alone, record, child)
                else:
                    player_open.alone(record, child)

    def test_it_opens_nothing_without_a_window(self):
        settings = {"lab_dir": str(self.root), "game_dir": str(self.root), "screen_lock": str(self.root / "screen")}
        with mock.patch.object(player_open.subprocess, "Popen") as start, self.assertRaisesRegex(machine.Failed, "no window from Marco"):
            player_open.session(settings)
        start.assert_not_called()


if __name__ == "__main__":
    unittest.main()
