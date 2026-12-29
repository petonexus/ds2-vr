"""OBS and the WebSocket it speaks, against a fake server on a real socket of this PC. No real OBS is ever started or asked."""
import base64
import hashlib
import json
import os
import socket
import struct
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from launcher import obs, websocket

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(data if isinstance(data, str) else json.dumps(data), encoding="utf-8")
    return path


class Folder(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="ds2vr-obs-test-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()


class FakeObs:
    """obs-websocket 5 as far as the launcher uses it, on a real socket of this PC. It writes down everything it receives."""

    def __init__(self, password=None, recording=False, bad_accept=False, ping=False):
        self.password, self.recording, self.bad_accept, self.ping = password, recording, bad_accept, ping
        self.requests, self.raw, self.masks, self.protocols, self.identified = [], bytearray(), [], [], []
        self.refuse, self.pongs, self.connections = {}, 0, 0
        self.delay, self.malformed = {}, set()  # a late answer, per request; an answer with no status, per request
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self.accepting, daemon=True).start()

    def stop(self):
        self.listener.close()

    def accepting(self):
        while True:
            try:
                sock, _ = self.listener.accept()
            except OSError:
                return
            self.connections += 1
            threading.Thread(target=self.talk, args=(sock,), daemon=True).start()

    def expected(self):
        if not self.password:
            return None
        secret = base64.b64encode(hashlib.sha256((self.password + "s" * 8).encode()).digest()).decode()
        return base64.b64encode(hashlib.sha256((secret + "c" * 8).encode()).digest()).decode()

    def talk(self, sock):
        try:
            self.converse(sock)
        except OSError:  # a client that goes away while the server reads is no news
            pass

    def converse(self, sock):
        sock.settimeout(5)
        with sock, sock.makefile("rb") as reader:
            lines = []
            while (line := reader.readline()) not in (b"\r\n", b""):
                lines.append(line)
            self.raw += b"".join(lines)
            headers = {l.split(b":", 1)[0].strip().lower().decode(): l.split(b":", 1)[1].strip().decode() for l in lines[1:]}
            self.protocols.append(headers.get("sec-websocket-protocol"))
            accept = base64.b64encode(hashlib.sha1((headers["sec-websocket-key"] + GUID).encode()).digest()).decode()
            accept = "x" + accept[1:] if self.bad_accept else accept
            sock.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                          f"Sec-WebSocket-Accept: {accept}\r\nSec-WebSocket-Protocol: obswebsocket.json\r\n\r\n").encode())
            hello = {"rpcVersion": 1, "obsWebSocketVersion": "5.5.0"}
            if self.password:
                hello["authentication"] = {"challenge": "c" * 8, "salt": "s" * 8}
            if self.ping:
                self.send(sock, b"", 0x9)
            self.send(sock, json.dumps({"op": 0, "d": hello}).encode())
            while (message := self.receive(reader)) is not None:
                body = json.loads(message)
                if body["op"] == 1:
                    if body["d"].get("authentication") != self.expected():
                        self.send(sock, struct.pack("!H", 4009) + b"Authentication failed.", 0x8)
                        return
                    self.identified.append(body["d"])
                    self.send(sock, json.dumps({"op": 2, "d": {"negotiatedRpcVersion": 1}}).encode())
                elif body["op"] == 6:
                    reply = self.answer(body["d"])
                    time.sleep(self.delay.get(reply["requestType"], 0))  # the request has taken effect; the answer comes late
                    self.send(sock, json.dumps({"op": 7, "d": reply}).encode())

    def answer(self, request):
        kind = request["requestType"]
        self.requests.append(kind)
        status, data = {"result": True, "code": 100}, {}
        if kind in self.refuse:
            status = {"result": False, "code": 500, "comment": self.refuse[kind]}
        elif kind == "GetRecordStatus":
            data = {"outputActive": self.recording}
        elif kind == "StartRecord":
            self.recording = True
        elif kind == "StopRecord":
            self.recording, data = False, {"outputPath": "C:/videos/test.mkv"}
        elif kind == "Echo":
            data = {"text": request["requestData"]["text"]}
        if kind in self.malformed:
            return {"requestType": kind, "requestId": request["requestId"]}
        return {"requestType": kind, "requestId": request["requestId"], "requestStatus": status, "responseData": data}

    def receive(self, reader):
        while True:
            head = reader.read(2)
            if len(head) < 2:
                return None
            opcode, length, masked = head[0] & 0xF, head[1] & 0x7F, bool(head[1] & 0x80)
            if length == 126:
                length = struct.unpack("!H", reader.read(2))[0]
            elif length == 127:
                length = struct.unpack("!Q", reader.read(8))[0]
            key = reader.read(4) if masked else b""
            data = reader.read(length)
            payload = bytes(b ^ key[i % 4] for i, b in enumerate(data)) if masked else data
            self.masks.append(masked)
            self.raw += payload
            if opcode == 0x8:
                return None
            if opcode == 0xA:
                self.pongs += 1
                continue
            return payload.decode()

    @staticmethod
    def send(sock, payload, opcode=0x1):
        size = len(payload)
        if size < 126:
            length = bytes([size])
        elif size < 65536:
            length = b"\x7e" + struct.pack("!H", size)
        else:
            length = b"\x7f" + struct.pack("!Q", size)
        sock.sendall(bytes([0x80 | opcode]) + length + payload)


class Sockets(unittest.TestCase):
    def setUp(self):
        self.server = FakeObs()
        self.addCleanup(self.server.stop)

    def connect(self):
        connection = websocket.connect("127.0.0.1", self.server.port, "obswebsocket.json")
        self.addCleanup(connection.close)
        return connection

    def identify(self, connection):
        connection.receive()
        connection.send(json.dumps({"op": 1, "d": {"rpcVersion": 1}}))
        return json.loads(connection.receive())

    def test_it_asks_for_the_protocol_and_masks_everything_it_sends(self):
        self.assertEqual(self.identify(self.connect())["op"], 2)
        self.assertEqual(self.server.protocols, ["obswebsocket.json"])
        self.assertTrue(self.server.masks and all(self.server.masks))

    def test_messages_of_every_size_go_both_ways(self):
        connection = self.connect()
        self.identify(connection)
        for size in (10, 300, 70000):  # the three ways a length is written; two bytes a letter makes the payload longer
            text = "\u00e9" * size
            connection.send(json.dumps({"op": 6, "d": {"requestType": "Echo", "requestId": "r", "requestData": {"text": text}}},
                                       ensure_ascii=False))
            self.assertEqual(json.loads(connection.receive())["d"]["responseData"]["text"], text)

    def test_a_ping_is_answered_and_the_message_after_it_still_arrives(self):
        self.server.ping = True
        self.identify(self.connect())
        self.assertEqual(self.server.pongs, 1)

    def test_a_server_that_does_not_prove_the_handshake_is_not_one(self):
        self.server.bad_accept = True
        with self.assertRaises(websocket.Broken):
            self.connect()

    def test_a_close_from_the_server_ends_the_wait(self):
        self.server.password = "secret"
        connection = self.connect()
        connection.receive()
        connection.send(json.dumps({"op": 1, "d": {"rpcVersion": 1}}))
        with self.assertRaises(websocket.Broken):
            connection.receive()

    def test_nobody_listening_is_an_error_of_the_connection(self):
        self.server.stop()
        with self.assertRaises(OSError):
            self.connect()


class Recording(Folder):
    def setUp(self):
        super().setUp()
        self.server = FakeObs()
        self.addCleanup(self.server.stop)
        self.exe = self.root / "obs-studio/bin/64bit/obs64.exe"
        self.running, self.launched = True, []
        self.config = self.root / "config.json"
        self.settings()

    def settings(self, enabled=True):
        write(self.config, {"server_enabled": enabled, "server_port": self.server.port, "auth_required": False,
                            "server_password": "from-the-config"})

    def recorder(self, password=None, exe=True):
        return obs.Recorder(password, config=self.config, running=lambda: self.running, exe=lambda: self.exe if exe else None,
                            launch=lambda command, **options: self.launched.append((command, options)))

    def test_without_obs_running_it_starts_obs_in_the_tray_already_recording(self):
        self.running = False
        recorder = self.recorder()
        recorder.start()
        self.assertEqual(self.launched, [([str(self.exe), "--startrecording", "--minimize-to-tray"], {"cwd": self.exe.parent})])
        self.assertTrue(recorder.ours)
        self.assertEqual(self.server.connections, 0)

    def test_an_obs_that_could_never_be_told_to_stop_is_not_started(self):
        self.running = False
        self.settings(enabled=False)
        recorder = self.recorder()
        with self.assertRaisesRegex(obs.Problem, "WebSocket server is off"):
            recorder.start()
        self.assertEqual((self.launched, recorder.ours), ([], False))

    def test_without_obs_installed_it_says_so_and_starts_nothing(self):
        self.running = False
        recorder = self.recorder(exe=False)
        with self.assertRaisesRegex(obs.Problem, "not installed"):
            recorder.start()
        self.assertEqual((self.launched, recorder.ours), ([], False))

    def test_with_obs_running_it_records_through_the_websocket_and_stops_what_it_started(self):
        recorder = self.recorder()
        recorder.start()
        self.assertEqual((self.server.recording, recorder.ours, self.server.requests), (True, True, ["GetRecordStatus", "StartRecord"]))
        recorder.stop()
        self.assertEqual((self.server.recording, recorder.ours, self.server.requests[-1]), (False, False, "StopRecord"))

    def test_a_recording_that_was_already_going_is_left_alone(self):
        self.server.recording = True
        recorder = self.recorder()
        recorder.start()
        recorder.stop()
        self.assertEqual((self.server.recording, recorder.ours, self.server.requests), (True, False, ["GetRecordStatus"]))

    def test_it_stops_nothing_it_did_not_start_and_asks_nothing_for_that(self):
        self.recorder().stop()
        self.assertEqual(self.server.connections, 0)

    def test_an_obs_it_started_is_stopped_through_the_websocket_when_that_is_on(self):
        self.running = False
        recorder = self.recorder()
        recorder.start()
        self.running, self.server.recording = True, True  # the OBS it started is recording by now
        recorder.stop()
        self.assertEqual((self.server.requests, self.server.recording, recorder.ours), (["GetRecordStatus", "StopRecord"], False, False))

    def test_a_recording_somebody_stopped_by_hand_is_done_without_a_stop_that_would_be_refused(self):
        self.running = False
        recorder = self.recorder()
        recorder.start()
        self.running = True
        recorder.stop()
        self.assertEqual((self.server.requests, recorder.ours), (["GetRecordStatus"], False))

    def test_an_obs_it_started_with_no_websocket_is_told_and_stays_ours_for_another_try(self):
        self.running = False
        recorder = self.recorder()
        recorder.start()
        self.running = True
        self.settings(enabled=False)
        with self.assertRaisesRegex(obs.Problem, "stop the recording in OBS"):
            recorder.stop()
        self.assertTrue(recorder.ours)

    def test_a_stop_gets_longer_than_any_other_request_since_obs_finishes_the_file_first(self):
        self.server.recording, self.server.delay["StopRecord"] = True, 0.8
        recorder = self.recorder()
        recorder.ours = True
        with mock.patch.object(obs, "TIMEOUT", 0.3), mock.patch.object(obs, "STOP_TIMEOUT", 5):
            recorder.stop()
        self.assertEqual((self.server.recording, recorder.ours), (False, False))

    def test_a_stop_that_runs_out_of_time_is_told_and_stays_ours_and_the_next_try_finds_it_done(self):
        self.server.recording, self.server.delay["StopRecord"] = True, 0.8
        recorder = self.recorder()
        recorder.ours = True
        with mock.patch.object(obs, "STOP_TIMEOUT", 0.3):
            with self.assertRaisesRegex(obs.Problem, "stop the recording in OBS"):
                recorder.stop()
        self.assertTrue(recorder.ours)
        self.server.delay.clear()
        recorder.stop()  # the first stop had taken effect: OBS says the recording is over
        self.assertEqual((recorder.ours, self.server.recording), (False, False))

    def test_an_answer_nobody_can_read_is_a_problem_to_tell_and_not_an_exception(self):
        self.server.malformed.add("StartRecord")
        recorder = self.recorder()
        with self.assertRaises(obs.Problem):
            recorder.start()
        self.assertFalse(recorder.ours)
        self.server.recording, self.server.malformed = True, {"StopRecord"}
        recorder.ours = True
        with self.assertRaisesRegex(obs.Problem, "stop the recording in OBS"):
            recorder.stop()
        self.assertTrue(recorder.ours)

    def test_an_obs_that_is_gone_has_nothing_left_to_stop(self):
        self.running = False
        recorder = self.recorder()
        recorder.start()
        recorder.stop()
        self.assertEqual((recorder.ours, self.server.connections), (False, 0))

    def test_a_websocket_that_is_off_or_unknown_is_told_in_plain_words(self):
        for setup in (lambda: self.settings(enabled=False), self.config.unlink):
            setup()
            with self.subTest(setup), self.assertRaisesRegex(obs.Problem, "WebSocket server is off"):
                self.recorder().start()
        self.assertEqual(self.server.connections, 0)

    def test_a_password_needed_and_not_given_says_where_to_put_it_and_never_takes_the_one_of_obs(self):
        self.server.password = "secret"
        with self.assertRaises(obs.Problem) as asked:
            self.recorder().start()
        self.assertIn("local.toml", str(asked.exception))
        self.assertIn("obs_password", str(asked.exception))
        self.assertEqual(self.server.identified, [])
        self.assertNotIn(b"from-the-config", bytes(self.server.raw))

    def test_the_password_of_local_toml_proves_itself_without_being_sent(self):
        self.server.password = "secret"
        recorder = self.recorder("secret")
        recorder.start()
        self.assertTrue(recorder.ours)
        self.assertNotIn(b"secret", bytes(self.server.raw))
        self.assertNotIn(b"from-the-config", bytes(self.server.raw))

    def test_a_wrong_password_is_told(self):
        self.server.password = "secret"
        with self.assertRaisesRegex(obs.Problem, "password"):
            self.recorder("wrong").start()

    def test_what_obs_refuses_is_told_in_its_own_words(self):
        self.server.refuse["StartRecord"] = "The output is busy"
        recorder = self.recorder()
        with self.assertRaisesRegex(obs.Problem, "The output is busy"):
            recorder.start()
        self.assertFalse(recorder.ours)

    def test_the_settings_of_the_websocket_are_two_values_and_never_the_password(self):
        found = obs.websocket_settings(self.config)
        self.assertEqual(found, {"enabled": True, "port": self.server.port})
        self.assertNotIn("from-the-config", str(found))
        write(self.config, "not json")
        self.assertEqual(obs.websocket_settings(self.config), {"enabled": False, "port": 4455})
        self.assertEqual(obs.websocket_settings(self.root / "none.json"), {"enabled": False, "port": 4455})

    def test_obs_is_found_in_program_files_or_by_its_registry_key(self):
        files = self.root / "Program Files"
        exe = files / "obs-studio/bin/64bit/obs64.exe"
        write(exe, "")
        elsewhere = self.root / "elsewhere"
        write(elsewhere / "bin/64bit/obs64.exe", "")
        with mock.patch.object(os, "environ", {**os.environ, "ProgramFiles": str(files), "ProgramFiles(x86)": str(self.root / "none")}):
            self.assertEqual(obs.find_exe(lambda: None), exe)
            exe.unlink()
            self.assertEqual(obs.find_exe(lambda: str(elsewhere)), elsewhere / "bin/64bit/obs64.exe")
            self.assertIsNone(obs.find_exe(lambda: None))


if __name__ == "__main__":
    unittest.main()
