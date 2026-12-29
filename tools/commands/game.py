"""talk to the running game: game status, log, shot <name>, get, set <name> <number>, camera <seconds> [--evidence --pid <n>], reload [dll], first, open, close, serve, window, standing, or anything game help
lists. game checklist [file] keeps the list of what to test in the next opening in the headset, or shows it.
game build compiles the mod and waits until the game runs it. game try <trial> [--scene NAME] [--keep ISSUE] [--full or --burst for smoke]
runs a trial of this checkout's mod in the open game (game trials lists them). game batch TRIAL@SCENE ... groups
independent trials by scene. --pid <n> chooses one of several. Answers are JSON"""
from concurrent.futures import ThreadPoolExecutor, wait
from contextlib import contextmanager, redirect_stdout
import json
import re
import shutil
import signal
import sys
import threading
import time
import traceback

import bench_data
import camera_evidence
import game
import machine
import native
import run_files
import runner
import stage as stages
import trial
import turn


def build(pid, target="mod_dll"):
    """Builds this checkout's DLL and has the game run it. From then on the game follows this checkout's builds."""
    tools, env = machine.toolchain()
    settings, preset = machine.local_settings(), machine.PRESETS[0]
    output = machine.build_dir(machine.ROOT, settings) / preset
    with machine.exclusive(output / "vrdev.lock"):
        return rebuild(pid, target, output, tools, env, machine.compile_dir(machine.ROOT, settings) / preset)


def rebuild(pid, target, output, tools, env, tree):
    before = game.ask(["status"], pid)
    started = time.monotonic()
    machine.step("build", [tools["cmake"], "--build", tree, "--target", target], machine.ROOT, env)
    lines = game.ask(["log", "1"], pid)["lines"]
    # After a trial, or with another checkout's DLL in the game, nothing looks at this file any more: name it. A game that
    # follows it already may have taken it by itself.
    mine, asked = output / "mod" / "ds2vr_mod.dll", time.monotonic() + 1
    while time.monotonic() - started < 60:
        if asked and time.monotonic() > asked:
            asked = None
            reply = game.ask(["reload", str(mine)], pid)
            if not reply.get("ok"):
                return {"ok": False, "why": reply.get("why", "the game refused the build")}
        now = game.ask(["status"], pid)
        if now["version"] != before["version"] and now["running"]:
            return {"ok": True, "seconds": round(time.monotonic() - started, 2), "version": now["version"]}
        last = game.ask(["log", "1"], pid)["lines"]
        if last != lines and "did not start" in last[-1]:
            return {"ok": False, "why": last[-1]}
        time.sleep(0.05)
    return {"ok": False, "why": "the game did not take a new version; was anything changed?", "dll": before["dll"]}


@contextmanager
def finish_restore():
    """Defer Ctrl+C only across the bounded off and readback commands on the CLI thread."""
    if threading.current_thread() is not threading.main_thread() or signal.getsignal(signal.SIGINT) != signal.default_int_handler:
        yield
        return
    interrupted = False

    def remember(*_):
        nonlocal interrupted
        interrupted = True

    previous = signal.signal(signal.SIGINT, remember)
    try:
        yield
    finally:
        signal.signal(signal.SIGINT, previous)
    if interrupted:
        raise KeyboardInterrupt


def camera(pid, *arguments, capture=None, guard=None):
    """Sample the forced camera during an attended walk, optionally capturing each phase."""
    if len(arguments) != 1 or arguments[0] not in {str(i) for i in range(1, 11)}:
        return {"ok": False, "why": "camera needs a whole number of seconds from 1 to 10"}
    pid = game.choose(pid)
    seconds = int(arguments[0])
    interval = 0.25
    origin = time.monotonic()
    result = dict(ok=False, pid=pid, frames=0, samples=0, trace=[])

    def record(phase, **details):
        row = dict(phase=phase, ms=round(1000 * (time.monotonic() - origin)), **details)
        result["trace"].append(row)
        return row

    def ask(*words, deadline=None, before_write=None):
        if before_write is not None:
            reply = game.ask(list(words), pid, before_write=before_write)
        elif deadline is None:
            reply = game.ask(list(words), pid)
        else:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise game.NoGame("camera trial deadline exceeded")
            reply = game.ask(list(words), pid, patience=min(5, remaining))
            if time.monotonic() > deadline:
                raise game.NoGame("camera reply exceeded the trial deadline")
        if not reply.get("ok"):
            raise game.NoGame(reply.get("why", "command refused"))
        return reply

    def flag(*args, deadline=None):
        return ask("call", "camera", *args, deadline=deadline).get("value")

    def status(row, deadline=None):
        reply = ask("status", deadline=deadline)
        if (type(reply.get("running")) is not bool or type(reply.get("frames")) is not int or
                type(reply.get("version")) is not int or reply["frames"] < 0 or reply["version"] < 0):
            raise game.NoGame("invalid status reply")
        row.update(running=reply["running"], frames=reply["frames"], version=reply["version"])
        return row

    def same_mod(now):
        if not now["running"] or now["version"] != before["version"]:
            raise game.NoGame("mod stopped or changed")

    def check(phase, expected, why, deadline=None):
        if deadline is not None and guard is not None:
            guard()
        row = record(phase)
        row["flag"] = flag(deadline=deadline)
        if row["flag"] != expected:
            raise game.NoGame(why)
        same_mod(status(row, deadline=deadline))
        return row

    def take(phase, state):
        record(phase, event="capture_start", frames=state["frames"],
               version=state["version"], flag=state["flag"])
        try:
            capture(phase)
        except game.NoGame as problem:
            raise game.NoGame(f"{phase} capture failed: {problem}") from None
        finally:
            record(phase, event="capture_end")

    def finish_picture(picture, deadline, last):
        # The picture is only valid while the same mod and the same camera are still active.
        try:
            picture.result(timeout=max(0, deadline - time.monotonic()))
        except TimeoutError:
            raise game.NoGame("during capture exceeded the trial deadline") from None
        if time.monotonic() > deadline:
            raise game.NoGame("during capture exceeded the trial deadline")
        verified = check("during", 1, "camera did not stay on during capture", deadline=deadline)
        if verified["frames"] < last:
            raise game.NoGame("frame count went backwards during capture")
        result["during_confirmed"] = True
        return verified["frames"]

    worker = None
    try:
        before = status(record("precheck"))
        if not before["running"] or not before["frames"]:
            return dict(result, why="no running frames")
        before["flag"] = flag()
        if before["flag"] != 0:
            return dict(result, why="the camera was not off")
        if capture is not None:
            take("before", before)
            verified = check("before", 0, "the camera was not off after before capture")
            if verified["frames"] <= before["frames"]:
                raise game.NoGame("no frame progress before enabling the camera")
            before = verified
        attempted = False

        def admit():
            nonlocal attempted
            if guard is not None:
                guard()
            attempted = True

        try:
            enabled = record("enable")
            enabled["flag"] = ask("call", "camera", "1", "0.25", before_write=admit).get("value")
            if enabled["flag"] != 1:
                raise game.NoGame("camera did not switch on")
            started = time.monotonic()
            walk_end = started + seconds
            deadline = walk_end + interval
            skip_until = started
            verified_frames = before["frames"]
            picture = None
            for tick in range(1, 4 * seconds + 1):
                target = started + tick * interval
                if picture is not None:
                    done, _ = wait([picture], timeout=max(0, target - time.monotonic()))
                    if done:
                        verified_frames = finish_picture(picture, deadline, before["frames"] + result["frames"])
                        picture = None
                        skip_until = time.monotonic()
                if target < skip_until:
                    continue
                time.sleep(max(0, target - time.monotonic()))
                if time.monotonic() > deadline:
                    raise game.NoGame("camera sampling exceeded the trial deadline")
                now = check("sample", 1, "camera did not stay on", deadline=deadline)
                skip_until = time.monotonic()
                progress = now["frames"] - before["frames"]
                if progress <= result["frames"] or now["frames"] < verified_frames:
                    raise game.NoGame("no frame progress")
                result["frames"] = progress
                result["samples"] += 1
                if capture is not None and worker is None and tick >= 2 * seconds:
                    if time.monotonic() >= walk_end:
                        raise game.NoGame("camera trial ended before during capture")
                    # Only image readback runs in parallel. Keep all camera calls on the polling thread.
                    worker = ThreadPoolExecutor(max_workers=1)
                    picture = worker.submit(take, "during", now)
            if picture is not None:
                finish_picture(picture, deadline, before["frames"] + result["frames"])
            if time.monotonic() > deadline:
                raise game.NoGame("camera trial deadline exceeded")
            if result["samples"] < 2:
                raise game.NoGame("fewer than two camera samples")
            if capture is not None and worker is None:
                raise game.NoGame("during capture did not complete")
        except game.NoGame as problem:
            result["why"] = str(problem)
        finally:
            if attempted:
                with finish_restore():
                    result["restored"] = False
                    restored = record("restore")
                    failure = "still on"
                    try:
                        off = flag("0", "0")
                        restored["flag"] = flag()
                        result["restored"] = off == 0 and restored["flag"] == 0
                    except game.NoGame as problem:
                        failure = str(problem)
                    if not result["restored"]:
                        failure = "could not confirm camera restore: " + failure
                        result["why"] = f'{result["why"]}. {failure}' if "why" in result else failure
        if capture is not None and "why" not in result:
            same_mod(status(restored))
            time.sleep(interval)
            after = check("after", 0, "camera did not stay off after restore")
            if after["frames"] <= restored["frames"]:
                raise game.NoGame("no frame progress after camera restore")
            take("after", after)
            verified = check("after", 0, "camera did not stay off during after capture")
            if verified["frames"] < after["frames"]:
                raise game.NoGame("frame count went backwards during after capture")
    except game.NoGame as problem:
        result.setdefault("why", str(problem))
    except KeyboardInterrupt as problem:
        why = "camera trial interrupted"
        result["why"] = f'{why}. {result["why"]}' if "why" in result else why
        problem.camera_result = result
        raise
    finally:
        # On interruption or timeout, restore first. The bounded helper may still be unwinding.
        if worker is not None:
            worker.shutdown(cancel_futures=True)
    result["ok"] = "why" not in result
    return result


def compile_mod():
    """Builds the mod, and judge.exe where this checkout has one. Returns the DLL and the judge's command, or None without one."""
    settings = machine.local_settings()

    def available():
        # The session owner checks again before opening and while serving. Avoid a heavy build on a busy PC.
        runner.allowed(settings, serve=True)
        app = machine.steam_app()
        if app not in (0, machine.game_record()["game"]["steam_app"]):
            raise machine.Failed(f"Steam is running another game (app {app})")

    available()
    tools, env = machine.toolchain()
    native.build_slots(1, env)
    build = native.Build(machine.PRESETS[0], settings, tools, env)
    with build.lock():
        available()
        build.configure()
        build.build(["mod_dll"] + (["judge"] if (machine.ROOT / "lab" / "judge" / "CMakeLists.txt").is_file() else []))
    judge = build.output / "lab" / "judge" / "judge.exe"
    return build.output / "mod" / "ds2vr_mod.dll", [judge] if judge.is_file() else None


def open_session(settings, scene, fresh=False):
    """The open game, or a new one; with a scene, that scene. With fresh, the game is closed and opened again with the host of
    this checkout. The session owner's work, imported only here."""
    import session
    if scene == "private-room":
        # The game waits there without free movement, which only the mod of this checkout takes for an arrival. So its own mod has to
        # be in the game before the save is loaded, and the first way there is longer than another scene's.
        now = session.current(settings)
        return session.ensure(settings, scene, wait=420, fresh=fresh or bool(now and now.scene != scene))
    return session.ensure(settings, scene, fresh=True) if fresh else session.ensure(settings, scene)


def touch_session(settings):
    """Called by a trial at every pause and look. It steps back when a person has taken the game's window."""
    import session
    session.used(settings)
    found = session.read(settings)
    if found and found.get("state") == "busy":
        raise machine.Failed(found.get("why") or "someone is using the game's window")


def preferred():
    """With stand-ins of other agents' tests running beside it, the game a person means is the one of the session."""
    if len(game.running()) < 2:
        return None
    import session
    found = session.current(machine.local_settings())
    return found.pid if found else None


def keep_run(run, issue):
    """Marks the run so the cleanup of old runs leaves it alone."""
    mark = run / "keep"
    kept = set(mark.read_text(encoding="utf-8").split()) if mark.exists() else set()
    mark.write_text("\n".join(sorted(kept | {str(issue)})) + "\n", encoding="utf-8")


def new_folder(run, name):
    """The folder for the evidence of this trial, numbered after those before it in this run."""
    folder = run / "trials"
    folder.mkdir(parents=True, exist_ok=True)
    number = max((int(path.name.split("-")[0]) for path in folder.iterdir() if re.match(r"\d+-", path.name)), default=0) + 1
    folder /= f"{number:03d}-{name}"
    folder.mkdir()
    return folder, number


def scene_again(settings, scene, run):
    """Takes the game back into the scene of the session, for a trial that left the player elsewhere. None without a scene.
    `run` is the folder of the opening, whose private copy of the saves the way to the scene is counted in."""
    if not scene:
        return None

    def reload(ask, say, *, system_seen=False):
        import scenes  # another piece of the bench
        import session
        try:
            if system_seen:
                raise scenes.NoMap("the game showed [19] without the map during cleanup. No Start sent")
            scenes.travel(scenes.load(machine.lab_dir(machine.ROOT, settings), scene),
                          runner.private_saves(run, machine.game_record()), ask, say, time.monotonic() + 300)
        except Exception:
            session.forget_scene(settings)  # the player is somewhere else: the next trial that wants the scene is taken there
            raise
    return reload


def run_trial(name, scene, keep, full, trials, ready, phases, say, burst=False):
    from session import read
    if burst and (name != "smoke" or full):
        raise machine.Failed("--burst is for half-size smoke only")
    settings = machine.local_settings()
    lab = machine.lab_dir(machine.ROOT, settings)
    context = bench_data.revision(machine.ROOT)
    context.pop("files")
    script_file = trials / f"{name}.py"
    script, script_hash = trial.load_checked(name, trials)
    context.update(trial_sha256=script_hash, full=full, ready=ready)
    if burst:
        context["burst_frames"] = 12
    began = time.monotonic()
    say("build")
    dll, judge = compile_mod()
    phases["build"] = round(time.monotonic() - began, 2)
    context.update(dll_sha256=bench_data.digest(dll), judge_sha256=bench_data.digest(judge[0]) if judge else None)

    def still_current():
        if (not context["dll_sha256"] or bench_data.digest(dll) != context["dll_sha256"]
                or bench_data.digest(script_file) != script_hash):
            raise machine.Failed("the DLL or trial changed while waiting, submit the current build again")

    began = time.monotonic()
    with turn.take(lab, f"{machine.ROOT.name}:{name}"):
        taken = time.monotonic()
        still_current()
        previous = read({"lab_dir": lab}) or {}
        session = open_session(settings, scene)
        if previous.get("pid") != session.pid or previous.get("created") != session.created:
            mode = "open"
        elif previous.get("scene") != session.scene:
            mode = "scene"
        else:
            mode = "reuse"
        arrived = time.monotonic()
        context["wait"] = {"queue": round(taken - began, 3), mode: round(arrived - taken, 3)}
        for reopened in (False, True):
            if reopened:
                context["wait"]["reopen"] = round(time.monotonic() - arrived, 3)
            phases["wait"] = round(sum(context["wait"].values()), 2)
            manifest = bench_data.scene_info(lab, session.scene) or {}
            context.update(scene=session.scene, scene_sha256=manifest.get("scene_sha256"),
                           host_commit=getattr(session, "commit", None), graphics_sha256=bench_data.digest(session.run / "graphics.json"))
            still_current()
            folder, number = new_folder(session.run, name)
            if keep:
                keep_run(session.run, keep)
            stage = stages.Stage(session.pid, session.run, folder, dll, ready=ready, full=full, used=lambda: touch_session(settings),
                                 reload=scene_again(settings, session.scene, session.run))
            stage.context.update(context)
            try:
                cause, leftovers, last, trace = trial.perform(script, stage, say, phases)
                break
            except trial.OtherHost as problem:  # a DLL of another checkout's host: the one case where opening the game again is right
                shutil.rmtree(folder, ignore_errors=True)
                if reopened:
                    raise machine.Failed(f"the game still has another host after opening it again: {problem}") from None
                say("the game has the host of another checkout: opening it again")
                still_current()
                session = open_session(settings, scene, fresh=True)
    began = time.monotonic()
    say("judge")
    trial.judge(judge, list(stage.looks.values()))
    if judge and bench_data.digest(judge[0]) != context["judge_sha256"]:
        stage.context["judge_sha256"] = None
        cause = ("broken", "judge changed during the trial")
    phases["judge"] = round(time.monotonic() - began, 2)
    phases["total"] = round(sum(phases.values()), 2)
    return trial.finish(name, number, stage, cause, leftovers, last, trace, phases)


def attempt(name, scene=None, keep=None, full=False, *, trials=trial.TRIALS, ready="eyes", burst=False, batch=False):
    """One trial in the open game, with the answer as the one line of JSON on stdout. Exit 0 passed, 1 failed, 2 unknown,
    3 broken. `trials` and `ready` are for the tests: the stand-in game has no engine, so its VR stops at the screen."""
    phases = {}

    def say(text):
        print(f"[try] {text}", file=sys.stderr, flush=True)

    def broken(why):
        return {"outcome": "broken", "why": why, "trial": name, "seconds": phases, "evidence": None}

    try:
        with redirect_stdout(sys.stderr):  # the steps below print their progress; stdout is for the answer
            result = run_trial(name, scene, keep, full, trials, ready, phases, say, burst)
    except KeyboardInterrupt:
        result = broken("interrupted")
    except Exception as problem:  # whatever it is, the answer is still one line, and 1 is for a mod that failed
        if not isinstance(problem, (machine.Failed, game.NoGame)):
            problem = f"{type(problem).__name__}: {problem}\n{traceback.format_exc()}"
        print(problem, file=sys.stderr)
        result = broken(" | ".join(line.strip() for line in str(problem).splitlines() if line.strip())[:300])
    code = trial.EXIT[result["outcome"]]
    if batch and code == 0:
        if result.get("cleanup"):
            result["batch_stop"] = "cleanup failed, check the scene before continuing"
            code = trial.EXIT["broken"]
        elif result.get("coverage") == "diagnostic":
            result["batch_stop"] = "the script recorded no expectations or judged looks"
            code = trial.EXIT["unknown"]
    print(json.dumps(result, default=str), flush=True)
    return code


def try_command(words):
    burst = False
    name, scene, keep, full, rest = None, None, None, False, list(words)
    try:
        while rest:
            word = rest.pop(0)
            if word == "--scene":
                scene = rest.pop(0)
            elif word == "--keep":
                keep = int(rest.pop(0))
            elif word == "--full":
                full = True
            elif word == "--burst":
                burst = True
            elif word.startswith("-") or name:
                raise ValueError
            else:
                name = word
        if not name or (burst and (name != "smoke" or full)):
            raise ValueError
    except (IndexError, ValueError):
        print(json.dumps({"outcome": "broken", "why": "usage: game try <trial> [--scene NAME] [--keep ISSUE] [--full or --burst for smoke]", "trial": name}))
        return trial.EXIT["broken"]
    if burst:
        return attempt(name, scene, keep, full, burst=True)
    return attempt(name, scene, keep, full)


def run(*words):
    if words[:1] == ("batch",):
        lab = machine.lab_dir(machine.ROOT, machine.local_settings())
        for job in bench_data.plan(lab, words[1:])["order"]:
            # Every job enters through the usual permissions and releases its own turn.
            code = attempt(*job.split("@"), batch=True)
            if code:
                return code
        return 0
    if words[:1] == ("try",):
        return try_command(words[1:])
    if words[:1] == ("trials",):
        for name, what in trial.names().items():
            print(f"{name:<8} {what}")
        return 0
    if words[:1] == ("checklist",):
        print(json.dumps(run_files.command(machine.lab_dir(machine.ROOT, machine.local_settings()), *words[1:]), indent=2))
        return 0
    words, pid = list(words), None
    if len(words) == 4 and words[:3] == ["open", "--player", "--continue-game"]:
        import new_game
        import player_open
        resume = new_game.Continue(words[3])
        answer = player_open.session(machine.local_settings(), play=resume.visit, prepare=resume.prepare)
        print(json.dumps(answer))
        return 0 if answer["ok"] else 1
    if words == ["open", "--player", "--new-game"]:
        import new_game
        import player_open
        answer = player_open.session(machine.local_settings(), play=new_game.visit, prepare=new_game.prepare_copy)
        print(json.dumps(answer))
        return 0 if answer["ok"] else 1
    if words[:2] == ["open", "--player"] and "--check" in words:
        import player_open
        if len(words) != 6 or words[2] != "--again" or words[4] != "--check":
            raise machine.Failed("usage: game open --player --again RUN --check MODE")
        answer = player_open.session(machine.local_settings(), words[3], check=words[5])
        print(json.dumps(answer))
        return 0 if answer["ok"] else 1
    if words[:2] == ["open", "--player"] and (len(words) == 2 or len(words) in (4, 5) and words[2] == "--again" and words[4:] in ([], ["--smoother"])):
        import player_open
        answer = player_open.session(machine.local_settings(), words[3] if len(words) > 2 else None, smoother=len(words) == 5)
        print(json.dumps(answer))
        return 0 if answer["ok"] else 1
    if words and words[0] in ("first", "open", "close", "serve", "window", "standing"):
        print(json.dumps(runner.command(*words)))
        return 0
    if "--pid" in words:
        at = words.index("--pid")
        try:
            pid = int(words[at + 1])
        except (IndexError, ValueError):
            raise machine.Failed("--pid needs a number") from None
        del words[at:at + 2]
    if words[:1] == ["job"]:
        raise machine.Failed("job is how game try puts a build in; use game try or game build")
    pid = preferred() if pid is None else pid
    try:
        if words[:1] == ["camera"]:
            if len(words) == 3 and words[2] == "--evidence":
                answer = camera_evidence.record(camera, pid, words[1])
            else:
                answer = camera(pid, *words[1:])
        elif words[:1] == ["build"]:
            answer = build(pid, *words[1:])
        else:
            answer = game.ask(words or ["help"], pid)
    except game.NoGame as problem:
        raise machine.Failed(str(problem)) from None
    print(json.dumps(answer, indent=2, ensure_ascii=False))
    return 0 if answer.get("ok") else 1
