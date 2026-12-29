"""Small local records. Investigation notes are immutable, CTest summaries rotate inside each build tree."""
from collections import Counter, defaultdict
import datetime as dt
import hashlib
import json
import os
import re
import sys
import time
from xml.etree import ElementTree

import machine
import saves


def attachments(folder):
    """A retained verdict can outlive its original images or poses."""
    import bench_data as data
    hashes = {}
    for item in folder.iterdir():
        if item.name != "result.json" and item.suffix.lower() in (".json", ".png"):
            digest = data.digest(item)
            if digest is None:
                raise OSError(f"cannot read {item.name}")
            hashes[item.name] = digest
    return hashes


def note(lab, topic, kind, message, evidence=None, next_step=None):
    import bench_data as data
    if not topic.strip() or not message.strip():
        raise machine.Failed("a note needs a topic and a finding")
    if evidence:
        path = data.evidence(lab, evidence)
        raw = path.read_bytes()
        row = data.record(path, raw)
        if not data.consistent(row, path.parent.name):
            raise machine.Failed("inconsistent trial summary or folder name")
    elif kind in ("observed", "ruled-out"):
        raise machine.Failed("a measured claim needs --evidence RUN/NNN-trial")
    now = dt.datetime.now(dt.timezone.utc)
    entry = dict(at=now.isoformat(), topic=topic, kind=kind, message=message, evidence=evidence, next=next_step,
                 **data.revision(machine.ROOT))
    if evidence:
        entry.update(outcome=row["outcome"], judged_looks=len(row.get("looks", {})), result_sha256=hashlib.sha256(raw).hexdigest(),
                     attachments=attachments(path.parent),
                     tested_commit=row.get("context", {}).get("commit"))
    folder = lab / "bench/notes"
    folder.mkdir(parents=True, exist_ok=True)
    # Each writer owns only its new file. A reader sees a whole note or none.
    saves.write_atomic(folder / f"{time.time_ns()}-{os.getpid()}.json", json.dumps(entry, indent=2))
    return entry


def handoff(lab, topic=None, peers=()):
    import bench_data as data
    current = data.revision(machine.ROOT)
    overlap = data.overlap(current, peers)
    notes, unreadable, scanned = [], 0, {}
    for path in sorted((lab / "bench/notes").glob("*.json"), reverse=True):
        try:
            row = data.read(path)
            if not all(isinstance(row.get(k), str) and row[k].strip() for k in ("topic", "kind", "message", "at")):
                raise ValueError("incomplete note")
            if topic and row["topic"].casefold() != topic.casefold():
                continue
            if row.get("evidence"):
                source = data.evidence(lab, row["evidence"])
                digest = data.digest(source)
                expected = row.pop("attachments", None)
                row["available"] = digest is not None and digest == row.get("result_sha256")
                row["media_verified"] = None  # older notes only fingerprinted the result
                if expected is not None and row["available"]:
                    if source not in scanned:
                        try:
                            scanned[source] = attachments(source.parent)
                        except OSError:
                            scanned[source] = None
                    row["media_verified"] = scanned[source] == expected
                    row["available"] = row["media_verified"]
            notes.append(row)
        except (OSError, ValueError, KeyError, TypeError, AttributeError, machine.Failed):
            unreadable += 1
    recent = data.history(lab, checkout=machine.ROOT.name, limit=5)
    latest = max((p.parent.name for p in (lab / "evidence/game").glob("*/headset.jsonl")
                  if data.RUN.fullmatch(p.parent.name)), default=None)
    headset = None
    if latest:
        try:
            headset = dict(available=True, **data.incident(lab, latest))
        except (OSError, ValueError, machine.Failed):
            headset = dict(run=latest, available=False)
    return dict(current=current, overlap=overlap, notes=notes, unreadable=unreadable, latest_headset=headset,
                recent_trials=recent["latest"], unreadable_trials=recent["unreadable"])


def stamp(path):
    try:
        info = path.stat()
        return info.st_mtime_ns, info.st_size
    except OSError:
        return None


def cases(path):
    rows = {}
    seen = set()
    for item in ElementTree.parse(path).getroot().findall("testcase"):
        name = item.attrib["name"]
        if name in seen:
            raise ValueError(f"duplicate CTest result for {name}")
        seen.add(name)
        status = item.get("status")
        if item.find("skipped") is not None or status in ("disabled", "notrun", "skipped"):
            continue
        failed = item.find("failure") is not None or item.find("error") is not None or status in ("fail", "failed")
        if failed or status in ("run", "passed", None):
            rows[name] = "fail" if failed else "pass"
    return rows


def summaries(folder):
    return sorted(path for path in folder.glob("*.json")
                  if re.fullmatch(r"[0-9]+-(test|check|unit|parallel|rest|serial)\.json", path.name))


def seed(folder):
    """Retain pre-history results before CTest replaces one report or splits a full check."""
    if not summaries(folder / "case-history"):
        for name in ("check.xml", "test.xml", "unit.xml"):
            remember(folder / name, None)


def remember(report, previous):
    """The build lock is held by the caller. An absent, old or broken report must never hide a CTest failure."""
    try:
        now = stamp(report)
        if not now or now == previous:
            return
        rows = cases(report)
        folder = report.parent / "case-history"
        folder.mkdir(exist_ok=True)
        saves.write_atomic(folder / f"{now[0]}-{report.stem}.json", json.dumps(rows))
        for old in summaries(folder)[:-40]:
            old.unlink(missing_ok=True)
    except (OSError, ValueError, ElementTree.ParseError, KeyError) as problem:
        print(f"[warn] cannot save CTest history for {report.name}: {problem}", file=sys.stderr)


def stability(lab, checkout=None):
    """A mixed result flags an investigation, never an automatic rerun or a flaky-test exemption."""
    counts = defaultdict(Counter)
    unreadable, reports = 0, 0
    for preset in machine.PRESETS:
        for folder in sorted((lab / "build").glob(f"*/{preset}")):
            tree = folder.parent.name
            if checkout and checkout not in (tree, tree.rpartition("-")[0]):
                continue
            saved = summaries(folder / "case-history")
            # check.xml may combine parallel and serial reports. Never count both the parts and the whole.
            for path in saved or [folder / "check.xml", folder / "test.xml", folder / "unit.xml"]:
                if not path.is_file():
                    continue
                try:
                    rows = json.loads(path.read_text(encoding="utf-8")) if saved else cases(path)
                    if not isinstance(rows, dict) or any(value not in ("pass", "fail") for value in rows.values()):
                        raise ValueError("malformed CTest summary")
                    for name, outcome in rows.items():
                        counts[tree, preset, name][outcome] += 1
                    reports += 1
                except (OSError, ValueError, TypeError, AttributeError, KeyError, ElementTree.ParseError):
                    unreadable += 1
    return dict(reports=reports, unreadable=unreadable,
                mixed=[dict(checkout=tree, preset=preset, case=name, **count)
                       for (tree, preset, name), count in sorted(counts.items()) if count["pass"] and count["fail"]],
                scope="Mixed outcomes in a build tree can also reflect code changes. Original failures still count.")
