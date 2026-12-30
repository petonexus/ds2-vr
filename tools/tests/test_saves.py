import hashlib
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import saves

CLOSED = lambda: []
OPEN = lambda: ["DS2.exe"]
TIME = 1_700_000_000_123_456_700  # whole 100 ns steps, which is what NTFS keeps


def snapshot(root):
    """Everything a folder holds, read without the code under test: hash and time of each file, and every folder."""
    files, folders = {}, set()
    for current, names, found in os.walk(root):
        folders |= {os.path.relpath(os.path.join(current, name), root).replace(os.sep, "/") for name in names}
        for name in found:
            path = Path(current, name)
            files[path.relative_to(root).as_posix()] = (hashlib.sha256(path.read_bytes()).hexdigest(), path.stat().st_mtime_ns)
    return files, folders


class Saves(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="ds2vr-saves-test-")
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name).resolve()
        self.source, self.store = self.dir / "Documents" / "Game Saves ação", self.dir / "lab" / "saves"
        for number, (rel, data) in enumerate({"profile.dat": b"profile" * 500, "copy.dat": b"profile" * 500,
                                              "slot one/autosave 1.dat": b"auto", "slot one/ação ünï.cfg": b"config",
                                              "slot one/scdat/deep/quest.bin": bytes(range(256)) * 20, "zero.bin": b""}.items()):
            self.write(self.source, rel, data, TIME + number * 10_000_000)
        (self.source / "slot one" / "empty folder").mkdir()

    def write(self, root, rel, data, time=TIME):
        path = root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        os.utime(path, ns=(time, time))

    def backup(self):
        return saves.backup(self.source, self.store, CLOSED)

    def objects(self):
        return list((self.store / "objects").glob("*/*"))

    def cli(self, *argv, game=None):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = saves.cli(argv, str(game or self.source), self.store, CLOSED)
        return code, out.getvalue(), err.getvalue()

    def test_a_round_trip_is_identical_by_hash_times_and_empty_folders(self):
        name = self.backup()[0]
        copy = self.dir / "copy"
        saves.restore(name, copy, self.store, CLOSED)
        files, folders = snapshot(copy)
        self.assertEqual((files, folders), snapshot(self.source))
        self.assertIn("slot one/ação ünï.cfg", files)  # spaces and accents
        self.assertIn("slot one/empty folder", folders)
        self.assertEqual(files["profile.dat"][1], TIME)

    def test_the_command_backs_up_and_protects_the_configured_redirected_documents(self):
        redirected = self.dir / "Other Documents" / self.source.name
        self.write(redirected, "slot one/autosave 1.dat", b"new progress")
        self.write(redirected, "slot two/manualsave1.dat", b"another profile")
        original, current = snapshot(self.source), snapshot(redirected)
        preview = self.dir / "preview"
        configured = f"~/Other Documents/{self.source.name}"
        with mock.patch.dict(os.environ, USERPROFILE=str(self.dir), HOME=str(self.dir)):
            self.assertEqual(self.cli("backup", game=configured)[0], 0)
            name, = saves.names(self.store)
            self.assertEqual(Path(saves.load(self.store, name)["source"]), redirected)
            self.assertEqual(self.cli("verify", name, game=configured)[0], 0)
            code, _, error = self.cli("restore", name, str(redirected), game=configured)
            self.assertEqual(code, 1)
            self.assertIn("--to-game", error)
            self.assertEqual(self.cli("restore", name, str(preview), "--dry-run", game=configured)[0], 0)
            self.assertFalse(preview.exists())
            self.assertEqual(self.cli("restore", name, str(preview), game=configured)[0], 0)
        self.assertEqual(snapshot(preview), current)
        self.assertEqual((snapshot(self.source), snapshot(redirected)), (original, current))

    def test_a_second_backup_stores_only_what_changed(self):
        _, _, new, size = self.backup()
        self.assertEqual(new, 5)  # six files, two of them with the same bytes
        stored = len(self.objects())
        self.assertEqual(self.backup()[2:], (0, 0))
        self.assertEqual(len(self.objects()), stored)
        self.write(self.source, "slot one/autosave 1.dat", b"changed")
        self.write(self.source, "new.dat", b"added")
        self.assertEqual(self.backup()[2:], (2, len(b"changed") + len(b"added")))
        self.assertEqual(len(saves.names(self.store)), 3)

    def test_damaged_and_missing_objects_are_caught_and_stop_a_restore_before_it_touches_anything(self):
        name, manifest, *_ = self.backup()
        target = self.dir / "target"
        self.write(target, "precious.dat", b"precious")
        entry = next(entry for entry in manifest["files"] if entry["path"].endswith("quest.bin"))
        stored = saves.object_path(self.store, entry["sha256"])
        good = stored.read_bytes()
        for damage in ("one bit", "cut short", "gone"):
            with self.subTest(damage):
                if damage == "gone":
                    stored.unlink()
                else:
                    stored.write_bytes(bytes([good[0] ^ 1]) + good[1:] if damage == "one bit" else good[:10])
                code, _, err = self.cli("verify", name)
                self.assertEqual(code, 1)
                self.assertIn("quest.bin", err)
                before = snapshot(target)
                with self.assertRaises(saves.Failed):
                    saves.restore(name, target, self.store, CLOSED)
                self.assertEqual(snapshot(target), before)
                self.assertEqual(saves.names(self.store), [name])  # no backup of the target was made either
                self.assertFalse((self.store / "set_aside").exists())
                stored.write_bytes(good)
        self.assertEqual(self.cli("verify", name)[0], 0)

    def test_the_next_backup_repairs_a_damaged_object(self):
        name, manifest, *_ = self.backup()
        stored = saves.object_path(self.store, manifest["files"][0]["sha256"])
        good = stored.read_bytes()
        stored.write_bytes(bytes([good[0] ^ 1]) + good[1:])  # the same size, one bit off
        self.assertEqual(self.backup()[2], 1)
        self.assertEqual(stored.read_bytes(), good)
        self.assertEqual(self.cli("verify", name)[0], 0)

    def test_moving_a_file_aside_to_another_disk_checks_the_copy_first(self):
        target, aside = self.dir / "target", self.dir / "aside"
        self.write(target, "stranger.dat", b"extra file")
        other_disk = mock.patch.object(saves.os, "rename", side_effect=OSError(17, "different disk"))
        with other_disk, mock.patch.object(saves, "digest", return_value="0" * 64), self.assertRaises(saves.Failed):
            saves.set_aside(target, "stranger.dat", aside)
        self.assertEqual((target / "stranger.dat").read_bytes(), b"extra file")
        with other_disk:
            saves.set_aside(target, "stranger.dat", aside)
        self.assertFalse((target / "stranger.dat").exists())
        self.assertEqual((aside / "stranger.dat").read_bytes(), b"extra file")
        self.assertEqual((aside / "stranger.dat").stat().st_mtime_ns, TIME)

    def test_extra_files_are_moved_aside_never_deleted(self):
        name = self.backup()[0]
        target = self.dir / "target"
        saves.restore(name, target, self.store, CLOSED)
        self.write(target, "stranger.dat", b"extra file")
        self.write(target, "extra folder/inner/file.dat", b"inside a folder")
        self.write(target, "profile.dat", b"different")
        self.write(target, "slot one/autosave 1.dat", b"AUTO")  # as long as the real one
        shutil.rmtree(target / "slot one" / "scdat")
        self.write(target, "slot one/scdat", b"a file where a folder belongs")
        (target / "slot one" / "empty folder").rmdir()
        todo, safety = saves.restore(name, target, self.store, CLOSED)
        self.assertEqual(snapshot(target), snapshot(self.source))
        self.assertEqual((todo["replace"], todo["aside"]), (["profile.dat", "slot one/autosave 1.dat"], ["extra folder", "slot one/scdat", "stranger.dat"]))
        aside, = (self.store / "set_aside").iterdir()
        self.assertEqual((aside / "stranger.dat").read_bytes(), b"extra file")
        self.assertEqual((aside / "extra folder" / "inner" / "file.dat").read_bytes(), b"inside a folder")
        self.assertEqual((aside / "slot one" / "scdat").read_bytes(), b"a file where a folder belongs")
        before = self.dir / "before"  # the target as it was when the restore began is restorable too
        saves.restore(safety, before, self.store, CLOSED)
        self.assertEqual((before / "profile.dat").read_bytes(), b"different")
        self.assertTrue((before / "stranger.dat").is_file())

    def test_a_file_with_the_right_bytes_and_the_wrong_time_only_gets_its_time_back(self):
        name, manifest, *_ = self.backup()
        target = self.dir / "target"
        saves.restore(name, target, self.store, CLOSED)
        os.utime(target / "profile.dat", ns=(5, 5))
        todo = saves.plan(manifest, target)
        self.assertEqual([todo[kind] for kind in saves.LABELS], [[], [], ["profile.dat"], [], []])
        saves.restore(name, target, self.store, CLOSED)
        self.assertEqual(snapshot(target), snapshot(self.source))

    def test_a_restore_that_stops_halfway_is_finished_by_running_it_again(self):
        name = self.backup()[0]
        target = self.dir / "target"
        self.write(target, "profile.dat", b"old")
        self.write(target, "stranger.dat", b"extra")
        real, placed = saves.place, []

        def power_cut(entry, folder, store, previous):
            if len(placed) == 2:  # the third file is half written under its temporary name
                (folder / (entry["path"] + saves.TEMP)).write_bytes(b"half")
                raise RuntimeError("power cut")
            placed.append(entry["path"])
            real(entry, folder, store, previous)

        with mock.patch.object(saves, "place", power_cut), self.assertRaises(RuntimeError):
            saves.restore(name, target, self.store, CLOSED)
        self.assertNotEqual(snapshot(target), snapshot(self.source))
        saves.restore(name, target, self.store, CLOSED)
        self.assertEqual(snapshot(target), snapshot(self.source))

    def test_restore_keeps_a_real_file_whose_name_looks_like_an_interrupted_copy(self):
        other = "profile.dat" + saves.TEMP
        self.write(self.source, other, b"also wanted")
        name = self.backup()[0]
        target = self.dir / "target"
        self.write(target, other, b"also wanted")
        saves.restore(name, target, self.store, CLOSED)
        self.assertEqual(snapshot(target), snapshot(self.source))

    def test_restore_keeps_empty_directories_when_moving_a_tree_aside(self):
        name = self.backup()[0]
        target = self.dir / "target"
        (target / "old/empty").mkdir(parents=True)
        saves.restore(name, target, self.store, CLOSED)
        aside, = (self.store / "set_aside").iterdir()
        self.assertTrue((aside / "old/empty").is_dir())

    def test_restore_cannot_follow_a_change_of_working_directory(self):
        name = self.backup()[0]
        first, second = self.dir / "first", self.dir / "second"
        for parent in (first, second):
            (parent / "target").mkdir(parents=True)
        cwd = Path.cwd()
        try:
            os.chdir(first)
            saves.restore(name, "target", self.store, CLOSED, lambda plan: os.chdir(second))
        finally:
            os.chdir(cwd)
        self.assertEqual(snapshot(first / "target"), snapshot(self.source))
        self.assertEqual(snapshot(second / "target"), ({}, set()))

    def test_prune_keeps_the_newest_and_the_marked_and_never_breaks_one(self):
        made = []
        for number in range(4):
            self.write(self.source, "slot one/autosave 1.dat", f"round {number}".encode())
            made.append(self.backup()[0])
        self.assertEqual(self.cli("keep", made[0])[0], 0)
        with self.assertRaises(saves.Failed):
            saves.prune(self.store, keep=0)
        self.assertEqual(saves.prune(self.store, keep=1)[:2], (2, 2))  # two backups, and the two autosaves only they held
        self.assertEqual(saves.names(self.store), [made[0], made[3]])
        for name in (made[0], made[3]):
            copy = self.dir / name
            saves.restore(name, copy, self.store, CLOSED)
            self.assertEqual((copy / "slot one" / "autosave 1.dat").read_bytes(), f"round {made.index(name)}".encode())
        (self.store / "manifests" / f"{made[3]}.json").write_text("{", encoding="utf-8")
        before = len(self.objects())
        with self.assertRaises(saves.Failed):  # cannot tell what the newest needs: delete nothing
            saves.prune(self.store, keep=1)
        self.assertEqual((len(saves.names(self.store)), len(self.objects())), (2, before))

    def test_nothing_happens_while_the_game_runs(self):
        with self.assertRaises(saves.Failed):
            saves.backup(self.source, self.store, OPEN)
        self.assertFalse(self.store.exists())
        name = self.backup()[0]
        target = self.dir / "target"
        with self.assertRaises(saves.Failed):
            saves.restore(name, target, self.store, OPEN)
        self.assertFalse(target.exists())
        self.assertEqual(saves.names(self.store), [name])

    def test_restore_refuses_a_target_that_changed_after_the_plan(self):
        name = self.backup()[0]
        for change in ("missing", "empty", "new file", "same action", "extra folder"):
            with self.subTest(change=change):
                target = self.dir / change
                if change != "missing":
                    target.mkdir()
                if change in ("new file", "same action"):
                    self.write(target, "other.dat", b"leave me here")
                if change == "same action":
                    self.write(target, "profile.dat", b"before")
                if change == "extra folder":
                    (target / "extra").mkdir()

                def confirm(todo):
                    nonlocal changed
                    if change == "extra folder":
                        self.assertEqual(todo["aside"], ["extra"])
                        (target / "extra" / "new").mkdir()
                    else:
                        self.assertIn("profile.dat", todo["replace" if change == "same action" else "add"])
                        self.write(target, "profile.dat", b"after!")
                    changed = snapshot(target)
                    return True

                changed = None
                with self.assertRaisesRegex(saves.Failed, "changed"):
                    saves.restore(name, target, self.store, CLOSED, confirm)
                self.assertEqual(snapshot(target), changed)
                self.assertFalse((self.store / "set_aside").exists())

    def test_restore_rechecks_the_target_against_the_safety_backup(self):
        name = self.backup()[0]
        publish = saves.write_atomic
        for change in ("bytes", "added", "removed", "time", "nested"):
            with self.subTest(change=change):
                target = self.dir / change
                self.write(target, "profile.dat", b"before")
                self.write(target, "extra/file.dat", b"another file")

                def after_backup(path, text):
                    nonlocal changed
                    publish(path, text)
                    if change == "bytes":  # both versions need a replace, with identical size and timestamp
                        self.write(target, "profile.dat", b"after!")
                    elif change == "added":
                        self.write(target, "copy.dat", b"new progress")
                    elif change == "removed":
                        (target / "profile.dat").unlink()
                    elif change == "time":
                        self.write(target, "profile.dat", b"before", TIME + 10_000_000)
                    else:
                        self.write(target, "extra/new.dat", b"same set-aside folder")
                    changed = snapshot(target)

                changed = None
                with mock.patch.object(saves, "write_atomic", after_backup), self.assertRaisesRegex(saves.Failed, "changed"):
                    saves.restore(name, target, self.store, CLOSED)
                self.assertEqual(snapshot(target), changed)
                self.assertFalse((self.store / "set_aside").exists())

    def test_restore_refuses_a_game_restart_before_writing_even_without_a_safety_backup(self):
        name = self.backup()[0]
        publish = saves.write_atomic
        for empty in (True, False):
            with self.subTest(empty=empty):
                target = self.dir / ("empty" if empty else "populated")
                target.mkdir()
                if not empty:
                    self.write(target, "extra.dat", b"progress")
                original = snapshot(target)
                running = []

                def confirm(todo):
                    if empty:
                        running.append("DS2.exe")
                    return True

                def during_backup(path, text):
                    running.append("DS2.exe")
                    publish(path, text)

                with mock.patch.object(saves, "write_atomic", during_backup), self.assertRaisesRegex(saves.Failed, "running"):
                    saves.restore(name, target, self.store, lambda: running, confirm)
                self.assertEqual(snapshot(target), original)
                self.assertFalse((self.store / "set_aside").exists())

    def test_restore_refuses_a_new_file_arriving_during_the_last_hash_pass(self):
        name = self.backup()[0]
        target = self.dir / "target"
        self.write(target, "profile.dat", b"before")
        publish, digest = saves.write_atomic, saves.digest
        published = False

        def after_backup(path, text):
            nonlocal published
            publish(path, text)
            published = True

        def while_hashing(path):
            sha = digest(path)
            if published and path == target / "profile.dat":
                self.write(target, "copy.dat", b"new progress")
            return sha

        with mock.patch.object(saves, "write_atomic", after_backup), mock.patch.object(saves, "digest", while_hashing):
            with self.assertRaisesRegex(saves.Failed, "changed"):
                saves.restore(name, target, self.store, CLOSED)
        self.assertEqual((target / "profile.dat").read_bytes(), b"before")
        self.assertEqual((target / "copy.dat").read_bytes(), b"new progress")
        self.assertEqual(len(snapshot(target)[0]), 2)

    def test_restore_requires_an_intact_safety_copy_on_disk(self):
        name = self.backup()[0]
        target = self.dir / "target"
        self.write(target, "profile.dat", b"only copy of new progress")
        original = snapshot(target)
        publish = saves.write_atomic

        def damaged(path, text):
            publish(path, text)
            saves.object_path(self.store, json.loads(text)["files"][0]["sha256"]).write_bytes(b"damaged")

        with mock.patch.object(saves, "write_atomic", damaged), self.assertRaisesRegex(saves.Failed, "not intact"):
            saves.restore(name, target, self.store, CLOSED)
        self.assertEqual(snapshot(target), original)

    def test_sync_at_the_process_check_is_not_overwritten(self):
        name = self.backup()[0]
        for existing, change_at in ((False, 2), (True, 3), (True, 4)):
            with self.subTest(change_at=change_at):
                target = self.dir / str(change_at)
                target.mkdir()
                if existing:
                    self.write(target, "profile.dat", b"before")
                checks = 0

                def running():
                    nonlocal checks
                    checks += 1
                    if checks == change_at:
                        self.write(target, "profile.dat", b"after!")
                    return []

                with self.assertRaisesRegex(saves.Failed, "changed"):
                    saves.restore(name, target, self.store, running)
                self.assertEqual((target / "profile.dat").read_bytes(), b"after!")
                if change_at < 4:
                    self.assertEqual(len(snapshot(target)[0]), 1)

    def test_replacement_during_the_last_file_check_is_preserved(self):
        name = self.backup()[0]
        target = self.dir / "target"
        self.write(target, "profile.dat", b"before")
        original, copy = saves.digest, saves.copy_hashed
        staged = False

        def stage(source, dest):
            nonlocal staged
            sha = copy(source, dest)
            staged |= dest.parent == target
            return sha

        def synced(path):
            sha = original(path)
            if staged and path == target / "profile.dat":
                self.write(self.dir, "sync.dat", b"after!")
                os.replace(self.dir / "sync.dat", path)
            return sha

        with mock.patch.object(saves, "copy_hashed", stage), mock.patch.object(saves, "digest", synced):
            with self.assertRaisesRegex(saves.Failed, "changed"):
                saves.restore(name, target, self.store, CLOSED)
        self.assertEqual((target / "profile.dat").read_bytes(), b"after!")

    def test_sync_during_staging_does_not_lose_new_progress(self):
        name, manifest, *_ = self.backup()
        sha = next(e["sha256"] for e in manifest["files"] if e["path"] == "zero.bin")
        source = saves.object_path(self.store, sha)
        copy = saves.copy_hashed
        for existing in (False, True):
            with self.subTest(existing=existing):
                target = self.dir / str(existing)
                if existing:
                    self.write(target, "zero.bin", b"before")

                def while_copying(path, dest):
                    value = copy(path, dest)
                    if path == source:
                        self.write(target, "zero.bin", b"after!")
                    return value

                with mock.patch.object(saves, "copy_hashed", while_copying), self.assertRaisesRegex(saves.Failed, "changed"):
                    saves.restore(name, target, self.store, CLOSED)
                self.assertEqual((target / "zero.bin").read_bytes(), b"after!")
                self.assertFalse(list(target.rglob("*" + saves.TEMP)))

    def test_restore_preview_still_skips_hashing_extra_files_and_obvious_replacements(self):
        name = self.backup()[0]
        target = self.dir / "target"
        self.write(target, "other.dat", b"extra")
        self.write(target, "profile.dat", b"short")
        original = snapshot(target)
        digest = saves.digest

        def check(path):
            self.assertFalse(path.is_relative_to(target))
            return digest(path)

        with mock.patch.object(saves, "digest", check):
            code, out, _ = self.cli("restore", name, str(target), "--dry-run")
        self.assertEqual((code, snapshot(target), saves.names(self.store)), (0, original, [name]))
        self.assertIn("1 replace", out)
        self.assertIn("1 set aside", out)

    def test_a_declined_restore_keeps_the_target_and_does_not_create_a_safety_backup(self):
        name = self.backup()[0]
        target = self.dir / "target"
        self.write(target, "profile.dat", b"keep this")
        original = snapshot(target)
        decline = mock.Mock(return_value=False)
        todo, safety = saves.restore(name, target, self.store, CLOSED, decline)
        decline.assert_called_once_with(todo)
        self.assertEqual(todo["replace"], ["profile.dat"])
        self.assertEqual((safety, snapshot(target), saves.names(self.store)), (None, original, [name]))

    def test_a_stale_plan_reports_the_original_backup_when_latest_changes(self):
        name = self.backup()[0]
        target = self.dir / "target"
        self.write(target, "profile.dat", b"before")

        def after_plan(todo):
            self.assertEqual(todo["replace"], ["profile.dat"])
            self.write(target, "profile.dat", b"after!")

        with mock.patch.object(saves, "show", after_plan):
            code, _, error = self.cli("restore", "latest", str(target))
        self.assertEqual(code, 1)
        self.assertNotEqual(saves.resolve(self.store, "latest"), name)
        self.assertIn(name, error)
        self.assertEqual((target / "profile.dat").read_bytes(), b"after!")

    def test_an_identical_target_keeps_its_safety_backup(self):
        name = self.backup()[0]
        original = snapshot(self.source)
        todo, safety = saves.restore(name, self.source, self.store, CLOSED)
        self.assertFalse(any(todo.values()))
        self.assertNotEqual(name, safety)
        self.assertEqual(saves.names(self.store), [name, safety])
        self.assertEqual(snapshot(self.source), original)

    def test_a_file_that_changes_during_the_backup_fails_the_backup(self):
        victim = self.source / "slot one" / "autosave 1.dat"  # its bytes are its own: an object that exists is not copied again
        digest, copy = saves.digest, saves.copy_hashed

        def after_hashing(path):
            sha = digest(path)
            if Path(path) == victim:
                victim.write_bytes(b"longer than before")
            return sha

        def after_hashing_in_place(path):  # same size, and the time put back: only the bytes tell
            sha = digest(path)
            if Path(path) == victim:
                time = victim.stat().st_mtime_ns
                victim.write_bytes(b"x" * victim.stat().st_size)
                os.utime(victim, ns=(time, time))
            return sha

        def after_copying(source, destination):  # the copy is right; the file changes right after
            sha = copy(source, destination)
            if Path(source) == victim:
                victim.write_bytes(victim.read_bytes() + b"!")
            return sha

        for what, hook, replaced in (("before copying", after_hashing, "digest"),
                                     ("in place before copying", after_hashing_in_place, "digest"),
                                     ("after copying", after_copying, "copy_hashed")):
            with self.subTest(what), mock.patch.object(saves, replaced, hook):
                self.write(self.source, "slot one/autosave 1.dat", b"auto")
                with self.assertRaisesRegex(saves.Failed, "changed while it was being read"):
                    self.backup()
                self.assertEqual(saves.names(self.store), [])
                self.assertEqual(list((self.store / "objects").glob("*.tmp")), [])

    def test_a_backup_refuses_a_changed_set_of_saves_before_committing_the_manifest(self):
        original_put = saves.put
        for change in ("add", "rewrite", "remove", "folder", "same size and time"):
            with self.subTest(change=change):
                source = self.dir / change
                shutil.copytree(self.source, source)
                copied = []

                def put(path, rel, store):
                    result = original_put(path, rel, store)
                    copied.append(path)
                    if len(copied) == 2:
                        if change == "add":
                            self.write(source, "slot two/new.dat", b"another slot")
                        elif change == "rewrite":
                            copied[0].write_bytes(b"changed after the first file was checked")
                        elif change == "same size and time":
                            first = copied[0]
                            self.write(source, first.name, b"!" * first.stat().st_size, first.stat().st_mtime_ns)
                        elif change == "remove":
                            copied[0].unlink()
                        else:
                            (source / "new empty profile").mkdir()
                    return result

                with mock.patch.object(saves, "put", put), self.assertRaisesRegex(saves.Failed, "changed"):
                    saves.backup(source, self.store, CLOSED)
                self.assertEqual(saves.names(self.store), [])
        self.assertEqual(len(self.backup()[1]["files"]), len(snapshot(self.source)[0]))

    def test_a_backup_of_nothing_is_an_error(self):
        for what in ("missing", "empty", "only empty folders"):
            with self.subTest(what):
                folder = self.dir / what
                if what != "missing":
                    (folder / ("a/b" if what == "only empty folders" else "")).mkdir(parents=True)
                with self.assertRaises(saves.Failed):
                    saves.backup(folder, self.store, CLOSED)
        self.assertEqual(saves.names(self.store), [])

    def test_links_and_reparse_points_are_refused_in_the_source_and_in_the_target(self):
        elsewhere = self.dir / "elsewhere"
        self.write(elsewhere, "x.dat", b"x")
        link = self.source / "junction"
        made = subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(elsewhere)], capture_output=True)
        if made.returncode:
            self.skipTest("this machine does not allow a junction")
        self.addCleanup(lambda: os.path.isdir(link) and os.rmdir(link))
        with self.assertRaisesRegex(saves.Failed, "reparse"):
            self.backup()
        os.rmdir(link)
        name = self.backup()[0]
        target = self.dir / "target"
        saves.restore(name, target, self.store, CLOSED)
        self.write(target, "stranger.dat", b"extra")
        subprocess.run(["cmd", "/c", "mklink", "/J", str(target / "junction"), str(elsewhere)], capture_output=True, check=True)
        self.addCleanup(lambda: os.path.isdir(target / "junction") and os.rmdir(target / "junction"))
        with self.assertRaisesRegex(saves.Failed, "reparse"):
            saves.restore(name, target, self.store, CLOSED)
        self.assertTrue((target / "stranger.dat").is_file())  # refused before anything moved
        self.assertEqual((elsewhere / "x.dat").read_bytes(), b"x")

    def test_an_empty_manifest_cannot_clear_the_target(self):
        name, manifest, *_ = self.backup()
        path = self.store / "manifests" / f"{name}.json"
        path.write_text(json.dumps(dict(manifest, files=[], dirs=[])), encoding="utf-8")
        target = self.dir / "target"
        self.write(target, "profile.dat", b"only copy")
        before = snapshot(target)
        with self.assertRaises(saves.Failed):
            saves.restore(name, target, self.store, CLOSED)
        self.assertEqual(before, snapshot(target))

    def test_an_inconsistent_manifest_stops_before_the_destination_changes(self):
        name, manifest, *_ = self.backup()
        path = self.store / "manifests" / f"{name}.json"
        files, dirs = manifest["files"], manifest["dirs"]
        # profile.dat and copy.dat share a single object. Both declarations must agree with it.
        wrong = [dict(e, size=e["size"] + 1) if e["path"] == "profile.dat" else e for e in files]
        for label, change in (
            ("unknown format", dict(format=2)),
            ("directory string", dict(dirs="")),
            ("missing parent", dict(dirs=[d for d in dirs if d != "slot one"])),
            ("duplicate path", dict(files=files + [files[0]])),
            ("duplicate folder", dict(dirs=dirs + [dirs[0]])),
            ("file and folder", dict(dirs=dirs + ["copy.dat"])),
            ("conflicting sizes", dict(files=wrong)),
            ("invalid name", dict(dirs=dirs + ["slot one/invalid\0folder"])),
            ("reserved name", dict(dirs=dirs + ["COM1"])),
            ("trailing spaces", dict(dirs=dirs + ["slot one "])),
            ("trailing dots", dict(dirs=dirs + ["slot one."])),
        ):
            with self.subTest(label=label):
                target = self.dir / label
                self.write(target, "precious.dat", b"latest")
                expected = snapshot(target)
                path.write_text(json.dumps(dict(manifest, **change)), encoding="utf-8")
                self.assertEqual(self.cli("verify", name)[0], 1)
                self.assertEqual(self.cli("restore", name, str(target))[0], 1)
                self.assertEqual(snapshot(target), expected)
                self.assertEqual(saves.names(self.store), [name])

    def test_a_manifest_that_names_a_path_outside_the_target_is_refused(self):
        name = self.backup()[0]
        path = self.store / "manifests" / f"{name}.json"
        manifest = json.loads(path.read_text(encoding="utf-8"))
        manifest["files"][0]["path"] = "../escape.dat"
        path.write_text(json.dumps(manifest), encoding="utf-8")
        target = self.dir / "target"
        with self.assertRaises(saves.Failed):
            saves.restore(name, target, self.store, CLOSED)
        self.assertFalse(target.exists() or (self.dir / "escape.dat").exists())

    def test_the_command_will_not_restore_over_the_game_folder_without_the_flag(self):
        name = self.backup()[0]
        original = snapshot(self.source)
        self.write(self.source, "profile.dat", b"changed afterwards")
        changed = snapshot(self.source)
        for target in (self.source, self.source.parent, self.source / "slot one"):  # it, what holds it, what lies in it
            with self.subTest(target):
                code, out, err = self.cli("restore", name, str(target))
                self.assertEqual((code, out, snapshot(self.source)), (1, "", changed))
                self.assertIn("--to-game", err)
        self.assertEqual(self.cli("restore", name, str(self.dir / "elsewhere"), "--to-game")[0], 1)  # the flag is for the game only
        for target in (self.source.parent, self.source / "slot one", self.source / "missing"):
            with self.subTest(wrong_root=target):
                # Reject the plan itself. A parent could contain unrelated documents, and a profile
                # below the save root would receive a second copy of every profile.
                code, out, err = self.cli("restore", name, str(target), "--to-game", "--dry-run")
                self.assertEqual((code, out, snapshot(self.source)), (1, "", changed))
                self.assertIn("--to-game", err)
        code, out, _ = self.cli("restore", name, str(self.source), "--to-game", "--dry-run")
        self.assertEqual((code, snapshot(self.source)), (0, changed))
        self.assertIn("1 replace", out)
        self.assertIn("profile.dat", out)
        code, out, _ = self.cli("restore", name, str(self.source), "--to-game")
        self.assertEqual((code, snapshot(self.source)), (0, original))
        self.assertIn("profile.dat", out)  # it said what it would change before changing it


if __name__ == "__main__":
    unittest.main()
