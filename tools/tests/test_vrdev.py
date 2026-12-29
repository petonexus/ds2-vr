import contextlib
import io
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import vrdev


class Vrdev(unittest.TestCase):
    def call(self, *arguments):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            return vrdev.main(list(arguments)), out.getvalue(), err.getvalue()

    def test_every_file_in_commands_is_a_command_that_explains_itself(self):
        code, out, _ = self.call("help")
        self.assertEqual(code, 0)
        for name in vrdev.COMMANDS:
            command = vrdev.load(name)
            self.assertTrue(command.__doc__ and callable(command.run), name)
            self.assertIn(f"    {name} ", out)

    def test_a_failed_parallel_check_is_not_lost(self):
        def broken():
            raise machine.Failed("failed in the background")
        with self.assertRaisesRegex(machine.Failed, "background"):
            vrdev.load("check").parallel([lambda: None, broken])

    def test_parallel_checks_report_both_failures_at_once(self):
        with self.assertRaises(machine.Failed) as failure:
            vrdev.load("check").parallel([mock.Mock(side_effect=machine.Failed(p)) for p in ("dev", "asan")])
        for preset in ("dev", "asan"):
            self.assertIn(preset, str(failure.exception))

    def test_a_command_that_does_not_exist_shows_the_ones_that_do(self):
        code, out, _ = self.call("chekc")
        self.assertEqual(code, 2)
        self.assertIn("check", out)

    def test_arguments_a_command_does_not_take_are_refused_before_it_runs(self):
        with mock.patch.object(vrdev.load("sim"), "run", side_effect=AssertionError("it ran")) as run:
            run.__signature__ = __import__("inspect").signature(lambda: None)
            self.assertEqual(self.call("sim", "extra")[0], 2)

    def test_a_failure_is_one_line_and_an_exit_code(self):
        def broken():
            raise machine.Failed("no toolchain")
        with mock.patch.object(vrdev.load("sim"), "run", broken):
            self.assertEqual(self.call("sim"), (1, "", "[FAIL] no toolchain\n"))


if __name__ == "__main__":
    unittest.main()
