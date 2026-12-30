"""A bounded set of Git worktrees. Only a clean, explicitly returned checkout may change branches."""
import contextlib
import json
import os
import stat
import subprocess
from dataclasses import dataclass
from pathlib import Path

import machine

COUNT = 12
MARK = "vrdev-place.json"


def git(root, *args):
    result = subprocess.run(["git", "--no-optional-locks", "-c", "core.fsmonitor=false", *args],
                            cwd=root, capture_output=True, encoding="utf-8")
    if result.returncode:
        raise machine.Failed(result.stderr.strip() or f"git {args[0]} failed")
    return result.stdout.rstrip("\n")


def ordinary(path):
    """Reject links, including junctions with a missing target."""
    try:
        info = path.lstat()
    except FileNotFoundError:
        return
    if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise machine.Failed(f"unexpected link at {path}")


@dataclass
class Place:
    path: Path
    admin: Path
    branch: str
    head: str

    def state(self):
        marker = self.admin / MARK
        ordinary(marker)
        try:
            state = json.loads(marker.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return "unmanaged"
        if not isinstance(state, dict) or state.get("path") != str(self.path) or state.get("branch") != self.branch:
            return "unmanaged"
        if state.get("released") is False:
            return "reserved"
        if state.get("released") is True and state.get("head") == self.head:
            return "returned"
        return "changed since return"

    def mark(self, branch, released):
        data = dict(path=str(self.path), branch=branch, released=released)
        if released:
            data["head"] = self.head
        temp = self.admin / (MARK + ".new")
        with temp.open("x", encoding="utf-8") as stream:
            json.dump(data, stream)
        temp.replace(self.admin / MARK)

    def clean(self):
        for name in ("index.lock", "MERGE_HEAD", "CHERRY_PICK_HEAD", "REVERT_HEAD", "rebase-apply",
                     "rebase-merge", "sequencer", "BISECT_START", "locked"):
            if os.path.lexists(self.admin / name):
                raise machine.Failed(f"Git operation or lock: {name}")
        if git(self.path, "branch", "--show-current") != self.branch or git(self.path, "rev-parse", "HEAD") != self.head:
            raise machine.Failed("branch or HEAD changed")
        if any(entry[:2] != "H " for entry in git(self.path, "ls-files", "-v", "-z").split("\0") if entry):
            raise machine.Failed("index contains hidden or unmerged paths")
        status = git(self.path, "status", "--porcelain", "-z", "--ignored=matching", "--untracked-files=normal")
        for entry in status.split("\0"):
            if not entry or entry == "!! build/":
                continue
            if entry.startswith("!! ") and entry.endswith("__pycache__/"):
                cache = self.path / entry[3:]
                ordinary(cache)
                if cache.name == "__pycache__" and all(not item.is_symlink() and item.is_file() and item.suffix == ".pyc"
                                                       for item in cache.iterdir()):
                    continue
            raise machine.Failed("commit or move local changes, including ignored files")

    @contextlib.contextmanager
    def idle(self):
        """Hold the same locks used by the compiler, CTest and game commands through the switch."""
        self.clean()
        settings = machine.local_settings(self.path)
        lab = machine.lab_dir(self.path, settings)
        folder = machine.build_dir(self.path, settings)
        link = self.path / "build"
        if not lab.is_absolute():
            raise machine.Failed("use an absolute lab_dir")
        if link.is_junction():
            # Windows returns the substitute name with an extended-length prefix.
            target = os.readlink(link).removeprefix("\\\\?\\")
            if not folder.is_dir() or Path(target) != folder:
                raise machine.Failed("build junction points elsewhere")
        else:
            ordinary(link)
            if link.exists() and lab != link:
                raise machine.Failed("unexpected local build directory")
        with contextlib.ExitStack() as stack:
            for parent in (lab, folder.parent, folder, *(folder / p for p in machine.PRESETS)):
                ordinary(parent)
            locks = [lab / "session.lock", folder / "compiler.lock",
                     *(folder / p / "vrdev.lock" for p in machine.PRESETS)]
            for lock in locks:
                if lock.parent.is_dir():
                    ordinary(lock)
                    stack.enter_context(machine.exclusive(lock, timeout=0))
            for name in ("active.json", "session.json"):
                record = lab / name
                if os.path.lexists(record):
                    ordinary(record)
                    data = json.loads(record.read_text(encoding="utf-8"))
                    checkout = data.get("checkout") if isinstance(data, dict) else None
                    if not isinstance(checkout, str) or not Path(checkout).is_absolute() or Path(checkout) == self.path:
                        raise machine.Failed(f"lab session may use this checkout ({name})")
            self.clean()
            yield


class Pool:
    def __init__(self, root):
        self.root = machine.main_checkout(root)
        self.common = self.root / ".git"
        self.home = self.root.parent / "wt"
        ordinary(self.common)
        ordinary(self.home)
        if not self.common.is_dir() or self.home == self.root:
            raise machine.Failed("expected a normal repository with room for a sibling wt directory")
        self.paths = [self.home / f"{self.root.name}-p{i:02}" for i in range(1, COUNT + 1)]
        self.lock = self.common / "vrdev-places.lock"
        ordinary(self.lock)

    def registered(self):
        listing = git(self.root, "worktree", "list", "--porcelain", "-z")
        rows = {}
        for entry in listing.split("\0\0"):
            if entry:
                fields = dict(field.partition(" ")[::2] for field in entry.split("\0"))
                rows[Path(fields["worktree"])] = fields
        return rows

    def place(self, path, row):
        ordinary(path)
        ordinary(path / ".git")
        if "locked" in row or "prunable" in row or "branch" not in row or not (path / ".git").is_file():
            raise machine.Failed("locked, missing or detached worktree")
        admin = Path(git(path, "rev-parse", "--absolute-git-dir"))
        if admin.parent != self.common / "worktrees" or machine.main_checkout(path) != self.root:
            raise machine.Failed("different repository")
        ordinary(admin.parent)
        ordinary(admin)
        return Place(path, admin, row["branch"].removeprefix("refs/heads/"), row["HEAD"])

    def listing(self):
        rows = self.registered()
        yield f"Up to {COUNT} reusable worktrees in {self.home}"
        for path in self.paths:
            if path in rows:
                try:
                    place = self.place(path, rows[path])
                    yield f"{path.name}  {place.state()}  {place.branch}"
                except machine.Failed as error:
                    yield f"{path.name}  {error}"
            elif os.path.lexists(path):
                yield f"{path.name}  unmanaged"

    def release(self, path):
        with machine.exclusive(self.lock):
            rows = self.registered()
            if path not in self.paths or path not in rows:
                raise machine.Failed("run place done at the root of a managed worktree")
            place = self.place(path, rows[path])
            if place.state() not in ("reserved", "changed since return"):
                raise machine.Failed("this worktree has no matching reservation")
            with place.idle():
                place.mark(place.branch, True)
            return place.path

    def take(self, branch, start=None):
        if not branch or branch.startswith("-") or git(self.root, "check-ref-format", "--branch", branch) != branch:
            raise machine.Failed("expected a literal branch name")
        with machine.exclusive(self.lock):
            rows = self.registered()
            ref = f"refs/heads/{branch}"
            here = next((path for path, row in rows.items() if row.get("branch") == ref), None)
            if here and here not in self.paths:
                raise machine.Failed(f"{branch} is checked out at {here}")
            known = ref in git(self.root, "for-each-ref", "--format=%(refname)", ref).splitlines()
            if known and start is not None:
                raise machine.Failed("a starting revision is only for a new branch")
            revision = ref if known else start or "refs/heads/main"
            commit = git(self.root, "rev-parse", "--verify", "--end-of-options", f"{revision}^{{commit}}")
            if "build" in git(self.root, "ls-tree", "--name-only", commit).lower().splitlines():
                raise machine.Failed("target revision tracks the build directory")
            skipped, vacant = [], []
            for path in [here] if here else self.paths:
                if path not in rows:
                    if not os.path.lexists(path):
                        vacant.append(path)
                    continue
                with contextlib.ExitStack() as stack:
                    try:
                        place = self.place(path, rows[path])
                        if (state := place.state()) != "returned":
                            raise machine.Failed(state)
                        stack.enter_context(place.idle())
                    except (OSError, ValueError, machine.Failed) as error:
                        skipped.append(f"{path.name}: {error}")
                        continue
                    # Once a switch starts, any failure must stop the request.
                    if not here:
                        args = [branch] if known else ["--no-track", "-c", branch, commit]
                        git(path, "switch", "--no-guess", "--no-overwrite-ignore", *args)
                    place.mark(branch, False)
                    return path, skipped
            if not vacant:
                raise machine.Failed("no available worktree: " + ("; ".join(skipped) or "all paths are occupied"))
            path = vacant[0]
            args = [str(path), branch] if known else ["--no-track", "-b", branch, str(path), commit]
            git(self.root, "worktree", "add", *args)
            self.place(path, self.registered()[path]).mark(branch, False)
            return path, skipped
