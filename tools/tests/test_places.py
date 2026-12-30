import contextlib
from concurrent.futures import ThreadPoolExecutor
import io
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import places
import vrdev


def git(root, *args):
    command = ["git", *args]
    return subprocess.run(command, cwd=root, check=True, capture_output=True, text=True).stdout.strip()


class Places(unittest.TestCase):
    def setUp(self):
        temp = self.enterContext(tempfile.TemporaryDirectory())
        self.home = Path(temp).resolve() / "two words"
        self.root = self.home / "source"
        self.root.mkdir(parents=True)
        git(self.root, "init", "-b", "main")
        (self.root / ".gitignore").write_text("build/\nlocal.toml\n__pycache__/\n*.log\n")
        (self.root / "tracked").write_text("one")
        git(self.root, "add", ".")
        git(self.root, "commit", "-m", "Initial version")
        self.lab = self.home / "lab"
        (self.root / "local.toml").write_text(f"lab_dir = '{self.lab.as_posix()}'\n")
        self.enterContext(mock.patch.object(machine, "ROOT", self.root))

    def command(self, *args, cwd=None, ok=True):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.chdir(cwd or self.root), contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = vrdev.main(["place", *args])
        self.assertEqual(code, 0 if ok else 1, err.getvalue() or out.getvalue())
        return (out if ok else err).getvalue().strip()

    def test_next_branch_reuses_the_build_but_keeps_the_first_commit(self):
        first = Path(self.command("work/one"))
        (first / "tracked").write_text("two")
        git(first, "commit", "-am", "Keep the first change")
        original = git(first, "rev-parse", "HEAD")
        build = machine.build_dir(first, machine.local_settings(first))
        for preset in machine.PRESETS:
            (build / preset).mkdir(parents=True)
            (build / preset / "object.obj").write_bytes(b"cached")
        self.command("done", cwd=first)
        second = Path(self.command("work/two"))
        self.assertEqual(first, second)
        self.assertEqual(git(second, "branch", "--show-current"), "work/two")
        self.assertEqual((second / "tracked").read_text(), "one")
        self.assertEqual(git(self.root, "rev-parse", "work/one"), original)
        self.assertEqual(machine.build_dir(second, machine.local_settings(second)), build)
        for preset in machine.PRESETS:
            self.assertEqual((build / preset / "object.obj").read_bytes(), b"cached")

    def test_junction_and_compiler_cache_survive_a_real_branch_switch(self):
        path = Path(self.command("first"))
        build = machine.build_dir(path, machine.local_settings(path))
        machine.link_build(path, build)
        (build / "object.obj").write_text("cached")
        self.command("done", cwd=path)
        self.assertEqual(Path(self.command("second")), path)
        self.assertTrue((path / "build").is_junction())
        self.assertEqual((build / "object.obj").read_text(), "cached")

    def test_unreturned_place_is_never_taken_and_the_cap_is_binding(self):
        with mock.patch("places.COUNT", 2):
            first = Path(self.command("first"))
            self.assertIn("reserved", self.command())
            second = Path(self.command("second"))
            self.assertNotEqual(first, second)
            self.command("third", ok=False)
            self.command("first", ok=False)
            self.command("done", cwd=second)
            self.assertEqual(Path(self.command("third")), second)
            self.assertEqual(git(first, "branch", "--show-current"), "first")

    def test_rejects_edits_before_and_after_return(self):
        path = Path(self.command("one"))
        for name in ("todo", "local.toml", "error.log"):
            with self.subTest(name=name):
                (path / name).write_text("keep")
                self.command("done", cwd=path, ok=False)
                self.assertEqual((path / name).read_text(), "keep")
                (path / name).unlink()
        (path / "tracked").write_text("changed")
        self.command("done", cwd=path, ok=False)
        git(path, "add", "tracked")
        self.command("done", cwd=path, ok=False)
        git(path, "commit", "-m", "Finish locally")
        self.command("done", cwd=path)
        (path / "local.toml").write_text("# keep")
        self.assertNotEqual(Path(self.command("another")), path)
        self.assertEqual(git(path, "branch", "--show-current"), "one")

    def test_manual_tree_is_not_a_slot_and_existing_branch_is_honored(self):
        manual = self.home / "wt/source-p01"
        git(self.root, "worktree", "add", "-b", "manual", str(manual))
        self.command("done", cwd=manual, ok=False)
        self.command("manual", ok=False)
        self.command("main", ok=False)
        first = Path(self.command("first"))
        self.assertNotEqual(first, manual)
        self.command("done", cwd=first)
        self.assertEqual(Path(self.command("first")), first)
        self.command("done", cwd=first)
        git(self.root, "branch", "existing", "main")
        self.assertEqual(Path(self.command("existing")), first)
        self.assertEqual(git(first, "branch", "--show-current"), "existing")

    def test_locked_detached_and_changed_checkouts_are_protected(self):
        path = Path(self.command("one"))
        git(self.root, "worktree", "lock", str(path))
        self.command("done", cwd=path, ok=False)
        git(self.root, "worktree", "unlock", str(path))
        self.command("done", cwd=path)
        git(path, "commit", "--allow-empty", "-m", "Work resumed")
        self.assertNotEqual(Path(self.command("two")), path)
        git(path, "switch", "--detach")
        self.assertNotEqual(Path(self.command("three")), path)
        self.assertEqual(git(path, "branch", "--show-current"), "")

    def test_build_locks_and_open_session_block_return(self):
        path = Path(self.command("one"))
        build = machine.build_dir(path, machine.local_settings(path))
        for lock in ("compiler.lock", "dev/vrdev.lock", "asan/vrdev.lock"):
            with self.subTest(lock=lock), machine.exclusive(build / lock):
                self.command("done", cwd=path, ok=False)
        record = self.lab / "session.json"
        record.write_text(json.dumps({"checkout": str(path)}))
        self.command("done", cwd=path, ok=False)
        record.unlink()
        self.command("done", cwd=path)
        with machine.exclusive(build / "dev/vrdev.lock"):
            self.assertNotEqual(Path(self.command("two")), path)

    def test_target_cannot_overwrite_an_ignored_build(self):
        path = Path(self.command("one"))
        self.command("done", cwd=path)
        (self.root / "build").mkdir()
        # A synthetic branch tracking a build path.
        git(self.root, "switch", "-c", "bad")
        (self.root / ".gitignore").write_text("")
        (self.root / "build/note").write_text("tracked")
        git(self.root, "add", ".gitignore", "build/note")
        git(self.root, "commit", "-m", "Track a path inside build")
        git(self.root, "switch", "main")
        self.command("bad", ok=False)
        self.assertEqual(git(path, "branch", "--show-current"), "one")

    def test_simultaneous_requests_never_share_a_returned_worktree(self):
        first = Path(self.command("first"))
        self.command("done", cwd=first)
        with ThreadPoolExecutor(max_workers=2) as executor:
            results = list(executor.map(places.Pool(self.root).take, ["two", "three"]))
        paths = {path for path, _ in results}
        self.assertIn(first, paths)
        self.assertEqual({git(path, "branch", "--show-current") for path in paths}, {"two", "three"})

    def test_a_foreign_junction_is_not_repointed(self):
        path = Path(self.command("first"))
        other = self.home / "another build"
        machine.link_build(path, other)
        self.command("done", cwd=path, ok=False)
        self.assertEqual((path / "build").resolve(), other)

    def test_branch_may_start_at_a_named_revision_and_only_python_caches_are_ignored(self):
        first = Path(self.command("first"))
        git(first, "commit", "--allow-empty", "-m", "A new starting point")
        sha = git(first, "rev-parse", "HEAD")
        cache = first / "tools/__pycache__"
        cache.mkdir(parents=True)
        (cache / "places.cpython-314.pyc").write_bytes(b"cache")
        (cache / "notes").write_text("keep")
        self.command("done", cwd=first, ok=False)
        (cache / "notes").unlink()
        self.command("done", cwd=first)
        follow = Path(self.command("follow", "first"))
        self.assertEqual(follow, first)
        self.assertEqual(git(follow, "rev-parse", "HEAD"), sha)

    def test_no_private_lab_keeps_the_build_under_the_checkout(self):
        (self.root / "local.toml").unlink()
        path = Path(self.command("first"))
        build = machine.build_dir(path, {})
        build.mkdir(parents=True)
        (build / "unit.obj").write_bytes(b"cached")
        self.command("done", cwd=path)
        self.assertEqual(Path(self.command("second")), path)
        self.assertEqual((build / "unit.obj").read_bytes(), b"cached")
