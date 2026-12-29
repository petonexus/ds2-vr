"""Whose turn it is to use the game: first come, first served across processes.

Each process that wants the game puts a ticket in lab/turn, a file named after the time it came, and keeps a byte lock on
it. Whoever holds the oldest living ticket goes first. A process that dies loses its lock with it, so its ticket counts for
nothing and the next one goes on. The lock file of machine.exclusive stays underneath, so two can never use the game at once,
even if a clock jumped back.
"""
import contextlib
import msvcrt
import os
import re
import sys
import time
from pathlib import Path

import machine

LOOK = 0.5  # seconds between two looks at those ahead
SAY = 30  # seconds between two reminders of who is ahead, when nothing changed


def alive(ticket):
    """A ticket lives as long as its process holds the lock. Getting the lock here means nobody held it."""
    try:
        with ticket.open("r+b") as file:
            try:
                msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError:
                return True
            msvcrt.locking(file.fileno(), msvcrt.LK_UNLCK, 1)
    except FileNotFoundError:
        return False
    except OSError:  # it cannot even be opened: whoever has it is alive
        return True
    with contextlib.suppress(OSError):
        ticket.unlink()  # left by a process that is gone
    return False


def waiting(folder):
    """The living tickets, oldest first."""
    return [ticket for ticket in sorted(folder.glob("*.ticket")) if alive(ticket)]


def describe(ticket, now):
    came, pid, who = ticket.stem.split("-", 2)
    return f"{who} (pid {pid}, {max(0, now - int(came) / 1e9):.0f} s)"


def lock(ticket):
    """Another process looking at the ticket right now may hold the byte for a moment."""
    for _ in range(100):
        try:
            return msvcrt.locking(ticket.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            time.sleep(0.01)
    raise machine.Failed("cannot lock the ticket for the turn")


@contextlib.contextmanager
def take(lab, who, wait=1800, first=False):
    """Waits for the turn, holds it inside the block, and gives it back also when the block fails or the process is killed.
    `first` goes before everybody who waits, for a person who wants to play now."""
    folder = Path(lab) / "turn"
    folder.mkdir(parents=True, exist_ok=True)
    mine = folder / f"{0 if first else time.time_ns():020d}-{os.getpid()}-{re.sub(r'[^A-Za-z0-9_.]+', '_', who)[:40]}.ticket"
    deadline = time.monotonic() + wait
    with mine.open("xb") as ticket:
        try:
            lock(ticket)
            told, when = None, 0.0
            while ahead := [t for t in waiting(folder) if t < mine]:
                names = ", ".join(describe(t, time.time()) for t in ahead)
                if time.monotonic() >= deadline:
                    raise machine.Failed(f"no turn after {wait} s; ahead of {who}: {names}")
                if ahead != told or time.monotonic() - when >= SAY:
                    print(f"[turn] {who} waits behind {names}", file=sys.stderr, flush=True)
                    told, when = ahead, time.monotonic()
                time.sleep(LOOK)
            with machine.exclusive(folder / "turn.lock", timeout=max(1, deadline - time.monotonic())):
                yield
        finally:
            ticket.close()
            with contextlib.suppress(OSError):
                mine.unlink()
