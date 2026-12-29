"""Exercise the client against local byte pipes, without a game or desktop."""
import _winapi
import os
import sys
import threading
import unittest
import uuid
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import game


class Pipe(unittest.TestCase):
    def serve(self, pid, reply=b'{"ok":true}\n', delay=0):
        prefix = "ds2vr-test-" + uuid.uuid4().hex + "-"
        self.enterContext(mock.patch.object(game, "PREFIX", prefix))
        handle = _winapi.CreateNamedPipe(game.PIPES + prefix + str(pid), _winapi.PIPE_ACCESS_DUPLEX,
                                        _winapi.PIPE_WAIT, 1, 4096, 4096, 0, 0)
        self.addCleanup(_winapi.CloseHandle, handle)
        release = threading.Event()
        received = []

        def serve():
            try:
                try:
                    _winapi.ConnectNamedPipe(handle)
                except OSError as error:
                    if error.winerror != _winapi.ERROR_PIPE_CONNECTED:
                        raise
                request, _ = _winapi.ReadFile(handle, 4096)
                received.append(request)
                if not release.wait(delay):
                    _winapi.WriteFile(handle, reply)
                    release.wait(2)  # Keep data available until the client has read it.
            except BrokenPipeError:
                pass  # An expired deadline or mismatched PID can close the connection.

        worker = threading.Thread(target=serve, daemon=True)
        worker.start()

        def finish():
            release.set()
            worker.join(2)
            self.assertFalse(worker.is_alive(), "pipe server did not close")

        self.addCleanup(finish)
        return received

    def test_camera_viewpoint_and_status_have_bounded_replies(self):
        for command in (["call", "camera", "1", "0.25"], ["viewpoint", "end"], ["status"]):
            with self.subTest(command=command):
                received = self.serve(os.getpid(), delay=0.40)
                with self.assertRaisesRegex(game.NoGame, "timed out"):
                    game.ask(command, os.getpid(), patience=0.10)
                self.assertEqual(received, [(" ".join(command) + "\n").encode()])

    def test_watch_can_still_reply_after_connection_patience(self):
        received = self.serve(os.getpid(), delay=0.25)
        self.assertEqual(game.ask(["watch", "42"], os.getpid(), patience=0.10), {"ok": True})
        self.assertEqual(received, [b"watch 42\n"])

    def test_a_list_made_between_two_pipes_does_not_lose_the_game(self):
        with mock.patch.object(game, "running", side_effect=[[], [], [7]]):
            self.assertEqual(game.choose(7), 7)
        with mock.patch.object(game, "running", return_value=[8]), mock.patch.object(game, "GAP", .05):
            with self.assertRaisesRegex(game.NoGame, "process 7"):
                game.choose(7)

    def test_pipe_name_is_not_proof_of_server_pid(self):
        fake_pid = os.getpid() + 1
        received = self.serve(fake_pid)
        with self.assertRaisesRegex(game.NoGame, "server PID"):
            game.ask(["status"], fake_pid)
        self.assertEqual(received, [])

    def test_bad_reply_uses_the_game_error(self):
        self.serve(os.getpid(), reply=b"invalid JSON\n")
        with self.assertRaisesRegex(game.NoGame, "invalid reply"):
            game.ask(["status"], os.getpid())

    def test_cancel_while_connecting_prevents_the_write(self):
        pipe = mock.MagicMock()
        pipe.__enter__.return_value = pipe

        def cancelled():
            raise game.NoGame("owner closed")

        with (mock.patch.object(game, "choose", return_value=42),
              mock.patch.object(game, "_connect", return_value=pipe),
              mock.patch.object(game, "_server_pid", return_value=42),
              self.assertRaisesRegex(game.NoGame, "owner closed")):
            game.ask(["call", "camera", "1", "0.25"], 42, before_write=cancelled)
        pipe.write.assert_not_called()

    def test_failed_read_never_replays_a_request(self):
        pipe = mock.MagicMock()
        pipe.__enter__.return_value = pipe
        pipe.write.side_effect = len
        pipe.read.side_effect = [OSError("read failed"), b'{"ok":true}\n']
        with mock.patch.object(game, "choose", return_value=42), \
                mock.patch.object(game, "open", return_value=pipe, create=True) as connect, \
                mock.patch.object(game, "_server_pid", return_value=42, create=True):
            with self.assertRaisesRegex(game.NoGame, "read failed"):
                game.ask(["set", "name", "1"], 42)
        connect.assert_called_once()
        pipe.write.assert_called_once_with(b"set name 1\n")
