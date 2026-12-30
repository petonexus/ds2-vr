"""The fast path must run fresh binaries and leave evidence from other tests alone."""
import json
import re
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from xml.etree import ElementTree
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bench_log
import machine
import native
import simulator
import tool_tests
import vrdev
from commands import check, game, test


class StepBack(unittest.TestCase):  # with real programs, which the stand-ins of Native would hide
    def test_a_program_that_steps_back_takes_what_it_starts_along(self):
        asks = "import ctypes; k = ctypes.WinDLL('kernel32'); k.GetCurrentProcess.restype = ctypes.c_void_p; print(k.GetPriorityClass(ctypes.c_void_p(k.GetCurrentProcess())))"
        whole = f"import sys, subprocess; sys.path.insert(0, {str(Path(native.__file__).parent)!r}); import native; assert native.step_back(); print(subprocess.run([sys.executable, '-c', {asks!r}], capture_output=True, text=True).stdout)"
        told = subprocess.run([sys.executable, "-c", whole], capture_output=True, text=True, creationflags=subprocess.NORMAL_PRIORITY_CLASS)
        self.assertEqual(told.stdout.strip(), str(subprocess.BELOW_NORMAL_PRIORITY_CLASS), told.stderr)


class Native(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.output = self.root / "dev"
        self.output.mkdir()
        self.tools = dict(cmake="cmake", ninja="ninja", ctest="ctest")
        self.enterContext(patch.object(machine, "toolchain", return_value=(self.tools, {})))
        self.enterContext(patch.object(machine, "local_settings", return_value={"lab_dir": str(self.root)}))
        self.enterContext(patch.object(machine, "build_dir", return_value=self.root))
        self.enterContext(patch.object(machine, "check_header_tracking"))
        self.step = self.enterContext(patch.object(machine, "step"))
        self.prepare = self.enterContext(patch.object(simulator, "prepare", return_value=self.root))
        self.enterContext(patch.object(simulator, "is_ignored", return_value=False))
        self.enterContext(patch.object(simulator, "installed_layers", return_value=[]))
        self.enterContext(patch.object(tool_tests, "run", return_value=({}, {}, {})))
        self.query = self.enterContext(patch.object(subprocess, "run"))

    def matches(self, **cases):
        tests = [dict(name=name, properties=[dict(name="LABELS", value=[level])]) for name, level in cases.items()]
        self.query.return_value = subprocess.CompletedProcess([], 0, json.dumps(dict(tests=tests)))

    def commands(self, tool):
        return [call.args[1] for call in self.step.call_args_list if call.args[1][0] == tool]

    def configured_files(self):
        for name in ("CMakeCache.txt", "build.ninja", "CMakeFiles/rules.ninja"):
            path = self.output / name
            path.parent.mkdir(exist_ok=True)
            path.touch()

    def test_heavy_suites_of_other_worktrees_wait_for_each_other(self):
        held = []

        def look(name, command, *args, **options):
            if command[0] == "ctest":
                try:
                    with machine.exclusive(self.root / "tests.lock", timeout=0):
                        held.append(False)
                except machine.Failed:
                    held.append(True)

        self.step.side_effect = look
        self.matches(depth="sim")
        test.run("^depth$")
        self.matches(core="unit")
        test.run("^core$")
        self.assertEqual(held, [True, False])

    def test_only_matching_targets_are_built_and_units_need_no_runtime(self):
        self.matches(core="unit", scan="unit")
        test.run("^(core|scan)$")
        self.prepare.assert_not_called()
        build = self.commands("cmake")[-1]
        self.assertEqual(build[build.index("--target") + 1:build.index("--")], ["for_test_core", "for_test_scan"])
        command, = self.commands("ctest")
        self.assertEqual(command[command.index("-R") + 1], "^(core|scan)$")
        self.assertIn("-j", command)

    def test_replays_need_explicit_local_samples(self):
        with self.assertRaisesRegex(machine.Failed, "replay_dir"):
            test.run("--replays")
        self.step.assert_not_called()

    def test_replay_cases_are_units_and_use_the_same_label_to_build_and_run(self):
        machine.local_settings.return_value["replay_dir"] = str(self.root / "samples")
        row = dict(name="throw_motion", properties=[dict(name="LABELS", value=["replay", "unit"])])
        self.query.return_value = subprocess.CompletedProcess([], 0, json.dumps(dict(tests=[row])))
        test.run("--replays")
        self.assertIn("for_test_throw_motion", self.commands("cmake")[-1])
        for command in (self.query.call_args.args[0], self.commands("ctest")[0]):
            self.assertEqual(command[command.index("-L") + 1], "^replay$")
            self.assertNotIn("-R", command)
        self.prepare.assert_not_called()
        self.assertEqual(native.Build("dev", machine.local_settings(), self.tools, {}).select("."), {"throw_motion": "unit"})

    def test_a_focused_run_cannot_overwrite_the_full_report(self):
        self.matches(core="unit")
        test.run("core")
        command, = self.commands("ctest")
        self.assertEqual(command[command.index("--output-junit") + 1], self.output / "test.xml")

    def test_module_build_does_not_need_steam_or_the_simulator(self):
        self.assertEqual(vrdev.main(["build", "asan"]), 0)
        self.assertIn("mod_dll", self.commands("cmake")[-1])
        self.assertFalse(self.commands("ctest"))
        self.prepare.assert_not_called()

    def test_a_live_build_cannot_race_a_test_in_the_same_tree(self):
        def check_lock(*args):
            with self.assertRaises(machine.Failed):
                with machine.exclusive(self.output / "vrdev.lock", timeout=0):
                    self.fail("unlocked build")

        self.step.side_effect = check_lock
        replies = [{"version": 1}, {"lines": []}, {"version": 2, "running": True}]
        with patch.object(game.game, "ask", side_effect=replies):
            self.assertTrue(game.build(10)["ok"])
        self.step.assert_called_once()

    def test_a_live_build_reaches_a_game_that_follows_another_file(self):
        asked = []

        def answer(words, pid):
            asked.append(words)
            taken = any(w[0] == "reload" for w in asked)
            return {"status": {"version": 2 if taken else 1, "running": True, "dll": "elsewhere.dll"}, "log": {"lines": ["x"]},
                    "reload": {"ok": True}}[words[0]]

        with patch.object(game.game, "ask", side_effect=answer):
            self.assertEqual(game.build(10)["version"], 2)
        self.assertIn(["reload", str(self.output / "mod" / "ds2vr_mod.dll")], asked)

    def test_every_part_of_a_check_counts_in_the_history(self):
        for number, part in enumerate(("check", "unit", "parallel", "rest", "serial")):
            (self.output / f"{number}-{part}.json").write_text("{}")
        self.assertEqual(len(bench_log.summaries(self.output)), 5)

    def test_unit_check_keeps_the_last_failure_on_first_use_of_history(self):
        self.matches(core="unit")
        (self.output / "unit.xml").write_text('<testsuite><testcase name="core"><failure/></testcase></testsuite>')
        with patch.object(check, "project"), patch.object(check, "join_reports"):
            self.assertEqual(check.run("unit"), 0)
        saved, = (self.output / "case-history").glob("*-unit.json")
        self.assertEqual(json.loads(saved.read_text()), {"core": "fail"})

    def test_unit_check_never_prepares_a_runtime_or_runs_a_stand_in(self):
        self.matches(core="unit", loader_loader="unit", loader_known="unit", live_host="unit", room="sim")
        with patch.object(check, "project"), patch.object(check, "join_reports") as joined:
            self.assertEqual(check.run("unit"), 0)
        self.assertEqual(joined.call_count, 2)
        self.prepare.assert_not_called()
        self.assertEqual(len(self.commands("ctest")), 2)
        for cmd in self.commands("ctest"):
            self.assertEqual(cmd[cmd.index("-R") + 1], "^(core|loader_loader)$")
            self.assertEqual(Path(cmd[cmd.index("--output-junit") + 1]).name, "unit.xml")
        for cmd in self.commands("cmake"):
            if "--build" in cmd:
                for name in ("mod_dll", "loader_dll", "player_dll", "for_test_core"):
                    self.assertIn(name, cmd)
                self.assertNotIn("for_test_room", cmd)

    def test_a_full_check_needs_both_levels(self):
        build = native.Build("dev", machine.local_settings(), self.tools, {})
        for level in ["sim", "unit"]:
            with self.subTest(level=level), self.assertRaisesRegex(machine.Failed, "unit and sim"):
                build.run({"one": level}, "2")

    def test_both_presets_run_in_parallel_but_measure_alone_with_complete_reports(self):
        tests = [
            dict(name="core", properties=[dict(name="LABELS", value=["unit"])]),
            dict(name="room", properties=[dict(name="LABELS", value=["sim"])]),
            dict(name="meter", properties=[dict(name="LABELS", value=["sim"]), dict(name="RUN_SERIAL", value=True)]),
        ]
        self.query.return_value = subprocess.CompletedProcess([], 0, json.dumps(dict(tests=tests)))
        overlap = threading.Barrier(2)
        finished = []
        measuring, measured = threading.Lock(), []

        def run(name, command, *args):
            if command[0] != "ctest":
                return
            folder = Path(command[command.index("--test-dir") + 1])
            selected = [case["name"] for case in tests if "-R" not in command or
                        re.search(command[command.index("-R") + 1], case["name"])]
            if "meter" in selected:
                self.assertEqual(selected, ["meter"])
                self.assertCountEqual(finished, ["dev", "asan"])
                self.assertTrue(measuring.acquire(blocking=False), "two measurements at once")
                time.sleep(.05)
                measured.append(folder.name)
                measuring.release()
            else:
                overlap.wait(3)
                finished.append(folder.name)
            report = ElementTree.Element("testsuite", tests=str(len(selected)), time="1", failures="0",
                                         disabled="0", skipped="0")
            for item in selected:
                ElementTree.SubElement(report, "testcase", name=item)
            ElementTree.ElementTree(report).write(command[command.index("--output-junit") + 1])

        self.step.side_effect = run
        with patch.object(check, "project"), patch.object(native, "workers", return_value="2"):
            self.assertEqual(check.run(), 0)
        self.assertCountEqual(measured, ["dev", "asan"])
        for preset in ("dev", "asan"):
            report = ElementTree.parse(self.root / preset / "check.xml").getroot()
            self.assertEqual(report.get("tests"), "3")
            self.assertCountEqual([t.get("name") for t in report.findall("testcase")], ["core", "room", "meter"])

    def test_budget_is_split_between_presets_and_respects_explicit_limits(self):
        with patch.object(native.os, "process_cpu_count", return_value=4, create=True):
            env = {}
            self.assertEqual(native.workers(1, env), "4")
            self.assertEqual(env["CMAKE_BUILD_PARALLEL_LEVEL"], "4")
        with patch.object(native.os, "process_cpu_count", return_value=16, create=True):
            env = {}
            self.assertEqual(native.workers(2, env), "4")
            self.assertEqual(env["CMAKE_BUILD_PARALLEL_LEVEL"], "6")
            env = {"CTEST_PARALLEL_LEVEL": "1", "CMAKE_BUILD_PARALLEL_LEVEL": "2"}
            self.assertEqual(native.workers(2, env), "1")
            self.assertEqual(env["CMAKE_BUILD_PARALLEL_LEVEL"], "2")

    def test_unbounded_parallelism_is_not_silently_accepted(self):
        env = {"CTEST_PARALLEL_LEVEL": "0"}
        with patch.object(machine, "toolchain", return_value=(self.tools, env)):
            self.matches(core="unit")
            with self.assertRaisesRegex(machine.Failed, "CTEST_PARALLEL_LEVEL"):
                test.run("core")

    def test_empty_selection_fails_before_build_or_cleanup(self):
        self.matches()
        with self.assertRaisesRegex(machine.Failed, "no tests"):
            test.run("^typo$")
        self.assertFalse(any("--build" in command for command in self.commands("cmake")))
        self.prepare.assert_not_called()

    def test_simulator_only_clears_the_selected_output(self):
        for name in ("depth", "hands"):
            (self.output / "simulator" / name).mkdir(parents=True)
        self.matches(depth="sim")
        test.run("^depth$")
        self.assertFalse((self.output / "simulator/depth").exists())
        self.assertTrue((self.output / "simulator/hands").is_dir())
        self.prepare.assert_called_once()

    def test_list_does_not_build_or_run(self):
        self.matches(depth="sim")
        test.run("--list")
        self.assertFalse(any("--build" in command for command in self.commands("cmake")))
        self.assertFalse(self.commands("ctest"))
        self.prepare.assert_not_called()

    def test_reuse_still_checks_ninja_inputs_and_changed_presets(self):
        self.matches(core="unit")
        presets = self.root / "CMakePresets.json"
        presets.write_text("first")
        with patch.object(machine, "ROOT", self.root):
            test.run("core")
            self.configured_files()
            test.run("core")
            self.assertEqual(len([c for c in self.commands("cmake") if "--preset" in c]), 1)
            self.assertIn("build.ninja", self.commands("ninja")[0])
            presets.write_text("second")
            test.run("core")
            configurations = [c for c in self.commands("cmake") if "--preset" in c]
            self.assertEqual(len(configurations), 2)
            self.assertNotIn("--fresh", configurations[-1])

    def test_external_replays_are_opt_in_and_can_be_removed_from_a_used_build_tree(self):
        for folder in ("", str(self.root / "external test samples"), ""):
            settings = machine.local_settings().copy()
            if folder:
                settings["replay_dir"] = folder
            self.step.reset_mock()
            native.Build("dev", settings, self.tools, {}).configure()
            commands = [cmd for cmd in self.commands("cmake") if "--preset" in cmd]
            self.assertEqual(len(commands), 1)
            self.assertIn(f"-DDS2VR_REPLAY_DIR:PATH={folder}", commands[0])
            self.configured_files()

    def test_changing_or_removing_a_compiler_launcher_reconfigures_the_same_tree(self):
        env = {}
        build = native.Build("dev", machine.local_settings(), self.tools, env)
        build.configure()
        self.configured_files()
        for launcher in ("D:/lab/tools/ccache.exe", ""):
            for lang in ("C", "CXX"):
                key = f"CMAKE_{lang}_COMPILER_LAUNCHER"
                if launcher:
                    env[key] = launcher
                else:
                    env.pop(key)
            self.step.reset_mock()
            build.configure()
            self.assertEqual(len(self.commands("cmake")), 1)
            self.assertNotIn("--fresh", self.commands("cmake")[0])
            for lang in ("C", "CXX"):
                self.assertIn(f"-DCMAKE_{lang}_COMPILER_LAUNCHER={launcher}", self.commands("cmake")[0])

    def test_new_msvc_or_windows_sdk_uses_a_fresh_cmake_cache(self):
        env = {"VCTOOLSVERSION": "14.40", "WINDOWSSDKVERSION": "10.0.22000.0"}
        build = native.Build("dev", machine.local_settings(), self.tools, env)
        build.configure()
        self.assertNotIn("--fresh", self.commands("cmake")[0])
        self.configured_files()
        for variable, version in (("VCTOOLSVERSION", "14.44"), ("WINDOWSSDKVERSION", "10.0.26100.0")):
            with self.subTest(variable=variable):
                env[variable] = version
                self.step.reset_mock()
                build.configure()
                self.assertIn("--fresh", self.commands("cmake")[0])
                self.step.reset_mock()
                build.configure()
                self.assertFalse(self.commands("cmake"))
                self.assertTrue(self.commands("ninja"))

    def test_the_build_tools_go_through_the_link_and_a_tree_of_another_name_starts_fresh(self):
        self.matches(core="unit")
        self.configured_files()
        build = native.Build("dev", machine.local_settings(), self.tools, {})
        build.configure()
        self.step.reset_mock()
        near = self.root / "near"
        machine._winapi.CreateJunction(str(self.root), str(near))
        self.addCleanup(near.rmdir)
        with patch.object(machine, "compile_dir", return_value=near):
            build = native.Build("dev", machine.local_settings(), self.tools, {})
            build.configure()
            self.assertIn("--fresh", self.commands("cmake")[0])
            build.configure()
            self.assertEqual(len(self.commands("cmake")), 1)
            build.build()
            build.run(build.select("core"), "1", "core")
            with patch.object(game.game, "ask", side_effect=[{"version": 1}, {"lines": []}, {"version": 2, "running": True}]):
                game.build(10)
        self.assertEqual(build.output, self.output)
        for command in [*self.commands("ninja"), *self.commands("cmake"), *self.commands("ctest"), self.query.call_args.args[0]]:
            named = [part for part in command if Path(part) in (near / "dev", self.output)]
            self.assertEqual(named, [near / "dev"], command)

    def test_a_different_compiler_path_with_same_version_is_a_toolchain_change(self):
        compiler_one, compiler_two = [self.root / part / "cl.exe" for part in ("one", "two")]
        for compiler in (compiler_one, compiler_two):
            compiler.parent.mkdir()
            compiler.touch()
        env = {"VCTOOLSVERSION": "14.40", "PATH": str(compiler_one.parent)}
        build = native.Build("dev", machine.local_settings(), self.tools, env)
        build.configure()
        self.configured_files()
        env["PATH"] = str(compiler_two.parent)
        self.step.reset_mock()
        build.configure()
        self.assertIn("--fresh", self.commands("cmake")[0])

    def test_an_existing_cmake_cache_without_a_toolchain_stamp_is_refreshed_once(self):
        self.configured_files()
        build = native.Build("dev", machine.local_settings(), self.tools, {})
        build.configure()
        self.assertIn("--fresh", self.commands("cmake")[0])
        self.step.reset_mock()
        build.configure()
        self.assertFalse(self.commands("cmake"))

    def test_private_cmake_feature_probes_do_not_populate_the_project_cache(self):
        env = {"CMAKE_C_COMPILER_LAUNCHER": "ccache", "CMAKE_CXX_COMPILER_LAUNCHER": "ccache", "PATH": "tools"}
        build = native.Build("dev", machine.local_settings(), self.tools, env)
        build.configure()
        self.assertEqual(self.step.call_args.args[3], {"PATH": "tools"})
        self.assertIn("-DCMAKE_CXX_COMPILER_LAUNCHER=ccache", self.commands("cmake")[0])
        self.assertEqual(env["CMAKE_C_COMPILER_LAUNCHER"], "ccache")

    def test_the_same_build_tree_has_only_one_writer_and_releases_on_error(self):
        lock = self.output / "writer.lock"
        with self.assertRaisesRegex(RuntimeError, "interrupted"):
            with machine.exclusive(lock):
                with machine.exclusive(self.root / "asan.lock", timeout=0):
                    with self.assertRaises(machine.Failed):
                        with machine.exclusive(lock, timeout=0):
                            self.fail("second writer")
                raise RuntimeError("interrupted")
        with machine.exclusive(lock, timeout=0):
            pass
