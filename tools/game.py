"""Talks to the game while it runs, through the pipe the development host opens (src/loader/live)."""
import ctypes
import json
import msvcrt
import os
import time
from ctypes import wintypes

PIPES = "\\\\.\\pipe\\"
PREFIX = "ds2vr-"
POLL = 0.02
GAP = 1.0  # seconds

_kernel = ctypes.WinDLL("kernel32", use_last_error=True)
_kernel.GetNamedPipeServerProcessId.argtypes = (wintypes.HANDLE, wintypes.LPDWORD)
_kernel.GetNamedPipeServerProcessId.restype = wintypes.BOOL
_kernel.PeekNamedPipe.argtypes = (wintypes.HANDLE, wintypes.LPVOID, wintypes.DWORD,
                                 wintypes.LPDWORD, wintypes.LPDWORD, wintypes.LPDWORD)
_kernel.PeekNamedPipe.restype = wintypes.BOOL


class NoGame(Exception):
    """No running game answers."""


class PipeClosed(NoGame):
    """The verified server closed its end while we were waiting for the reply."""


def running():
    """Process ids of the games that have the development host inside."""
    return sorted(int(name[len(PREFIX):]) for name in os.listdir(PIPES)
                  if name.startswith(PREFIX) and name[len(PREFIX):].isdigit())


def choose(pid=None):
    found = running()
    if pid is not None:
        # The host closes its pipe after each reply and opens the next. A list made between the two does not name a game that is there.
        until = time.monotonic() + GAP
        while pid not in found:
            if time.monotonic() >= until:
                raise NoGame(f"no game with the mod in process {pid}")
            time.sleep(POLL)
            found = running()
        return pid
    if not found:
        raise NoGame("no game with the development host is running")
    if len(found) > 1:
        raise NoGame(f"several are running: choose one with --pid, from {', '.join(map(str, found))}")
    return found[0]


def _connect(pid, deadline):
    """Retry only before sending any part of the request."""
    path = f"{PIPES}{PREFIX}{pid}"
    while True:
        try:
            return open(path, "r+b", buffering=0)
        except OSError as problem:  # busy with others, or between two connections
            left = deadline - time.monotonic()
            if left <= 0:
                raise NoGame(f"the game does not answer: {problem}") from None
            time.sleep(min(POLL, left))


def _server_pid(pipe):
    pid = wintypes.DWORD()
    if not _kernel.GetNamedPipeServerProcessId(msvcrt.get_osfhandle(pipe.fileno()), ctypes.byref(pid)):
        raise ctypes.WinError(ctypes.get_last_error())
    return pid.value


def _read_size(pipe, deadline):
    """Only read bytes already buffered when the caller has a reply deadline."""
    if deadline is None:
        return 65536
    handle = msvcrt.get_osfhandle(pipe.fileno())
    available = wintypes.DWORD()
    pause = 0.001
    while (left := deadline - time.monotonic()) > 0:
        if not _kernel.PeekNamedPipe(handle, None, 0, None, ctypes.byref(available), None):
            raise ctypes.WinError(ctypes.get_last_error())
        if available.value:
            return min(65536, available.value)
        time.sleep(min(pause, left))
        pause = min(POLL, pause * 2)
    raise NoGame("timed out waiting for the game reply")


def ask(words, pid=None, patience=5, *, before_write=None):
    """Send one command and return its reply. Also bound reply time for camera, viewpoint and status."""
    line = " ".join('"' + word.replace('"', '\\"') + '"' if not word or any(c in word for c in ' \t"') else word
                    for word in words)
    request = line.encode("utf-8") + b"\n"
    pid = choose(pid)
    deadline = time.monotonic() + patience
    bounded = tuple(words[:1]) == ("viewpoint",) or tuple(words) == ("status",) or tuple(words[:2]) == ("call", "camera")
    reply_deadline = deadline if bounded else None
    reading = False
    try:
        with _connect(pid, deadline) as pipe:
            server = _server_pid(pipe)
            if server != pid:
                raise NoGame(f"game pipe server PID {server} does not match process {pid}")
            if reply_deadline is not None and time.monotonic() >= reply_deadline:
                raise NoGame("timed out before sending the game command")
            if before_write is not None:
                before_write()
            if pipe.write(request) != len(request):
                raise NoGame("the game did not receive the complete command")
            reading = True
            answer = bytearray()
            while not answer.endswith(b"\n"):
                piece = pipe.read(_read_size(pipe, reply_deadline))
                if not piece:
                    raise PipeClosed("the game closed the connection without a complete answer")
                answer.extend(piece)
    except OSError as problem:
        error = PipeClosed if reading and getattr(problem, "winerror", None) in (109, 232, 233) else NoGame
        raise error(f"the game does not answer: {problem}") from None
    try:
        reply = json.loads(answer)
    except (ValueError, RecursionError):
        raise NoGame("invalid reply from the game") from None
    if not isinstance(reply, dict):
        raise NoGame("invalid reply from the game")
    return reply
