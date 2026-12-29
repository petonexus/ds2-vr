import contextlib
import hashlib
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import play_home
import runner
import saves


class IsolatedHome(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.source = self.root / "personal" / "Documents" / "Example"
        self.source.mkdir(parents=True)
        self.file = self.source / "one.dat"
        self.file.write_bytes(b"safe")
        self.run_dir = self.root / "trial"
        self.run_dir.mkdir()
        self.store = self.root / "backups"
        self.backup, self.manifest, *_ = saves.backup(self.source, self.store, lambda: [])

    def test_only_the_child_writes_to_its_own_windows_documents(self):
        original = dict(os.environ)
        env = play_home.prepare(self.run_dir, self.store, self.backup, original)
        copy = Path(env["USERPROFILE"]) / "Documents/Example"
        self.assertFalse(any(saves.plan(self.manifest, copy).values()))
        subprocess.run([sys.executable, "-c",
                        "from pathlib import Path; (Path.home()/'Documents/Example/one.dat').write_bytes(b'new')"],
                       check=True, env=env)
        self.assertEqual((copy / "one.dat").read_bytes(), b"new")
        self.assertEqual(self.file.read_bytes(), b"safe")
        self.assertEqual(original, dict(os.environ))
        self.assertEqual(play_home.changes(self.manifest, copy), 1)
        with self.assertRaises(FileExistsError):
            play_home.prepare(self.run_dir, self.store, self.backup, original)

    def test_only_the_private_copy_starts_offline(self):
        settings = self.source / "1234" / "game_settings.cfg"
        settings.parent.mkdir()
        before = b'"Camera" "3"\r\n"AutoLogin" "1"\r\n"NoAutoLogin" "1"\r\n'
        settings.write_bytes(before)
        backup, manifest, *_ = saves.backup(self.source, self.store, lambda: [])
        env = play_home.prepare(self.run_dir, self.store, backup, dict(os.environ))
        copy = Path(env["USERPROFILE"]) / "Documents/Example"
        self.assertEqual((copy / "1234/game_settings.cfg").read_bytes(), before.replace(b'"AutoLogin" "1"', b'"AutoLogin" "0"', 1))
        self.assertEqual(settings.read_bytes(), before)
        self.assertEqual(saves.intact(self.store, backup)[1], manifest)  # the stored copy is whole
        self.assertEqual(play_home.changes(manifest, copy), 1)
        self.assertFalse(play_home.start_offline(self.root / "trial"))

    def test_steam_comparison_is_read_only_and_detects_an_older_save(self):
        cache = self.root / "remotecache.vdf"
        sha = hashlib.sha1(b"safe").hexdigest()
        stamp = int(self.file.stat().st_mtime)
        text = ('"1"\n{\n"Example/one.dat"\n{\n"size" "4"\n"sha" "' + sha +
                '"\n"localtime" "' + str(stamp) + '"\n"syncstate" "1"\n"persiststate" "0"\n}\n}')
        cache.write_text(text)
        (self.source / "Example.log").write_text("session log")
        (self.source / "nested").mkdir()
        (self.source / "nested/steam_autocloud.vdf").write_text("marker")
        self.assertEqual(play_home.compare_cache(self.source, cache), 1)
        self.file.write_bytes(b"else")
        with self.assertRaises(machine.Failed):
            play_home.compare_cache(self.source, cache)
        self.assertEqual(cache.read_text(), text)
        self.file.write_bytes(b"safe")
        cache.write_text("truncated")
        with self.assertRaises(machine.Failed):
            play_home.compare_cache(self.source, cache)

    def test_unindexed_startup_download_is_backed_up_and_watched(self):
        cache = self.root / "remotecache.vdf"

        def entry(file):
            sha = hashlib.sha1(file.read_bytes()).hexdigest()
            stamp = int(file.stat().st_mtime)
            name = file.relative_to(self.source.parent).as_posix()
            return (f'"{name}"\n{{\n"size" "{file.stat().st_size}"\n"sha" "{sha}"\n"localtime" "{stamp}"\n'
                    '"syncstate" "1"\n"persiststate" "0"\n}\n')

        cache.write_text(entry(self.file))
        item = self.source / "12345678901234567/Download/upprm--1-1"
        item.parent.mkdir(parents=True)
        item.write_bytes(b"local")
        self.assertEqual(play_home.compare_cache(self.source, cache), 1)
        _, manifest, *_ = saves.backup(self.source, self.store, lambda: [])
        self.assertEqual(len(manifest["files"]), 2)
        watch = play_home.watch(self.source, manifest)
        for other in (item.with_name("unknown"), self.source / item.name, item.with_name("upprm--1-2")):
            other.write_bytes(b"unrecognized")
            with self.assertRaisesRegex(machine.Failed, "set of saves"):
                play_home.compare_cache(self.source, cache)
            other.unlink()
        watch()
        cache.write_text(entry(self.file) + entry(item))
        self.assertEqual(play_home.compare_cache(self.source, cache), 2)
        item.write_bytes(b"changed")
        with self.assertRaises(machine.Failed):
            play_home.compare_cache(self.source, cache)
        with self.assertRaises(machine.Failed):
            watch()

    def test_cache_is_copied_into_the_private_profile_only(self):
        seed = self.root / "shaders"
        local = self.run_dir / "AppData/Local"
        local.mkdir(parents=True)
        self.assertEqual(play_home.seed_shaders(seed, local), 0)
        entries = {}
        for name in ("D3DSCache/ab12/game.dxcache", "D3DSCache/ab12/game.dxcache-wal",
                     "D3DSCache/ab12/game.dxcache-shm", "NVIDIA/DXCache/ab12.nvph"):
            src = seed / name
            src.parent.mkdir(parents=True, exist_ok=True)
            src.write_bytes(b"compiled")
            entries[name] = saves.digest(src)
        (seed / "manifest.json").write_text(json.dumps(entries))
        self.assertEqual(play_home.seed_shaders(seed, local), 4)
        self.assertEqual({k: saves.digest(local / k) for k in saves.scan(local)[0]}, entries)
        (local / name).write_bytes(b"modified in the lab")
        self.assertEqual(src.read_bytes(), b"compiled")
        self.assertEqual(self.told(seed, local), 0)  # never over what a profile already has
        self.assertEqual((local / name).read_bytes(), b"modified in the lab")
        self.assertEqual(len(saves.scan(local)[0]), 4)

    def told(self, seed, local):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            count = play_home.seed_shaders(seed, local)
        self.said = out.getvalue()
        return count

    def test_incomplete_or_unrelated_cache_is_not_used(self):
        local = self.run_dir / "Local"
        local.mkdir()
        for case, name in enumerate(("Documents/save", "NVIDIA/DXCache/extra.dll", "D3DSCache/abcd/file.dxcache")):
            seed = self.root / str(case)
            path = seed / name
            path.parent.mkdir(parents=True)
            path.write_bytes(b"data")
            (seed / "manifest.json").write_text(json.dumps({name: "0" * 64 if case == 2 else saves.digest(path)}))
            self.assertEqual(self.told(seed, local), 0)
            self.assertIn("the game compiles its shaders again", self.said)
        self.assertFalse(saves.scan(local)[0])

    def test_a_shader_cache_that_does_not_match_never_stops_the_opening(self):
        """As on 22 December: somebody only read the cache, SQLite rewrote its index, and no session opened any more."""
        game, lab = self.root / "game", self.root / "lab"
        game.mkdir()
        (game / "sample.exe").write_text("test")
        seed = lab / "shaders" / saves.digest(game / "sample.exe")
        names = [f"D3DSCache/ab12/game.dxcache{end}" for end in ("", "-wal", "-shm")] + ["NVIDIA/DXCache/ab12.nvph"]
        record = {"game": {"save_dir": str(self.source), "exe": "sample.exe", "processes": []}, "mod": {"loader": "version.dll"}}
        copy = shutil.copyfileobj

        def fails_late(source, target):
            copy(source, target)
            if target.name.endswith(".nvph"):
                raise RuntimeError("no idea")

        def cut():
            (seed / "manifest.json").write_text('{"D3D')

        wrong = {
            "whole": lambda: None,
            "the index was rewritten": lambda: (seed / names[2]).write_bytes(b"another index"),
            "another byte": lambda: (seed / names[0]).write_bytes(b"compileD"),
            "a file is missing": lambda: (seed / names[3]).unlink(),
            "no manifest": lambda: (seed / "manifest.json").unlink(),
            "a manifest that is no JSON": cut,
            "the copy fails halfway": lambda: None,
        }
        for number, (name, change) in enumerate(wrong.items()):
            with self.subTest(name):
                shutil.rmtree(seed, ignore_errors=True)
                for rel in names:
                    (seed / rel).parent.mkdir(parents=True, exist_ok=True)
                    (seed / rel).write_bytes(b"compiled")
                (seed / "manifest.json").write_text(json.dumps({rel: saves.digest(seed / rel) for rel in names}))
                change()
                run = self.root / f"run{number}"
                run.mkdir()
                late = mock.patch.object(shutil, "copyfileobj", fails_late) if "halfway" in name else contextlib.nullcontext()
                with (contextlib.redirect_stdout(io.StringIO()) as out, late, mock.patch.object(machine, "graphics", return_value={}),
                      mock.patch.object(machine, "running", return_value=[]),
                      mock.patch.object(runner.install, "command", return_value=0),
                      mock.patch.object(runner.install, "built_files", return_value={"version.dll": "test"}),
                      runner.prepared({"lab_dir": str(lab), "game_dir": str(game)}, record, lambda: None, run) as (env, _)):
                    found = {rel for rel in saves.scan(Path(env["LOCALAPPDATA"]))[0] if rel in names}
                self.assertEqual(found, set(names) if name == "whole" else set())
                self.assertIn("private shader cache files 4" if name == "whole" else "the game compiles its shaders again",
                              out.getvalue())

    def test_real_save_change_stops_the_session(self):
        guard = play_home.watch(self.source, self.manifest)
        guard()
        self.file.write_bytes(b"other")
        with self.assertRaises(machine.Failed):
            guard()
