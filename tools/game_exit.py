"""Window ownership and the observed exit of a single game process."""
import ctypes
import json
import subprocess

import saves


def has_window(pid):
    """Whether this process has a window of its own at the top level."""
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_ssize_t)
    def look(hwnd, _):
        number = ctypes.c_ulong()
        ctypes.windll.user32.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(number))
        found.append(number.value == pid)
        return 1

    ctypes.windll.user32.EnumWindows(look, 0)
    return any(found)


def close(child, grace=15):
    """Address only windows belonging to the child we started. Never kill a replacement started by Steam."""
    if child.poll() is not None:
        return "already exited"
    user = ctypes.windll.user32
    posted = False

    @ctypes.WINFUNCTYPE(ctypes.c_int, ctypes.c_void_p, ctypes.c_ssize_t)
    def post(hwnd, _):
        nonlocal posted
        pid = ctypes.c_ulong()
        user.GetWindowThreadProcessId(ctypes.c_void_p(hwnd), ctypes.byref(pid))
        if pid.value == child.pid:
            if user.PostMessageW(ctypes.c_void_p(hwnd), 0x10, 0, 0):  # WM_CLOSE
                posted = True
        return 1

    user.EnumWindows(post, 0)
    try:
        child.wait(timeout=grace)
    except subprocess.TimeoutExpired:
        print("game close: grace expired; terminating process", flush=True)
        child.terminate()
        child.wait(timeout=10)
        return "terminated after close timeout"
    return "exited after close request" if posted else "exited without a posted close request"


def report_exit(path, origin, close_result, child):
    """Keep the actual status, even when the process had already exited before the close request."""
    code = child.returncode
    hex_code = None if code is None else f"0x{code & 0xFFFFFFFF:08X}"
    status = "pending" if code is None else f"{code} ({hex_code})"
    print(f"game exit: {origin}; {close_result}; code {status}", flush=True)
    if path is not None:
        record = dict(pid=child.pid, origin=origin, close=close_result, code=code, hex=hex_code)
        try:
            saves.write_atomic(path, json.dumps(record, indent=2))
        except OSError as problem:
            print("could not save the game exit record:", problem, flush=True)
