"""Start a new game in the verified temporary profile and stop at the first witnessed walk."""
import json
import os
import re
import shutil
import time
from pathlib import Path

import machine
import saves
from scenes import LOADING, RECAP, SAVE, SPLASH, TITLE

OBSERVATION = "new-game-observation.json"
START_LIMIT = 495
POLL = .15
PULSE = .55
ONSET_MM = 150
IDLE_MM = 30
MAX_WALK_MM = 2500
MODE_WAIT = 20


def prepare_copy(run, profile, record):
    """Set aside only the copied game slots, with the original account configuration still in the private profile."""
    run = Path(run).resolve(strict=True)
    home = (run / "profile").resolve(strict=True)
    source = Path(record["game"]["save_dir"]).expanduser().resolve(strict=True)
    documents = (home / "Documents").resolve(strict=True)
    copy = (documents / source.name).resolve(strict=True)
    if (Path(profile["USERPROFILE"]).resolve(strict=True) != home or home != run / "profile"
            or documents != home / "Documents" or copy != documents / source.name or saves.overlaps(run, source)):
        raise machine.Failed("new game requires a separate verified copy of the save folder")
    files, _ = saves.scan(copy)
    slots = sorted(Path(name) for name in files if SAVE.fullmatch(Path(name).name))
    if not slots:
        raise machine.Failed("fresh private profile did not have the copied save slots")
    archived = run / "before-new-game"
    archived.mkdir()
    for path in slots:
        destination = archived / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        (copy / path).rename(destination)
    remaining, _ = saves.scan(copy)
    if any(SAVE.fullmatch(Path(name).name) for name in remaining):
        raise machine.Failed("the private copy still has an old save slot")
    return len(slots)


def observation(path):
    try:
        with path.open("rb") as stream:
            text = stream.read(4097)
        row = json.loads(text) if len(text) <= 4096 else None
    except (OSError, UnicodeError, ValueError):
        return None
    return row if isinstance(row, dict) else None


def number(row, name):
    raw = row.get(name)
    return raw if type(raw) is int else None


def pages_of(row):
    mask = row.get("pages")
    return tuple(mask) if isinstance(mask, list) and len(mask) <= 16 and all(type(n) is int and 0 <= n < 256 for n in mask) else None


def footing(row):
    tick, epoch, distance = (number(row, field) for field in ("tick", "epoch", "forward_mm"))
    if row.get("walk_ready") is True and pages_of(row) == () and None not in (tick, epoch, distance):
        return tick, epoch, distance
    return None


def walk(seen, first, sample):
    """One forward pulse, and a release even if the witness or game stops."""
    seen.beat(.25)
    rest = footing(sample() or {})
    if not rest or rest[0] <= first[0] or rest[1] != first[1] or abs(rest[2] - first[2]) > IDLE_MM:
        return None
    try:
        seen.sim("stick l 0 0.55")
        for _ in range(4):
            seen.beat(PULSE / 4)
            row = sample() or {}
            if pages_of(row) not in ((), None):
                return None
            moved = footing(row)
            if moved and moved[0] > rest[0] and moved[1] == rest[1]:
                distance = moved[2] - rest[2]
                if distance > MAX_WALK_MM:
                    return None
                if distance >= ONSET_MM:
                    return {"walk_mm": distance, "walk_tick": moved[0], "epoch": moved[1],
                            **{k: number(row, k) for k in ("origin_x_mm", "origin_y_mm") if number(row, k) is not None}}
    finally:
        seen.sim("stick l 0 0")
    return None


def inspect_choice(seen, sample, clock, serial, pages, tick):
    # Development only. All input is to an already verified copy. Never generate menu choices in an unfamiliar scene.
    leaf = f"choice-{serial:02d}"
    seen.picture(leaf)
    print(f"review {leaf} pages {pages} tick {tick}", flush=True)
    decision = seen.run / (leaf + ".answer")
    start = clock()
    while clock() - start < 80:
        seen.beat(.16)
        row = sample() or {}
        if pages_of(row) != pages or row.get("faults") or row.get("walk_ready"):
            return
        if (number(row, "tick") or 0) <= tick or not decision.is_file():
            continue
        content = decision.read_text(encoding="ascii").strip().split()
        if len(content) != 2 or content[0] != str(tick):
            raise machine.Failed("expired choice")
        action = content[1]
        if action == "stop":
            raise machine.Failed("unverified choice stopped")
        if action == "wait":
            return
        if action != "a":
            raise machine.Failed("only the reviewed A prompt can be confirmed")
        return True
    raise machine.Failed("no reviewed choice")


def route(seen, sample, clock, review=inspect_choice, *, require_recovery=False, continuing=False, origin=None):
    began = clock()
    serial = 0
    selected = False
    resume = {}
    previous = None
    changed = began
    failed = flat = 0
    tick, failed_tick, flat_tick = -1, None, None
    heard = began
    while clock() - began < START_LIMIT:
        seen.beat(POLL)
        row = sample()
        if row is None or (fresh := number(row, "tick")) is None or fresh <= tick:
            if clock() - heard >= MODE_WAIT:
                raise machine.Failed(f"no fresh new-game witness for {MODE_WAIT} s; last state: {previous}")
            continue
        tick, heard = fresh, clock()
        pages = pages_of(row)
        if (pages, row.get("state")) != previous:
            previous, changed = (pages, row.get("state")), clock()
        next_failed, next_flat = (number(row, name) for name in ("scene_failed", "scene_flat"))
        if next_failed is not None and next_flat is not None:
            if next_flat > next_failed:
                raise machine.Failed("the witness reported flat before its scene failure")
            if next_failed < failed or next_flat < flat:
                raise machine.Failed("the scene recovery counters went backwards")
            if require_recovery and not selected and next_failed:
                raise machine.Failed("a scene failure was already present before new game")
            if next_failed > failed:
                failed_tick = tick
            if next_flat > flat:
                flat_tick = tick
            failed, flat = next_failed, next_flat
        if (number(row, "faults") or 0) > 0:
            raise machine.Failed("the mod faulted during new game")
        if continuing:
            if pages == (TITLE, 39):
                raise machine.Failed("unexpected new game confirmation while continuing")
            if selected and pages in ((LOADING,), (RECAP,)) and not resume.get("loading_tick"):
                resume.update(loading_tick=tick, loading_pages=list(pages))
            if selected and pages == (RECAP,) and clock() - changed >= 2:
                seen.sim("btn b press 150")
                changed = clock()
                continue
            if selected and pages == (TITLE,):
                if clock() - changed >= MODE_WAIT:
                    raise machine.Failed("Continue stayed at the title")
                continue
        if pages in ((TITLE,), (TITLE, 39)):
            if clock() - changed >= (2 if selected else 5):
                serial += 1
                if review(seen, sample, clock, serial, pages, tick):
                    confirm = sample() or {}
                    if pages_of(confirm) == pages and (number(confirm, "tick") or -1) >= tick and not confirm.get("faults"):
                        seen.sim("btn a press 150")
                        seen.expect(f"reviewed choice {serial} on pages {pages}", True, "a")
                        selected = True
                        if continuing:
                            resume.update(reviewed_continue=True, continue_tick=number(confirm, "tick"))
                changed = heard = clock()
            continue
        if selected:
            if row.get("state") == "failed" and clock() - changed >= MODE_WAIT:
                raise machine.Failed("VR failed and did not return to a flat screen")
            if pages and pages != (LOADING,) and clock() - changed >= MODE_WAIT:
                seen.picture("new-game-waiting")
                raise machine.Failed(f"new game awaits an unverified choice on pages {list(pages)}")
            if ready := footing(row):
                recovered = failed > 0 and flat == failed and failed_tick <= flat_tick
                if recovered and tick == flat_tick:
                    continue  # require a later first-person witness, before sending the forward pulse
                if require_recovery and (not recovered or failed != 1):
                    raise machine.Failed(f"expected one finished scene interruption before walking; failed={failed}, flat={flat}")
                direct = continuing and "loading_tick" not in resume
                if direct:
                    # On a fast load the next observation can already be in the world. Only a reviewed Continue
                    # and the exact same first anchor of the single verified checkpoint can replace a loading page.
                    point = (number(row, "origin_x_mm"), number(row, "origin_y_mm"))
                    if (None in point or point != origin or ready[1] != 1 or row.get("state") != "eyes"
                            or row.get("first_person") is not True or not resume.get("reviewed_continue")
                            or tick <= resume["continue_tick"]):
                        raise machine.Failed("the previous save was not seen loading or at its verified origin")
                if (motion := walk(seen, ready, sample)) is None:
                    continue
                if direct:
                    if (motion.get("origin_x_mm"), motion.get("origin_y_mm")) != origin:
                        raise machine.Failed("the resumed origin changed during movement")
                    resume["restored_origin_tick"] = tick
                seen.expect("first controlled walk", True, f"{motion['walk_mm']} mm after {clock() - began:.1f} s")
                if failed:
                    seen.expect("every observed scene failure reached a flat screen", recovered, f"{flat} of {failed}")
                result = {**motion, **resume, "seconds": round(clock() - began, 1), "scene_failed": failed,
                          "scene_flat": flat, "fallback_observed": recovered}
                if recovered:
                    result["recovery"] = {"failed_tick": failed_tick, "flat_tick": flat_tick, "eyes_tick": tick}
                return result
        elif pages and pages != (SPLASH,) and clock() - changed >= MODE_WAIT:
            seen.picture("new-game-waiting")
            raise machine.Failed(f"cannot verify the title on pages {list(pages)}")
    raise machine.Failed(f"new game did not give a confirmed walk in {START_LIMIT} s; last state: {previous}")


def visit(seen, again=False, smoother=False, *, clock=time.monotonic, require_recovery=False):
    archived = seen.run / "before-new-game"
    if again or smoother or not archived.is_dir():
        raise machine.Failed("the new game trial needs the fresh private profile prepared before launch")
    files, _ = saves.scan(archived)
    if not files or any(not SAVE.fullmatch(Path(name).name) for name in files):
        raise machine.Failed("the private archive does not identify the previous game slots")
    seen.start(False)
    result = route(seen, lambda: observation(seen.log.parent / OBSERVATION), clock, require_recovery=require_recovery)
    saves.write_atomic(seen.run / "new-game.json", json.dumps({**result, "archived_slots": len(files)}, indent=2))
    seen.end()


def private_slots(folder):
    files, _ = saves.scan(folder)
    return [Path(name) for name in files if SAVE.fullmatch(Path(name).name)]


class Continue:
    """Reopen only a verified, fresh checkpoint. The next game gets a new isolated
    Windows profile with the same progress and fit, and its own offline settings."""

    def __init__(self, source):
        if not re.fullmatch(r"[0-9]{8}-[0-9]{6}", source):
            raise machine.Failed("Continue requires a new-game run identifier")
        self.source = source
        self.origin = None

    def prepare(self, run, profile, record):
        import player_checks
        run = Path(run).absolute()
        source = run.parent / self.source
        if run.resolve(strict=True) != run or source == run:
            raise machine.Failed("Continue needs separate simulator runs")
        home = player_checks.private_home(source, source / player_checks.HOME)
        saves_name = Path(record["game"]["save_dir"]).name
        src = source / "profile/Documents" / saves_name
        archived = source / "before-new-game"
        dest = run / "profile/Documents" / saves_name
        anew = run / player_checks.HOME
        if (src.resolve(strict=True) != src or archived.resolve(strict=True) != archived
                or Path(profile["LOCALAPPDATA"]).resolve() / "ds2vr" != anew
                or saves.overlaps(source, Path(record["game"]["save_dir"]).expanduser().resolve())):
            raise machine.Failed("unverified profile path")
        audit = observation(source / "audit.json") or {}
        first = observation(source / "new-game.json") or {}
        closed = observation(source / "exit.json") or {}
        if (not audit.get("backup") or any(audit.get(k) != "same" for k in ("saves", "installation", "graphics"))
                or closed.get("code") != 0 or closed.get("origin") != "player visit"
                or not ONSET_MM <= (number(first, "walk_mm") or 0) <= MAX_WALK_MM):
            raise machine.Failed("the first visit did not finish a verified walk and restore the PC")
        proof, fit = source / "player.json", home / "fit.json"
        if not player_checks.ordinary(proof, 1 << 20) or not player_checks.ordinary(fit, 1 << 20):
            raise machine.Failed("unverified prior settings or checks")
        checks = json.loads(proof.read_text(encoding="utf-8"))
        if not isinstance(checks, list) or not checks or not all(isinstance(v, dict) and v.get("ok") is True for v in checks):
            raise machine.Failed("the new game visit did not pass")
        slots = private_slots(src)
        if len(slots) != 1 or len(slots[0].parts) != 2 or not slots[0].name.startswith("checkpointsave"):
            raise machine.Failed("expected a single identifiable checkpoint")
        slot = slots[0]
        profile_file = slot.with_name("profile.dat")
        if not all(player_checks.ordinary(src / f, 64 << 20) and (src / f).stat().st_size for f in (slot, profile_file)):
            raise machine.Failed("checkpoint or profile is not an ordinary file")
        checksum = saves.digest(src / slot)
        prior = private_slots(archived)
        if not prior or any(saves.digest(archived / f) == checksum for f in prior):
            raise machine.Failed("the checkpoint is not distinct from the old slots")
        count = prepare_copy(run, profile, record)
        if not player_checks.ordinary(dest / profile_file, 64 << 20):
            raise machine.Failed("unverified account in the fresh profile")
        (dest / profile_file).rename(run / "before-continue-profile.dat")
        anew.mkdir(parents=True, exist_ok=True)
        player_checks.private_home(run, anew)

        def transfer(before, after):
            info = before.stat()
            expected = saves.digest(before)
            with before.open("rb") as reader, after.open("xb") as writer:
                shutil.copyfileobj(reader, writer)
            os.utime(after, ns=(info.st_atime_ns, info.st_mtime_ns))
            if saves.digest(after) != expected or after.stat().st_size != info.st_size:
                raise machine.Failed("verification of the private copy failed")
            return dict(name=after.name, size=info.st_size, sha256=expected)

        checkpoint = transfer(src / slot, dest / slot)
        metadata = transfer(src / profile_file, dest / profile_file)
        transfer(fit, anew / "fit.json")
        if checkpoint["sha256"] != checksum or private_slots(dest) != [slot]:
            raise machine.Failed("another slot appeared before opening the game")
        receipt = dict(source_run=source.name, target_run=run.name, slot_count=1, checkpoint=checkpoint, profile=metadata)
        saves.write_atomic(run / "continue-input.json", json.dumps(receipt, indent=2))
        self.origin = (number(first, "origin_x_mm"), number(first, "origin_y_mm"))
        return count

    def visit(self, seen, again=False, smoother=False):
        if again or smoother or not (seen.run / "continue-input.json").is_file():
            raise machine.Failed("a verified checkpoint transfer is required")
        seen.start(True)
        result = route(seen, lambda: observation(seen.log.parent / OBSERVATION), time.monotonic, continuing=True,
                       origin=self.origin)
        saves.write_atomic(seen.run / "continue-game.json", json.dumps(result, indent=2))
        seen.end()
