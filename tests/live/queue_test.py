"""A camera trial against one hidden stand-in process, with its real pipe. No installed game or user settings."""
import json
import os
import subprocess
import sys
import time
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import camera_evidence
import game
from commands import game as command


def camera_trial(pid, folder):
    # Stand in for the game's flag with a visible shift of the lab camera.
    # All other calls, including timing and image readback, go through the real pipe.
    ask = game.ask

    def talk(words, target, patience=5, *, before_write=None):
        assert target == pid
        if words[:2] != ["call", "camera"]:
            return ask(words, target, patience=patience)
        if before_write is not None:
            before_write()
        if len(words) > 2:
            height = "0.5" if words[2] == "1" else "0"
            assert ask(["set", "head.raise", height], target)["ok"]
        # The native getter runs on the next frame. A plain "get" would simply read the same
        # frame twice if a slow capture left the next sample already due.
        assert ask(["call", "GameAdd", "0"], target)["ok"]
        height = ask(["get"], target)["values"]["head.raise"]
        return dict(ok=True, value=int(height != 0))

    def capture(path):
        if path.stem == "during":
            time.sleep(0.3)  # exercise a capture slower than one sampling period, as on software D3D12
        assert ask(["screen", path.stem], pid)["ok"]
        assert not any((folder / (path.stem + suffix)).exists() for suffix in ("_left.png", "_right.png")), \
            "a flat camera sample should not encode either eye"
        path.write_bytes((folder / (path.stem + "_screen.png")).read_bytes())

    assert not ask(["call", "camera"], pid)["ok"]  # a fake image cannot use the Decima addresses
    with mock.patch.object(game, "ask", talk):
        trial = camera_evidence.collect(command.camera, pid, "2", folder, capture)
    assert trial["ok"] and trial["restored"], trial
    print("lab camera", trial)
    before, during, after = [(folder / (name + "_screen.png")).read_bytes() for name in ("before", "during", "after")]
    assert before == after and before != during
    records = list(folder.glob("camera-*/camera.json"))
    assert len(records) == 1, records
    evidence = json.loads(records[0].read_text(encoding="utf-8"))
    assert evidence["ok"] and evidence["restored"] and evidence["same_size"] and not evidence["identical"]
    assert [row["phase"] for row in evidence["trace"] if row.get("event") == "capture_start"] == [
        "before", "during", "after"]
    # The imposed delay spans one full polling interval. Telemetry must keep up during readback.
    start, end = [row["ms"] for row in evidence["trace"] if row["phase"] == "during" and "event" in row]
    assert any(row["phase"] == "sample" and start < row["ms"] < end for row in evidence["trace"]), evidence
    for phase, expected in zip(("before", "during", "after"), (before, during, after)):
        assert (records[0].parent / evidence["images"][phase]["file"]).read_bytes() == expected


def run():
    if not __debug__:
        raise RuntimeError("the live camera test requires Python assertions")
    program, mods = map(Path, sys.argv[1:])
    root = Path(os.environ["XRSIM_DIR"])
    root.mkdir(parents=True, exist_ok=True)
    local = root / "local"
    local.mkdir()
    builds = root / "build"
    builds.mkdir()
    dll = builds / "cyan.dll"
    dll.write_bytes((mods / "lab_mod_cyan.dll").read_bytes())
    child = subprocess.Popen([program, "--seconds", "60"], cwd=program.parent,
                             env={**os.environ, "LOCALAPPDATA": str(local), "DS2VR_MOD": str(dll)})
    try:
        until = time.monotonic() + 20
        # The host publishes its pipe before the first present. A status with
        # zero frames cannot supply the baseline image for the camera trial.
        while True:
            remaining = until - time.monotonic()
            if remaining <= 0 or child.poll() is not None:
                raise RuntimeError("no running stand-in frame")
            if child.pid in game.running():
                state = game.ask(["status"], child.pid, patience=min(5, remaining))
                if not state.get("ok"):
                    raise RuntimeError(f"stand-in refused status: {state}")
                if state.get("running") and state["frames"] > 0:
                    break
            time.sleep(0.05)
        camera_trial(child.pid, local / "ds2vr")
    finally:
        if child.poll() is None:
            child.terminate()
        child.wait(timeout=20)  # a loaded PC takes its time to end a process


if __name__ == "__main__":
    run()
