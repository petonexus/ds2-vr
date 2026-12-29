"""`game try` against the hidden stand-in with the real mod DLL: each outcome, and the game given back every time.

The stand-in has no engine, so its VR reaches the screen and never the two eyes: the stage is built for that here, and
only here. The compiler and the session owner are replaced; the turn, the job, VR, the simulator and the pictures are real.
"""
import contextlib
import io
import json
import os
import shutil
import subprocess
import sys
import textwrap
import time
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import game
import machine
import simulator
from commands import game as command

PASSES = "import json; print(json.dumps({'verdict': 'passed', 'why': 'stub', 'metrics': {}}))"


def lab_for(root):
    """A lab of the runner's shape around the simulator this test was given, as the stand-in's host insists on."""
    source = Path(os.environ["XR_RUNTIME_JSON"]).parent
    lab = root / "lab"
    package = lab / "xr-sim" / source.name
    (package / "build" / "bin").mkdir(parents=True)
    shutil.copy(source / "build" / "bin" / "xrsim.dll", package / "build" / "bin" / "xrsim.dll")
    shutil.copy(source / "ready.json", package / "ready.json")
    simulator.write_manifest(package)
    run = lab / "evidence" / "game" / "fixture"
    run.mkdir(parents=True)
    (lab / "active.json").write_text("{}\n")
    return lab, run, simulator.manifest(package)


def script(folder, name, body):
    (folder / f"{name}.py").write_text("def trial(stage):\n    '''Proves something.'''\n" + textwrap.indent(textwrap.dedent(body), "    "))


def attempt(folder, name, lab, session, dll, judge):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err), \
            mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(lab)}), \
            mock.patch.object(command, "compile_mod", lambda: (dll, judge)), \
            mock.patch.object(command, "open_session", lambda settings, scene, fresh=False: session), \
            mock.patch.object(command, "touch_session", lambda settings: None):
        code = command.attempt(name, trials=folder, ready="screen")
    lines = out.getvalue().splitlines()
    assert len(lines) == 1, out.getvalue()
    answer = json.loads(lines[0])
    print(f"{name}: {answer['outcome']} in {answer['seconds'].get('total')} s {answer['seconds']}: {answer['why']}", flush=True)
    return code, answer


def given_back(pid, lab):
    now = game.ask(["vr", "status"], pid)
    assert now["on"] is False and now["state"] in ("off", "failed"), now
    assert game.ask(["get"], pid)["values"]["eyes.separation"] == 1, "values are back"
    assert not list((lab / "turn").glob("*.ticket")), "the turn is given back"


def run():
    if not __debug__:
        raise RuntimeError("the live try test requires Python assertions")
    program, mod = map(Path, sys.argv[1:])
    root = Path(os.environ["XRSIM_DIR"]).resolve()  # the lab by its real name: the mod compares it with the runtime's manifest
    root.mkdir(parents=True, exist_ok=True)
    lab, run_dir, manifest = lab_for(root)
    local, trials = root / "local", root / "trials"
    local.mkdir()
    trials.mkdir()
    dll = root / "mod.dll"
    shutil.copy(mod, dll)
    judge = [sys.executable, "-E", "-c", PASSES]
    child = subprocess.Popen([program, "--seconds", "110"], cwd=program.parent,
                             env={**os.environ, "LOCALAPPDATA": str(local), "DS2VR_MOD": str(dll),
                                  "XR_RUNTIME_JSON": str(manifest), "XRSIM_DIR": str(run_dir)})
    try:
        until = time.monotonic() + 20
        while child.pid not in game.running():
            assert time.monotonic() < until and child.poll() is None, "no stand-in"
            time.sleep(0.05)
        session = SimpleNamespace(pid=child.pid, created=0, run=run_dir, scene="stand-in")
        pid = child.pid

        script(trials, "passes", '''
            stage.ask("set", "eyes.separation", "0")
            stage.sim("fov 45 45")
            stage.head(yaw=20)
            stage.look("screen")
            stage.expect(stage.ask("vr", "status")["state"] == stage.ready, "VR shows the game")
            ''')
        code, answer = attempt(trials, "passes", lab, session, dll, judge)
        assert (code, answer["outcome"], answer["looks"]) == (0, "passed", {"screen": "passed"}), answer
        evidence = Path(answer["evidence"])
        assert evidence == run_dir / "trials" / "001-passes", evidence
        assert {path.name for path in evidence.iterdir()} == {"screen.json", "screen_left.png", "screen_right.png", "result.json", "sheet.html"}
        assert (evidence / "screen_left.png").read_bytes().startswith(b"\x89PNG")
        assert answer["numbers"]["sim_frames"] > 0 and answer["numbers"]["vr_frames"] > 0, answer
        given_back(pid, lab)

        script(trials, "wrong", 'stage.expect(False, "the mod is wrong")\n')
        code, answer = attempt(trials, "wrong", lab, session, dll, judge)
        assert (code, answer["outcome"], answer["why"]) == (1, "failed", "the mod is wrong"), answer
        given_back(pid, lab)

        script(trials, "typo", 'raise RuntimeError("a script is code too")\n')
        code, answer = attempt(trials, "typo", lab, session, dll, judge)
        assert (code, answer["outcome"]) == (3, "broken") and "RuntimeError" in answer["why"], answer
        given_back(pid, lab)

        script(trials, "seen", 'stage.look("screen")\n')
        code, answer = attempt(trials, "seen", lab, session, dll, None)
        assert (code, answer["outcome"]) == (2, "unknown") and "judge.exe is not built" in answer["why"], answer
        given_back(pid, lab)

        script(trials, "underneath", 'stage.ask("reload")\nstage.look("after")\n')
        code, answer = attempt(trials, "underneath", lab, session, dll, judge)
        assert (code, answer["outcome"]) == (3, "broken") and "version changed" in answer["why"], answer
        given_back(pid, lab)

        script(trials, "silent", '''
            import shutil, tempfile
            from pathlib import Path
            elsewhere = tempfile.mkdtemp()  # the state of the simulator is still there to read, but nobody reads commands
            shutil.copy(stage.sim_folder / "state.json", elsewhere)
            stage.sim_folder, stage.sim_patience = Path(elsewhere), 0.5
            stage.head(yaw=5)
            ''')
        code, answer = attempt(trials, "silent", lab, session, dll, judge)
        assert (code, answer["outcome"]) == (3, "broken") and "the simulator did not take" in answer["why"], answer
        given_back(pid, lab)

        script(trials, "dies", f'import os, signal\nstage.look("alive")\nos.kill({pid}, signal.SIGTERM)\nstage.ask("status")\n')
        code, answer = attempt(trials, "dies", lab, session, dll, judge)
        assert (code, answer["outcome"]) == (3, "broken") and "the game stopped answering" in answer["why"], answer
        assert not list((lab / "turn").glob("*.ticket"))
    finally:
        if child.poll() is None:
            child.terminate()
        child.wait(timeout=10)


if __name__ == "__main__":
    run()
