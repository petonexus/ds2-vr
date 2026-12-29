import contextlib
import io
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import turn


class Turn(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.lab = Path(folder.name)
        patch = mock.patch.object(turn, "LOOK", 0.02)
        patch.start()
        self.addCleanup(patch.stop)
        self.enterContext(contextlib.redirect_stderr(io.StringIO()))  # who is ahead is said, but not here

    def tickets(self):
        return list((self.lab / "turn").glob("*.ticket"))

    def test_the_turn_is_given_back_when_the_block_ends_or_fails(self):
        with turn.take(self.lab, "one"):
            self.assertEqual(len(self.tickets()), 1)
        self.assertEqual(self.tickets(), [])
        with self.assertRaises(ZeroDivisionError), turn.take(self.lab, "two"):
            1 / 0
        self.assertEqual(self.tickets(), [])
        with turn.take(self.lab, "three"):
            pass

    def test_first_come_first_served_and_never_two_at_once(self):
        order, inside, most = [], [0], [0]
        guard = threading.Lock()
        holder_in, holder_go = threading.Event(), threading.Event()

        def user(name, hold=None):
            with turn.take(self.lab, name):
                with guard:
                    inside[0] += 1
                    most[0] = max(most[0], inside[0])
                    order.append(name)
                if hold:
                    holder_in.set()
                    holder_go.wait(10)
                time.sleep(0.05)
                with guard:
                    inside[0] -= 1

        threads = [threading.Thread(target=user, args=("a", True))]
        threads[0].start()
        self.assertTrue(holder_in.wait(5))
        for number, name in enumerate("bcdef", 2):
            threads.append(threading.Thread(target=user, args=(name,)))
            threads[-1].start()
            while len(self.tickets()) < number:  # each has come before the next
                time.sleep(0.005)
        holder_go.set()
        for thread in threads:
            thread.join(10)
        self.assertEqual(order, list("abcdef"))
        self.assertEqual(most[0], 1)

    def test_a_person_who_wants_to_play_goes_before_everybody_who_waits(self):
        order, go = [], threading.Event()

        def wait(name, **how):
            with contextlib.redirect_stderr(io.StringIO()), turn.take(self.lab, name, **how):
                order.append(name)

        with turn.take(self.lab, "now"):
            threads = [threading.Thread(target=wait, args=("agent",))]
            threads[0].start()
            time.sleep(0.3)
            threads.append(threading.Thread(target=wait, args=("person",), kwargs={"first": True}))
            threads[1].start()
            time.sleep(0.8)
        for thread in threads:
            thread.join(10)
        self.assertEqual(order, ["person", "agent"])

    def test_a_waiter_says_who_is_ahead(self):
        told = io.StringIO()

        def wait_and_leave():
            with turn.take(self.lab, "late"):
                pass

        with turn.take(self.lab, "holder_name"), contextlib.redirect_stderr(told):
            late = threading.Thread(target=wait_and_leave)
            late.start()
            end = time.monotonic() + 5
            while not told.getvalue() and time.monotonic() < end:
                time.sleep(0.01)
        late.join(5)
        self.assertRegex(told.getvalue(), r"late waits behind holder_name \(pid \d+, \d+ s\)")

    def test_waiting_too_long_names_who_is_ahead(self):
        with turn.take(self.lab, "slow_holder"):
            with self.assertRaisesRegex(machine.Failed, "no turn after 0.3 s; ahead of impatient: slow_holder"):
                with turn.take(self.lab, "impatient", wait=0.3):
                    pass
        self.assertEqual(self.tickets(), [])

    def test_a_clock_that_jumped_back_does_not_let_two_in_at_once(self):
        inside, second_in = threading.Event(), threading.Event()

        def late_comer():
            with mock.patch.object(turn.time, "time_ns", return_value=5):  # a ticket older than any
                with turn.take(self.lab, "jumped"):
                    second_in.set()

        with turn.take(self.lab, "first"):
            thread = threading.Thread(target=late_comer)
            thread.start()
            time.sleep(0.4)
            self.assertFalse(second_in.is_set(), "the lock under the tickets keeps it out")
        thread.join(5)
        self.assertTrue(second_in.is_set())

    def test_a_ticket_nobody_holds_does_not_block(self):
        (self.lab / "turn").mkdir()
        old = self.lab / "turn" / "00000000000000000001-1-ghost.ticket"
        old.write_bytes(b"")
        started = time.monotonic()
        with turn.take(self.lab, "now"):
            pass
        self.assertLess(time.monotonic() - started, 2)
        self.assertFalse(old.exists())

    def test_a_process_that_dies_holding_the_turn_lets_go(self):
        code = ("import sys, time; sys.path.insert(0, sys.argv[1]); import turn\n"
                "with turn.take(sys.argv[2], 'ghost'):\n    print('in', flush=True); time.sleep(120)\n")
        tools = Path(turn.__file__).parent
        child = subprocess.Popen([sys.executable, "-E", "-c", code, str(tools), str(self.lab)], stdout=subprocess.PIPE, text=True)
        self.addCleanup(child.stdout.close)
        self.addCleanup(child.kill)
        self.assertEqual(child.stdout.readline().strip(), "in")
        with self.assertRaises(machine.Failed):
            with turn.take(self.lab, "blocked", wait=0.3):
                pass
        child.kill()
        child.wait(5)
        started = time.monotonic()
        with turn.take(self.lab, "next"):
            pass
        self.assertLess(time.monotonic() - started, 3)


if __name__ == "__main__":
    unittest.main()
