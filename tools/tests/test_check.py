"""The blocks of a check: what runs side by side, what waits, what is left out because it is kept, and the list at the end."""
import contextlib
import io
import sys
import tempfile
import threading
import time
import types
import unittest
from pathlib import Path
from unittest.mock import patch
from xml.etree import ElementTree

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import native
import tool_tests
import vrdev
from commands import check

GREEN = dict(key="k", commit="abc12345+", at="2026-12-25T14:02:00", tests=3)


class Check(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.cases = {**{f"core{n}": "unit" for n in range(20)}, "room": "sim", "meter": "sim"}
        self.kept, self.bad, self.uncompiled = {}, {}, set()  # what a preset keeps, fails and cannot build
        self.runs, self.now, self.together, self.lock = [], [], [], threading.Lock()
        self.parallel_start = None
        self.begun = []  # how much had run when the check stepped back
        self.tools = types.SimpleNamespace(ran={"test_a.py": 4}, green={"test_b.py": GREEN}, failed={}, wait=None, fresh=[])
        self.enterContext(patch.object(machine, "toolchain", return_value=({}, {})))
        self.enterContext(patch.object(machine, "local_settings", return_value={"lab_dir": str(self.root)}))
        self.enterContext(patch.object(native, "workers", return_value="2"))
        self.enterContext(patch.object(native, "Build", side_effect=self.build))
        self.project = self.enterContext(patch.object(check, "project"))
        self.enterContext(patch.object(tool_tests, "run", side_effect=self.tool_run))
        self.alone = self.enterContext(patch.object(native, "alone", return_value=contextlib.nullcontext()))
        self.enterContext(patch.object(native, "step_back", side_effect=lambda: self.begun.append(len(self.runs))))

    def tool_run(self, root, folder, count, fresh):
        self.tools.fresh.append(fresh)
        if self.tools.wait is not None:
            self.assertTrue(self.tools.wait.wait(timeout=10), "the serial round never waited for tools")
        self.runs.append(("tools", "", [], ""))
        return self.tools.ran, self.tools.green, self.tools.failed

    def build(self, preset, *_):
        output = self.root / preset
        output.mkdir(exist_ok=True)

        def compile_all(targets=()):
            if preset in self.uncompiled:
                raise machine.Failed(f"{preset}: build failed")

        def run(cases, jobs, pattern, *, report):
            with self.lock:
                self.now.append(preset)
                self.runs.append((preset, report.stem, sorted(cases), jobs))
                self.together.append(sorted(self.now))
            if self.parallel_start and report.stem == "parallel":
                self.parallel_start.wait(timeout=5)
            else:
                time.sleep(.05)
            suite = ElementTree.Element("testsuite")
            for name in cases:
                row = ElementTree.SubElement(suite, "testcase", name=name)
                if name in self.bad.get(preset, ()):
                    ElementTree.SubElement(row, "failure")
            ElementTree.ElementTree(suite).write(report)
            with self.lock:
                self.now.remove(preset)
            if set(cases) & set(self.bad.get(preset, ())):
                raise machine.Failed(f"{preset}: tests failed")

        return types.SimpleNamespace(preset=preset, output=output, lab=self.root, serial={"meter"}, lock=contextlib.nullcontext,
                                     configure=lambda: None, build=compile_all, select=lambda _: dict(self.cases), run=run,
                                     green=lambda cases: {name: GREEN for name in cases if name in self.kept.get(preset, ())})

    def check(self, *arguments):
        """-> exit code, everything it printed"""
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            return vrdev.main(["check", *arguments]), out.getvalue()

    def ran(self, preset):
        return sorted(name for run in self.runs if run[0] == preset for name in run[2])

    def test_a_first_check_runs_every_case_of_both_presets_once(self):
        code, said = self.check()
        self.assertEqual((code, self.ran("dev"), self.ran("asan")), (0, sorted(self.cases), sorted(self.cases)))
        self.assertIn("dev: 22 of 22 tests", said)
        self.assertNotIn("again", said)

    def test_the_second_half_with_address_sanitizer_takes_the_slots_of_both(self):
        # A slow start of the second worker must not turn a parallel round into two non-overlapping 50 ms sleeps.
        self.parallel_start = threading.Barrier(2)
        self.check()
        blocks = [run for run in self.runs if run[0] != "tools"]
        self.assertEqual(sorted((run[0], run[1], run[3]) for run in blocks[:2]), [("asan", "parallel", "2"), ("dev", "parallel", "2")])
        self.assertEqual([(run[0], run[1], run[3]) for run in blocks[2:]],
                         [("asan", "rest", "4"), ("dev", "serial", "2"), ("asan", "serial", "2")])
        self.assertIn(["asan", "dev"], self.together)
        self.assertEqual(self.together[2:], [["asan"], ["dev"], ["asan"]])

    def test_the_whole_check_gives_way_to_what_else_the_pc_does(self):
        self.check()
        self.assertEqual(self.begun, [0], "once, before anything of it starts")

    def test_timed_tests_wait_for_the_tool_tests(self):
        # Finish the tools when the native runner reaches its wait, even on a busy build host.
        self.tools.wait = threading.Event()
        run = check.run_tests

        def observe(plans, jobs, account, quiet):
            def wait_for_tools():
                self.tools.wait.set()
                quiet()
            return run(plans, jobs, account, wait_for_tools)

        with patch.object(check, "run_tests", observe):
            code, output = self.check()
        self.assertEqual(code, 0, output)
        order = [run[1] or run[0] for run in self.runs]
        self.assertLess(order.index("rest"), order.index("tools"))
        self.assertLess(order.index("tools"), order.index("serial"))

    def test_only_what_has_no_kept_green_runs_and_the_list_says_from_where(self):
        self.kept = {"dev": set(self.cases), "asan": set(self.cases) - {"core3"}}
        code, said = self.check()
        self.assertEqual((code, self.ran("dev"), self.ran("asan")), (0, [], ["core3"]))
        for line in ("dev: 0 of 22 tests", "asan: 1 of 22 tests", "asan: 21 from abc12345+, 2026-12-25 14:02:00",
                     "tool tests: 1 of 2 modules, 7 tests in all"):
            self.assertIn(line, said)

    def test_with_everything_kept_nothing_runs_and_nobody_waits_for_the_machine(self):
        self.kept = dict.fromkeys(machine.PRESETS, set(self.cases))
        self.assertEqual(self.check()[0], 0)
        self.assertEqual(self.ran("dev") + self.ran("asan"), [])
        self.alone.assert_not_called()
        self.project.assert_called_once()  # limits and signatures are never kept

    def test_check_all_ignores_what_is_kept(self):
        self.kept = dict.fromkeys(machine.PRESETS, set(self.cases))
        self.assertEqual(self.check("all")[0], 0)
        self.assertEqual((self.ran("dev"), self.ran("asan"), self.tools.fresh), (sorted(self.cases), sorted(self.cases), [True]))

    def test_a_failed_block_stops_no_other_and_the_list_names_it(self):
        self.bad, self.tools.failed = {"dev": {"core1"}, "asan": {"meter"}}, {"test_a.py": "a plain reason"}
        self.project.side_effect = machine.Failed("a file is too long")
        code, said = self.check()
        self.assertEqual((code, self.ran("dev"), self.ran("asan")), (1, sorted(self.cases), sorted(self.cases)))
        for line in ("dev: core1", "asan: meter", "tool tests: test_a.py", "a plain reason", "a file is too long",
                     "limits and signatures: stopped", "again  python tools/vrdev.py check (it runs"):
            self.assertIn(line, said)

    def test_a_preset_that_does_not_compile_stops_only_its_own_tests(self):
        self.uncompiled = {"asan"}
        code, said = self.check()
        self.assertEqual((code, self.ran("dev"), self.ran("asan")), (1, sorted(self.cases), []))
        self.assertIn("asan: build failed", said)
        self.assertIn("asan: stopped before its tests", said)

    def test_neither_preset_compiles_and_the_tool_tests_still_count(self):
        self.uncompiled = set(machine.PRESETS)
        code, said = self.check()
        self.assertEqual(code, 1)
        self.assertIn("tool tests: 1 of 2 modules", said)
        self.assertNotIn("Traceback", said)

    def test_a_block_that_breaks_is_a_failure_with_the_rest_of_the_list(self):
        self.project.side_effect = RuntimeError("a mistake in the check itself")
        code, said = self.check()
        self.assertEqual((code, self.ran("dev")), (1, sorted(self.cases)))
        self.assertIn("a mistake in the check itself", said)
        self.assertIn("dev: 22 of 22 tests", said)

    def test_one_preset_alone_runs_in_one_go(self):
        self.assertEqual(self.check("dev")[0], 0)
        self.assertEqual([run[:2] for run in self.runs if run[0] != "tools"], [("dev", "check")])


if __name__ == "__main__":
    unittest.main()
