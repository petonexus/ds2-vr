"""The tool tests run side by side, lose no module, and run again only for what they read. The modules here are small real ones."""
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import kept
import limits
import machine
import tool_tests

PLAIN = "import unittest\nclass T(unittest.TestCase):\n    def test_one(self): {}\n    def test_two(self): pass\n"
READS = 'self.assertTrue(open("{}").read())'


class ToolTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve() / "project"
        # Its files must not count as temporary ones, which the trace leaves out.
        elsewhere = self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(patch.dict("os.environ", TEMP=elsewhere, TMP=elsewhere))
        self.folder = self.root.parent / "build"
        self.write("src/hand.h", "hand")
        self.write("docs/notes.md", "notes")
        self.write("tools/tests/test_plain.py", PLAIN.format("pass"))
        self.write("tools/tests/test_reads.py", PLAIN.format(READS.format("src/hand.h")))
        shutil.copy(Path(tool_tests.__file__).with_name("module_trace.py"), self.root / "tools/module_trace.py")
        self.enterContext(patch.object(limits, "project_files", side_effect=lambda root: sorted(
            path.relative_to(root).as_posix() for path in root.rglob("*") if path.is_file() and "__pycache__" not in path.parts)))
        self.enterContext(patch.object(machine, "local_settings", return_value={}))
        self.enterContext(patch.object(kept, "origin", return_value=dict(commit="abc12345", at="2026-12-25T14:00:00")))
        self.computer = self.enterContext(patch.object(kept, "computer", return_value=["python 1"]))

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def run_all(self, **options):
        return tool_tests.run(self.root, self.folder, 2, **options)

    def assert_runs(self, *names):
        ran, green, failed = self.run_all()
        self.assertEqual(sorted(ran), sorted(f"test_{name}.py" for name in names))
        self.assertEqual(sorted([*ran, *green]), tool_tests.modules(self.root))
        return failed

    def test_no_module_and_no_test_is_lost(self):
        self.write("tools/tests/test_third.py", PLAIN.format("pass"))
        self.write("tools/tests/fake_hand.py", PLAIN.format("self.fail()"))
        whole = subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", "tools/tests"], cwd=self.root,
                               capture_output=True, text=True).stderr
        ran, _, failed = self.run_all()
        self.assertEqual((sum(ran.values()), failed), (int(re.search(r"Ran (\d+) tests", whole)[1]), {}))
        _, green, _ = self.run_all()
        self.assertEqual({name: row["tests"] for name, row in green.items()}, ran)
        self.write("tools/tests/more/__init__.py", "")
        with self.assertRaisesRegex(machine.Failed, "more"):
            self.run_all()

    def test_a_module_runs_again_only_for_a_file_that_it_read(self):
        self.write("tools/helper.py", "WORD = 1\n")
        self.write("tools/tests/test_imports.py", "import sys\nsys.path.insert(0, 'tools')\nimport helper\n" + PLAIN.format("pass"))
        self.assert_runs("plain", "reads", "imports")
        self.run_all(fresh=True)  # now Python reads the compiled copies of the imports
        self.assert_runs()
        self.write("docs/notes.md", "other notes")
        self.assert_runs()
        self.write("src/hand.h", "other hand")
        self.assert_runs("reads")
        self.write("tools/helper.py", "WORD = 22\n")
        self.assert_runs("imports")
        self.write("tools/tests/test_plain.py", PLAIN.format("self.assertTrue(1)"))
        self.assert_runs("plain")

    def test_a_new_file_another_python_and_a_file_outside_the_project_run_again(self):
        outside = self.root.parent / "settings.toml"
        self.write("tools/tests/test_plain.py", PLAIN.format(READS.format(outside.as_posix())))
        outside.write_text("one")
        self.assert_runs("plain", "reads")
        outside.write_text("three")
        self.assert_runs("plain")
        self.write("docs/more.md", "more")  # a test can ask whether a file is there, and nothing tells
        self.assert_runs("plain", "reads")
        self.write("tools/tests/test_new.py", PLAIN.format("pass"))
        self.assert_runs("plain", "reads", "new")
        self.computer.return_value = ["python 2"]
        self.assert_runs("plain", "reads", "new")
        with patch.dict("os.environ", DS2VR_ONE_EYE="1"):
            self.assert_runs("plain", "reads", "new")

    def test_a_module_that_starts_a_program_depends_on_the_whole_project(self):
        self.write("tools/tests/test_plain.py", PLAIN.format("__import__('subprocess').run(['cmd', '/c', 'exit'])"))
        self.assert_runs("plain", "reads")
        self.assert_runs()
        self.write("docs/notes.md", "other notes")
        self.assert_runs("plain")

    def test_a_failure_or_a_crash_is_never_kept_and_never_stops_the_others(self):
        self.write("tools/tests/test_crash.py", PLAIN.format("__import__('os')._exit(0)"))
        self.write("tools/tests/test_fails.py", PLAIN.format("self.fail('a plain reason')"))
        self.write("tools/tests/test_broken.py", "import no_such_module\n")
        failed = self.assert_runs("plain", "reads", "crash", "fails", "broken")
        self.assertEqual(sorted(failed), ["test_broken.py", "test_crash.py", "test_fails.py"])
        self.assertIn("a plain reason", failed["test_fails.py"])
        self.assert_runs("crash", "fails", "broken")

    def test_a_green_is_forgotten_before_its_module_runs_again(self):
        self.run_all()
        with patch.object(tool_tests, "trace", side_effect=KeyboardInterrupt), self.assertRaises(KeyboardInterrupt):
            self.run_all(fresh=True)
        self.assert_runs("plain", "reads")

    def test_check_all_runs_what_is_kept(self):
        self.run_all()
        self.assertEqual(len(self.run_all(fresh=True)[0]), 2)

    def test_a_file_that_changes_during_the_run_keeps_nothing(self):
        self.write("tools/tests/test_reads.py", PLAIN.format("open('src/hand.h', 'a').write('x')"))
        self.write("tools/tests/test_starts.py", PLAIN.format(
            "[__import__('subprocess').run(['cmd', '/c', 'exit']), open('docs/' + 'notes.md', 'a').write('x')]"))
        self.assert_runs("plain", "reads", "starts")
        self.assert_runs("reads", "starts")

    def test_the_number_at_once_is_small_and_can_be_set(self):
        self.assertEqual([tool_tests.workers(slots, {}) for slots in (0, 2, 12)], [1, 2, 4])
        self.assertEqual(tool_tests.workers(12, {tool_tests.LEVEL: "7"}), 7)
        with self.assertRaisesRegex(machine.Failed, tool_tests.LEVEL):
            tool_tests.workers(12, {tool_tests.LEVEL: "0"})


if __name__ == "__main__":
    unittest.main()
