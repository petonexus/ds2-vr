"""Recording a test in the headset with OBS: start the recording, and stop the one that was started here.

OBS not running: it is started in the tray with the recording already on. OBS running: obs-websocket 5 on this PC starts the
recording, unless OBS was already recording, which is left alone. The password of OBS is never read from OBS's own files: if
the WebSocket asks for one, only `obs_password` of local.toml is used, and a request for it that has no answer is told plainly.
"""
import base64
import hashlib
import json
import os
import subprocess
import uuid
import winreg
from pathlib import Path

import machine
from launcher import websocket

PORT = 4455
PROTOCOL = "obswebsocket.json"
TIMEOUT = 5  # seconds OBS has to answer
STOP_TIMEOUT = 60  # a stop is answered when OBS has closed the file
OFF = "OBS's WebSocket server is off: turn it on in OBS (Tools, WebSocket Server Settings)"
UNREADABLE = (ValueError, KeyError, TypeError, AttributeError)  # what a reply that is not what OBS says looks like


class Problem(Exception):
    """Why recording could not be started or stopped, in words for the person who clicked."""


def config_file():
    return Path(os.environ.get("APPDATA", "")) / "obs-studio" / "plugin_config" / "obs-websocket" / "config.json"


def websocket_settings(path):
    """Whether OBS's WebSocket server is on, and its port. Only these two values are taken from the file, which also holds
    the password of the server: that one is never read out."""
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
        port = data.get("server_port", PORT)
        return {"enabled": data.get("server_enabled") is True, "port": port if type(port) is int else PORT}
    except (OSError, ValueError, AttributeError):
        return {"enabled": False, "port": PORT}


def install_folder():
    """Where the OBS installer says OBS is, or None."""
    for view in (winreg.KEY_WOW64_64KEY, winreg.KEY_WOW64_32KEY):
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\OBS Studio", 0, winreg.KEY_READ | view) as key:
                return winreg.QueryValueEx(key, "")[0]
        except OSError:
            continue
    return None


def find_exe(registry=install_folder):
    """obs64.exe under Program Files, or where the registry says OBS is. None when neither has it."""
    places = [Path(base) / "obs-studio" for base in (os.environ.get("ProgramFiles"), os.environ.get("ProgramFiles(x86)")) if base]
    if folder := registry():
        places.append(Path(folder))
    return next((path for path in (place / "bin" / "64bit" / "obs64.exe" for place in places) if path.is_file()), None)


def proof(password, hello):
    """The answer to the challenge of OBS: the password is never sent, only what it makes of the salt and the challenge."""
    secret = base64.b64encode(hashlib.sha256((password + hello["salt"]).encode()).digest()).decode()
    return base64.b64encode(hashlib.sha256((secret + hello["challenge"]).encode()).digest()).decode()


class Session:
    """One identified connection to obs-websocket."""

    def __init__(self, port, password, timeout):
        self.connection = websocket.connect("127.0.0.1", port, PROTOCOL, timeout)
        try:
            hello = json.loads(self.connection.receive())["d"]
            identify = {"rpcVersion": 1, "eventSubscriptions": 0}
            if "authentication" in hello:
                if not password:
                    raise Problem("OBS needs its WebSocket password: put it in local.toml as obs_password")
                identify["authentication"] = proof(password, hello["authentication"])
            self.connection.send(json.dumps({"op": 1, "d": identify}))
            try:
                json.loads(self.connection.receive())
            except websocket.Broken:
                raise Problem("OBS did not take the password in obs_password of local.toml") from None
        except BaseException:
            self.connection.close()
            raise

    def request(self, kind):
        """What OBS answers to one request, or Problem with its own words when it refuses."""
        number = str(uuid.uuid4())
        self.connection.send(json.dumps({"op": 6, "d": {"requestType": kind, "requestId": number}}))
        while True:
            message = json.loads(self.connection.receive())
            if message.get("op") == 7 and message["d"].get("requestId") == number:
                break
        status = message["d"]["requestStatus"]
        if not status["result"]:
            raise Problem(f"OBS refused {kind}: {status.get('comment') or status.get('code')}")
        return message["d"].get("responseData") or {}

    def close(self):
        self.connection.close()


class Recorder:
    """`ours` is true while a recording that this started goes on: only that one is stopped."""

    def __init__(self, password=None, *, config=None, running=None, exe=find_exe, launch=subprocess.Popen):
        self.password, self.config, self.exe, self.launch = password, config, exe, launch
        self.running = running or (lambda: bool(machine.pids(["obs64.exe"])))
        self.ours = False

    def talk(self, ask, timeout=None):
        """ask(session) on a connection to OBS. Whatever goes wrong, a refusal, a late or an unreadable answer, comes out as a
        Problem in words and never as an exception of its own."""
        found = websocket_settings(self.config or config_file())
        if not found["enabled"]:
            raise Problem(OFF)
        try:
            session = Session(found["port"], self.password, TIMEOUT if timeout is None else timeout)
        except websocket.Broken as problem:
            raise Problem(f"OBS did not answer on its WebSocket: {problem}") from problem
        except OSError as problem:
            raise Problem(f"OBS does not answer on port {found['port']}: {problem}") from problem
        except UNREADABLE as problem:
            raise Problem("OBS answered something this launcher cannot read") from problem
        try:
            return ask(session)
        except OSError as problem:  # a closed connection, or an answer that did not come in time
            raise Problem(f"OBS stopped answering: {problem}") from problem
        except UNREADABLE as problem:
            raise Problem("OBS answered something this launcher cannot read") from problem
        finally:
            session.close()

    def start(self):
        """Recording is on when this returns, or Problem says why not. What happened, in a few words."""
        if not self.running():
            exe = self.exe()
            if not exe:
                raise Problem("OBS is not installed in Program Files nor where the OBS installer says")
            if not websocket_settings(self.config or config_file())["enabled"]:  # it would record, and nothing here could stop it
                raise Problem(OFF)
            self.launch([str(exe), "--startrecording", "--minimize-to-tray"], cwd=exe.parent)  # OBS must run from its folder
            self.ours = True
            return "OBS started, recording"
        if self.talk(lambda session: session.request("GetRecordStatus").get("outputActive")):
            return "OBS was already recording; left as it was"
        self.talk(lambda session: session.request("StartRecord"))
        self.ours = True
        return "recording with OBS"

    def stop(self):
        """Stop the recording this started. It stays ours until OBS is closed, the recording is over or a stop has worked, so
        that another try can follow one that did not; a recording that cannot be stopped from here is told."""
        if not self.ours:
            return "nothing to stop"
        if not self.running():
            self.ours = False
            return "OBS is closed"

        def finish(session):
            if session.request("GetRecordStatus").get("outputActive"):  # somebody may have stopped it by hand
                session.request("StopRecord")

        try:
            self.talk(finish, STOP_TIMEOUT)
        except Problem as problem:
            raise Problem(f"OBS keeps recording: stop the recording in OBS ({problem})") from problem
        self.ours = False
        return "recording stopped"
