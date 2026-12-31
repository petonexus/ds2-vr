"""Install and remove, against fake game folders in temp directories. The real game folder is never touched."""
import contextlib
import hashlib
import io
import json
import os
import subprocess
import sys
import tempfile
import time
import types
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import install
import machine
import vrdev

LOADER = machine.game_record()["mod"]["loader"]
EXE = b"the game"
OTHER = "extra.dll"
# A real kill: the process ends at the rename of `victim`, so nothing gets to undo anything.
KILLED = """
import json, os, sys, types
sys.path.insert(0, sys.argv[1])
import install, machine
game, lab, record, files, victim = json.loads(sys.argv[2])
real = os.replace
def replace(src, dst, *rest):
    if os.path.basename(str(dst)) == victim and str(src).endswith("ds2vr-tmp"):
        os._exit(3)
    return real(src, dst, *rest)
os.replace = replace
machine = types.SimpleNamespace(identify_exe=machine.identify_exe, lock_holder=machine.lock_holder, running=lambda n: [])
install.install(install.Place(game, lab, record, None, machine), files)
"""


class Fake(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.dir = Path(folder.name).resolve()
        self.game, self.lab, self.build = self.dir / "game", self.dir / "lab", self.dir / "build"
        self.game.mkdir()
        self.build.mkdir()
        (self.game / "DS2.exe").write_bytes(EXE)
        (self.game / "data.pak").write_bytes(b"assets")
        (self.game / "sub").mkdir()
        (self.game / "sub" / "keep.txt").write_bytes(b"keep")
        self.record = {"game": {"exe": "DS2.exe", "processes": ["DS2.exe"]},
                       "build": [{"version": "1.0", "size": len(EXE), "sha256": hashlib.sha256(EXE).hexdigest()}]}
        self.open_now, self.lock = [], self.dir / "screen.lock"
        self.machine = types.SimpleNamespace(identify_exe=machine.identify_exe, lock_holder=machine.lock_holder,
                                             running=lambda names: self.open_now)
        self.place = install.Place(self.game, self.lab, self.record, self.lock, self.machine)
        self.state = self.lab / "install.json"

    def product(self, name, content):
        """A file a build made."""
        path = self.build / name
        path.write_bytes(content)
        return path

    def files(self, version=b"v1", *names):
        return {name: self.product(name, name.encode() + version) for name in (names or (LOADER,))}

    def snapshot(self, folder):
        """Every name under the folder and the hash of its content, so 'as before' means byte for byte."""
        found = {}
        for path in sorted(Path(folder).rglob("*")):
            found[str(path.relative_to(folder))] = (install.digest_of(path) if path.is_file() else "folder")
        return found

    def junction(self, link, target):
        subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(target)], check=True, capture_output=True)
        self.addCleanup(lambda: os.rmdir(link) if os.path.lexists(link) else None)

    def assert_refused(self, text, files=None, place=None):
        before = self.snapshot(self.game)
        with self.assertRaisesRegex(install.Refused, text):
            install.install(place or self.place, files if files is not None else self.files())
        self.assertEqual(self.snapshot(self.game), before)
        self.assertFalse(self.state.exists(), "a refused install leaves no record")

    def fail_commit_of(self, name):
        """Make the rename that puts `name` in place fail (the undo renames are left alone)."""
        real = os.replace

        def replace(src, dst, *rest):
            if Path(dst).name == name and str(src).endswith("ds2vr-tmp"):
                raise OSError("injected failure")
            return real(src, dst, *rest)

        return mock.patch("install.os.replace", replace)


class TemporaryPlayer(Fake):
    def setUp(self):
        super().setUp()
        self.record["mod"] = {"loader": LOADER}
        self.original = self.game / LOADER
        self.original.write_bytes(b"earlier Player")
        self.digest = install.sha256(self.original)
        self.settings = {"game_dir": self.game, "simulator_player_sha256": self.digest}
        self.approval = {"standing": True, "until": time.time() + 120, "owner": {"pid": 1}, "run": "test"}
        self.lab.mkdir()
        (self.lab / "active.json").write_text(json.dumps(self.approval))
        self.machine.standing_release = lambda lab, lock, approval: self.approval == approval
        self.before = self.snapshot(self.game)

    def borrow(self):
        return install.install(self.place, self.files(), self.approval, borrow=self.digest)

    def test_requires_both_a_known_player_and_the_exact_local_pin(self):
        self.assertIsNone(install.session_options(self.settings, self.record, self.approval, "loader"))
        with self.assertRaises(install.Refused):
            self.borrow()
        with mock.patch("install.known_player", return_value=True):
            options = install.session_options
            self.assertEqual(options(self.settings, self.record, self.approval, "loader"), {"borrow": self.digest})
            self.assertIsNone(options(dict(game_dir=self.game), self.record, self.approval, "loader"))
            self.assertIsNone(options(self.settings, self.record, None, "loader"))
            self.assertIsNone(options(self.settings, self.record, self.approval, "player"))
            self.assertIsNone(options(self.settings, self.record, {"standing": True}, "loader"))
            with self.assertRaises(install.Refused):
                install.install(self.place, self.files(), borrow=self.digest)
            (self.lab / "active.json").unlink()
            with self.assertRaises(install.Refused):
                self.borrow()
        self.assertEqual(self.snapshot(self.game), self.before)
        self.assertFalse(self.state.exists())

    def test_borrow_and_restore_verified_player_even_after_interruption(self):
        with mock.patch("install.known_player", return_value=True):
            for state in ("running", "missing", "before rename"):
                with self.subTest(state=state):
                    stamp = self.original.stat().st_mtime_ns
                    self.borrow()
                    self.assertNotEqual(install.sha256(self.original), self.digest)
                    self.assertEqual(install.read_state(self.place)["files"][0]["restore"], self.digest)
                    with self.assertRaises(install.Refused):
                        install.install(self.place, self.files())
                    if state == "missing":
                        self.original.unlink()
                    elif state == "before rename":
                        self.original.write_bytes(b"earlier Player")
                    install.remove(self.place)
                    self.assertEqual(self.snapshot(self.game), self.before)
                    if state != "before rename":
                        self.assertEqual(self.original.stat().st_mtime_ns, stamp)
                    self.assertFalse(self.state.exists())

    def test_refuse_changed_copy_or_foreign_target_and_retain_recovery_record(self):
        with mock.patch("install.known_player", return_value=True):
            self.borrow()
            backup = install.player_backup(self.place, self.digest)
            self.assertEqual(install.sha256(backup), self.digest)
            backup.write_bytes(b"corrupted")
            with self.assertRaises(install.Refused):
                install.remove(self.place)
            self.assertTrue(self.state.exists())
            dev = self.original.read_bytes()
            self.original.write_bytes(b"new third party mod")
            backup.write_bytes(b"earlier Player")
            with self.assertRaises(install.Refused):
                install.remove(self.place)
            self.assertEqual(self.original.read_bytes(), b"new third party mod")
            self.assertTrue(self.state.exists())
            self.original.write_bytes(dev)
            install.remove(self.place)
            self.assertEqual(self.snapshot(self.game), self.before)

    def test_failed_borrow_leaves_original_untouched(self):
        with mock.patch("install.known_player", return_value=True), self.fail_commit_of(LOADER):
            with self.assertRaisesRegex(OSError, "injected failure"):
                self.borrow()
        self.assertEqual(self.snapshot(self.game), self.before)
        self.assertFalse(self.state.exists())


class Install(Fake):
    def test_install_copies_only_our_files_and_remove_leaves_the_folder_as_before(self):
        before = self.snapshot(self.game)
        done = install.install(self.place, self.files(b"v1", LOADER, OTHER))
        self.assertEqual(done["installed"], [LOADER, OTHER])
        self.assertEqual((self.game / LOADER).read_bytes(), LOADER.encode() + b"v1")
        self.assertEqual(sorted(set(self.snapshot(self.game)) - set(before)), sorted([LOADER, OTHER]))
        record = json.loads(self.state.read_text(encoding="utf-8"))
        self.assertEqual(record["status"], "installed")
        self.assertEqual([entry["name"] for entry in record["files"]], [LOADER, OTHER])
        self.assertEqual(record["files"][0]["sha256"], hashlib.sha256(LOADER.encode() + b"v1").hexdigest())
        self.assertEqual([entry["replaced"] for entry in record["files"]], [False, False])

        done = install.remove(self.place)
        self.assertEqual((done["removed"], done["left"], done["cleaned"]), ([LOADER, OTHER], {}, []))
        self.assertEqual(self.snapshot(self.game), before)
        self.assertFalse(self.state.exists())

    def test_the_record_is_written_before_the_first_rename(self):
        seen, real = [], os.replace

        def replace(src, dst, *rest):
            if Path(dst).parent == self.game:
                seen.append(json.loads(self.state.read_text(encoding="utf-8")))
            return real(src, dst, *rest)

        with mock.patch("install.os.replace", replace):
            install.install(self.place, self.files(b"v1", LOADER, OTHER))
        self.assertEqual(len(seen), 2)
        self.assertEqual(seen[0]["status"], "installing")
        self.assertEqual([(entry["name"], entry["replaced"]) for entry in seen[0]["files"]],
                         [(LOADER, False), (OTHER, False)])
        self.assertEqual(seen[0]["files"][0]["sha256"], hashlib.sha256(LOADER.encode() + b"v1").hexdigest())

    def test_nothing_is_installed_when_the_machine_is_not_ready(self):
        (self.game / "DS2.exe").unlink()
        self.assert_refused("does not exist")
        (self.game / "DS2.exe").write_bytes(b"patched!")  # the right size, another hash
        self.assert_refused("not a build listed in game.toml")
        (self.game / "DS2.exe").write_bytes(b"another size")
        self.assert_refused("not a build listed in game.toml")
        (self.game / "DS2.exe").write_bytes(EXE)
        self.open_now = ["DS2.exe"]
        self.assert_refused("game is running")
        self.open_now = []
        self.lock.write_text(f"MARCO {int(time.time()) + 600}\n", encoding="utf-8")
        self.assert_refused("screen is held by MARCO")
        self.lock.write_text("garbage", encoding="utf-8")
        self.assert_refused("screen is held")
        self.lock.write_text(f"MARCO {int(time.time()) - 5}\n", encoding="utf-8")  # it ended
        install.install(self.place, self.files())

    def test_reserved_open_can_install_only_for_the_exact_active_owner(self):
        self.lock.write_text("MARCO 9999999999")
        self.machine.open_release = machine.open_release
        self.lab.mkdir()
        owner = self.lab / "active.json"
        approval = dict(open_only=True, words="fixture", end=time.time() + 1800, reopens=0,
                        reservation=machine.reservation_id(self.lock))
        owner.write_text(json.dumps(approval))
        self.assert_refused("screen is held")
        with self.assertRaises(install.Refused):
            install.install(self.place, self.files(), {**approval, "words": "different"})
        before = self.snapshot(self.game)
        install.install(self.place, self.files(), approval)
        self.assertNotEqual(self.snapshot(self.game), before)
        install.remove(self.place)
        self.assertEqual(self.snapshot(self.game), before)
        self.lock.unlink()
        with self.assertRaises(install.Refused):
            install.install(self.place, self.files(), approval)

    def test_the_owners_standing_session_installs_only_while_marco_s_permission_stands(self):
        for name in ("standing_release", "Failed", "first_release"):
            setattr(self.machine, name, getattr(machine, name))
        self.lab.mkdir()
        record = {"words": "Marco's words", "date": "2026-12-17"}
        (self.lab / "standing.json").write_text(json.dumps(record))
        approval = {**record, "standing": True, "owner": {"pid": 1, "created": 2}, "run": "20261217-100000"}
        (self.lab / "active.json").write_text(json.dumps(approval))
        for held in ("MARCO 9999999999", "DS2VR 9999999999"):  # his own reservation, and the owner's own hold
            self.lock.write_text(held)
            install.install(self.place, self.files(), approval)
            install.remove(self.place)
        refusals = {"another holder": lambda: self.lock.write_text("SOMEONE 9999999999"),
                    "words changed": lambda: (self.lab / "standing.json").write_text(json.dumps(dict(record, words="x"))),
                    "permission taken away": lambda: (self.lab / "standing.json").unlink()}
        for name, change in refusals.items():
            with self.subTest(name):
                self.lock.write_text("MARCO 9999999999")
                (self.lab / "standing.json").write_text(json.dumps(record))
                change()
                with self.assertRaisesRegex(install.Refused, "no matching screen release"):
                    install.install(self.place, self.files(), approval)
                self.assertFalse(self.state.exists())
        self.lock.write_text("MARCO 9999999999")
        (self.lab / "standing.json").write_text(json.dumps(record))
        (self.lab / "active.json").write_text(json.dumps(dict(approval, run="other")))  # not the session that is marked
        with self.assertRaisesRegex(install.Refused, "no matching screen release"):
            install.install(self.place, self.files(), approval)

    def test_nothing_to_install_is_said_clearly(self):
        self.assert_refused("nothing to install yet", files={})

    def test_a_name_that_could_leave_the_folder_is_refused(self):
        for name in ("../evil.dll", "..\\evil.dll", "sub/x.dll", "sub\\x.dll", "C:evil.dll", "/evil.dll", "x.dll:stream",
                     "", ".", "..", "NUL", "con.txt", "dot.", " space.dll", "a*b.dll", "a?.dll"):
            with self.subTest(name):
                self.assert_refused("not a plain file name", files={name: self.product("src.dll", b"x")})
        self.assertFalse((self.dir / "evil.dll").exists())

    def test_two_targets_that_differ_only_by_case_are_refused(self):
        source = self.product("src.dll", b"x")
        self.assert_refused("differ only by case", files={"Mod.dll": source, "mod.dll": source})

    def test_a_missing_build_output_is_refused(self):
        self.assert_refused("did not produce", files={LOADER: self.build / "missing.dll"})

    def test_another_mods_version_dll_stays_untouched(self):
        (self.game / LOADER).write_bytes(b"another mod")
        self.assert_refused("not ours")
        self.assertEqual(install.remove(self.place), {"removed": [], "left": {}, "cleaned": []})
        self.assertEqual((self.game / LOADER).read_bytes(), b"another mod")

    def test_a_folder_symlink_or_junction_in_the_way_is_never_replaced_or_followed(self):
        outside = self.dir / "outside"
        outside.mkdir()
        (outside / "precious.txt").write_bytes(b"precious")
        self.junction(self.game / LOADER, outside)
        self.assert_refused("folder, symlink or junction")
        (self.game / LOADER).rmdir()
        (self.game / LOADER).mkdir()
        self.assert_refused("folder, symlink or junction")
        self.assertEqual((outside / "precious.txt").read_bytes(), b"precious")

    def test_a_file_that_windows_reports_as_a_reparse_point_is_not_a_plain_file(self):
        (self.game / LOADER).write_bytes(b"looks ordinary")
        real = os.lstat

        def lstat(path, *rest, **named):
            info = real(path, *rest, **named)
            if Path(path).name != LOADER:
                return info
            return types.SimpleNamespace(st_mode=info.st_mode, st_file_attributes=info.st_file_attributes | 0x400)

        with mock.patch("install.os.lstat", lstat):
            self.assertEqual(install.digest_of(self.game / LOADER), install.NOT_PLAIN)
            self.assert_refused("folder, symlink or junction")
        self.assertEqual((self.game / LOADER).read_bytes(), b"looks ordinary")

    def test_a_copy_that_does_not_match_its_source_is_never_renamed_into_place(self):
        before = self.snapshot(self.game)
        with mock.patch("install.shutil.copyfileobj", lambda source, copy: copy.write(b"torn")):
            with self.assertRaisesRegex(install.Refused, "does not match its source"):
                install.install(self.place, self.files())
        self.assertEqual(self.snapshot(self.game), before)
        self.assertFalse(self.state.exists())

    def test_installing_again_changes_nothing_and_a_new_build_replaces_ours_only(self):
        before = self.snapshot(self.game)
        install.install(self.place, self.files())
        self.assertEqual(install.install(self.place, self.files()), {"installed": [], "unchanged": [LOADER]})
        self.assertEqual(install.install(self.place, self.files(b"v2"))["installed"], [LOADER])
        self.assertEqual((self.game / LOADER).read_bytes(), LOADER.encode() + b"v2")
        self.assertEqual(install.remove(self.place)["removed"], [LOADER])
        self.assertEqual(self.snapshot(self.game), before)

    def test_a_record_for_another_folder_is_not_mixed_up(self):
        install.install(self.place, self.files())
        elsewhere = self.dir / "elsewhere"
        elsewhere.mkdir()
        (elsewhere / "DS2.exe").write_bytes(EXE)
        other = install.Place(elsewhere, self.lab, self.record, None, self.machine)
        with self.assertRaisesRegex(install.Refused, "belongs to"):
            install.install(other, self.files())
        with self.assertRaisesRegex(install.Refused, "belongs to"):
            install.remove(other)
        self.assertTrue((self.game / LOADER).exists())

    def test_a_record_that_cannot_be_read_stops_both_commands(self):
        self.lab.mkdir()
        for text in ("{", "[]", '{"files": [{"name": "../x", "sha256": "0"}], "game_dir": "x"}'):
            self.state.write_text(text, encoding="utf-8")
            with self.subTest(text):
                before = self.snapshot(self.game)
                with self.assertRaisesRegex(install.Refused, "cannot be read"):
                    install.install(self.place, self.files())
                with self.assertRaisesRegex(install.Refused, "cannot be read"):
                    install.remove(self.place)
                self.assertEqual(self.snapshot(self.game), before)

    def test_two_installs_at_once_are_refused(self):
        if install.msvcrt is None:
            self.skipTest("Windows only")
        self.lab.mkdir()
        with install.exclusive(self.place):
            self.assert_refused("another install or remove is running")


class Interrupted(Fake):
    def test_a_failure_between_two_renames_undoes_the_first(self):
        before = self.snapshot(self.game)
        with self.fail_commit_of(OTHER), self.assertRaisesRegex(OSError, "injected"):
            install.install(self.place, self.files(b"v1", LOADER, OTHER))
        self.assertEqual(self.snapshot(self.game), before)
        self.assertFalse(self.state.exists())

    def test_a_failed_update_puts_back_the_files_of_the_earlier_install(self):
        install.install(self.place, self.files(b"v1", LOADER, OTHER))
        before, record = self.snapshot(self.game), self.state.read_text(encoding="utf-8")
        with self.fail_commit_of(OTHER), self.assertRaisesRegex(OSError, "injected"):
            install.install(self.place, self.files(b"v2", LOADER, OTHER))
        self.assertEqual(self.snapshot(self.game), before)
        self.assertEqual(self.state.read_text(encoding="utf-8"), record)

    def test_when_the_undo_itself_fails_remove_finishes_it(self):
        before = self.snapshot(self.game)
        install.install(self.place, self.files(b"v1", LOADER, OTHER))
        real = os.replace

        def replace(src, dst, *rest):
            if str(src).endswith("ds2vr-old") or (Path(dst).name == OTHER and str(src).endswith("ds2vr-tmp")):
                raise OSError("injected failure")
            return real(src, dst, *rest)

        with mock.patch("install.os.replace", replace), self.assertRaisesRegex(install.Refused, "run remove"):
            install.install(self.place, self.files(b"v2", LOADER, OTHER))
        self.assertEqual(json.loads(self.state.read_text(encoding="utf-8"))["status"], "installing")
        install.remove(self.place)
        self.assertEqual(self.snapshot(self.game), before)

    def test_a_file_that_changes_during_the_install_is_not_overwritten(self):
        real = install.stage

        def stage_then_change(path, source, digest):
            real(path, source, digest)
            (self.game / LOADER).write_bytes(b"someone was faster")

        with mock.patch("install.stage", stage_then_change):
            with self.assertRaisesRegex(install.Refused, "changed while the install ran"):
                install.install(self.place, self.files())
        self.assertEqual((self.game / LOADER).read_bytes(), b"someone was faster")
        self.assertEqual([name for name in os.listdir(self.game) if "ds2vr" in name], [])

    def kill(self, files, victim):
        arguments = [str(self.game), str(self.lab), self.record, {name: str(path) for name, path in files.items()},
                     victim]
        run = subprocess.run([sys.executable, "-c", KILLED, str(Path(__file__).resolve().parents[1]),
                              json.dumps(arguments)], capture_output=True, text=True)
        self.assertEqual(run.returncode, 3, run.stderr)

    def test_an_install_that_was_killed_half_way_is_undone_by_remove(self):
        before = self.snapshot(self.game)
        self.kill(self.files(b"v1", LOADER, OTHER), victim=OTHER)
        after = self.snapshot(self.game)
        self.assertIn(LOADER, after)  # the first rename happened
        self.assertTrue([name for name in after if name.endswith(".ds2vr-tmp")])  # the second never did
        self.assertEqual(json.loads(self.state.read_text(encoding="utf-8"))["status"], "installing")
        self.assertIn(("WARN", "Install", "an install was interrupted; python tools/vrdev.py remove undoes it"),
                      install.status(self.place))

        done = install.remove(self.place)
        self.assertEqual(done["removed"], [LOADER])
        self.assertEqual(len(done["cleaned"]), 1)
        self.assertEqual(self.snapshot(self.game), before)
        self.assertFalse(self.state.exists())

    def test_a_killed_update_is_undone_even_when_the_old_file_was_already_replaced(self):
        before = self.snapshot(self.game)
        install.install(self.place, self.files(b"v1", LOADER, OTHER))
        self.kill(self.files(b"v2", LOADER, OTHER), victim=OTHER)
        self.assertEqual((self.game / LOADER).read_bytes(), LOADER.encode() + b"v2")
        self.assertEqual((self.game / OTHER).read_bytes(), OTHER.encode() + b"v1")  # two versions, both ours
        done = install.remove(self.place)
        self.assertEqual(sorted(done["removed"]), sorted([LOADER, OTHER]))
        self.assertEqual(self.snapshot(self.game), before)


class Remove(Fake):
    def test_retry_a_transient_sharing_failure_and_recheck_ownership(self):
        real = Path.unlink
        loader = self.game / LOADER
        for changed in (False, True):
            install.install(self.place, self.files())
            failed = []

            def busy(path, *args, **kwargs):
                if path == loader and not failed:
                    failed.append(path)
                    if changed:
                        path.write_bytes(b"foreign")
                    raise PermissionError("still mapped")
                return real(path, *args, **kwargs)

            with mock.patch.object(Path, "unlink", busy):
                result = install.remove(self.place)
            self.assertEqual(failed, [loader])
            self.assertEqual(loader.exists(), changed)
            if changed:
                self.assertIn(LOADER, result["left"])
                self.assertEqual(loader.read_bytes(), b"foreign")
            else:
                self.assertEqual(result["removed"], [LOADER])

    def test_busy_file_leaves_ownership_record_for_recovery(self):
        install.install(self.place, self.files())
        with mock.patch.object(Path, "unlink", side_effect=PermissionError("still busy")), \
                mock.patch("time.sleep") as delay:
            with self.assertRaises(PermissionError):
                install.remove(self.place)
            self.assertGreater(delay.call_count, 0)
            self.assertLessEqual(sum(call.args[0] for call in delay.call_args_list), 10)
        self.assertTrue(self.state.exists())
        self.assertEqual(install.remove(self.place)["removed"], [LOADER])

    def test_a_file_changed_after_the_install_is_left_in_place_and_reported(self):
        install.install(self.place, self.files(b"v1", LOADER, OTHER))
        (self.game / LOADER).write_bytes(b"another mod took the name")
        done = install.remove(self.place)
        self.assertEqual(done["removed"], [OTHER])
        self.assertEqual(list(done["left"]), [LOADER])
        self.assertIn("changed after the install", done["left"][LOADER])
        self.assertEqual((self.game / LOADER).read_bytes(), b"another mod took the name")
        self.assertFalse((self.game / OTHER).exists())

    def test_remove_twice_is_safe(self):
        before = self.snapshot(self.game)
        install.install(self.place, self.files())
        install.remove(self.place)
        self.assertEqual(install.remove(self.place), {"removed": [], "left": {}, "cleaned": []})
        self.assertEqual(self.snapshot(self.game), before)

    def test_remove_without_any_install_does_nothing(self):
        before = self.snapshot(self.game)
        self.assertEqual(install.remove(self.place)["removed"], [])
        self.assertEqual(self.snapshot(self.game), before)
        self.assertFalse(self.lab.exists(), "a remove that has nothing to do leaves no trace")

    def test_remove_refuses_while_the_game_runs(self):
        install.install(self.place, self.files())
        self.open_now = ["DS2.exe"]
        with self.assertRaisesRegex(install.Refused, "game is running"):
            install.remove(self.place)
        self.assertTrue((self.game / LOADER).exists())
        self.assertTrue(self.state.exists())

    def test_remove_still_works_when_the_executable_is_no_longer_a_known_build(self):
        install.install(self.place, self.files())
        (self.game / "DS2.exe").write_bytes(b"a newer game")
        self.assertEqual(install.remove(self.place)["removed"], [LOADER])

    def test_a_file_replaced_by_a_link_is_left_alone_and_the_target_is_not_followed(self):
        install.install(self.place, self.files())
        outside = self.dir / "outside"
        outside.mkdir()
        (outside / "precious.txt").write_bytes(b"precious")
        (self.game / LOADER).unlink()
        self.junction(self.game / LOADER, outside)
        done = install.remove(self.place)
        self.assertEqual(done["removed"], [])
        self.assertIn("folder, symlink or junction", done["left"][LOADER])
        self.assertEqual((outside / "precious.txt").read_bytes(), b"precious")

    def test_only_leftovers_of_our_names_are_cleaned(self):
        before = self.snapshot(self.game)
        install.install(self.place, self.files())
        ours = [f"{LOADER}.0123456789abcdef.ds2vr-tmp", f"{LOADER}.fedcba9876543210.ds2vr-old"]
        foreign = [f"{LOADER}.bak", f"{LOADER}.0123456789abcdef.txt", f"{OTHER}.0123456789abcdef.ds2vr-tmp",
                   f"{LOADER}.0123456789abcde.ds2vr-tmp"]
        for name in ours + foreign:
            (self.game / name).write_bytes(b"x")
        (self.game / "sub" / f"{LOADER}.0123456789abcdef.ds2vr-tmp").write_bytes(b"deeper is not ours to clean")
        done = install.remove(self.place)
        self.assertEqual(sorted(done["cleaned"]), sorted(ours))
        left = set(self.snapshot(self.game)) - set(before)
        self.assertEqual(left, set(foreign) | {f"sub\\{LOADER}.0123456789abcdef.ds2vr-tmp"})

    def test_remove_does_not_touch_a_folder_called_like_a_leftover(self):
        install.install(self.place, self.files())
        (self.game / f"{LOADER}.0123456789abcdef.ds2vr-tmp").mkdir()
        self.assertEqual(install.remove(self.place)["cleaned"], [])
        self.assertTrue((self.game / f"{LOADER}.0123456789abcdef.ds2vr-tmp").is_dir())


class Status(Fake):
    def lines(self):
        return {(what, detail) for _, what, detail in install.status(self.place)}

    def test_status_follows_the_install(self):
        self.assertIn(("Install", "nothing installed"), self.lines())
        install.install(self.place, self.files())
        self.assertIn((LOADER, "ours"), self.lines())
        (self.game / LOADER).write_bytes(b"changed")
        self.assertIn((LOADER, "changed by someone else; it is left alone"), self.lines())
        (self.game / LOADER).unlink()
        self.assertIn((LOADER, "missing"), self.lines())
        self.assertIn(("Game", "1.0"), self.lines())

    def test_status_never_writes(self):
        before = self.snapshot(self.game)
        install.status(self.place)
        self.assertFalse(self.lab.exists(), "status must not even create the lab folder")
        install.install(self.place, self.files())
        before = (self.snapshot(self.game), self.snapshot(self.lab))
        install.status(self.place)
        self.assertEqual((self.snapshot(self.game), self.snapshot(self.lab)), before)


class Command(Fake):
    def machine_of(self, settings):
        return types.SimpleNamespace(ROOT=self.dir, local_settings=lambda: settings, game_record=lambda: self.record,
                                     build_dir=lambda root, found: self.build, lab_dir=lambda root, found: self.lab,
                                     identify_exe=self.machine.identify_exe, lock_holder=self.machine.lock_holder,
                                     running=self.machine.running)

    def run_command(self, name, settings, files=None):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err), \
                mock.patch("install.built_files", lambda record, build: files or {}):
            code = install.command(name, self.machine_of(settings))
        return code, out.getvalue(), err.getvalue()

    def test_steam_hint_belongs_only_to_an_attended_session(self):
        self.record["game"]["steam_app"] = 321
        marker = self.game / "steam_appid.txt"
        hint = self.dir / "hint"
        hint.write_bytes(b"321")
        settings = {"game_dir": str(self.game)}
        owner = self.machine_of(settings)
        before = self.snapshot(self.game)
        with mock.patch("install.built_files", side_effect=lambda *_: self.files()):
            self.assertEqual(install.command("install", owner), 0)
            self.assertFalse(marker.exists())
            self.assertEqual(install.command("remove", owner), 0)
            self.assertEqual(install.command("install", owner, steam_hint=hint), 1)
            (self.lab / "active.json").write_text("{}")
            hint.write_bytes(b"999")
            self.assertEqual(install.command("install", owner, steam_hint=hint), 1)
            hint.write_bytes(b"321")
            self.assertEqual(self.snapshot(self.game), before)
            self.assertEqual(install.command("install", owner, steam_hint=hint), 0)
            self.assertEqual(marker.read_bytes(), b"321")
            self.assertEqual(install.command("remove", owner), 0)
            self.assertEqual(self.snapshot(self.game), before)

    def test_never_adopt_an_existing_app_id_even_when_identical(self):
        (self.game / "steam_appid.txt").write_bytes(b"321")
        self.assert_refused("steam_appid", {**self.files(), "steam_appid.txt": self.product("hint", b"321")})

    def test_the_players_dll_goes_in_over_the_development_one_and_comes_out(self):
        self.record["mod"] = {"loader": LOADER}
        for kind in ("loader", "player"):
            built = self.build / "dev" / kind / LOADER
            built.parent.mkdir(parents=True, exist_ok=True)
            built.write_bytes(kind.encode())
        settings = {"game_dir": str(self.game), "lab_dir": str(self.lab)}
        owner, before = self.machine_of(settings), self.snapshot(self.game)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(install.command("install", owner), 0)
            self.assertEqual((self.game / LOADER).read_bytes(), b"loader")
            self.assertEqual(install.command("install", owner, player=True), 0)
            self.assertEqual((self.game / LOADER).read_bytes(), b"player")
            self.assertEqual(install.command("remove", owner), 0)
        self.assertEqual(self.snapshot(self.game), before)

    def test_with_nothing_built_install_says_so_and_needs_no_game_folder(self):
        code, out, _ = self.run_command("install", {})
        self.assertEqual(code, 0)
        self.assertIn("nothing to install yet", out)

    def test_vrdev_offers_the_three_commands(self):
        self.assertTrue({"install", "remove", "status"} <= set(vrdev.COMMANDS))
        out = io.StringIO()
        with contextlib.redirect_stdout(out), mock.patch.object(machine, "local_settings", lambda: {}), \
                mock.patch("install.built_files", lambda record, build: {}):
            self.assertEqual(vrdev.main(["install"]), 0)
        self.assertIn("nothing to install yet", out.getvalue())

    def test_the_three_commands_end_to_end(self):
        settings = {"game_dir": str(self.game), "lab_dir": str(self.lab)}
        before = self.snapshot(self.game)
        code, out, _ = self.run_command("install", settings, self.files())
        self.assertEqual((code, LOADER in out), (0, True))
        code, out, _ = self.run_command("status", settings)
        self.assertIn(f"{LOADER}: ours", out)
        (self.game / LOADER).write_bytes(b"changed")
        code, out, _ = self.run_command("remove", settings)
        self.assertEqual(code, 0)
        self.assertIn(f"left {LOADER} in place", out)
        self.assertEqual(self.snapshot(self.game)["data.pak"], before["data.pak"])

    def test_a_refusal_is_a_failure_with_a_reason(self):
        code, _, err = self.run_command("install", {}, self.files())
        self.assertEqual(code, 1)
        self.assertIn("game_dir is not set", err)
        self.open_now = ["DS2.exe"]
        code, _, err = self.run_command("install", {"game_dir": str(self.game)}, self.files())
        self.assertEqual((code, "game is running" in err), (1, True))


if __name__ == "__main__":
    unittest.main()
