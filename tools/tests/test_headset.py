"""A session in the headset: only with a window for it, with this PC's own runtime, and VR as soon as the headset is there."""
import contextlib
import io
import json
import sys
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import game
import machine
import runner
import scenes


class Headset(unittest.TestCase):
    def test_marked_sample_reaches_the_offline_handoff_with_the_requested_build(self):
        import bench_data
        import bench_log
        lab = self.run_dir.parents[2]
        path = self.run_dir / "profile/AppData/Local/ds2vr/checklist.json"
        path.parent.mkdir(parents=True)
        path.write_text('{"title":"test","items":[{"id":"jump","text":"Jump","mark":"ok"}]}')
        wearing = runner.Wearing("slope", self.run_dir, lambda: None, SimpleNamespace(pid=7), requested_dll="d"*64)
        wearing.there = True
        path.write_text('{"title":"test","items":[{"id":"jump","text":"Jump","mark":"not ok"}]}')
        with mock.patch.object(wearing, "ask", return_value={"state": "eyes", "panel": True}), \
                mock.patch.object(runner.ofxr, "card", return_value={}), mock.patch.object(runner.ofxr, "rates", return_value=None), \
                contextlib.redirect_stdout(io.StringIO()):
            wearing.observe({"running": True, "frames": 1, "version": 3, "faults": 0})
        session = bench_log.handoff(lab)["latest_headset"]
        self.assertEqual((session["checkout"], session["requested_dll_sha256"]), (machine.ROOT.name, "d"*64))
        self.assertEqual(session["marks"], {"jump": [0]})
        sample, = bench_data.incident(lab, self.run_dir.name, mark="jump")["samples"]
        self.assertEqual((sample["version"], sample["panel"]), (3, True))

    def test_checklist_marks_are_timed_from_changes_only_and_torn_writes_are_ignored(self):
        path = self.run_dir / "profile/AppData/Local/ds2vr/checklist.json"
        path.parent.mkdir(parents=True)

        def mark(value):
            path.write_text(json.dumps({"title": "trial", "items": [{"id": "jump", "text": "Jump", "mark": value}]}))

        mark("not ok")
        wearing = runner.Wearing("slope", self.run_dir, lambda: None, SimpleNamespace(pid=7))
        wearing.there = True
        with mock.patch.object(wearing, "ask", return_value={"state": "eyes"}), \
                mock.patch.object(runner.ofxr, "card", return_value={}), mock.patch.object(runner.ofxr, "rates", return_value=None), \
                contextlib.redirect_stdout(io.StringIO()):
            for change in ("not ok", None, "torn", "not ok", "not ok"):
                if change == "torn":
                    path.write_text("{")
                else:
                    mark(change)
                wearing.looked = 0
                wearing.observe({"running": True, "frames": 1, "version": 1, "faults": 0})
            self.assertEqual(wearing.ask.call_count, 5)
        samples = [json.loads(line) for line in (self.run_dir / "headset.jsonl").read_text().splitlines()]
        self.assertEqual([s.get("incidents", []) for s in samples], [[], [], [], ["jump"], []])
        self.assertEqual(samples[-1]["start_scene"], "slope")

    def test_the_telemetry_belongs_to_the_child(self):
        wearing = runner.Wearing(None, self.run_dir, lambda: None, SimpleNamespace(pid=7))
        wearing.there = True
        with mock.patch.object(wearing, "ask", return_value={"state": "eyes"}), \
                mock.patch.object(runner.ofxr, "card", return_value=None), \
                mock.patch.object(runner.ofxr, "rates", return_value=None) as rates:
            wearing.observe({"running": True, "frames": 1, "version": 1, "faults": 0})
        rates.assert_called_once_with(pid=7, since=wearing.since)
        self.assertIsNone(json.loads((self.run_dir / "headset.jsonl").read_text())["ofxr"])

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.run_dir = Path(temp.name) / "evidence/game/20260101-000000"
        self.run_dir.mkdir(parents=True)

    def test_the_game_gets_the_runtime_of_this_pc_and_its_sound_but_only_the_virtual_controller(self):
        # Clearing the native Windows environment during teardown drops inherited empty values (including Git's).
        with mock.patch.object(runner.os, "environ", {**runner.os.environ, "LOCALAPPDATA": "real"}):
            env = runner.wear(self.run_dir, {"PATH": "p", "XR_RUNTIME_JSON": "sim.json", "xrsim_dir": "there", "LOCALAPPDATA": "l"})
        self.assertEqual(env, {"PATH": "p", "LOCALAPPDATA": "l", "OFXR_BRIDGE_PROFILE_DIR": str(Path("real") / "ofxr-bridge"),
                               "DS2VR_HEADSET": str(self.run_dir.resolve()), runner.QUIET: "1"})

    def test_a_window_for_the_headset_opens_nothing_else_and_nothing_else_opens_the_headset(self):
        for window, headset in (({"headset": True}, False), ({}, True)):
            with self.subTest(window), mock.patch.object(runner, "allowed", return_value={"words": "w", "end": time.time() + 60} | window):
                with self.assertRaisesRegex(machine.Failed, "a window for the headset"):
                    runner.attended({}, dual=True, native=True, headset=headset)

    @mock.patch.object(runner.ofxr, "card", lambda pid: None)
    @mock.patch.object(runner.ofxr, "rates", lambda **_: None)
    def test_it_enters_goes_to_the_scene_and_keeps_asking_for_vr_until_the_headset_is_there(self):
        asked, states = [], [{"state": "off"}, {"state": "failed", "why": "no headset"}, {"state": "eyes"}]

        def ask(words, pid, **_):
            asked.append(words)
            return dict(states.pop(0)) if words == ["vr", "status"] else {"ok": True, "state": "waiting"}

        child = SimpleNamespace(pid=7, poll=lambda: None)
        wearing = runner.Wearing("slope", self.run_dir, lambda: None, child)
        with mock.patch.object(game, "ask", ask), mock.patch.object(scenes, "enter") as enter, \
                mock.patch.object(scenes, "travel") as travel, mock.patch.object(scenes, "load", return_value="the slope"), \
                contextlib.redirect_stdout(io.StringIO()) as said:
            self.assertFalse(wearing.observe({"running": False, "frames": 0, "version": 1, "faults": 0}))
            status = {"running": True, "frames": 9, "version": 1, "faults": 0}
            self.assertTrue(wearing.observe(status))  # a long job of its own is no stall
            self.assertEqual((enter.call_count, travel.call_args.args[0], asked), (1, "the slope", []))
            name = Path(machine.game_record()["game"]["save_dir"]).name
            self.assertEqual(travel.call_args.args[1], self.run_dir / "profile/Documents" / name)  # counted in this opening's copy
            for _ in range(3):
                wearing.looked = 0
                wearing.observe(status)
            wearing.observe(status)  # too soon to look again
        self.assertEqual(asked, [["vr", "status"], ["vr", "on"], ["vr", "status"], ["vr", "on"], ["vr", "status"]])
        self.assertIn("no headset", said.getvalue())
        self.assertEqual([json.loads(line)["state"] for line in (self.run_dir / "headset.jsonl").read_text().splitlines()],
                         ["waiting", "waiting", "eyes"])

    def test_a_scene_it_cannot_reach_leaves_him_in_the_game_where_it_opened(self):
        wearing = runner.Wearing("slope", self.run_dir, lambda: None, SimpleNamespace(pid=7, poll=lambda: None))
        with mock.patch.object(scenes, "enter"), mock.patch.object(scenes, "load"), mock.patch.object(scenes, "leave") as leave, \
                mock.patch.object(scenes, "travel", side_effect=machine.Failed("the wheel")), \
                contextlib.redirect_stdout(io.StringIO()) as said:
            self.assertTrue(wearing.observe({"running": True, "frames": 9, "version": 1, "faults": 0}))
        self.assertTrue(wearing.there)
        leave.assert_called_once()
        self.assertIn("staying where the game opened", said.getvalue())


if __name__ == "__main__":
    unittest.main()
