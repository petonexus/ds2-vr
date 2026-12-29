"""Running one trial: the build goes into the game, both eyes come up, the script runs, the judge reads the pictures, the game
is given back neutral. The answer is one of four outcomes and never a guess: passed, failed (the mod did something wrong),
unknown (the evidence cannot be had) or broken (the bench, the scene or the script).
"""
import ast
import contextlib
import hashlib
import importlib.util
import json
import os
import re
import signal
import subprocess
import threading
import time
import traceback
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import machine
import saves
import sheet
import stage as stages

TRIALS = machine.ROOT / "lab" / "trials"
EXIT = {"passed": 0, "failed": 1, "unknown": 2, "broken": 3}
RANK = {"broken": 3, "failed": 2, "unknown": 1, "passed": 0}
JUDGE_CODE = {"passed": 0, "failed": 1, "unknown": 2}


def names(folder=TRIALS):
    """Every trial and what it proves, read without running anything."""
    found = {}
    for path in sorted(Path(folder).glob("*.py")):
        for node in ast.parse(path.read_text(encoding="utf-8")).body:
            if isinstance(node, ast.FunctionDef) and node.name == "trial":
                found[path.stem] = (ast.get_docstring(node) or "").split("\n")[0]
    return found


def load(name, folder=TRIALS):
    return load_checked(name, folder)[0]


def load_checked(name, folder):
    """Compile the bytes we fingerprint. A timestamp-based pyc may describe a different same-size edit."""
    path = Path(folder) / f"{name}.py"
    if not re.fullmatch(r"\w+", name) or not path.is_file():
        raise machine.Failed(f"no trial {name!r}; the trials are: {', '.join(names(folder)) or 'none'}")
    spec = importlib.util.spec_from_file_location(f"trial_{name}", path)
    module = importlib.util.module_from_spec(spec)
    try:
        source = path.read_bytes()
        exec(compile(source, str(path), "exec", dont_inherit=True), vars(module))
        return module.trial, hashlib.sha256(source).hexdigest()
    except (Exception, SystemExit) as problem:
        raise machine.Failed(f"trial {name} does not load: {type(problem).__name__}: {problem}") from None


@contextlib.contextmanager
def undisturbed():
    """A Ctrl+C while the game is being given back waits until it is."""
    if threading.current_thread() is not threading.main_thread():
        yield
        return
    previous = signal.signal(signal.SIGINT, lambda *_: None)
    try:
        yield
    finally:
        signal.signal(signal.SIGINT, previous)


def where(problem, script):
    """The line of the trial that failed, and how."""
    frames = [frame for frame in traceback.extract_tb(problem.__traceback__) if frame.filename == script.__code__.co_filename]
    place = f"{Path(frames[-1].filename).name}:{frames[-1].lineno} " if frames else ""
    return f"the script failed: {place}{type(problem).__name__}: {problem}"


class OtherHost(Exception):
    """The open game has the host of another checkout, and the only cure is to open it again."""


def swap(stage):
    """`job`: the mod of this checkout starts from nothing, with VR off, and polling for new files stops."""
    job = stage.ask("job", str(stage.dll), patience=60)
    if not job.get("ok"):
        if "another host" in str(job.get("why")):
            raise OtherHost(job["why"])
        raise stages.Failed(f"the game would not run this build: {job.get('why')}")
    stage.version = job["version"]
    expected = stage.context.get("dll_sha256")
    if expected:
        with stage.dll.open("rb") as dll:
            if hashlib.file_digest(dll, "sha256").hexdigest() != expected:
                raise stages.Broken("the DLL changed during the swap")
    now = stage.ask("status")
    stage.check_version(now)
    if os.path.normcase(os.path.normpath(now["dll"])) != os.path.normcase(os.path.normpath(stage.dll)):
        raise stages.Broken(f"the game runs {now['dll']}, not {stage.dll}")
    if not now["running"] or now["faults"]:
        raise stages.Failed(f"the mod did not come up: {now.get('last_fault') or 'it is not running'}")


def perform(script, stage, say, phases):
    """Everything that needs the game, from the job to giving it back. Returns why it ended, what could not be given back,
    the numbers of the end, and the traceback of a script that failed."""
    cause, last, trace = None, None, None

    @contextlib.contextmanager
    def phase(name):
        began = time.monotonic()
        say(f"{name}")
        try:
            yield
        finally:
            phases[name] = round(time.monotonic() - began, 2)

    try:
        stage.used()
        with phase("swap"):
            swap(stage)
        with phase("eyes"):
            stage.note(eyes_after_ms=stage.eyes().get("eyes_after_ms"))
            stage.neutral()
            stage.begin()
        with phase("script"):
            script(stage)
            if stage.context.get("burst_frames"):
                stage.burst(stage.context["burst_frames"])
            last = stage.verify()
    except OtherHost:
        raise  # nothing has started: the game is to be opened again
    except stages.Outcome as problem:
        cause = (problem.outcome, str(problem))
    except KeyboardInterrupt:
        cause = ("broken", "interrupted")
    except machine.Failed as problem:  # the session owner, say
        cause = ("broken", str(problem))
    except Exception as problem:  # the script is code too
        cause, trace = ("broken", where(problem, script)), traceback.format_exc()
    with phase("leave"), undisturbed():
        leftovers = stage.leave()
    return cause, leftovers, last, trace


def judge_one(command, look):
    """What judge.exe says of one look; anything it cannot say is unknown."""
    if command is None:
        return {"verdict": "unknown", "why": "judge.exe is not built, so the pictures cannot be read", "metrics": {}}
    try:
        done = subprocess.run([*command, *look.words()], capture_output=True, text=True, timeout=120)
        answer = json.loads(done.stdout.strip().splitlines()[-1])
        if JUDGE_CODE.get(answer["verdict"]) != done.returncode:
            raise ValueError(f"it said {answer['verdict']} and exited {done.returncode}")
        return {"verdict": answer["verdict"], "why": answer.get("why", ""), "metrics": answer.get("metrics", {})}
    except (OSError, subprocess.TimeoutExpired, ValueError, IndexError, KeyError) as problem:
        return {"verdict": "unknown", "why": f"judge.exe gave no answer: {problem}", "metrics": {}}


def judge(command, looks):
    """Judges every look, side by side: each is a program of its own."""
    with ThreadPoolExecutor(max_workers=4) as pool:
        for look, verdict in zip(looks, pool.map(lambda look: judge_one(command, look), looks)):
            look.verdict = verdict


def conclude(cause, looks, leftovers, expectations):
    """The outcome of the whole trial, why, and what else was found. A broken bench outweighs a failed mod, a failed mod
    what could not be told, and only a trial that passed is spoiled by a game that was not given back. The way back into
    the scene is no part of the trial: when it fails the verdict stands and the failure is said beside it."""
    lost = [text for text in leftovers if text.startswith(f"{stages.SCENE}:")]
    leftovers = [text for text in leftovers if text not in lost]
    found = [cause] if cause else []
    found += [(look.verdict["verdict"], f"look {look.name}: {look.verdict['why']}") for look in looks
              if look.verdict["verdict"] != "passed"]
    said = [f"broken: {text}" for text in lost]
    if found:
        said.extend(f"broken: {text}" for text in leftovers)
    elif leftovers:
        found = [("broken", "the game was not left neutral: " + "; ".join(leftovers))]
    if not found:
        return "passed", f"expectations held: {len(expectations)}; looks judged: {len(looks)}", said
    found.sort(key=lambda row: -RANK[row[0]])
    return found[0][0], found[0][1], [f"{outcome}: {why}" for outcome, why in found[1:]] + said


def numbers(stage, last):
    """The figures every trial shows, and what it noted itself."""
    shown = {"version": stage.version}
    if last:
        shown |= {"game_frames": last["frames"] - stage.first["frames"], "vr_frames": last["vr_frames"] - stage.first["vr_frames"],
                  "sim_frames": last["sim_frame"] - stage.first["sim_frame"], "pairs": last["pairs"]}
    return shown | stage.facts


def coverage(looks, expectations):
    """What the script actually checked, independent of the general session checks."""
    return "judged" if looks else "expectations" if expectations else "diagnostic"


def finish(name, number, stage, cause, leftovers, last, trace, phases):
    """The answer, with its evidence written beside the pictures: result.json and sheet.html."""
    outcome, why, also = conclude(cause, list(stage.looks.values()), leftovers, stage.expectations)
    result = {"outcome": outcome, "why": why, "trial": name, "number": number, "seconds": phases,
              "numbers": numbers(stage, last), "looks": {look.name: look.verdict["verdict"] for look in stage.looks.values()},
              "evidence": str(stage.folder), "context": stage.context, "coverage": coverage(stage.looks, stage.expectations)}
    full = result | {"also": also, "cleanup": leftovers, "expectations": stage.expectations, "traceback": trace,
                     "verdicts": {look.name: look.verdict for look in stage.looks.values()}}
    saves.write_atomic(stage.folder / "result.json", json.dumps(full, indent=1))
    try:
        saves.write_atomic(stage.folder / "sheet.html", sheet.render(full, list(stage.looks.values())))
    except (OSError, ValueError, KeyError, TypeError) as error:
        result["sheet_error"] = str(error)
    return result | ({"also": also} if also else {}) | ({"cleanup": leftovers} if leftovers else {})
