"""Exercise the real session owner with a disposable stand-in, its hash-specific proxy and synthetic saves."""
import hashlib
import json
import os
import shutil
import sys
import threading
import time
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import machine
import runner


def run():
    if not __debug__:
        raise RuntimeError("the first-run test requires Python assertions")
    source, dll = map(Path, sys.argv[1:])
    root = Path(os.environ["XRSIM_DIR"])
    folder, lab, saves = root / "program", root / "lab", root / "personal"
    settings = {"lab_dir": str(lab), "game_dir": str(folder), "screen_lock": str(root / "screen")}
    for path in (folder, lab, saves):
        path.mkdir(parents=True)
    exe = folder / "fake_game.exe"
    shutil.copyfile(source, exe)
    shutil.copyfile(source.parent / "steam_api64.dll", folder / "steam_api64.dll")
    base = machine.build_dir(machine.ROOT, settings) / "dev"
    for dest, origin in (("loader/version.dll", source.parent / "version.dll"), ("mod/ds2vr_mod.dll", dll)):
        (base / dest).parent.mkdir(parents=True)
        shutil.copyfile(origin, base / dest)
    record = {"game": {"exe": exe.name, "processes": [], "save_dir": str(saves), "install_folder": "synthetic-first-test"},
              "mod": {"loader": "version.dll"},
              "build": [{"size": exe.stat().st_size, "version": "0.0.0-test",
                         "sha256": hashlib.sha256(exe.read_bytes()).hexdigest()}]}
    record["game"]["steam_app"] = 321
    (saves / "sample").write_text("before")
    (saves / "personal.log").write_text("[Steam] Restarting.")
    expected = runner.snapshot(folder), runner.snapshot(saves)
    lock = Path(settings["screen_lock"])
    lock.write_text("MARCO 9999999999")
    reservation = machine.reservation_id(lock)
    (lab / "window.json").write_text(json.dumps({"words": "fixture only", "end": time.time() + 60,
                                                "first": True, "reservation": reservation}))
    runtime = Path(os.environ["XR_RUNTIME_JSON"]).parent

    monitor = runner.monitor

    def inspect(child, *args):
        assert child.args == [exe, "-nolauncher"], child.args
        active = json.loads((lab / "active.json").read_text(encoding="utf-8"))
        session = active.get("child", {})
        assert session.get("pid") == child.pid and session.get("first") is True, session
        assert session["created"] > 0 and session["until"] > time.monotonic()
        left = active["end"] - time.time()
        assert session["until"] - time.monotonic() < left - 24, session
        assert (lab / "evidence/game" / session["run"] / "profile").is_dir()
        return monitor(child, *args)

    def signal():
        deadline = time.monotonic() + 25
        while time.monotonic() < deadline:
            if list(lab.glob("evidence/game/*/profile/AppData/Local/ds2vr/ds2vr.log")):
                time.sleep(3)
                break
            time.sleep(0.1)
        runner.command("close")

    def check(program):
        assert program == exe
        if (lab / "install.json").exists():
            assert (folder / "steam_appid.txt").read_bytes() == b"321"
            private = next(lab.glob("evidence/game/*/profile/Documents/personal"))
            log = private / "personal.log"
            assert not log.exists()
            log.write_text("[Steam] Successfully initialized.")

    with patch.object(machine, "local_settings", return_value=settings), patch.object(machine, "game_record", return_value=record), \
            patch.object(runner.simulator, "home", return_value=runtime), patch.object(runner, "offline", check), \
            patch.object(runner.play_home, "steam", return_value=1), patch.object(runner, "monitor", inspect):
        task = threading.Thread(target=signal, daemon=True)
        task.start()
        outcome = runner.command("first")
        task.join(5)
    stats = outcome["observed"]
    assert outcome["ok"] and stats["last_frame"] > stats["first_frame"] and stats["exit"] == 0, outcome
    assert stats["steam_initialized"] is True
    assert machine.reservation_id(lock) == reservation
    assert (runner.snapshot(folder), runner.snapshot(saves)) == expected
    assert not any((lab / file).exists() for file in ("active.json", "window.json", "install.json", "close"))
    assert len(list((lab / "saves/manifests").glob("*.json"))) == 1
    audit = json.loads(next(lab.glob("evidence/game/*/audit.json")).read_text(encoding="utf-8"))
    assert {k: v for k, v in audit.items() if k != "backup"} == {
        "installation": "same", "saves": "same", "steam_index": 1, "graphics": "same"}, audit
    print("stand-in session", stats)


if __name__ == "__main__":
    run()
