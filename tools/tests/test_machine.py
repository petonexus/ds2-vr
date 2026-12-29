import contextlib
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from types import SimpleNamespace
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine


class Machine(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name).resolve()

    def test_the_game_record_is_complete(self):
        record = machine.game_record()
        self.assertEqual(record["game"]["exe"], "DS2.exe")
        for build in record["build"]:
            self.assertRegex(build["sha256"], r"^[0-9a-f]{64}$")
            self.assertIn(build["sha256"], (machine.ROOT / build["hook_map"]).read_text(encoding="utf-8"))

    def test_the_compiler_environment_is_asked_once_until_something_changes(self):
        asked = []

        def ask(vs):
            asked.append(vs)
            return {**os.environ, "INCLUDE": f"headers {len(asked)}"}
        (self.dir / "vs/VC/Tools/MSVC/14.1").mkdir(parents=True)
        with mock.patch.object(machine, "build_dir", lambda root, settings: self.dir / "build"), \
                mock.patch.object(machine, "local_settings", lambda: {}):
            def included():
                return machine.remembered_environment(self.dir / "vs", ask)["INCLUDE"]
            self.assertEqual([included(), included()], ["headers 1"] * 2)
            with mock.patch("machine.os.environ", {**os.environ, "DS2VR_TEST_VARIABLE": "new"}):
                self.assertEqual(machine.remembered_environment(self.dir / "vs", ask)["DS2VR_TEST_VARIABLE"], "new")
            (self.dir / "vs/VC/Tools/MSVC/14.2").mkdir()
            self.assertEqual([included(), included()], ["headers 2"] * 2)
            (self.dir / "build/compiler.json").write_text("half a fi", encoding="utf-8")
            self.assertEqual(included(), "headers 3")
            with mock.patch("machine.os.environ", {**os.environ, "PATH": "elsewhere"}):
                self.assertEqual(included(), "headers 4")

    def test_optional_compiler_cache_is_local_to_the_lab_and_respects_other_launchers(self):
        exe = self.dir / "tools/ccache.exe"
        exe.parent.mkdir()
        settings = {"lab_dir": str(self.dir), "ccache": str(exe)}
        link = self.enterContext(mock.patch.object(machine, "link_build"))
        env = {}
        machine.compiler_cache(settings, env)
        self.assertEqual(env, {})
        exe.touch()
        other = {"CMAKE_CXX_COMPILER_LAUNCHER": "custom"}
        machine.compiler_cache(settings, other)
        self.assertEqual(other, {"CMAKE_CXX_COMPILER_LAUNCHER": "custom"})
        link.assert_not_called()
        machine.compiler_cache(settings, env)
        self.assertEqual(Path(env["CCACHE_DIR"]), self.dir / "ccache-shared")
        self.assertEqual(env["CCACHE_MAXSIZE"], "20G")
        self.assertEqual((Path(env["CCACHE_BASEDIR"]), env["CCACHE_NOHASHDIR"]), (machine.ROOT, "1"))
        # The one option with the path of the checkout in it. What it leaves in the object is the same for all of them.
        self.assertEqual(env["CCACHE_IGNOREOPTIONS"], "/d1trimfile:*")
        self.assertIn('add_compile_options("/d1trimfile:${checkout}', (machine.ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))
        link.assert_called_once_with(machine.ROOT, machine.build_dir(machine.ROOT, settings))
        for lang in ("C", "CXX"):
            self.assertEqual(Path(env[f"CMAKE_{lang}_COMPILER_LAUNCHER"]), exe)

    def test_every_checkout_sees_its_sources_from_the_same_place(self):
        settings = {"lab_dir": str(self.dir / "lab")}
        seen = set()
        for name in ("one", "another-longer-name"):
            root = self.dir / "wt" / name
            root.mkdir(parents=True)
            real = machine.build_dir(root, settings)
            self.assertEqual(machine.compile_dir(root, settings), real)  # no link yet
            machine.link_build(root, real)
            machine.link_build(root, real)
            tree = machine.compile_dir(root, settings)
            (tree / "made.obj").write_text("here")
            self.assertTrue((real / "made.obj").is_file())
            seen.add(os.path.relpath(root / "src", tree / "dev"))
        self.assertEqual(seen, {os.path.join("..", "..", "src")})

    def test_a_link_to_another_build_folder_is_made_anew_and_deletes_nothing(self):
        root, settings = self.dir / "checkout", {"lab_dir": str(self.dir / "lab")}
        root.mkdir()
        old = self.dir / "lab/build/old-name"
        machine.link_build(root, old)
        (old / "made.obj").write_text("kept")
        self.assertEqual(machine.compile_dir(root, settings), machine.build_dir(root, settings))
        machine.link_build(root, machine.build_dir(root, settings))
        self.assertEqual(machine.compile_dir(root, settings), root / "build")
        self.assertEqual((old / "made.obj").read_text(), "kept")

    def test_a_folder_named_build_is_left_alone(self):
        root, settings = self.dir / "checkout", {"lab_dir": str(self.dir / "lab")}
        (root / "build").mkdir(parents=True)
        (root / "build/notes.txt").write_text("someone's")
        with contextlib.redirect_stderr(io.StringIO()) as said:
            machine.link_build(root, machine.build_dir(root, settings))
        self.assertIn("in the way", said.getvalue())
        self.assertEqual(machine.compile_dir(root, settings), machine.build_dir(root, settings))
        self.assertEqual((root / "build/notes.txt").read_text(), "someone's")

    def test_without_a_lab_the_builds_need_no_link(self):
        root = self.dir / "checkout"
        root.mkdir()
        machine.link_build(root, machine.build_dir(root, {}))
        self.assertFalse((root / "build").exists())
        self.assertEqual(machine.compile_dir(root, {}), machine.build_dir(root, {}))

    def test_deleting_a_checkout_or_its_build_reaches_nothing_else(self):
        root, settings = self.dir / "checkout", {"lab_dir": str(self.dir / "lab")}
        (root / "src").mkdir(parents=True)
        (root / "src/pose.h").write_text("work")
        real = machine.build_dir(root, settings)
        machine.link_build(root, real)
        shutil.rmtree(real)
        self.assertEqual((root / "src/pose.h").read_text(), "work")
        machine.link_build(root, real)
        (real / "made.obj").write_text("build")
        shutil.rmtree(root)
        self.assertEqual((real / "made.obj").read_text(), "build")

    def test_compiler_setup_does_not_start_the_telemetry_shell(self):
        with mock.patch("machine.subprocess.run", return_value=subprocess.CompletedProcess([], 0, "LIB=ok")) as run:
            self.assertEqual(machine.compiler_environment(self.dir)["LIB"], "ok")
        self.assertEqual(run.call_args.kwargs["env"]["VSCMD_SKIP_SENDTELEMETRY"], "1")

    def test_an_executable_is_known_only_by_its_exact_content(self):
        exe = self.dir / "DS2.exe"
        exe.write_bytes(b"the game")
        record = {"build": [{"version": "1.0", "size": 8, "sha256": hashlib.sha256(b"the game").hexdigest()}]}
        self.assertEqual(machine.identify_exe(exe, record), "1.0")
        exe.write_bytes(b"the gamE")
        self.assertIsNone(machine.identify_exe(exe, record))
        exe.write_bytes(b"another size")
        self.assertIsNone(machine.identify_exe(exe, record))

    def test_the_screen_lock(self):
        lock = self.dir / "screen.lock"
        self.assertIsNone(machine.lock_holder(lock, now=100))
        lock.write_text("MARCO 200\n", encoding="utf-8")
        self.assertEqual(machine.lock_holder(lock, now=100), ("MARCO", 200))
        self.assertIsNone(machine.lock_holder(lock, now=200))

    def test_a_lock_that_cannot_be_read_counts_as_held(self):
        lock = self.dir / "screen.lock"
        for text in ("", "MARCO", "MARCO soon"):
            with self.subTest(text):
                lock.write_text(text, encoding="utf-8")
                self.assertIsNotNone(machine.lock_holder(lock, now=100))

    def test_local_settings_do_not_wait_for_git_when_present(self):
        (self.dir / "local.toml").write_text("lab_dir = 'D:/lab'")
        with mock.patch.object(machine, "main_checkout") as lookup:
            self.assertEqual(machine.local_settings(self.dir), {"lab_dir": "D:/lab"})
            lookup.assert_not_called()

    def test_worktrees_read_the_settings_of_the_main_checkout_but_build_apart(self):
        main, tree = self.dir / "repo", self.dir / "wt" / "repo"
        main.mkdir()

        def git(*args):
            subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.com", *args], cwd=main, check=True,
                           capture_output=True)

        git("init", "-b", "main")
        git("commit", "--allow-empty", "-m", "start")
        git("worktree", "add", str(tree))
        (main / "local.toml").write_text("lab_dir = 'X:/lab'\n", encoding="utf-8")
        self.assertEqual(machine.local_settings(tree), {"lab_dir": "X:/lab"})
        settings = machine.local_settings(tree)
        self.assertNotEqual(machine.build_dir(main, settings), machine.build_dir(tree, settings))
        self.assertEqual(machine.build_dir(tree, settings).parent, Path("X:/lab/build"))

    def test_without_a_lab_the_build_stays_in_the_checkout(self):
        self.assertTrue(machine.build_dir(self.dir, {}).is_relative_to(self.dir / "build"))

    def test_the_oldest_session_can_still_be_the_source_of_a_reopen(self):
        folder = self.dir / "evidence" / "game"
        old = [folder / f"202001{day:02}-000000" for day in range(1, 11)]
        for visit in old:
            visit.mkdir(parents=True)
        # The reopening must still be able to copy settings and the previous history after creating its output.
        (old[0] / "fit.json").write_bytes(b"settings")
        (old[0] / "part.jsonl").write_bytes(b"recording")
        with mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(self.dir)}):
            new = machine.new_run("game", source=old[0].name)
            self.assertEqual((old[0] / "fit.json").read_bytes(), b"settings")
            self.assertEqual((old[0] / "part.jsonl").read_bytes(), b"recording")
            self.assertTrue(new.is_dir() and not (old[0] / "keep").exists())
            self.assertTrue(all(visit.is_dir() for visit in old))
            machine.new_run("game")
        self.assertFalse(old[0].exists(), "an unmarked source returns to normal retention after this reopen")
        self.assertEqual(len(list(folder.iterdir())), 10)

    def test_a_reopen_in_the_same_second_has_its_own_evidence(self):
        before = machine.dt.datetime(2026, 12, 18, 23, 59, 59, 950000)
        after = before + machine.dt.timedelta(milliseconds=70)
        with (mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(self.dir)}),
              mock.patch.object(machine.dt, "datetime") as clock, mock.patch.object(machine.time, "sleep")):
            clock.now.side_effect = [before, before, after]
            first = machine.new_run("game")
            (first / "audit.json").write_text("previous")
            second = machine.new_run("game")
        self.assertEqual((first.name, second.name), ("20261218-235959", "20261219-000000"))
        self.assertEqual((first / "audit.json").read_text(), "previous")
        self.assertFalse(list(second.iterdir()))

    def test_only_the_ten_newest_runs_of_a_kind_are_kept(self):
        for day in range(1, 13):
            (self.dir / "evidence" / "lab" / f"202601{day:02}-000000").mkdir(parents=True)
        (self.dir / "evidence" / "game" / "20250101-000000").mkdir(parents=True)
        (self.dir / "evidence" / "lab" / "20260102-000000" / "keep").write_text("48\n")  # an open issue needs this one
        (self.dir / "evidence" / "lab" / "20260101-000000" / "headset.jsonl").touch()  # a session of the player in the headset
        with mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(self.dir)}):
            run = machine.new_run("lab")
        kept = sorted(path.name for path in run.parent.iterdir())
        self.assertEqual(kept, ["20260101-000000", "20260102-000000"] + [f"202601{day:02}-000000" for day in range(4, 13)] + [run.name])
        self.assertTrue((self.dir / "evidence" / "game" / "20250101-000000").is_dir())

    def test_a_build_that_cannot_see_header_changes_is_refused(self):
        rules = self.dir / "CMakeFiles" / "rules.ninja"
        rules.parent.mkdir()
        rules.write_bytes(b"msvc_deps_prefix = Note: including file: \n")
        machine.check_header_tracking(self.dir)
        rules.write_bytes("msvc_deps_prefix = Observação: incluindo arquivo: \n".encode("cp1252"))
        with self.assertRaises(machine.Failed):
            machine.check_header_tracking(self.dir)


class Neighbours(unittest.TestCase):
    """What the owner reads about the machine around the game: processes, Steam and the graphics key. Read only."""

    def test_a_program_is_known_with_the_one_that_started_it(self):
        child = subprocess.Popen([sys.executable, "-c", "input()"], stdin=subprocess.PIPE)
        self.addCleanup(child.communicate, b"\n")
        name = Path(sys.executable).name
        self.assertIn(child.pid, machine.pids([name]))
        self.assertEqual(machine.parents([name])[child.pid], os.getpid())

    def test_a_process_is_known_by_its_number_and_its_creation_time(self):
        mine = machine.process_created(os.getpid())
        self.assertTrue(machine.alive(os.getpid(), mine))
        self.assertFalse(machine.alive(os.getpid(), mine + 1))  # the same number with another time is another process
        for bad in (None, "x", 1.5):
            self.assertFalse(machine.alive(bad, mine))
            self.assertFalse(machine.alive(os.getpid(), bad))
        child = subprocess.Popen([sys.executable, "-c", "pass"])
        number, born = child.pid, machine.process_created(child.pid)
        child.wait()
        self.assertIsNone(machine.process_created(number))
        self.assertFalse(machine.alive(number, born))

    def test_windows_says_how_much_memory_it_can_still_promise(self):
        left, limit = machine.room()
        self.assertTrue(0 < left < limit)
        self.assertGreater(limit, 2**30)

    def test_the_file_of_a_running_program_is_read_or_unknown(self):
        copy = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve() / "stand-in é.exe"
        shutil.copy2(Path(os.environ["SystemRoot"]) / "System32/PING.EXE", copy)
        child = subprocess.Popen([copy, "-n", "60", "127.0.0.1"], stdout=subprocess.DEVNULL)
        self.addCleanup(child.wait)
        self.addCleanup(child.kill)
        self.assertEqual(machine.program(child.pid), copy)
        self.assertIsNone(machine.program(0))  # Windows' own idle process: nobody may open it

    def test_only_the_process_with_that_number_and_time_can_be_ended(self):
        child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
        self.addCleanup(child.kill)
        born = machine.process_created(child.pid)
        machine.stop_process(child.pid, born + 1)
        with self.assertRaises(subprocess.TimeoutExpired):
            child.wait(0.5)  # still running: a number with another creation time is another process
        machine.stop_process(child.pid, born)
        self.assertEqual(child.wait(5), 1)

    def test_the_running_programs_are_listed_by_name_without_starting_anything(self):
        name = Path(sys.executable).name
        self.assertIn(os.getpid(), machine.pids([name.upper()]))
        self.assertEqual(machine.pids(["no-such-program.exe"]), [])
        self.assertEqual(machine.pids([]), [])

    def test_running_names_the_programs_that_run_without_starting_tasklist(self):
        name = Path(sys.executable).name
        with mock.patch.object(machine.subprocess, "run", side_effect=AssertionError("no program is started to ask")):
            self.assertEqual(machine.running([name.upper(), "no-such-program.exe"]), [name.upper()])
            self.assertEqual(machine.running([]), [])

    def test_the_steam_game_that_runs_is_read_from_the_registry(self):
        key = mock.MagicMock()
        with mock.patch.object(machine.winreg, "OpenKey", return_value=key) as opened, \
                mock.patch.object(machine.winreg, "QueryValueEx", return_value=(3280350, 4)) as read:
            self.assertEqual(machine.steam_app(), 3280350)
        self.assertEqual(opened.call_args.args, (machine.winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam"))
        self.assertEqual(read.call_args.args[1], "RunningAppID")
        for problem in (FileNotFoundError, ValueError):
            with mock.patch.object(machine.winreg, "OpenKey", side_effect=problem):
                with self.assertRaises(machine.Failed):
                    machine.steam_app()

    def test_the_graphics_key_is_read_whole_and_never_written(self):
        tree = {"": {"Fullscreen": (1, 4), "Blob": (b"\x01\xff", 3)}, "Sub": {"Mode": ("a", 1)}}

        class Key:
            def __init__(self, name):
                self.name = name

            def __enter__(self):
                return self

            def __exit__(self, *_):
                return False

        registry = SimpleNamespace(
            HKEY_CURRENT_USER="hkcu", OpenKey=lambda base, path: Key("" if base == "hkcu" else path),
            QueryInfoKey=lambda key: (len(tree) - 1 if key.name == "" else 0, len(tree[key.name])),
            EnumValue=lambda key, index: (lambda name: (name, *tree[key.name][name]))(list(tree[key.name])[index]),
            EnumKey=lambda key, index: [name for name in tree if name][index])
        paths = []
        original = registry.OpenKey
        registry.OpenKey = lambda base, path: paths.append(path) or original(base, path)
        record = {"game": {"install_folder": "DEATH STRANDING 2 - ON THE BEACH"}}
        with mock.patch.object(machine, "winreg", registry):
            found = machine.graphics(record)
        self.assertEqual(found, {"Fullscreen": [4, 1], "Blob": [3, "01ff"], "Sub\\Mode": [1, "a"]})
        self.assertEqual(paths[0], r"Software\KOJIMA PRODUCTIONS\DEATH STRANDING 2 - ON THE BEACH\Graphics")
        registry.OpenKey = mock.Mock(side_effect=FileNotFoundError)
        with mock.patch.object(machine, "winreg", registry):
            self.assertIsNone(machine.graphics(record))

    def test_waiting_for_a_lock_is_told_on_the_error_stream_so_one_json_answer_stays_clean(self):
        lock = Path(tempfile.mkdtemp()) / "x.lock"
        self.addCleanup(lambda: lock.parent.exists() and __import__("shutil").rmtree(lock.parent))
        held, release = threading.Event(), threading.Event()

        def hold():
            with machine.exclusive(lock):
                held.set()
                release.wait(5)

        holder = threading.Thread(target=hold)
        holder.start()
        held.wait(5)
        timer = threading.Timer(1.0, release.set)
        timer.start()
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err), machine.exclusive(lock, timeout=5):
            pass
        holder.join(5)
        self.assertEqual(out.getvalue(), "")
        self.assertIn("[wait]", err.getvalue())


if __name__ == "__main__":
    unittest.main()
