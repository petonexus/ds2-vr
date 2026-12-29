"""The tool tests, each module in a process of its own and several side by side. A module that passed runs again only when
something that it read has changed (module_trace.py)."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

import kept
import machine

FOLDER = "tools/tests"
LEVEL = "TOOL_TEST_PARALLEL_LEVEL"


def workers(slots, env=os.environ):
    """How many modules at once: up to four, or what the variable says."""
    count = env.get(LEVEL) or str(max(1, min(slots, 4)))
    if not re.fullmatch(r"[1-9][0-9]*", count):
        raise machine.Failed(f"{LEVEL} must be a positive number of workers")
    return int(count)


def modules(root):
    """The files that `unittest discover -s tools/tests` loads."""
    folder = Path(root) / FOLDER
    packages = [path.parent.name for path in folder.glob("*/__init__.py")]
    if packages:
        raise machine.Failed(f"unittest also looks inside {', '.join(packages)}: teach tools/tool_tests.py about it")
    return sorted(path.name for path in folder.glob("test*.py"))


def identity(path, tree):
    """What a read of this path gave: the names in a folder, the content of a file of the project, and the size and time of
    any other file."""
    try:
        if os.path.isdir(path):
            return sorted(name for name in os.listdir(path) if name != "__pycache__")
        if Path(path).is_relative_to(tree.root):
            return kept.digest(path)
        info = os.stat(path)
        return [info.st_size, info.st_mtime_ns]
    except OSError:
        return None


def key(reads, programs, tree, computer):
    """A program that a module starts can read anything, so such a module depends on the whole project."""
    return kept.seal([kept.FORMAT, computer, tree.names, {path: identity(path, tree) for path in reads},
                      tree.whole if programs else None])


def steady(reads, programs, tree, since):
    """Whether nothing that the module read has changed since `since`, when `tree` was read."""
    for path in reads:
        path = Path(path)
        if path.is_relative_to(tree.root):
            name = path.relative_to(tree.root).as_posix()
            if name in tree.files and tree.files[name] != kept.digest(path):
                return False
        elif path.is_file() and path.stat().st_mtime >= since:
            return False
    return not programs or kept.Tree(tree.root).whole == tree.whole


def trace(root, name):
    """Run one module. -> (its report, or None unless it passed; what it printed)"""
    with tempfile.TemporaryDirectory(prefix="ds2vr-tool-tests-") as folder:
        report = Path(folder) / "report.json"
        result = subprocess.run([sys.executable, "-E", "-m", "tools.module_trace", name, str(report)], cwd=root, text=True,
                                encoding="utf-8", errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        try:
            told = json.loads(report.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            told = None
    return (None if result.returncode else told), result.stdout


def run(root, folder, count, fresh=False):
    """-> ({module: its tests, 0 when it failed}, {module: its kept result}, {module that failed: what it printed})"""
    root = Path(root)
    with machine.exclusive(folder / "tool-tests.lock"):
        since, tree, computer = time.time(), kept.Tree(root).now(), [kept.computer(), kept.watched(os.environ)]
        ledger, names = kept.Ledger(folder / "tool-tests.json"), modules(root)
        rows = ledger.rows()

        def still(row):
            return row["key"] == key(row.get("reads", ()), row.get("programs", True), tree, computer)

        green = {} if fresh else {name: rows[name] for name in names if name in rows and still(rows[name])}
        # The longest first. Forget them all now: what fails or never ends keeps nothing.
        todo = sorted((name for name in names if name not in green), key=lambda n: -rows.get(n, {}).get("seconds", 1e9))
        ledger.change(set(rows) - set(green))
        made = kept.origin(root) if todo else {}
        ran, failed = dict.fromkeys(todo, 0), {}

        def one(name):
            started = time.monotonic()
            told, output = trace(root, name)
            if told is None:
                failed[name] = output
                return
            ran[name], reads, programs = told["tests"], told["reads"], told["programs"]
            if steady(reads, programs, tree, since):
                ledger.change((), {name: dict(key=key(reads, programs, tree, computer), reads=reads, programs=programs,
                                              tests=ran[name], seconds=round(time.monotonic() - started, 1), **made)})

        with ThreadPoolExecutor(max_workers=count) as pool:
            list(pool.map(one, todo))
    return ran, green, failed
