"""mutate [path ...] try one change at a time on lines changed since origin/main, in a private lab copy"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import limits
import machine


def sensitive(name):
    path = Path(name)
    return (path.as_posix().lower().startswith(("src/loader/", "src/decima/"))
            or path.stem.lower() in {"install", "remove", "saves", "guard", "runner", "jobs", "land", "mutate",
                                     "machine", "vrdev", "game", "game_record", "play_home", "owner", "session"} or path.name == "game.toml")


def changed(diff):
    for start, count in re.findall(r"^@@ -\d+(?:,\d+)? \+(\d+)(?:,(\d+))? @@", diff, re.M):
        yield from range(int(start), int(start) + int(count or 1))


PAIRS = {"true": "false", "True": "False", "<=": ">", ">=": "<", "==": "!=", "&&": "||", "and": "or"}
PAIRS.update({b: a for a, b in PAIRS.items()})
TOKEN = re.compile(r"""(?:"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')|(?P<op>\b(?:[Tt]rue|[Ff]alse|and|or)\b|<=|>=|==|!=|&&|\|\||(?<=\s)[<>](?=\s))""")


def flip(line):
    code = re.split(r"//|#", line, maxsplit=1)[0]
    if code.strip().startswith(("/*", "*")):
        return None
    for token in TOKEN.finditer(code):
        if token["op"]:
            return line[:token.start()] + PAIRS[token[0]] + line[token.end():]
    return None


def git(*args):
    proc = subprocess.run(["git", *args], cwd=machine.ROOT, encoding="utf-8", capture_output=True)
    if proc.returncode:
        raise machine.Failed(proc.stderr.strip() or "git failed")
    return proc.stdout.strip()


def lines(paths):
    base = git("merge-base", "HEAD", "origin/main")
    allowed = set(limits.project_files(machine.ROOT))
    names = set(git("diff", "--name-only", "--no-renames", "-z", base, "--", *paths).split("\0"))
    untracked = set(git("ls-files", "-z", "--others", "--exclude-standard", "--", *paths).split("\0"))
    for name in sorted((names | untracked) & allowed):
        if not name.startswith(("src/", "tools/")) or name.startswith("tools/tests/"):
            continue
        if Path(name).suffix not in (".cpp", ".h", ".py"):
            continue
        text = (machine.ROOT / name).read_text(encoding="utf-8").splitlines()
        numbers = range(1, len(text) + 1) if name in untracked else changed(git("diff", "-U0", base, "--", name))
        matches = [n for n in numbers if flip(text[n - 1]) is not None]
        if matches:
            yield name, matches


def trial(root, changes, test):
    blocked = False
    for name, numbers in changes.items():
        file = root / name
        original = file.read_bytes()
        lines = original.decode("utf-8").splitlines(keepends=True)
        for number in numbers:
            new = flip(lines[number - 1])
            if new is None:
                continue
            try:
                file.write_bytes("".join(lines[:number - 1] + [new] + lines[number:]).encode("utf-8"))
                result = test()
            finally:
                file.write_bytes(original)
            print(f"{name}:{number} {result}: {new.strip()}", flush=True)
            if result != "caught" and sensitive(name):
                blocked = True
    return blocked


def run(*paths):
    changes = dict(lines(paths))
    if not changes:
        print("no changed comparisons or booleans")
        return 0
    lab = machine.lab_dir(machine.ROOT, machine.local_settings())
    lab.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=lab, prefix="mutation-") as temp:
        root = Path(temp)
        for name in limits.project_files(machine.ROOT):
            file = machine.ROOT / name
            if file.is_symlink() or not file.resolve().is_relative_to(machine.ROOT):
                raise machine.Failed("no links in the mutation copy")
            (root / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(file, root / name)
        # No game settings, no Git remote, no writes in the working checkout. Reuse just the simulator and dependencies.
        (root / "local.toml").write_text(f"lab_dir = '{lab.as_posix()}'\n", encoding="utf-8")
        build = machine.build_dir(root, {"lab_dir": lab})
        env = {**os.environ, "PYTHONDONTWRITEBYTECODE": "1"}

        def test():
            command = ([sys.executable, "-B", "-m", "unittest", "discover", "-s", "tools/tests"] if python else
                       [sys.executable, "-B", "tools/vrdev.py", "test", "."])
            try:
                result = subprocess.run(command, cwd=root, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        text=True, encoding="utf-8", errors="replace", timeout=300)
            except subprocess.TimeoutExpired:
                return "timeout"
            if not result.returncode:
                return "survived"
            if "build failed:" in result.stdout or "SyntaxError:" in result.stdout or "configure failed:" in result.stdout:
                return "invalid build"
            if "FAILED (failures=" in result.stdout or "Test Failed." in result.stdout or "***Failed" in result.stdout:
                return "caught"
            return "inconclusive"

        blocked = False
        try:
            for python in (True, False):
                group = {name: ids for name, ids in changes.items() if name.endswith(".py") == python}
                if not group:
                    continue
                if test() != "survived":
                    raise machine.Failed("baseline tests failed in the lab copy")
                blocked |= trial(root, group, test)
        finally:
            if build.parent.resolve() == (lab / "build").resolve() and build.name.startswith(root.name + "-") and build.exists():
                shutil.rmtree(build)
        return int(blocked)
