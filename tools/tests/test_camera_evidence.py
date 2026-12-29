"""An attended trial must never use another window or ask the game to launch."""
import contextlib
import io
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from commands import game as command
import game
import machine
import runner


def png(pixel):
    def chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))
    header = struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", zlib.compress(bytes([0, pixel, 25, 65]))) + chunk(b"IEND", b""))


class CameraEvidence(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.lab = Path(temp.name)
        self.settings = {"lab_dir": str(self.lab), "screen_lock": str(self.lab / "screen")}
        self.run = self.lab / "evidence/game/20261216-120000"
        self.log = self.run / "profile/Documents/private/private.log"
        self.log.parent.mkdir(parents=True)
        self.log.write_text("[Steam] Successfully initialized.")
        self.helper = machine.build_dir(machine.ROOT, self.settings) / "dev/camera_window.exe"
        self.helper.parent.mkdir(parents=True)
        self.helper.touch()
        self.active = self.lab / "active.json"
        self.session = dict(pid=42, created=56789, first=True, run=self.run.name, until=time.monotonic() + 90)
        self.approval = dict(words="test", end=time.time() + 90, child=self.session)
        self.active.write_text(json.dumps(self.approval))
        self.observed, self.writes, self.flag, self.frames = [], [], 0, 9
        self.problem = None

    def talk(self, words, pid, **options):
        self.assertEqual(pid, 42)
        if "before_write" in options:
            options["before_write"]()
        if words == ["status"]:
            self.frames += 1
            return dict(ok=True, running=True, version=1, frames=self.frames)
        self.assertEqual(words[:2], ["call", "camera"])
        if len(words) > 2:
            self.flag = int(words[2])
            self.writes.append(self.flag)
        return dict(ok=True, value=self.flag)

    def shot(self, args, **options):
        self.assertEqual(list(map(str, args[:3])), [str(self.helper), "42", "56789"])
        path = Path(args[4])
        self.assertEqual(args[3], "0" if path.stem == "before" else "23")
        self.assertTrue(path.is_relative_to(self.run))
        self.observed.append((path.stem, self.flag))
        self.assertGreater(options["timeout"], 0)
        if self.problem:
            answer = self.problem(path)
        else:
            path.write_bytes(png(self.flag))
            answer = subprocess.CompletedProcess(args, 0, stderr="")
        if answer.stdout is None:
            answer.stdout = json.dumps(dict(hwnd=23, frame_100ns=len(self.observed)))
        return answer

    def trial(self, pid=42):
        record = {"game": {"save_dir": "private", "steam_app": 123}}
        output = io.StringIO()
        with (patch.object(machine, "local_settings", return_value=self.settings),
              patch.object(machine, "game_record", return_value=record),
              patch.object(game, "choose", return_value=pid),
              patch.object(game, "ask", self.talk),
              patch.object(subprocess, "run", self.shot),
              patch.object(time, "sleep"), contextlib.redirect_stdout(output)):
            code = command.run("camera", "5", "--evidence", "--pid", str(pid))
        answer = json.loads(output.getvalue())
        self.assertEqual(code, 0 if answer["ok"] else 1)
        return answer

    def test_captures_at_the_correct_flags_and_keeps_a_distinct_record_for_each_trial(self):
        first = self.trial()
        self.assertTrue(first["ok"] and first["restored"], first)
        self.assertEqual(self.observed, [("before", 0), ("during", 1), ("after", 0)])
        self.assertEqual(self.writes, [1, 0])
        folder = Path(first["evidence"])
        self.assertEqual(json.loads((folder / "camera.json").read_text()), first)
        self.assertNotEqual(first["images"]["during"]["sha256"], first["images"]["before"]["sha256"])
        self.assertEqual(first["images"]["after"]["sha256"], first["images"]["before"]["sha256"])
        self.assertEqual(first["images"]["before"]["width"], 1)
        self.assertEqual(first["images"]["before"]["hwnd"], 23)
        self.assertEqual(first["images"]["during"]["frame_100ns"], 2)
        self.assertTrue(first["trace"])
        self.assertNotEqual(self.trial()["evidence"], first["evidence"])

    def test_refuses_a_different_pid_expired_session_closing_owner_or_missing_steam_confirmation(self):
        for change in ({"pid": 43}, {"until": 1}, {"run": "../elsewhere"}, {"created": 0}):
            self.active.write_text(json.dumps(dict(self.approval, child=dict(self.session, **change))))
            with self.assertRaises(machine.Failed):
                self.trial()
        self.active.write_text(json.dumps(self.approval))
        stop = self.lab / "close"
        stop.touch()
        with self.assertRaises(machine.Failed):
            self.trial()
        stop.unlink()
        self.log.write_text("[Steam] Restarting.")
        with self.assertRaises(machine.Failed):
            self.trial()
        self.active.unlink()
        with self.assertRaises(machine.Failed):
            self.trial()
        self.assertFalse(self.observed or self.writes)

    def test_the_owners_session_is_accepted_while_marco_s_standing_permission_stands(self):
        runner.standing(self.lab, "Marco's words")
        record = {**machine.standing(self.lab), "standing": True, "owner": {"pid": 1, "created": 2}, "run": self.run.name}
        child = dict(self.session, first=False, until=time.monotonic() + 90)
        self.active.write_text(json.dumps(dict(record, child=child)))
        self.assertTrue(self.trial()["ok"])
        (self.lab / "screen").write_text("MARCO 9999999999")  # his reservation does not stop it
        self.assertTrue(self.trial()["ok"])
        (self.lab / "screen").write_text("SOMEONE 9999999999")
        with self.assertRaises(machine.Failed):
            self.trial()
        (self.lab / "screen").unlink()
        for change in ({"first": True}, {"pid": 43}):  # a first-run child is not served; another process is not ours
            self.active.write_text(json.dumps(dict(record, child=dict(child, **change))))
            with self.assertRaises(machine.Failed):
                self.trial()
        self.active.write_text(json.dumps(dict(record, words="somebody else's", child=child)))
        with self.assertRaises(machine.Failed):
            self.trial()
        self.active.write_text(json.dumps(dict(record, child=child)))
        (self.lab / "standing.json").unlink()
        with self.assertRaises(machine.Failed):
            self.trial()
        self.assertEqual(self.writes, [1, 0, 1, 0])  # only the two accepted trials touched the flag

    def test_only_one_window_with_new_frames_is_accepted(self):
        for failure in ("window", "frame"):
            with self.subTest(failure=failure):
                self.writes.clear()
                self.observed.clear()
                def replace(path):
                    path.write_bytes(png(self.flag))
                    hwnd = 24 if path.stem == "during" and failure == "window" else 23
                    frame = 1 if failure == "frame" else len(self.observed)
                    return subprocess.CompletedProcess([], 0, stdout=json.dumps(dict(hwnd=hwnd, frame_100ns=frame)))
                self.problem = replace
                result = self.trial()
                self.assertFalse(result["ok"], result)
                self.assertTrue(result["restored"])
                self.assertEqual(self.writes, [1, 0])
                self.assertIn("during", result["why"])

    def test_closing_after_the_last_precheck_blocks_enable(self):
        talk = self.talk
        def closing(words, pid, **options):
            answer = talk(words, pid, **options)
            if words == ["status"] and self.observed and not self.writes:
                (self.lab / "close").touch()
            return answer
        self.talk = closing
        answer = self.trial()
        self.assertFalse(answer["ok"], answer)
        self.assertFalse(self.writes)

    def test_session_can_close_while_connecting_to_the_setter(self):
        talk = self.talk
        def close_pipe(words, pid, **options):
            if words[:3] == ["call", "camera", "1"]:
                (self.lab / "close").touch()
            return talk(words, pid, **options)
        self.talk = close_pipe
        result = self.trial()
        self.assertFalse(result["ok"], result)
        self.assertEqual(self.writes, [])

    def test_unconfirmed_middle_picture_is_not_presented_as_a_valid_phase(self):
        def late(pid, seconds, capture, **kwargs):
            capture("before")
            capture("during")
            return dict(pid=pid, ok=False, restored=True, why="missed deadline")
        with patch.object(command, "camera", late):
            answer = self.trial()
        self.assertEqual(list(answer["images"]), ["before"])
        folder = Path(answer["evidence"])
        self.assertFalse((folder / "during.png").exists())
        self.assertTrue((folder / "during-unconfirmed.png").is_file())

    def test_missing_frame_identity_refuses_before_writing(self):
        def invalid(path):
            path.write_bytes(png(0))
            return subprocess.CompletedProcess([], 0, stdout="{}")
        self.problem = invalid
        self.assertFalse(self.trial()["ok"])
        self.assertFalse(self.writes)

    def test_missing_or_partial_png_prevents_enable(self):
        def partial(path):
            path.write_bytes(b"\x89PNG\r\n\x1a\n")
            return subprocess.CompletedProcess([], 0)
        self.problem = partial
        self.assertFalse(self.trial()["ok"])
        self.assertFalse(self.writes)

    def test_timeout_midway_restores_and_leaves_partial_evidence(self):
        def timeout(path):
            if path.stem == "during":
                raise subprocess.TimeoutExpired("capture", 3)
            path.write_bytes(png(0))
            return subprocess.CompletedProcess([], 0)
        self.problem = timeout
        result = self.trial()
        self.assertFalse(result["ok"])
        self.assertTrue(result["restored"])
        self.assertEqual(self.writes, [1, 0])
        self.assertIn("during", result["why"])
        self.assertEqual(list(result["images"]), ["before"])
        self.assertTrue((Path(result["evidence"]) / "camera.json").exists())

    def test_interrupt_preserves_telemetry_and_the_result_of_cleanup(self):
        def interrupt(path):
            if path.stem == "during":
                raise KeyboardInterrupt
            path.write_bytes(png(0))
            return subprocess.CompletedProcess([], 0)
        self.problem = interrupt
        with self.assertRaises(KeyboardInterrupt):
            self.trial()
        result = json.loads(next(self.run.glob("camera-*/camera.json")).read_text())
        self.assertFalse(result["ok"])
        self.assertTrue(result["restored"])
        self.assertEqual(list(result["images"]), ["before"])
        self.assertEqual(result["trace"][-1]["phase"], "restore")

    def test_no_time_left_for_the_trial_refuses_without_a_write(self):
        self.session["until"] = time.monotonic() + 1
        self.active.write_text(json.dumps(self.approval))
        with self.assertRaises(machine.Failed):
            self.trial()
        self.assertFalse(self.observed or self.writes)

    def test_ownership_lost_while_capturing_never_enables(self):
        def stop(path):
            path.write_bytes(png(0))
            self.active.unlink()
            return subprocess.CompletedProcess([], 0)
        self.problem = stop
        self.assertFalse(self.trial()["ok"])
        self.assertFalse(self.writes)
