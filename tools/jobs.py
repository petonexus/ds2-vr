"""Waiting for a game that may be slow, without ever blocking the one who waits."""
import queue
import threading
import time

import machine

STALL = 75


class Stalled(machine.Failed):
    pass


class Exited(Exception):
    """The game being waited on is gone: nothing it could still say is worth waiting for."""


def exited_after_disconnect(child, guard, deadline):
    """The server can close its handles just before Windows reports its exit code. Never resend the request."""
    until = min(deadline, time.monotonic() + 1)
    while child.poll() is None:
        guard()
        left = until - time.monotonic()
        if left <= 0:
            return False
        time.sleep(min(left, 0.05))
    return True


def wait(action, guard, deadline, child=None):
    """A blocked synchronous pipe read cannot keep the owner from closing the program, and neither can a game that has gone
    while it was asked: with `child`, the wait ends within a quarter of a second of its exit."""
    replies = queue.Queue()

    def send():
        try:
            replies.put(action())
        except Exception as exc:
            replies.put(exc)

    guard()
    if child is not None and child.poll() is not None:
        raise Exited()
    if deadline <= time.monotonic():
        raise Stalled("no progress within the time limit")
    threading.Thread(target=send, daemon=True).start()
    while (left := deadline - time.monotonic()) > 0:
        guard()
        if child is not None and child.poll() is not None:
            raise Exited()
        try:
            result = replies.get(timeout=min(left, 0.2))
        except queue.Empty:
            continue
        if isinstance(result, Exception):
            raise result
        return result
    raise Stalled("no progress within the time limit")
