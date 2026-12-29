"""Several short trials of one scene in one turn of the queue. Between two of them the game is given back and the mod starts anew, as
the queue itself does, so none inherits anything. One that fails does not keep the next from its turn."""
import json
import os
import time

import machine
import saves
import stage as stages
import trial

LATEST = 400  # seconds after which no other one begins. The queue stops a trial at 540


def again(stage):
    """Gives the game back and begins again, or says why it cannot."""
    if left := stage.leave():
        return "the game was not left neutral: " + "; ".join(left)
    stage.context.pop("restore_private_scene", None)  # each says for itself whether its scene has to be loaded again
    trial.swap(stage)
    stage.eyes()
    stage.neutral()
    stage.begin()


def one(stage, name, script, home):
    """Its outcome and why, with its numbers and pictures in a folder of its own."""
    stage.folder, stage.facts, stage.expectations, stage.looks = home / name, {}, [], {}
    stage.folder.mkdir(exist_ok=True)
    began = time.monotonic()
    try:
        script(stage)
        stage.verify()
        outcome, why = "passed", f"expectations held: {len(stage.expectations)}"
    except stages.Outcome as problem:
        outcome, why = problem.outcome, str(problem)
    except Exception as problem:  # the script is code too
        outcome, why = "broken", trial.where(problem, script)
    said = dict(outcome=outcome, why=why, seconds=round(time.monotonic() - began, 1))
    saves.write_atomic(stage.folder / "said.json", json.dumps(said | dict(numbers=stage.facts, expectations=stage.expectations), indent=1, default=str))
    return said


def run_several(stage, clock=time.monotonic):
    names = [name for name in os.environ.get("DS2VR_TRIAL_NAMES", "").split(",") if name]
    if not names:
        stage.broken("DS2VR_TRIAL_NAMES names no trial")
    scripts = {}  # all of them first: a name that does not load costs no minute of the game
    for name in names:
        scripts[name if name not in scripts else f"{name}_{1 + sum(key == name or key.startswith(name + '_') and key[len(name) + 1:].isdigit() for key in scripts)}"] = trial.load(name)
    home, facts, held, looks, began, said, stuck = stage.folder, stage.facts, {}, {}, clock(), {}, None
    waiting = list(scripts)
    try:
        while waiting:
            name = waiting.pop(0)
            if said and not stuck:
                try:
                    stuck = again(stage)
                except (stages.Outcome, machine.Failed) as problem:
                    stuck = str(problem)
            if stuck or clock() - began > LATEST:
                said.setdefault(name, dict(outcome="not reached", why=stuck or "the time was up"))
                continue
            if name not in said:
                waiting += [name]  # what the bench breaks has a second go when the others are done
            said[name] = one(stage, name, scripts[name], home)
            if said[name]["outcome"] != "broken" and name in waiting:
                waiting.remove(name)
            held[name] = [dict(row, text=f"{name}: {row['text']}") for row in stage.expectations]
            for look in stage.looks.values():
                look.name = f"{name}/{look.name}"  # the judge reads them all at the end, and two trials may name one alike
            looks[name] = {look.name: look for look in stage.looks.values()}
    finally:
        stage.folder, stage.facts, stage.expectations = home, facts, sum(held.values(), [])
        stage.looks = {key: look for mine in looks.values() for key, look in mine.items()}
        stage.note(several=said)
    worst = [name for name, row in said.items() if row["outcome"] != "passed"]
    if not worst:
        return
    text = "; ".join(f"{name} {row['outcome']}" + (f" ({row['why'][:150]})" if name in worst else "") for name, row in said.items())
    if any(said[name]["outcome"] == "failed" for name in worst):
        raise stages.Failed(text)
    stage.unknown(text)
