"""The shader cache that one session leaves for the next. The databases are real, small and still have their log unmerged."""
import contextlib
import io
import json
import os
import shutil
import sqlite3
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gpu_meter
import machine
import runner
import saves
import shaders

DATABASE = "D3DSCache/151eb099328602fe/6F75932F-7DFC_VEN_10DE&DEV_2702&REV_A1.dxcache"
DRIVER = "NVIDIA/DXCache/0002a93ce7e9468f.nvph"
GAME = "ab" * 32


class Fixture(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.lab = self.root / "lab"
        self.lab.mkdir()
        self.version, self.runs, self.said = "621.47", 0, ""
        for change in (mock.patch.object(gpu_meter, "version", lambda: self.version), mock.patch.object(shaders, "ROOM", 0), mock.patch.object(shaders, "FEW", 0),
                       mock.patch.dict(os.environ, {shaders.SWITCH: "1"})):
            change.start()
            self.addCleanup(change.stop)

    def told(self, call, *args):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            result = call(*args)
        self.said = out.getvalue()
        return result

    def opening(self):
        """A run with a fresh private profile, seeded as the runner does it."""
        self.runs += 1
        run = self.root / f"run{self.runs}"
        local = run / "profile/AppData/Local"
        (local / "Temp").mkdir(parents=True)
        return run, local, self.told(shaders.seed, self.lab, GAME, run, local)

    def compile(self, local, *names):
        """What the game does: rows that are still only in the log when it ends, and the driver's own file."""
        path, away = local / DATABASE, self.root / "away"
        path.parent.mkdir(parents=True, exist_ok=True)
        away.mkdir()
        for old in path.parent.glob(path.name + "*"):
            old.replace(away / old.name)
        with contextlib.closing(sqlite3.connect(away / path.name)) as game:
            game.execute("pragma journal_mode=wal")
            game.execute("create table if not exists keys(keyid integer primary key, key blob unique, last_accessed real)")
            game.execute("create table if not exists vals(value blob)")
            game.executemany("insert into keys(key, last_accessed) values (?, 1)", [(name.encode(),) for name in names])
            game.executemany("insert into vals values (?)", [(name.encode() * 50,) for name in names])
            game.commit()
            for file in away.iterdir():  # as they are while it still has them open
                shutil.copyfile(file, path.parent / file.name)
        shutil.rmtree(away)
        self.assertGreater((local / (DATABASE + "-wal")).stat().st_size, 0)
        (local / DRIVER).parent.mkdir(parents=True, exist_ok=True)
        (local / DRIVER).write_bytes(b"nvph" + " ".join(names).encode())

    def close(self, run, local, start, code=0, close="exited after close request"):
        (run / "exit.json").write_text(json.dumps({"code": code, "close": close}))
        self.told(shaders.keep, self.lab, GAME, run, local, start)

    def session(self, *names, **how):
        run, local, start = self.opening()
        self.compile(local, *names)
        self.close(run, local, start, **how)
        return start

    def compiled(self, local):
        with contextlib.closing(sqlite3.connect(local / DATABASE)) as game:
            return {row[0].decode() for row in game.execute("select key from keys")}

    def folders(self):
        return sorted((self.lab / "shaders/kept").glob("*/*"))


class Kept(Fixture):
    def test_long_private_lab_path_keeps_the_database_and_its_log(self):
        suffix = Path("shaders/kept") / f"{GAME}-{self.version}" / ("0" * 20) / DATABASE
        # A short live profile can still cross MAX_PATH when archived by game, driver and time.
        padding = max(1, 268 - len(str(self.lab / suffix)) - 1)
        self.lab /= "l" * padding
        self.lab.mkdir()
        # TemporaryDirectory's own cleanup walks the tree with ordinary Windows paths.
        self.addCleanup(self.lab.rename, self.root / "short")
        self.assertGreaterEqual(len(str(self.lab / suffix)), 268)
        self.session("warm", "still in the log")
        saved = self.said
        _, local, start = self.opening()
        self.assertEqual(start["entries"], 2, saved + self.said)
        self.assertEqual(self.compiled(local), {"warm", "still in the log"})

    def test_the_next_session_starts_with_all_that_the_last_one_compiled(self):
        self.assertEqual(self.session("a", "b"), {"driver": "621.47", "from": None, "entries": 0, "on": True})
        run, local, start = self.opening()
        self.assertEqual((start["entries"], start["from"]), (2, self.folders()[0].name))
        self.assertEqual(self.compiled(local), {"a", "b"})
        self.assertEqual((local / DRIVER).read_bytes(), b"nvpha b")
        self.compile(local, "c")
        self.close(run, local, start)
        self.assertIn("1 of them new", self.said)
        self.assertEqual(self.compiled(self.opening()[1]), {"a", "b", "c"})
        self.assertEqual(len(self.folders()), 1)  # one kept cache, however many sessions
        self.assertEqual(json.loads((run / "shaders.json").read_text())["end"]["entries"], 3)

    def test_a_handful_of_new_ones_is_not_worth_writing_it_all_again(self):
        def merge(local):
            with contextlib.closing(sqlite3.connect(local / DATABASE)) as game:
                game.execute("pragma wal_checkpoint(truncate)")

        self.session("a", "b")
        first = self.folders()
        for names, kept in ((("c",), 2), (("c", "d", "e"), 5)):
            with mock.patch.object(shaders, "FEW", 3):
                run, local, start = self.opening()
                self.compile(local, *names)
                merge(local)
                self.close(run, local, start)
            self.assertEqual(self.opening()[2]["entries"], kept)
            self.assertEqual(self.folders() == first, kept == 2)
            self.assertEqual(json.loads((run / "shaders.json").read_text())["end"]["entries"], 2 + len(names))

    def test_the_private_copy_and_the_kept_one_never_share_a_file(self):
        self.session("a")
        kept = {name: saves.digest(self.folders()[0] / name) for name in shaders.cached(self.folders()[0])}
        run, local, start = self.opening()
        self.compile(local, "b")
        (local / DRIVER).write_bytes(b"written by the game")
        self.assertEqual({name: saves.digest(self.folders()[0] / name) for name in kept}, kept)
        before = {path: saves.digest(path) for path in local.rglob("*") if path.is_file()}
        self.close(run, local, start)
        self.assertEqual({path: saves.digest(path) for path in local.rglob("*") if path.is_file()}, before)

    def test_only_a_game_that_closed_by_itself_leaves_its_cache(self):
        for code, close in ((3221226505, "already exited"), (1, "terminated after close timeout"),
                            (0, "terminated after close timeout"), (None, "close incomplete")):
            with self.subTest(code=code, close=close):
                self.session("a", code=code, close=close)
                self.assertIn("did not close by itself", self.said)
                self.assertEqual(self.folders(), [])
        run, local, start = self.opening()
        self.compile(local, "a")
        self.told(shaders.keep, self.lab, GAME, run, local, start)  # no exit record at all
        self.assertEqual(self.folders(), [])
        self.session("a", close="already exited")
        self.assertEqual(len(self.folders()), 1)

    def test_a_crash_leaves_the_last_good_cache_for_the_next_session(self):
        self.session("a", "b")
        self.session("c", code=3221226505, close="already exited")
        self.assertEqual(self.compiled(self.opening()[1]), {"a", "b"})

    def test_another_driver_starts_empty_and_then_replaces_the_old_cache(self):
        self.session("a", "b")
        old = self.folders()
        self.version = "630.10"
        run, local, start = self.opening()
        self.assertEqual((start["from"], shaders.cached(local)), (None, {}))
        self.compile(local, "n")
        self.close(run, local, start)
        self.assertEqual(len(self.folders()), 1)
        self.assertNotEqual(self.folders(), old)
        self.assertEqual(self.compiled(self.opening()[1]), {"n"})

    def test_a_driver_that_changed_during_the_session_or_is_unknown_keeps_nothing(self):
        run, local, start = self.opening()
        self.compile(local, "a")
        self.version = "630.10"
        self.close(run, local, start)
        self.assertEqual(self.folders(), [])
        self.version = None
        self.session("a")
        self.assertEqual(self.folders(), [])
        self.assertIn("driver", self.said)

    def test_a_copy_cut_short_is_never_used_and_goes(self):
        self.session("a", "b")
        half = self.folders()[0].with_name("9" * 20)  # newer than the good one, without the manifest that comes last
        (half / DATABASE).parent.mkdir(parents=True)
        (half / DATABASE).write_bytes(b"SQLite format 3\0")
        run, local, start = self.opening()
        self.assertEqual(self.compiled(local), {"a", "b"})
        self.close(run, local, start)  # nothing new either: the half copy goes all the same
        self.assertIn("nothing new", self.said)
        self.assertEqual([path.name for path in self.folders()], [start["from"]])

    def test_a_copy_that_fails_halfway_leaves_nothing_behind(self):
        self.session("a")
        good, real = self.folders(), saves.copy_hashed

        def full(source, target):
            if source.name.endswith(".nvph"):
                raise OSError(28, "No space left on device")
            return real(source, target)

        run, local, start = self.opening()
        self.compile(local, "b")
        with mock.patch.object(saves, "copy_hashed", full):
            self.close(run, local, start)
            self.assertIn("No space left", self.said)
            self.assertEqual(self.folders(), good)
            _, fresh, begun = self.opening()  # and an opening goes on with a clean start
            self.assertEqual((begun["from"], shaders.cached(fresh)), (None, {}))
        self.assertEqual(self.compiled(self.opening()[1]), {"a"})

    def test_a_power_cut_at_any_point_of_the_copy_leaves_the_last_good_cache_in_use(self):
        """Nothing can clean up then, so the half copy stays as it is."""
        self.session("a")
        good = self.folders()[0].name
        for step in (0, 1, 2, "check", "manifest"):
            with self.subTest(step=step):
                run, local, start = self.opening()
                self.compile(local, f"new{step}")
                copied, real = [], saves.copy_hashed

                def cut(source, target):
                    copied.append(source)
                    if len(copied) - 1 == step:
                        Path(target).write_bytes(b"half")
                        raise SystemExit("the power went")
                    return real(source, target)

                gone = mock.Mock(side_effect=SystemExit("the power went"))
                target = {"check": (shaders, "entries"), "manifest": (saves, "write_atomic")}.get(step)
                with (mock.patch.object(shaders.simulator, "remove"), mock.patch.object(saves, "copy_hashed", cut),
                      mock.patch.object(*target, gone) if target else contextlib.nullcontext(), self.assertRaises(SystemExit)):
                    self.close(run, local, start)
                self.assertGreater(len(self.folders()), 1)
                _, fresh, begun = self.opening()
                self.assertEqual((begun["from"], self.compiled(fresh)), (good, {"a"}))

    def test_a_damaged_cache_is_not_used_and_does_not_block_the_next_one(self):
        self.session("a", "b", "c")
        with (self.folders()[0] / DRIVER).open("r+b") as file:
            file.write(b"XXXX")
        run, local, start = self.opening()
        self.assertEqual((start["from"], shaders.cached(local)), (None, {}))
        self.assertIn("damaged", self.said)
        self.compile(local, "a")  # fewer than the damaged one said it had
        self.close(run, local, start)
        self.assertEqual(self.compiled(self.opening()[1]), {"a"})

    def test_a_damaged_database_of_a_session_is_not_kept(self):
        self.session("a")
        run, local, start = self.opening()
        self.compile(local, "b")
        with contextlib.closing(sqlite3.connect(local / DATABASE)) as game:
            game.execute("pragma wal_checkpoint(truncate)")
            page, = game.execute("select rootpage from sqlite_master where name = 'vals'").fetchone()
            size, = game.execute("pragma page_size").fetchone()
        with (local / DATABASE).open("r+b") as file:
            file.seek(size * (page - 1))
            file.write(b"\xff" * size)
        self.assertEqual(self.compiled(local), {"a", "b"})  # counting the keys alone would not notice
        self.close(run, local, start)
        self.assertIn("not kept", self.said)
        self.assertEqual(self.compiled(self.opening()[1]), {"a"})

    def test_two_sessions_at_once_leave_the_one_that_holds_more(self):
        first, second, third = self.opening(), self.opening(), self.opening()
        self.compile(first[1], "a", "b", "c")
        self.compile(second[1], "a", "x")
        self.compile(third[1], "a", "b", "c", "d")
        self.close(first[0], first[1], first[2])
        self.close(second[0], second[1], second[2])  # ends later with less: it did not start from what is kept now
        self.assertEqual(self.compiled(self.opening()[1]), {"a", "b", "c"})
        self.close(third[0], third[1], third[2])
        self.assertEqual(self.compiled(self.opening()[1]), {"a", "b", "c", "d"})

    def test_a_cache_the_driver_made_smaller_replaces_the_one_it_came_from(self):
        self.session("a", "b", "c")
        run, local, start = self.opening()
        shutil.rmtree(local / "D3DSCache")  # a runtime that throws the old one away
        self.compile(local, "a")
        self.close(run, local, start)
        self.assertEqual(self.compiled(self.opening()[1]), {"a"})

    def test_an_opening_waits_for_a_copy_and_then_starts_without_one(self):
        self.session("a")
        held, go = threading.Event(), threading.Event()

        def other():
            with machine.exclusive(self.lab / "shaders.lock"):
                held.set()
                go.wait(10)

        thread = threading.Thread(target=other)
        thread.start()
        self.addCleanup(thread.join)
        self.addCleanup(go.set)
        self.assertTrue(held.wait(10))
        with mock.patch.object(shaders, "WAIT", 0.2):
            _, local, start = self.opening()
        self.assertEqual((start["from"], shaders.cached(local)), (None, {}))
        go.set()
        thread.join()
        self.assertEqual(self.compiled(self.opening()[1]), {"a"})

    def test_the_size_limit_and_the_free_disk_space_hold(self):
        self.session("a")
        good = self.folders()
        with mock.patch.object(shaders, "MOST", 100):
            self.session("b")
        self.assertIn("over the limit", self.said)
        with mock.patch.object(shaders, "ROOM", 1 << 60):
            run, local, start = self.opening()
            self.assertEqual((start["from"], shaders.cached(local)), (None, {}))
            self.compile(local, "b", "c")
            self.close(run, local, start)
        self.assertIn("free", self.said)
        self.assertEqual(self.folders(), good)

    def test_only_shader_files_travel(self):
        run, local, start = self.opening()
        self.compile(local, "a")
        (local / "NVIDIA/DXCache/note.txt").write_text("x")
        (local / "ds2vr").mkdir()
        (local / "ds2vr/ds2vr.log").write_text("log")
        self.close(run, local, start)
        self.assertEqual({path.relative_to(self.folders()[0]).as_posix() for path in self.folders()[0].rglob("*") if path.is_file()},
                         {DATABASE, DATABASE + "-wal", DRIVER, "manifest.json"})

    def test_the_players_own_cache_is_never_a_target(self):
        mine = self.root / "Users/me/AppData/Local"
        (mine / DRIVER).parent.mkdir(parents=True)
        (mine / DRIVER).write_bytes(b"his")
        self.session("a")
        with mock.patch.dict(os.environ, {"LOCALAPPDATA": str(mine)}), self.assertRaises(machine.Failed):
            shaders.seed(self.lab, GAME, self.root, mine)
        with mock.patch.dict(os.environ, {"LOCALAPPDATA": str(self.root)}):  # even when Windows says another folder is his
            self.told(shaders.seed, self.lab, GAME, self.root, mine)
        self.assertEqual((mine / DRIVER).read_bytes(), b"his")


class Aside(Fixture):
    """A game that ends while it enters on a kept cache takes that cache out of use, until somebody asks for one again."""

    def lab_copy(self):
        """The lab's checked copy of 16 December, which a session starts from without a kept one."""
        source = self.lab / "shaders" / GAME
        (source / DRIVER).parent.mkdir(parents=True)
        (source / DRIVER).write_bytes(b"checked")
        (source / "manifest.json").write_text(json.dumps({DRIVER: saves.digest(source / DRIVER)}))

    def end(self, code=3221226505, close="already exited", log="ready: the game\n"):
        run, local, start = self.opening()
        self.compile(local, "c")
        (local / "ds2vr").mkdir()
        (local / "ds2vr/ds2vr.log").write_text(log)
        (run / "exit.json").write_text(json.dumps({"code": code, "close": close}))
        self.told(shaders.doubt, self.lab, GAME, run, local, start)
        return run, start

    def test_an_end_while_entering_puts_it_aside_whole_and_the_next_start_from_the_lab_s_copy(self):
        self.lab_copy()
        self.session("a", "b")
        (folder,) = (self.lab / "shaders/kept").glob("*/*")
        files = {path.name: saves.digest(path) for path in folder.rglob("*") if path.is_file()}
        run, start = self.end()
        self.assertIn("is aside", self.said)
        aside = self.lab / "shaders/aside" / f"{GAME}-621.47"
        self.assertEqual({path.name: saves.digest(path) for path in (aside / folder.name).rglob("*") if path.is_file()}, files)
        self.assertEqual(json.loads((aside / "why.json").read_text()),
                         {"run": run.name, "exit": {"code": 3221226505, "close": "already exited"}, "cache": start["from"]})
        self.assertFalse(folder.exists())
        for _ in range(2):  # and a good session after it brings no other one into use by itself
            run, local, start = self.opening()
            self.assertEqual((start["from"], (local / DRIVER).read_bytes()), (None, b"checked"))
            self.assertIn("aside", self.said)
            self.compile(local, "a", "b", "c")
            self.close(run, local, start)
            self.assertIn("not kept: the kept ones are aside", self.said)
        self.version = "630.10"  # another driver has caches of its own
        self.session("n")
        self.assertEqual(self.compiled(self.opening()[1]), {"n"})

    def test_a_close_by_force_or_a_stopped_game_before_the_world_counts_too(self):
        for code, close in ((1, "terminated after close timeout"), (0, "terminated after close timeout"), (None, "close incomplete")):
            with self.subTest(code=code, close=close):
                shutil.rmtree(self.lab / "shaders", ignore_errors=True)
                self.session("a")
                self.end(code, close)
                self.assertIsNone(self.opening()[2]["from"])

    def test_an_end_in_the_world_a_clean_one_or_one_without_a_kept_cache_changes_nothing(self):
        self.end()  # nothing was kept, so nothing is to blame
        self.assertFalse((self.lab / "shaders").exists())
        self.session("a")
        self.end(log="ready: the game\n[x] VR: first person ready. Menus: 0\n")
        self.end(code=0)
        run, local, start = self.opening()
        self.told(shaders.doubt, self.lab, GAME, run, local, start)  # the game was never started
        self.assertEqual(self.compiled(self.opening()[1]), {"a"})


class Prepared(Fixture):
    """The launcher's button."""

    def left_on_disk(self, name, *names, code=0, driver="621.47", game=GAME):
        """A session of his whose cache is still in its evidence, but was not kept."""
        run = self.lab / "evidence/game" / name
        local = run / "profile/AppData/Local"
        self.compile(local, *names)
        (run / "shaders.json").write_text(json.dumps({"game": game, "start": {"driver": driver}}))
        (run / "exit.json").write_text(json.dumps({"code": code, "close": "already exited"}))

    def prepare(self):
        return shaders.prepare(self.lab, GAME)

    def test_it_says_what_is_ready_and_finds_nothing_when_there_is_nothing(self):
        self.assertEqual(self.prepare(), {"driver": "621.47", "aside": False, "entries": None, "day": None})
        self.session("a", "b")
        seen = self.prepare()
        self.assertEqual((seen["entries"], seen["day"]), (2, time.strftime("%Y-%m-%d")))
        self.assertEqual(self.compiled(self.opening()[1]), {"a", "b"})

    def test_a_session_that_left_more_replaces_the_kept_cache_and_no_other_one_does(self):
        self.session("a", "b")
        for number, wrong in enumerate((dict(code=3221226505), dict(driver="630.10"), dict(game="cd" * 32))):
            self.left_on_disk(f"20261223-10000{number}", "a", "b", "c", "d", **wrong)
        self.assertEqual(self.prepare()["entries"], 2)
        self.left_on_disk("20261223-090000", "a")  # it ended well, with less
        self.assertEqual(self.prepare()["entries"], 2)
        self.left_on_disk("20261223-110000", "a", "b", "c")
        self.assertEqual(self.prepare()["entries"], 3)
        self.assertEqual(self.compiled(self.opening()[1]), {"a", "b", "c"})

    def test_a_damaged_one_goes_and_the_next_session_takes_none(self):
        self.session("a")
        with (self.folders()[0] / DRIVER).open("r+b") as file:
            file.write(b"XXXX")
        self.assertIsNone(self.prepare()["entries"])
        self.assertEqual(self.folders(), [])

    def test_after_a_crash_only_a_later_session_s_cache_comes_into_use(self):
        self.session("a")
        Aside.end(self)
        self.assertEqual(self.prepare(), {"driver": "621.47", "aside": True, "entries": None, "day": None})
        self.left_on_disk("20261223-120000", "a", "b")
        seen = self.prepare()
        self.assertEqual((seen["aside"], seen["entries"]), (False, 2))
        self.assertEqual(self.compiled(self.opening()[1]), {"a", "b"})
        self.assertEqual(len(list((self.lab / "shaders/aside").glob("*/*/manifest.json"))), 1)  # what the crash left stays

    def test_without_a_driver_it_does_nothing(self):
        self.version = None
        with self.assertRaises(machine.Failed):
            self.prepare()


class Switched(Fixture):
    def test_without_the_switch_the_sessions_start_from_the_lab_s_copy_and_leave_nothing(self):
        Aside.lab_copy(self)
        self.session("a")
        for kept in ("0", None):
            with self.subTest(kept), mock.patch.object(shaders, "ON", False), mock.patch.dict(os.environ, {shaders.SWITCH: kept or ""}):
                run, local, start = self.opening()
                self.assertEqual((start["from"], (local / DRIVER).read_bytes()), (None, b"checked"))
                self.compile(local, "a", "b")
                self.close(run, local, start)
        self.assertEqual(self.compiled(self.opening()[1]), {"a"})

    def test_a_kept_cache_with_an_empty_log_that_a_reader_left_is_used_without_it(self):
        self.session("a")
        (folder,) = (self.lab / "shaders/kept").glob("*/*")
        stray = folder / DATABASE.replace("6F75932F", "52264C4C")
        Path(f"{stray}-wal").touch()
        run, local, start = self.opening()
        self.assertEqual((start["from"], self.compiled(local)), (folder.name, {"a"}))
        self.assertFalse((local / f"{DATABASE.replace('6F75932F', '52264C4C')}-wal").exists())
        Path(f"{stray}-wal").write_bytes(b"x")  # one with something in it is not nobody's
        self.assertIsNone(self.opening()[2]["from"])


class NeverInTheWay(Fixture):
    """Whatever is wrong with a kept cache, the session opens. It says what happened and the game compiles again."""

    def setUp(self):
        super().setUp()
        run, local, start = self.opening()
        self.compile(local, "a", "b")
        self.close(run, local, start)
        (self.folder,) = (self.lab / "shaders/kept").glob("*/*")

    def open(self):
        """The runner's own opening, with the real cache code. Returns what the game would find in its profile."""
        for name in ("game", "personal", "run"):
            shutil.rmtree(self.root / name, ignore_errors=True)
            (self.root / name).mkdir()
        (self.root / "game/sample.exe").write_text("test")
        (self.root / "personal/save").write_text("safe")
        record = {"game": {"save_dir": str(self.root / "personal"), "exe": "sample.exe", "processes": []},
                  "mod": {"loader": "version.dll"}}
        settings = {"lab_dir": str(self.lab), "game_dir": str(self.root / "game")}
        digest = saves.digest
        with (contextlib.redirect_stdout(io.StringIO()) as out, mock.patch.object(shaders, "keep"),
              mock.patch.object(saves, "digest", lambda path, *a: GAME if Path(path).name == "sample.exe" else digest(path, *a)),
              mock.patch.object(machine, "graphics", return_value={}), mock.patch.object(machine, "running", return_value=[]),
              mock.patch.object(runner.install, "command", return_value=0),
              mock.patch.object(runner.install, "built_files", return_value={"version.dll": "test"}),
              runner.prepared(settings, record, lambda: None, self.root / "run") as (env, _)):
            found = shaders.cached(Path(env["LOCALAPPDATA"]))
        self.said = out.getvalue()
        return set(found)

    def test_a_whole_cache_is_there_when_the_game_opens(self):
        self.assertEqual(self.open(), {DATABASE, DATABASE + "-wal", DRIVER})
        self.assertIn("2 entries ready", self.said)

    def test_a_database_whose_log_was_already_merged_is_kept_and_used(self):
        """As seen on 22 December: SQLite puts an empty log beside such a database as soon as somebody reads it."""
        run, local, start = self.opening()
        other = local / DATABASE.replace("6F75932F", "52264C4C")
        with contextlib.closing(sqlite3.connect(other)) as game:
            game.execute("pragma journal_mode=wal")
            game.execute("create table keys(keyid integer primary key, key blob unique, last_accessed real)")
            game.execute("insert into keys(key, last_accessed) values ('c', 1)")
            game.commit()
        self.assertFalse(other.with_name(other.name + "-wal").exists())
        self.close(run, local, start)
        self.assertIn("kept 3 entries", self.said)
        self.assertEqual(self.open(), {DATABASE, DATABASE + "-wal", DRIVER, other.relative_to(local).as_posix()})
        self.assertIn("3 entries ready", self.said)

    def test_the_last_good_cache_stays_until_the_next_session_would_take_the_new_one(self):
        run, local, start = self.opening()
        self.compile(local, "c")
        whole = saves.write_atomic

        def beside(path, text):
            whole(path, text)
            if Path(path).name == "manifest.json":
                (Path(path).parent / DRIVER).with_name("0123456789abcdef.nvph").write_bytes(b"of nobody")

        with mock.patch.object(saves, "write_atomic", beside):
            self.close(run, local, start)
        self.assertIn("not kept: the next session would not take the copy", self.said)
        self.open()
        self.assertIn("2 entries ready", self.said)

    def test_somebody_who_only_reads_a_kept_cache_does_not_spoil_it(self):
        path = self.folder / DATABASE
        with contextlib.closing(sqlite3.connect(f"{path.resolve().as_uri()}?mode=ro", uri=True)) as reader:
            self.assertEqual(reader.execute("select count(*) from keys").fetchone(), (2,))
            self.assertTrue(path.with_name(path.name + "-shm").exists(), "SQLite wrote its index beside the database")
        path.with_name(path.name + "-shm").write_bytes(b"another index")
        self.assertEqual(self.open(), {DATABASE, DATABASE + "-wal", DRIVER})
        self.assertIn("2 entries ready", self.said)

    def test_nothing_that_is_wrong_with_it_stops_the_opening(self):
        good = self.root / "good"
        shutil.copytree(self.folder, good)

        def spoil(name, change):
            path = self.folder / name
            path.write_bytes(change(path.read_bytes()))

        wrong = {
            "another byte": lambda: spoil(DATABASE, lambda data: data[:-1] + bytes([data[-1] ^ 1])),
            "cut short": lambda: spoil(DATABASE + "-wal", lambda data: data[:100]),
            "a file is missing": lambda: (self.folder / DRIVER).unlink(),
            "no manifest": lambda: (self.folder / "manifest.json").unlink(),
            "a manifest that is no JSON": lambda: spoil("manifest.json", lambda data: data[:20]),
            "a manifest of another kind": lambda: spoil("manifest.json", lambda _: b"[1]"),
        }
        for name, change in wrong.items():
            with self.subTest(name):
                shutil.rmtree(self.folder, ignore_errors=True)
                shutil.copytree(good, self.folder)
                change()
                self.assertEqual(self.open(), set())
                self.assertIn("the game compiles them", self.said)

    def test_an_error_nobody_thought_of_does_not_stop_it_either(self):
        for target in ("copy", "kept", "room"):
            with self.subTest(target), mock.patch.object(shaders, target, side_effect=RuntimeError("no idea")):
                self.assertEqual(self.open(), set())
                self.assertIn("the game compiles them again: no idea", self.said)

    def test_a_profile_that_already_has_one_keeps_it_and_opens(self):
        run, local, _ = self.opening()
        self.compile(local, "mine")
        before = {name: saves.digest(local / name) for name in shaders.cached(local)}
        start = self.told(shaders.seed, self.lab, GAME, run, local)
        self.assertIsNone(start["from"])
        self.assertIn("already has", self.said)
        self.assertEqual({name: saves.digest(local / name) for name in shaders.cached(local)}, before)


class InTheRunner(unittest.TestCase):
    """The session keeps its cache only after the mod is out and nothing differs, and never when it failed."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.done = []
        for name in ("lab", "game", "personal", "run"):
            (self.root / name).mkdir()
        (self.root / "game/sample.exe").write_text("test")
        (self.root / "personal/save").write_text("safe")
        self.record = {"game": {"save_dir": str(self.root / "personal"), "exe": "sample.exe", "processes": []},
                       "mod": {"loader": "version.dll"}}
        self.settings = {"lab_dir": str(self.root / "lab"), "game_dir": str(self.root / "game")}

    @contextlib.contextmanager
    def prepared(self):
        def step(name, result=None):
            return lambda *args: (self.done.append((name, *args)), result)[1]

        def command(name, *_, **__):
            self.done.append((name,))
            return 0

        with (mock.patch.object(shaders, "seed", step("seed", {"from": "x"})), mock.patch.object(shaders, "keep", step("keep")),
              mock.patch.object(shaders, "doubt", step("doubt")),
              mock.patch.object(machine, "graphics", return_value={}), mock.patch.object(machine, "running", return_value=[]),
              mock.patch.object(runner.install, "command", command),
              mock.patch.object(runner.install, "built_files", return_value={"version.dll": "test"}),
              runner.prepared(self.settings, self.record, lambda: None, self.root / "run") as session):
            yield session

    def test_a_good_session_seeds_first_and_keeps_last(self):
        with self.prepared() as (env, _):
            pass
        self.assertEqual([row[0] for row in self.done], ["seed", "install", "remove", "doubt", "keep"])
        place = (self.root / "lab", saves.digest(self.root / "game/sample.exe"), self.root / "run", Path(env["LOCALAPPDATA"]))
        self.assertEqual(self.done[0][1:], place)
        self.assertEqual(self.done[-1][1:], (*place, {"from": "x"}))

    def test_a_failed_session_or_a_difference_keeps_nothing(self):
        with self.assertRaisesRegex(machine.Failed, "crashed"), self.prepared():
            raise machine.Failed("the game crashed")
        self.assertEqual([row[0] for row in self.done], ["seed", "install", "remove", "doubt"])
        self.done.clear()
        shutil.rmtree(self.root / "run")
        (self.root / "run").mkdir()
        with self.assertRaisesRegex(machine.Failed, "differ"), self.prepared():
            (self.root / "personal/save").write_text("changed")
        self.assertNotIn("keep", [row[0] for row in self.done])


class Version(unittest.TestCase):
    def test_the_driver_is_read_or_unknown(self):
        library = mock.Mock(nvmlInit_v2=mock.Mock(return_value=0))

        def read(text, size):
            text.value = b"621.47"
            return 0

        library.nvmlSystemGetDriverVersion = read
        self.assertEqual(gpu_meter.version(lambda: library), "621.47")
        library.nvmlShutdown.assert_called_once()
        library.nvmlSystemGetDriverVersion = lambda text, size: 1
        self.assertIsNone(gpu_meter.version(lambda: library))
        library.nvmlInit_v2.return_value = 1
        self.assertIsNone(gpu_meter.version(lambda: library))
        self.assertIsNone(gpu_meter.version(mock.Mock(side_effect=OSError)))


if __name__ == "__main__":
    unittest.main()
