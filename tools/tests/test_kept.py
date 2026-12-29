"""A green counts only while everything that it depends on is the same, and only a pass is ever kept."""
import contextlib
import io
import json
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from xml.etree import ElementTree

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bench_log
import kept
import limits
import machine
import native
import simulator


def program(code=b"code", time=1, debug=b"first number"):
    """A linked program as far as kept.py reads it: one section with the code and the record of the debug file."""
    data = bytearray(0x400)
    data[:2], data[0x3C:0x40] = b"MZ", struct.pack("<I", 0x40)
    struct.pack_into("<4s2xHI8xH2xH", data, 0x40, b"PE\0\0", 1, time, 0xF0, 0x20B)
    struct.pack_into("<II", data, 0x40 + 24 + 112 + 48, 0x1000, 28)
    struct.pack_into("<8sIIII", data, 0x40 + 24 + 0xF0, b".rdata", 0x200, 0x1000, 0x200, 0x200)
    struct.pack_into("<IIHHIIII", data, 0x200, 0, time, 0, 0, 2, 4 + len(debug), 0x1040, 0x240)
    data[0x240:0x244 + len(debug)] = b"RSDS" + debug
    data[0x300:0x300 + len(code)] = code
    return bytes(data)


class Kept(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.source, self.lab = self.root / "source", self.root / "lab"
        self.output = self.lab / "build" / "tree" / "dev"
        self.env = {"VCTOOLSVERSION": "14.51"}
        self.write(self.source / "docs/notes.md", "notes")
        self.write(self.source / "tests/live/small_headset.json", "{}")
        self.enterContext(patch.object(machine, "ROOT", self.source))
        self.enterContext(patch.object(machine, "build_dir", return_value=self.output.parent))
        self.enterContext(patch.object(machine, "local_settings", return_value={}))
        self.enterContext(patch.object(limits, "project_files", side_effect=lambda root: sorted(
            path.relative_to(root).as_posix() for path in Path(root).rglob("*") if path.is_file() and self.output not in path.parents)))
        self.enterContext(patch.object(simulator, "installed_layers", return_value=[]))
        self.enterContext(patch.object(simulator, "prepare", side_effect=lambda lab, *_: simulator.home(lab)))
        self.enterContext(patch.object(simulator, "is_ignored", return_value=False))
        self.machine = self.enterContext(patch.object(kept, "computer", return_value=["windows", "driver 1"]))
        self.enterContext(patch.object(kept, "origin", return_value=dict(commit="abc12345", at="2026-12-25T14:00:00")))
        self.step = self.enterContext(patch.object(machine, "step", side_effect=self.ctest))
        self.listing = self.enterContext(patch.object(subprocess, "run", side_effect=self.list))
        self.write(simulator.runtime_dll(simulator.home(self.lab)), "simulator")
        self.results, self.meanwhile, self.cases = {}, lambda: None, {}
        self.exe("core.exe")
        self.case("core", self.output / "core.exe")
        self.build = native.Build("dev", {"lab_dir": str(self.lab)}, dict(ctest="ctest"), self.env)

    def write(self, path, content):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content if isinstance(content, bytes) else content.encode())
        return path

    def exe(self, name, **how):
        return self.write(self.output / name, program(**how))

    def case(self, name, *command, level="unit", **properties):
        rows = [dict(name="LABELS", value=[level]), *(dict(name=k, value=v) for k, v in properties.items())]
        self.cases[name] = dict(name=name, command=[str(part) for part in command], properties=rows)

    def list(self, command, **_):
        return subprocess.CompletedProcess(command, 0, json.dumps(dict(tests=list(self.cases.values()))))

    def ctest(self, name, command, *_):
        """CTest without a program: a report with the results asked for. None is a case that never ended."""
        self.meanwhile()
        names = command[command.index("-R") + 1].strip("^()$").split("|")
        suite = ElementTree.Element("testsuite")
        for case in names:
            result = self.results.get(case, "pass")
            if result is None:
                raise machine.Failed("CTest was killed")
            row = ElementTree.SubElement(suite, "testcase", name=case, status="notrun" if result == "skip" else "run")
            if result != "pass":
                ElementTree.SubElement(row, "failure" if result == "fail" else "skipped", message="SKIP_RETURN_CODE=77")
        ElementTree.ElementTree(suite).write(command[command.index("--output-junit") + 1])
        if "fail" in self.results.values():
            raise machine.Failed("a test failed")

    def check(self):
        """What a check does with one preset. -> the names that it had to run"""
        cases = self.build.select(".")
        todo = {name: level for name, level in cases.items() if name not in self.build.green(cases)}
        if todo:
            with contextlib.suppress(machine.Failed):
                self.build.run(todo, "2", "^(" + "|".join(todo) + ")$", report=self.output / "check.xml")
        return sorted(todo)

    def assert_runs(self, *names):
        self.assertEqual(self.check(), sorted(names))

    def test_a_kept_pass_is_used_and_says_where_it_came_from(self):
        self.assert_runs("core")
        self.assert_runs()
        self.assertEqual(self.build.green(["core"])["core"]["commit"], "abc12345")

    def test_a_new_test_runs_and_the_others_stay_kept(self):
        self.check()
        self.exe("scan.exe")
        self.case("scan", self.output / "scan.exe")
        self.assert_runs("scan")
        self.assertEqual(list(self.build.green(["core"])), ["core"])

    def test_changed_code_runs_again_and_a_link_of_the_same_code_does_not(self):
        self.check()
        self.exe("core.exe", time=2, debug=b"other number")
        self.assert_runs()
        self.exe("core.exe", code=b"cods", time=2)
        self.assert_runs("core")

    def test_a_dll_beside_the_program_or_in_a_folder_of_modules_counts(self):
        self.exe("live/host.exe")
        modules = self.exe("live/mods/one.dll").parent
        self.exe("live/steam.dll")
        self.write(modules / "half.dll", "MZ and then the linker stopped")
        self.case("live", self.output / "live/host.exe", modules, "swap")
        self.check()
        self.write(modules / "half.dll", "MZ again")  # what a case leaves there on purpose is no module
        self.assert_runs()
        self.exe("live/mods/one.dll", code=b"new")
        self.assert_runs("live")
        self.exe("live/steam.dll", code=b"new")
        self.assert_runs("live")

    def test_a_changed_fixture_argument_or_property_runs_again(self):
        fixture = self.source / "tests/live/small_headset.json"
        given = dict(ENVIRONMENT=[f"XRSIM_HEADSET_CONFIG={fixture}", f"XRSIM_DIR={self.output / 'sim'}"])
        self.case("core", self.output / "core.exe", **given)
        self.check()
        self.write(self.output / "sim/state.json", "what the case writes itself")
        self.assert_runs()
        self.write(fixture, '{"width": 1}')
        self.assert_runs("core")
        self.case("core", self.output / "core.exe", "--long", **given)
        self.assert_runs("core")
        self.case("core", self.output / "core.exe", "--long", TIMEOUT=5, **given)
        self.assert_runs("core")

    def test_another_simulator_toolchain_computer_or_variable_runs_again(self):
        self.check()
        self.write(simulator.runtime_dll(simulator.home(self.lab)), "other simulator")
        self.assert_runs("core")
        self.env["VCTOOLSVERSION"] = "14.52"
        self.assert_runs("core")
        self.machine.return_value = ["windows", "driver 2"]
        self.assert_runs("core")
        self.env["DS2VR_ONE_EYE"] = "1"
        self.assert_runs("core")
        self.assert_runs()

    def test_a_script_and_a_program_that_knows_its_source_depend_on_the_whole_project(self):
        self.case("script", sys.executable, "-E", self.source / "tests/live/first_test.py", self.output / "core.exe")
        self.write(self.source / "tests/live/first_test.py", "pass")
        for name, path in (("narrow", str(self.source / "tests/a.cpp").encode()),
                           ("wide", (self.source / "tests/a.cpp").as_posix().encode("utf-16-le"))):
            self.exe(f"{name}.exe", code=path)
            self.case(name, self.output / f"{name}.exe")
        self.check()
        self.assert_runs()
        self.write(self.source / "docs/notes.md", "other notes")
        self.assert_runs("script", "narrow", "wide")

    def test_a_source_named_from_the_build_tree_counts_as_well(self):
        self.output = self.build.tree = self.source / "build/dev"
        for name, path in (("near", rb"..\..\tests\unit\a.cpp"), ("posix", b"../../tests/unit/a.cpp"), ("core", b"code")):
            self.exe(f"{name}.exe", code=path)
            self.case(name, self.output / f"{name}.exe")
        self.check()
        self.assert_runs()
        self.write(self.source / "docs/notes.md", "other notes")
        self.assert_runs("near", "posix")

    def test_a_module_whose_path_is_compiled_in_counts_and_must_be_there(self):
        module = self.exe("mod/ds2vr_mod.dll")
        self.exe("host.exe", code=module.as_posix().encode())
        self.case("host", self.output / "host.exe")
        self.check()
        self.exe("mod/ds2vr_mod.dll", code=b"new")
        self.assert_runs("host")
        self.assert_runs()
        module.unlink()
        self.assert_runs("host")
        self.assert_runs("host")

    def test_a_case_without_its_program_is_never_kept(self):
        for command in ([], [str(self.output / "core.exe"), str(self.output / "gone.dll")]):
            self.cases["core"]["command"] = command
            self.assert_runs("core")
            self.assert_runs("core")

    def test_a_failure_a_skip_and_a_run_without_a_report_keep_nothing(self):
        self.build.select(".")
        for result in ("fail", "skip", None):
            with self.subTest(result=result):
                self.results.clear()
                self.build.run({"core": "unit"}, "1", "^(core)$")
                self.assert_runs()
                self.results["core"] = result
                with contextlib.suppress(machine.Failed):  # the same program again, asked for by name
                    self.build.run({"core": "unit"}, "1", "^(core)$")
                self.assert_runs("core")

    def test_an_interrupted_run_keeps_nothing(self):
        self.check()
        self.meanwhile = unittest.mock.Mock(side_effect=KeyboardInterrupt)
        with self.assertRaises(KeyboardInterrupt):
            self.build.run({"core": "unit"}, "1", "^(core)$")
        self.assertEqual(self.build.green(["core"]), {})

    def test_the_pass_beside_a_failure_is_kept(self):
        self.exe("scan.exe")
        self.case("scan", self.output / "scan.exe")
        self.results["scan"] = "fail"
        self.assert_runs("core", "scan")
        self.assert_runs("scan")

    def test_a_program_that_changes_while_it_runs_is_not_kept(self):
        self.meanwhile = lambda: self.exe("core.exe", code=b"new")
        self.assert_runs("core")
        self.meanwhile = lambda: None
        self.exe("core.exe")  # the first program again, which never ran to its end
        self.assert_runs("core")
        self.assert_runs()

    def test_a_broken_or_older_file_keeps_nothing_and_a_broken_report_does_not_hide_the_failure(self):
        file = self.output / "passed.json"
        self.check()
        rows = json.loads(file.read_text())
        for text in ("{", "[]", json.dumps({**rows, "format": 0}), json.dumps({**rows, "kept": {"core": {}}})):
            file.write_text(text)
            self.assert_runs("core")
        self.assertFalse(list(self.output.glob("*.tmp")))
        self.step.side_effect = lambda name, command, *_: self.write(command[command.index("--output-junit") + 1], "<")
        with contextlib.redirect_stderr(io.StringIO()):
            self.build.run({"core": "unit"}, "1", "^(core)$")
        self.assert_runs("core")


if __name__ == "__main__":
    unittest.main()
