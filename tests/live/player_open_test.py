"""Rehearse the one opening with the players' DLL on the stand-in: the real preparation, installing, visit, removal and audit, with
a synthetic game folder and synthetic saves. The stand-in has no world, so the way into it is left out."""
import ctypes
import hashlib
import json
import os
import shutil
import sys
import threading
import time
from contextlib import ExitStack
from ctypes import wintypes
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import machine
import player_open
import runner


class State(ctypes.Structure):
    """The first part of fakegame::State (lab/game.h), up to what this needs."""
    _fields_ = [("turns", ctypes.c_uint64), ("frames", ctypes.c_uint64), ("longest_ms", ctypes.c_double), ("head_height", ctypes.c_float),
                ("counter", ctypes.c_size_t), ("setting", ctypes.c_uint), ("offline", ctypes.c_bool), ("chord", ctypes.c_bool),
                ("pause_pad", ctypes.c_bool), ("paused", ctypes.c_bool), ("pad_axes", ctypes.c_uint64), ("pad_buttons", ctypes.c_uint),
                ("pad_result", wintypes.DWORD), ("pad_packet", wintypes.DWORD), ("pad_neutral_packet", wintypes.DWORD),
                ("presentation_window", ctypes.c_size_t), ("presentation_begin", ctypes.c_bool)]


def begin(pid, said):
    """The stand-in makes its picture only when told to, and that must be after the mod watches for it."""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenFileMappingW.restype, kernel.OpenFileMappingW.argtypes = wintypes.HANDLE, (wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR)
    kernel.MapViewOfFile.restype = ctypes.c_void_p
    kernel.MapViewOfFile.argtypes = (wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD, wintypes.DWORD, ctypes.c_size_t)
    end = time.monotonic() + 30
    while " is running" not in said():
        assert time.monotonic() < end, "the mod did not start: " + said()
        time.sleep(0.1)
    memory = kernel.OpenFileMappingW(0xF001F, False, f"Local\\ds2vr-fake-game-{pid}")
    view = kernel.MapViewOfFile(memory, 0xF001F, 0, 0, 0)
    assert view, "no shared memory of the stand-in"
    state = State.from_address(view)
    while not state.presentation_window:
        assert time.monotonic() < end, "the stand-in has no window"
        time.sleep(0.1)
    state.presentation_begin = True


def child_of(answer, lab):
    return json.loads((lab / "evidence/game" / answer["run"] / "exit.json").read_text(encoding="utf-8"))


def run():
    source = Path(sys.argv[1])
    root = Path(os.environ["XRSIM_DIR"])
    folder, lab, saves, lock = root / "program", root / "lab", root / "personal", root / "screen"
    settings = {"lab_dir": str(lab), "game_dir": str(folder), "screen_lock": str(lock)}
    for path in (folder, lab, saves):
        path.mkdir(parents=True)
    exe = folder / "fake_game.exe"
    shutil.copyfile(source, exe)
    shutil.copyfile(source.parent / "steam_api64.dll", folder / "steam_api64.dll")
    built = machine.build_dir(machine.ROOT, settings) / "dev/player/version.dll"
    built.parent.mkdir(parents=True)
    shutil.copyfile(source.parent / "version.dll", built)
    record = {"game": {"exe": exe.name, "processes": [], "save_dir": str(saves), "steam_app": 321, "install_folder": "synthetic-player-test"},
              "mod": {"loader": "version.dll"},
              "build": [{"size": exe.stat().st_size, "version": "0.0.0-test", "sha256": hashlib.sha256(exe.read_bytes()).hexdigest()}]}
    (saves / "sample").write_text("before")
    expected = runner.snapshot(folder), runner.snapshot(saves)
    lock.write_text("MARCO 9999999999")
    runtime = Path(os.environ["XR_RUNTIME_JSON"]).parent
    start = player_open.subprocess.Popen

    def check(program):
        if (lab / "install.json").exists():
            newest = max(lab.glob("evidence/game/*"), key=lambda path: path.name)
            (newest / "profile/Documents/personal/personal.log").write_text("[Steam] Successfully initialized.")

    def popen(words, **options):
        if Path(words[0]) != exe:  # the preparation asks Windows for the private folders in a program of its own
            return start(words, **options)
        assert words == [exe, "-nolauncher"], words
        assert not [name for name in options["env"] if name.upper().startswith("DS2VR_")], "a player sets no switch"
        assert (folder / "version.dll").read_bytes() == built.read_bytes(), "the players' own DLL is in the folder"
        child = start([exe, "--hdr-fixture"], **options)
        log = Path(options["env"]["LOCALAPPDATA"]) / "ds2vr/ds2vr.log"
        said = lambda: log.read_text(encoding="utf-8", errors="replace") if log.is_file() else ""
        threading.Thread(target=begin, args=(child.pid, said), daemon=True).start()
        return child

    def play(seen, again, smoother):  # no world here: the game's flat picture stands for it
        seen.start(again)
        _, _, shown = seen.picture("screen")
        seen.expect("Native Framegen is selected by default", "Native Framegen requested" in seen.said())
        seen.expect("one screen", [layer["type"] for layer in shown["layers"]] == ["quad"], shown["layers"])
        seen.end()

    with ExitStack() as stack:
        for target, name, value in ((machine, "local_settings", lambda *_: settings), (machine, "game_record", lambda *_: record),
                                    (runner.simulator, "home", lambda *_: runtime), (runner, "offline", check),
                                    (runner.play_home, "steam", lambda *_: 1), (machine, "steam_app", lambda: 0),
                                    # the stand-in has no second view to prepare, and says so
                                    (player_open, "BAD", tuple(word for word in player_open.BAD if word != "could not be prepared")),
                                    (player_open.subprocess, "Popen", popen)):
            stack.enter_context(patch.object(target, name, value))
        def broken(seen, *_):  # in the middle, with VR on and the guide open
            seen.until("VR", lambda: "VR: panel opened" in seen.said(), 60)
            raise RuntimeError("forced in the middle")

        def endless(seen, *_):
            while True:
                seen.beat()

        first = None
        for again, visit, says in ((None, play, ""), ("first", play, ""), ("smoother", play, ""), (None, broken, "forced in the middle"), (None, endless, "the longest")):
            stack.enter_context(patch.object(player_open, "LIMIT", 15 if visit is endless else 120))
            words = json.dumps({"words": "fixture only", "end": time.time() + 200, "reopens": 0, "open_only": True,
                                "reservation": machine.reservation_id(lock)})
            (lab / "window.json").write_text(words)
            answer = player_open.session(settings, first if again else None, play=visit, smoother=again == "smoother")
            failed = [row for row in answer["checks"] if not row["ok"]]
            assert answer["ok"] == (not says) and len(failed) == bool(says) and (not says or says in failed[0]["detail"]), json.dumps(answer, indent=1)
            assert child_of(answer, lab)["code"] == 0, "the game closes by itself also then"
            assert not (folder / "version.dll").exists() and not (folder / "steam_appid.txt").exists()
            assert (runner.snapshot(folder), runner.snapshot(saves)) == expected
            assert not any((lab / name).exists() for name in ("active.json", "window.json", "install.json", "close"))
            audit = json.loads((lab / "evidence/game" / answer["run"] / "audit.json").read_text(encoding="utf-8"))
            assert (audit["installation"], audit["saves"], audit["graphics"]) == ("same", "same", "same"), audit
            first = first or answer["run"]
    print("five visits, the last two broken on purpose", first, answer["run"])


if __name__ == "__main__":
    run()
