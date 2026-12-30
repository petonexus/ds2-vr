"""reuse a worktree and its builds: place <branch> [start], place done from that worktree, or place to list"""
import sys
from pathlib import Path

import machine
import places


def run(branch=None, start=None):
    try:
        pool = places.Pool(machine.ROOT)
        if branch is None:
            for line in pool.listing():
                print(line)
        elif branch == "done":
            if start is not None:
                raise machine.Failed("run place done from the worktree you are returning")
            print(f"Released {pool.release(Path.cwd())}")
        else:
            path, skipped = pool.take(branch, start)
            for reason in skipped:
                print(f"[skip] {reason}", file=sys.stderr)
            print(path)
    except (OSError, ValueError) as error:
        raise machine.Failed(f"cannot manage worktrees: {error}") from error
    return 0
