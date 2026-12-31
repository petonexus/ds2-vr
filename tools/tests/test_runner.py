import contextlib
import hashlib
import io
import json
import os
import sys
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import game
import jobs
import machine
import runner


class Runs(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.lab = Path(temp.name) / 'lab'
        self.lab.mkdir()
        self.lock = self.lab / "screen"
        self.settings = {"lab_dir": str(self.lab), "screen_lock": str(self.lock)}
        self.window = self.lab / "window.json"
        # The real registry is never read by these tests: the graphics key is whatever a test says it is.
        reading = patch.object(machine, "graphics", return_value={})
        reading.start()
        self.addCleanup(reading.stop)

    def test_no_window_expired_fake_or_held_refuses_before_any_install(self):
        for approval in ({}, {"words": "ok", "end": 1}, {"words": "", "end": time.time() + 500},
                         {"words": "ok", "end": float("inf")}):
            self.window.write_text(json.dumps(approval))
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings)
        self.window.write_text(json.dumps({"words": "literal approval", "end": time.time() + 500}))
        self.assertEqual(runner.allowed(self.settings)["words"], "literal approval")
        self.lock.write_text("MARCO 9999999999")
        with self.assertRaisesRegex(machine.Failed, "MARCO"):
            runner.allowed(self.settings)

    def test_owner_release_is_one_first_run_only_bound_to_the_existing_reservation(self):
        self.lock.write_text("MARCO 9999999999")
        approval = {"words": "fixture", "end": time.time() + 1200, "first": True,
                    "reservation": machine.reservation_id(self.lock)}
        self.window.write_text(json.dumps(approval))
        self.assertEqual(runner.allowed(self.settings, first=True), approval)
        with self.assertRaises(machine.Failed):
            runner.allowed(self.settings)
        for changed in ({"end": time.time() - 1}, {"reopens": 1}, {"reservation": "other"}):
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, {**approval, **changed}, first=True)
        self.lock.write_text("MARCO 9999999998")
        with self.assertRaises(machine.Failed):
            runner.allowed(self.settings, approval, first=True)
        self.lock.write_text("someone 9999999998")
        approval["reservation"] = machine.reservation_id(self.lock)
        with self.assertRaises(machine.Failed):
            runner.allowed(self.settings, approval, first=True)

    def test_release_is_for_one_supervised_open_and_does_not_free_the_shared_screen(self):
        self.lock.write_text("MARCO 9999999999")
        original = machine.reservation_id(self.lock)

        def end(hours):
            return runner.dt.datetime.fromtimestamp(time.time() + hours * 3600, runner.dt.timezone.utc).isoformat()

        with patch.object(machine, "local_settings", return_value=self.settings):
            with self.assertRaises(machine.Failed):
                runner.command("window", end(8), "fixture", "--open-only")
            try:
                runner.command("window", end(6), "fixture", "--open-only")
            except machine.Failed as error:
                self.fail(f"refused a valid interactive session: {error}")
            with self.assertRaises(machine.Failed):
                runner.command("window", end(2), "second", "--open-only")
        approved = runner.allowed(self.settings, interactive=True)
        self.assertEqual(approved["words"], "fixture")
        self.assertEqual(approved["reservation"], original)
        self.assertEqual(machine.reservation_id(self.lock), original)
        from commands import doctor
        with (patch.object(machine, "local_settings", return_value=self.settings),
              patch.object(machine, "visual_studio", return_value="fixture"),
              patch.object(machine, "build_tools", return_value={}), patch("builtins.print") as output):
            doctor.run()
            self.assertIn("one game open", str(output.call_args_list))
        import guard
        context = guard.context(machine.ROOT, str(machine.ROOT), None)
        context["settings"] = self.settings
        self.assertIsNone(guard.scan("python tools/vrdev.py game open", context))
        for action in ("first", "serve"):
            self.assertEqual(guard.scan(f"python tools/vrdev.py game {action}", context)[0], "launch-game")
        for change in ({"open_only": False}, {"words": ""}, {"words": "   "}, {"words": None}, {"end": "soon"}):
            self.assertFalse(machine.open_release(self.lock, {**approved, **change}))
        with self.assertRaises(machine.Failed):
            runner.allowed(self.settings, first=True, interactive=True)
        for mode in ({}, {"first": True}):
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, **mode)
        for change in ({"reopens": 1}, {"first": True}, {"end": time.time() - 1}, {"reservation": "other"}):
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, {**approved, **change}, interactive=True)
        for content in ("MARCO 9999999998", "someone 9999999999", "invalid", None):
            if content:
                self.lock.write_text(content)
            else:
                self.lock.unlink()
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, approved, interactive=True)

    def test_standard_window_keeps_explicit_retry_count(self):
        end = runner.dt.datetime.fromtimestamp(time.time() + 600, runner.dt.timezone.utc).isoformat()
        with patch.object(machine, "local_settings", return_value=self.settings):
            runner.command("window", end, "fixture", "2")
            self.assertEqual(runner.attempts(runner.allowed(self.settings)), 3)
            self.window.unlink()
            runner.command("window", end, "fixture")
            self.assertEqual(runner.attempts(runner.allowed(self.settings)), 1)

    def test_open_release_is_consumed_even_if_the_game_fails(self):
        with self.session_fixture("[Steam] Successfully initialized.") as (settings, active, launch, close):
            self.lock.write_text("MARCO 9999999999")
            approval = dict(words="fixture", end=time.time() + 100, open_only=True, reopens=0,
                            reservation=machine.reservation_id(self.lock))
            self.window.write_text(json.dumps(approval))
            with patch.object(machine, "local_settings", return_value=settings):
                with self.assertRaises(machine.Failed):
                    runner.command("serve")  # a window given by hand is not the standing permission
            launch.assert_not_called()
            with patch.object(runner, "prepared", wraps=runner.prepared) as prepare:
                with self.assertRaisesRegex(machine.Failed, "game exited"):
                    runner.session(settings)
                self.assertEqual(prepare.call_args.args[-1], approval)
            launch.assert_called_once()
            close.assert_called_once()
            self.assertFalse(active.exists() or self.window.exists())
            with self.assertRaises(machine.Failed):
                runner.session(settings)

    def test_back_up_first_and_remove_even_after_a_failed_launch(self):
        game, saves = self.lab.parent / "game", self.lab.parent / "savesource"
        game.mkdir()
        saves.mkdir()
        (game / "sample.exe").write_text("test")
        (saves / "save").write_text("safe")
        record = {"game": {"save_dir": str(saves), "exe": "sample.exe", "processes": []},
                  "mod": {"loader": "version.dll"}}
        actions = []

        def command(name, _machine):
            self.assertTrue(list((self.lab / "saves/manifests").glob("*.json")))
            actions.append(name)
            return 0

        with patch("runner.install.command", command), patch("machine.running", return_value=[]), \
                patch("runner.install.built_files", return_value={"version.dll": "test"}):
            first, second = self.lab / "first", self.lab / "second"
            first.mkdir()
            second.mkdir()
            with self.assertRaisesRegex(machine.Failed, "launch"):
                with runner.prepared(dict(self.settings, game_dir=str(game)), record, lambda: None, first) as session:
                    env, observe = session
                    copy = Path(env["USERPROFILE"]) / "Documents" / saves.name / "save"
                    self.assertEqual(copy.read_text(), "safe")
                    self.assertEqual(runner.private_saves(first, record), copy.parent)  # where the scenes count their way
                    copy.write_text("in the lab")
                    observe()
                    self.assertEqual((saves / "save").read_text(), "safe")
                    raise machine.Failed("launch failed")
            self.assertEqual(actions, ["install", "remove"])
            with self.assertRaisesRegex(machine.Failed, "differ"):
                with runner.prepared(dict(self.settings, game_dir=str(game)), record, lambda: None, second):
                    (saves / "save").write_text("changed")
            self.assertEqual((saves / "save").read_text(), "changed")

    def test_every_close_compares_the_graphics_options_and_writes_one_audit(self):
        game, personal = self.lab.parent / "game", self.lab.parent / "personal"
        for directory in (game, personal):
            directory.mkdir()
        (game / "sample.exe").write_text("test")
        (personal / "save").write_text("safe")
        record = {"game": {"save_dir": str(personal), "exe": "sample.exe", "processes": [], "install_folder": "x"},
                  "mod": {"loader": "version.dll"}}
        options, runs = {"Fullscreen": [4, 1], "Sub\\Mode": [1, "a"]}, []
        settings = dict(self.settings, game_dir=str(game))

        def opening(change=lambda: None):
            run = self.lab / f"run{len(runs)}"
            run.mkdir()
            runs.append(run)
            with (patch.object(machine, "graphics", side_effect=lambda _: dict(options)),
                  patch.object(runner.install, "command", return_value=0), patch.object(machine, "running", return_value=[]),
                  patch.object(runner.install, "built_files", return_value={"version.dll": "test"}),
                  runner.prepared(settings, record, lambda: None, run)):
                change()
            return run

        run = opening()
        self.assertEqual(json.loads((run / "graphics.json").read_text()), options)
        audit = json.loads((run / "audit.json").read_text())
        self.assertEqual({k: v for k, v in audit.items() if k != "backup"},
                         {"installation": "same", "saves": "same", "steam_index": None, "graphics": "same"})
        for change, expected in ((lambda: options.update(Fullscreen=[4, 0]), {"Fullscreen": [[4, 1], [4, 0]]}),
                                 (lambda: options.pop("Sub\\Mode"), {"Sub\\Mode": [[1, "a"], None]}),
                                 (lambda: options.update(Added=[4, 2]), {"Added": [None, [4, 2]]})):
            before = dict(options)
            with self.assertRaisesRegex(machine.Failed, "folders differ.*graphics"):
                opening(change)
            audit = json.loads((runs[-1] / "audit.json").read_text())
            self.assertEqual(audit["graphics"], expected)
            self.assertTrue(runner.saves.flag(self.lab / "saves", audit["backup"]).exists())
            options.clear()
            options.update(before)

    def test_two_readings_of_the_graphics_key_differ_by_name_value_and_existence(self):
        self.assertEqual(runner.moved(None, None), {})
        self.assertEqual(runner.moved({"a": [4, 1]}, {"a": [4, 1]}), {})
        self.assertEqual(runner.moved(None, {"a": [4, 1]}), {"a": [None, [4, 1]]})
        self.assertEqual(runner.moved({"a": [4, 1]}, None), {"a": [[4, 1], None]})
        self.assertEqual(runner.moved({"a": [4, 1]}, {"a": [3, 1]}), {"a": [[4, 1], [3, 1]]})

    def test_remove_failure_still_reports_changed_saves_and_keeps_the_backup(self):
        game, personal, run = self.lab.parent / "game", self.lab.parent / "personal", self.lab / "run"
        for directory in (game, personal, run):
            directory.mkdir()
        (game / "sample.exe").write_text("test")
        (personal / "save").write_text("safe")
        record = {"game": {"save_dir": str(personal), "exe": "sample.exe", "processes": []},
                  "mod": {"loader": "version.dll"}}
        with (patch.object(runner.install, "command", side_effect=[0, 1]),
              patch.object(machine, "running", return_value=[]),
              patch.object(runner.install, "built_files", return_value={"version.dll": "test"}),
              self.assertRaisesRegex(machine.Failed, "removal failed.*saves changed")):
            with runner.prepared(dict(self.settings, game_dir=str(game)), record, lambda: None, run):
                (personal / "save").write_text("changed")
        backup = json.loads((run / "backup.json").read_text())["backup"]
        self.assertTrue(runner.saves.flag(self.lab / "saves", backup).is_file())
        self.assertEqual((personal / "save").read_text(), "changed")

    def test_the_log_says_how_little_memory_was_left_while_a_game_that_died_still_ran(self):
        game, personal, run = self.lab.parent / "game", self.lab.parent / "personal", self.lab / "run"
        for directory in (game, personal, run):
            directory.mkdir()
        (game / "sample.exe").write_text("test")
        (personal / "save").write_text("safe")
        record = {"game": {"save_dir": str(personal), "exe": "sample.exe", "processes": []}, "mod": {"loader": "version.dll"}}
        left = iter([40, 31, 2, 30, 30])
        with (patch.object(runner.install, "command", return_value=0), patch.object(machine, "running", return_value=[]),
              patch.object(runner.install, "built_files", return_value={"version.dll": "test"}),
              patch.object(machine, "room", lambda: (next(left) * 2**30, 68 * 2**30)),
              contextlib.redirect_stdout(io.StringIO()) as out, self.assertRaisesRegex(machine.Failed, "it died")):
            with runner.prepared(dict(self.settings, game_dir=str(game)), record, lambda: None, run) as (_, observe):
                observe()
                observe()
                raise machine.Failed("it died")
        self.assertIn("memory: 40.0 of 68.0 GB left to promise\n", out.getvalue())
        self.assertRegex(out.getvalue(), r"memory: lowest 2\.0 GB left at \d\d:\d\d:\d\d, now 30\.0 GB\n")

    def test_startup_summary_separates_queue_active_page_and_screen(self):
        log = self.lab / "ds2vr.log"
        self.assertEqual(runner.startup_summary(log)["result"], "no trace")
        log.write_text("[timestamp] startup ui: skip ms=13 phase=3 top=38 next=-1\n"
                       "[timestamp] startup ui: returned ms=14 phase=3 top=38 next=37\n")
        self.assertEqual(runner.startup_summary(log)["result"], "no sample after request")
        with log.open("a") as dst:
            dst.write("[timestamp] startup ui: updated ms=15 phase=3 top=38 next=37\n")
        self.assertEqual(runner.startup_summary(log)["result"], "title pending")
        with log.open("a") as dst:
            dst.write("[timestamp] startup ui: frame ms=19 phase=3 top=-1 next=-1\n")
        self.assertEqual(runner.startup_summary(log)["result"], "queue cleared without observed title")
        with log.open("a") as dst:
            dst.write("[timestamp] startup ui: frame ms=20 phase=3 top=37 next=-1\n")
        self.assertEqual(runner.startup_summary(log)["result"], "title on stack")
        with log.open("a") as dst:
            dst.write("[timestamp] startup ui: frame ms=21 phase=3 top=-1 next=-1\n"
                      "[timestamp] startup ui: trace complete\n")
        report = runner.startup_summary(log)
        self.assertEqual(report["result"], "title left top")
        self.assertEqual((report["skip_ms"], report["pending_ms"], report["title_ms"]), (13, 14, 20))
        self.assertEqual(report["events"], 6)
        with log.open("a") as dst:
            dst.write("[timestamp] startup ui: frame ms=22 phase=3 depth=-1 top=-1 next=-1\n")
        self.assertEqual(runner.startup_summary(log)["result"], "controller unavailable")

    def test_first_run_requires_frames_the_correct_log_and_clean_exit(self):
        log = self.lab / "ds2vr.log"
        text = "ready: sample.exe is build 1.0 (size)\nfound all 4 places in the game\nversion 1 is running\n"
        log.write_text(text)
        stats = {"samples": 3, "first_frame": 2, "last_frame": 65, "seconds": 7, "exit": 0, "faults": 0}
        runner.verify_first(stats, log, "sample.exe", "1.0", 4)
        for change in ({"seconds": 301}, {"exit": 1}, {"faults": 1}, {"last_frame": 2}, {"samples": 1}):
            with self.assertRaises(machine.Failed):
                runner.verify_first({**stats, **change}, log, "sample.exe", "1.0", 4)
        for bad in ("", text.replace("all 4", "all 3"), text.replace("1.0", "2.0"), text + "the mod faulted"):
            log.write_text(bad)
            with self.assertRaises(machine.Failed):
                runner.verify_first(stats, log, "sample.exe", "1.0", 4)

    def test_unchanged_content_archives_are_reused_but_code_is_always_hashed(self):
        folder = self.lab / "game"
        folder.mkdir()
        cache = self.lab / "index.json"
        exe, pack, stream = (folder / name for name in ("sample.exe", "pack.core", "pack.core.stream"))
        for path in (exe, pack, stream):
            path.write_bytes(b"before")
        before = runner.inventory(folder, self.lab / "before.json", cache)
        with patch.object(runner.saves, "digest", wraps=runner.saves.digest) as digest:
            self.assertEqual(runner.inventory(folder, self.lab / "after.json", cache), before)
            self.assertEqual([exe], [c.args[0] for c in digest.call_args_list])
            stamp = pack.stat().st_mtime_ns
            time.sleep(0.02)
            pack.write_bytes(b"change")
            os.utime(pack, ns=(stamp, stamp))
            digest.reset_mock()
            changed = runner.inventory(folder, self.lab / "changed.json", cache)
            self.assertEqual(changed[1]["pack.core"], hashlib.sha256(b"change").hexdigest())
            self.assertCountEqual([exe, pack], [c.args[0] for c in digest.call_args_list])
            stream.unlink()
            (folder / "empty").mkdir()
            self.assertEqual(runner.inventory(folder, self.lab / "removed.json", cache), runner.snapshot(folder))

    def test_invalid_archive_cache_falls_back_to_hashing_the_file(self):
        folder = self.lab / "game"
        folder.mkdir()
        archive = folder / "one.core"
        archive.write_bytes(b"original")
        cache = self.lab / "index.json"
        expected = runner.snapshot(folder)
        for invalid in ("{", "[]", '{"one.core": null}'):
            cache.write_text(invalid)
            with patch.object(runner.saves, "digest", wraps=runner.saves.digest) as digest:
                self.assertEqual(runner.inventory(folder, self.lab / "before.json", cache), expected)
                digest.assert_called_once_with(archive)

    def test_transient_launcher_file_does_not_hide_a_real_change(self):
        volatile = self.lab / "transient"
        volatile.write_bytes(b"temporary")
        steady = self.lab / "steady"
        steady.write_bytes(b"before")
        digest = runner.saves.digest

        def read(path):
            if path == volatile:
                volatile.unlink()
                steady.write_bytes(b"after")
            return digest(path)

        with patch.object(runner.saves, "digest", read):
            self.assertEqual(runner.snapshot(self.lab), (set(), {"steady": hashlib.sha256(b"after").hexdigest()}))

    def test_only_a_new_private_steam_log_can_confirm_startup(self):
        log = self.lab / "test.log"
        for content in ("", "[Steam] Initializing.", "[Steam] Successfully initialized.\n[Steam] Restarting."):
            log.write_text(content)
            with self.assertRaises(machine.Failed):
                runner.verify_steam(log)
        log.write_text("00:00 [Steam] Successfully initialized.\n")
        runner.verify_steam(log)

    def test_restart_is_detected_only_in_the_child_log(self):
        log = self.lab / "sample.log"
        self.assertFalse(runner.steam_restart(log))
        log.write_text("[Steam] Initializing.\n[Steam] Restarting.\n")
        self.assertTrue(runner.steam_restart(log))
        log.write_text("[Other] Restarting.\n")
        self.assertFalse(runner.steam_restart(log))

    @contextlib.contextmanager
    def session_fixture(self, steam_log, reopens=0):
        approval = dict(words="fixture", end=time.time() + 60, reopens=reopens)
        self.window.write_text(json.dumps(approval))
        active = self.lab / "active.json"
        settings = dict(self.settings, game_dir=str(self.lab / "fake_game"))
        record = dict(game=dict(exe="fake_game.exe", processes=[], steam_app=7, save_dir="personal"))
        build = self.lab / "build"
        (build / "dev/mod").mkdir(parents=True)
        (build / "dev/mod/ds2vr_mod.dll").touch()
        run = self.lab / "run"
        (run / "profile/Documents/personal").mkdir(parents=True)
        profile = {"USERPROFILE": str(run / "profile"), "LOCALAPPDATA": str(run / "profile/AppData/Local")}
        runner.private_log(profile, record).write_text(steam_log)

        def publish(path, approval, *_args):
            path.write_text(json.dumps(dict(approval, child={"pid": 42})))

        with contextlib.ExitStack() as stack:
            for subject, name, value in (
                (machine, "game_record", record), (machine, "build_dir", build), (machine, "new_run", run),
                (machine, "identify_exe", "0.0"), (runner.simulator, "is_ready", True),
                (runner.simulator, "is_ignored", False), (runner.simulator, "environment", {}),
                (runner.install, "built_files", True), (runner.install, "sha256", "same"),
                (runner.install, "digest_of", "same"), (runner, "offline", None),
                (runner, "prepared", contextlib.nullcontext((profile, lambda: None))),
            ):
                stack.enter_context(patch.object(subject, name, return_value=value))
            stack.enter_context(patch.object(runner, "publish_child", publish))
            launch = stack.enter_context(patch.object(runner.subprocess, "Popen",
                                                       return_value=SimpleNamespace(pid=42, returncode=1, poll=lambda: 1)))
            stack.enter_context(patch.object(runner, "monitor", side_effect=jobs.Stalled("game exited with 1")))
            close = stack.enter_context(patch.object(runner, "close", return_value="already exited"))
            yield settings, active, launch, close

    def test_an_attended_game_is_never_asked_to_be_quiet(self):
        with self.session_fixture("[Steam] Successfully initialized.") as (settings, _, launch, _):
            with patch.object(runner.simulator, "environment", return_value={runner.QUIET: "1"}):
                with self.assertRaisesRegex(machine.Failed, "game exited"):
                    runner.session(settings)
        self.assertNotIn(runner.QUIET, launch.call_args.kwargs["env"])

    def in_the_headset(self, steam_log, failure):
        """A session in the headset that the mod marks a checklist and changes a fit in, and that ends in `failure`."""
        listed = {"title": "T", "items": [{"id": "walk", "text": "Walk", "mark": None}]}
        marked = {"title": "T", "items": [{"id": "walk", "text": "Walk", "mark": "ok"}]}
        with self.session_fixture(steam_log) as (settings, _, launch, _):
            (self.lab / "checklist.json").write_text(json.dumps(listed))
            (self.lab / "fit.json").write_text('{"hand.distance": 0.4}')
            self.window.write_text(json.dumps(dict(words="fixture", end=time.time() + 60, headset=True)))
            folder, seen = self.lab / "run/profile/AppData/Local/ds2vr", {}

            def start(*_, **__):  # what the game finds in its log folder when it begins
                seen.update({path.name: path.read_text() for path in folder.iterdir()})
                return SimpleNamespace(pid=42, returncode=1, poll=lambda: 1)

            def play(*_, **__):  # what the mod does in the headset, and then the game ends badly
                (folder / "checklist.json").write_text(json.dumps(marked))
                (folder / "fit.json").write_text('{"hand.distance": 0.5}')
                raise jobs.Stalled("game exited with 1")

            launch.side_effect = start
            with patch.object(runner, "monitor", side_effect=play), patch.object(runner, "render_trial"), \
                    patch.object(runner.run_files, "sign", return_value="0123abcd"), \
                    patch.object(runner, "allowed", side_effect=lambda _, approval=None, **__: approval or json.loads(self.window.read_text())):
                with self.assertRaisesRegex(machine.Failed, failure):
                    runner.attended(settings, dual=True, native=True, headset=True)
        self.assertEqual(json.loads(seen["checklist.json"]), dict(listed, title="T [0123abcd]"))  # which build this opening is
        self.assertEqual(seen["fit.json"], '{"hand.distance": 0.4}')
        self.assertEqual(json.loads((self.lab / "run/checklist.json").read_text()), marked)
        self.assertEqual(json.loads((self.lab / "checklist.json").read_text()), marked)
        self.assertEqual(json.loads((self.lab / "fit.json").read_text()), {"hand.distance": 0.5})

    def test_a_headset_session_takes_the_checklist_and_the_fit_in_and_brings_them_back_even_when_the_game_fails(self):
        self.in_the_headset("[Steam] Successfully initialized.", "game exited")

    def test_the_checklist_and_the_fit_come_back_even_when_closing_the_game_is_what_fails(self):
        with patch("builtins.print"):
            self.in_the_headset("[Steam] Restarting.", "Steam took over startup")

    def test_a_session_that_is_not_in_the_headset_leaves_both_files_where_they_are(self):
        folder = self.lab / "run/profile/AppData/Local/ds2vr"

        def play(*_, **__):  # a mod that writes a fit in a game on the bench
            folder.mkdir(parents=True)
            (folder / "fit.json").write_text('{"hand.distance": 0.9}')
            raise jobs.Stalled("game exited with 1")

        with self.session_fixture("[Steam] Successfully initialized.") as (settings, _, launch, _), \
                patch.object(runner, "monitor", side_effect=play):
            (self.lab / "checklist.json").write_text("{}")
            (self.lab / "fit.json").write_text('{"hand.distance": 0.4}')
            with self.assertRaisesRegex(machine.Failed, "game exited"):
                runner.session(settings)
            launch.assert_called_once()
        self.assertEqual([path.name for path in folder.iterdir()], ["fit.json"])  # nothing came in beside the mod's own
        self.assertEqual((self.lab / "fit.json").read_text(), '{"hand.distance": 0.4}')
        self.assertFalse((self.lab / "run/checklist.json").exists())

    def test_dual_trial_only_uses_the_recognized_build_in_an_explicit_interactive_child(self):
        key = "DS2VR_DUAL_VIEW_BUILD"
        env = {key: "inherited"}
        record = dict(build=[dict(version="fixture", sha256="1" * 64)])
        runner.render_trial(env, record, "fixture", False)
        self.assertNotIn(key, env)
        with self.assertRaises(runner.machine.Failed):
            runner.render_trial(env, record, "unknown", True)
        self.assertNotIn(key, env)
        runner.render_trial(env, record, "fixture", True)
        self.assertEqual(env[key], "1" * 64)
        with patch.object(runner.machine, "local_settings", return_value=self.settings), \
                patch.object(runner, "session", return_value={}) as session:
            runner.command("open", "--dual-view")
            session.assert_called_once_with(self.settings, dual=True)
            with self.assertRaises(runner.machine.Failed):
                runner.command("serve", "--dual-view")
            with self.assertRaises(runner.machine.Failed):
                runner.command("first", "--dual-view")
            session.assert_called_once()

    def test_native_graphics_needs_a_fresh_explicit_dual_view_request(self):
        key = "DS2VR_NATIVE_GRAPHICS"
        env = {key: "inherited"}
        record = dict(build=[dict(version="fixture", sha256="1" * 64)])
        runner.render_trial(env, record, "fixture", True)
        self.assertNotIn(key, env)
        with self.assertRaises(runner.machine.Failed):
            runner.render_trial(env, record, "fixture", False, native=True)
        runner.render_trial(env, record, "fixture", True, native=True)
        self.assertEqual(env[key], "1" * 64)
        runner.render_trial(env, record, "fixture", False)
        self.assertNotIn(key, env)
        with patch.object(runner.machine, "local_settings", return_value=self.settings), \
                patch.object(runner, "session", return_value={}) as session:
            runner.command("open", "--dual-view", "--native-graphics")
            for invalid in [("first", "--dual-view"), ("serve", "--dual-view"), ("open",)]:
                with self.assertRaises(runner.machine.Failed):
                    runner.command(*invalid, "--native-graphics")
            session.assert_called_once_with(self.settings, dual=True, native=True)

    def test_steam_handoff_on_failed_exit_does_not_reopen(self):
        with self.session_fixture("[Steam] Restarting.", reopens=1) as (settings, _, launch, close), \
                patch("builtins.print") as output:
            with self.assertRaisesRegex(machine.Failed, "Steam took over startup"):
                runner.session(settings)
            launch.assert_called_once()
            close.assert_called_once()
            self.assertTrue(any("Steam restart requested" in call.args[0] for call in output.call_args_list))

    def test_does_not_open_a_session_that_no_longer_has_time_to_close(self):
        with self.session_fixture("[Steam] Successfully initialized.") as (settings, _, launch, _):
            self.window.write_text(json.dumps(dict(words="fixture", end=time.time() + 15)))
            with self.assertRaisesRegex(machine.Failed, "time to close"):
                runner.session(settings)
            launch.assert_not_called()

    def test_monitor_failure_revokes_child_before_close(self):
        with self.session_fixture("[Steam] Successfully initialized.") as (settings, active, _, close):
            def check_on_close(_):
                published = json.loads(active.read_text())
                self.assertNotIn("child", published)
                self.assertEqual(published["words"], "fixture")

            close.side_effect = check_on_close
            with self.assertRaisesRegex(machine.Failed, "exited"):
                runner.session(settings)
            close.assert_called_once()
            self.assertFalse(active.exists())

    def test_failed_publication_revocation_still_closes_and_signals_stop(self):
        with self.session_fixture("[Steam] Successfully initialized.") as (settings, _, _, close), \
                patch.object(runner.saves, "write_atomic", side_effect=PermissionError("locked")):
            def check_on_close(_):
                self.assertTrue((self.lab / "close").exists())

            close.side_effect = check_on_close
            with self.assertRaisesRegex(machine.Failed, "exited"):
                runner.session(settings)
            close.assert_called_once()

    def test_viewpoint_cleanup_precedes_revocation_and_close_even_on_timeout(self):
        active, stop = self.lab / "active.json", self.lab / "close"
        approval = {"words": "fixture"}
        child = SimpleNamespace(pid=42, returncode=0, poll=lambda: None)
        for reply in ({"ok": True, "owned": False}, runner.game.NoGame("timed out")):
            with self.subTest(reply=reply):
                active.write_text(json.dumps(dict(approval, child={"pid": 42})))
                stop.unlink(missing_ok=True)
                actions = []

                def release(words, pid, *, patience):
                    self.assertEqual((words, pid), (["viewpoint", "end"], child.pid))
                    self.assertLessEqual(patience, 1)
                    self.assertIn("child", json.loads(active.read_text()))
                    actions.append("viewpoint")
                    if isinstance(reply, Exception):
                        raise reply
                    return reply

                def close(process):
                    self.assertIs(process, child)
                    self.assertNotIn("child", json.loads(active.read_text()))
                    actions.append("close")
                    return "exited after close request"

                with (patch.object(runner.game, "ask", release), patch.object(runner, "close", close),
                      patch("builtins.print") as output):
                    runner.finish_child(child, active, approval, stop, False, None, None, exit_path="controller stop")
                self.assertEqual(actions, ["viewpoint", "close"])
                output.assert_any_call("game exit: controller stop; exited after close request; code 0 (0x00000000)", flush=True)

    def test_monitor_allows_an_in_progress_reload_within_the_stall_budget(self):
        # A status request during a reload still gets the session's full stall budget.
        polls = iter([None, 0])
        child = SimpleNamespace(pid=42, poll=lambda: next(polls), returncode=0)

        def loading(words, pid, patience=5):
            self.assertEqual((words, pid), (["status"], child.pid))
            if patience < 20:
                raise runner.game.NoGame("premature camera timeout during reload")
            self.assertLessEqual(patience, jobs.STALL)
            return dict(frames=1, running=True)

        with (patch.object(runner.game, "running", return_value=[42]),
              patch.object(runner.game, "ask", loading), patch.object(time, "sleep")):
            runner.monitor(child, lambda: None)

    def test_stalled_command_and_session_limits(self):
        with self.assertRaisesRegex(machine.Failed, "progress"):
            jobs.wait(lambda: time.sleep(0.4), lambda: None, time.monotonic() + 0.04)
        self.assertEqual(jobs.STALL, 75)
        self.assertEqual(runner.attempts({"reopens": 99}), 4)
        self.assertEqual(runner.attempts({}), 1)


class Standing(unittest.TestCase):
    """Marco's standing permission: written with his words, honoured only by game serve, never over another holder."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.lab = Path(temp.name) / "lab"
        self.lab.mkdir()
        self.lock = self.lab / "screen"
        self.settings = {"lab_dir": str(self.lab), "screen_lock": str(self.lock)}

    def grant(self, words="Marco: open the game for simulator tests whenever I am not playing"):
        with patch.object(machine, "local_settings", return_value=self.settings):
            return runner.command("standing", words)

    def test_the_words_and_the_date_are_written_and_taken_away_by_off(self):
        answer = self.grant()
        saved = json.loads((self.lab / "standing.json").read_text(encoding="utf-8"))
        self.assertEqual(saved, {"words": "Marco: open the game for simulator tests whenever I am not playing",
                                 "date": runner.dt.date.today().isoformat()})
        self.assertEqual(answer, {"ok": True, "standing": saved})
        self.assertEqual(machine.standing(self.lab), saved)
        with patch.object(machine, "local_settings", return_value=self.settings):
            self.assertEqual(runner.command("standing", "off"), {"ok": True, "standing": False})
            for bad in ("", "   "):
                with self.assertRaises(machine.Failed):
                    runner.command("standing", bad)
            with self.assertRaises(machine.Failed):
                runner.command("standing")
        self.assertFalse((self.lab / "standing.json").exists())
        with self.assertRaisesRegex(machine.Failed, "no standing permission"):
            machine.standing(self.lab)

    def test_game_offline_is_for_one_timed_simulator_grant(self):
        end = (runner.dt.datetime.now(runner.dt.timezone.utc) + runner.dt.timedelta(minutes=10)).isoformat()
        with patch.object(machine, "local_settings", return_value=self.settings):
            for args in (("--game-offline",), ("--until", end, "--unknown")):
                with self.assertRaises(machine.Failed):
                    runner.command("standing", "test the copy", *args)
            runner.command("standing", "test the copy", "--until", end, "--game-offline")
            approval = runner.allowed(self.settings, serve=True)
            self.assertIs(approval["game_offline"], True)
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, approval, interactive=True)
            runner.command("standing", "test the copy", "--until", end)
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, approval, serve=True)
            record = machine.standing_record("normal")
            for bad in (dict(record, game_offline=True), dict(record, game_offline="yes")):
                (self.lab / "standing.json").write_text(json.dumps(bad))
                with self.assertRaises(machine.Failed):
                    machine.standing(self.lab)

    def test_a_record_without_his_words_or_a_date_is_no_permission(self):
        for text in ("{", "[]", "{}", '{"words": "", "date": "2026-12-17"}', '{"words": "ok"}',
                     '{"words": "ok", "date": "yesterday"}', '{"words": 5, "date": "2026-12-17"}'):
            (self.lab / "standing.json").write_text(text)
            with self.assertRaises(machine.Failed):
                machine.standing(self.lab)
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, serve=True)

    def test_only_game_serve_honours_it(self):
        self.grant()
        approved = runner.allowed(self.settings, serve=True)
        self.assertEqual(approved["standing"], True)
        for mode in ({}, {"first": True}, {"interactive": True}):
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, **mode)  # a plain window, a first run and an attended game need their own window
        with self.assertRaisesRegex(machine.Failed, "only for game serve"):
            runner.allowed(self.settings, approved, interactive=True)
        with self.assertRaisesRegex(machine.Failed, "only for game serve"):
            runner.allowed(self.settings, approved)
        for mode in ({"first": True}, {"interactive": True}):
            with self.assertRaisesRegex(machine.Failed, "only for game serve"):
                runner.allowed(self.settings, serve=True, **mode)

    def test_help_and_options_never_grant_or_replace_simulator_permission(self):
        path = self.lab / machine.STANDING
        end = runner.dt.datetime.now(runner.dt.timezone.utc) + runner.dt.timedelta(minutes=10)
        with patch.object(machine, "local_settings", return_value=self.settings):
            for existing in (False, True):
                if existing:
                    runner.command("standing", "only these ten minutes", "--until", end.isoformat())
                before = path.read_bytes() if existing else None
                for word in ("--help", "-h", "help", "/?"):
                    with self.subTest(word=word, existing=existing):
                        response = runner.command("standing", word)
                        self.assertEqual(path.read_bytes() if path.exists() else None, before)
                        self.assertIn("--until", response["usage"])
                for args in (("--until",), ("--status",), ("--help", "--until", end.isoformat()), (" off ",)):
                    with self.subTest(args=args, existing=existing):
                        with self.assertRaises(machine.Failed):
                            runner.command("standing", *args)
                        self.assertEqual(path.read_bytes() if path.exists() else None, before)

    def test_timed_simulator_permission_expires_during_use_and_is_closed_to_older_readers(self):
        end = runner.dt.datetime.now(runner.dt.timezone.utc) + runner.dt.timedelta(minutes=10)
        with patch.object(machine, "local_settings", return_value=self.settings):
            runner.command("standing", "only these ten minutes", "--until", end.isoformat())
            marker = runner.allowed(self.settings, serve=True)
            self.assertEqual(marker["words"], "only these ten minutes")
            self.assertEqual(marker["until"], end.timestamp())
            self.assertNotIn("words", json.loads((self.lab / "standing.json").read_text()))
            with self.assertRaises(machine.Failed):
                runner.allowed(self.settings, marker, interactive=True)
            with patch.object(time, "time", return_value=end.timestamp()):
                for tag in (None, marker):
                    with self.assertRaisesRegex(machine.Failed, "expired"):
                        runner.allowed(self.settings, tag, serve=True)
            runner.command("standing", "off")
            with self.assertRaises(machine.Failed):
                machine.standing(self.lab)

    def test_a_bad_expiry_can_never_become_unlimited(self):
        with patch.object(machine, "local_settings", return_value=self.settings):
            for when in ("never", "2000-01-01T00:00:00+00:00", "2100-01-01T00:00:00"):
                with self.assertRaises(machine.Failed):
                    runner.command("standing", "one session", "--until", when)
            self.assertFalse((self.lab / "standing.json").exists())
        for until in (True, None, float("inf"), "tomorrow", 0):
            record = dict(temporary_words="one session", date="2026-12-17", until=until)
            (self.lab / "standing.json").write_text(json.dumps(record))
            with self.assertRaises(machine.Failed):
                machine.standing(self.lab)
            (self.lab / "standing.json").write_text(json.dumps(dict(record, words="ambiguous")))
            with self.assertRaises(machine.Failed):
                machine.standing(self.lab)

    def test_a_window_given_by_hand_is_not_the_standing_permission(self):
        (self.lab / "window.json").write_text(json.dumps({"words": "a window", "end": time.time() + 600}))
        with self.assertRaisesRegex(machine.Failed, "no standing permission"):
            runner.allowed(self.settings, serve=True)
        self.grant()
        self.assertEqual(runner.allowed(self.settings, serve=True)["words"][:6], "Marco:")

    def test_it_goes_over_marco_s_own_reservation_and_never_touches_the_lock_file(self):
        self.grant()
        self.lock.write_text("MARCO 9999999999\r\n")
        before = (self.lock.read_bytes(), self.lock.stat().st_mtime_ns)
        runner.allowed(self.settings, serve=True)
        self.assertEqual((self.lock.read_bytes(), self.lock.stat().st_mtime_ns), before)
        with self.assertRaises(machine.Failed):
            runner.allowed(self.settings)  # his reservation still stops everything else

    def test_it_never_goes_over_another_holder_and_the_owner_s_own_hold_is_fine(self):
        self.grant()
        for content in ("SOMEONE 9999999999", "marco 9999999999", "MARCO2 9999999999", "garbage", "MARCO"):
            self.lock.write_text(content)
            with self.assertRaises(machine.Failed, msg=content):
                runner.allowed(self.settings, serve=True)
        self.lock.write_text("DS2VR 9999999999")
        runner.allowed(self.settings, serve=True)
        self.lock.write_text("SOMEONE 1")  # ran out
        runner.allowed(self.settings, serve=True)

    def test_what_active_json_says_must_be_this_same_permission(self):
        self.grant()
        approved = runner.allowed(self.settings, serve=True)
        owned = dict(approved, owner={"pid": 1, "created": 2}, run="20261217-100000", child={"pid": 3})
        self.assertEqual(runner.allowed(self.settings, owned, serve=True), approved)
        for change in ({"words": "other"}, {"date": "2026-01-01"}, {"standing": False}, {"extra": 1}):
            with self.assertRaisesRegex(machine.Failed, "changed"):
                runner.allowed(self.settings, {**owned, **change}, serve=True)
        (self.lab / "standing.json").unlink()
        with self.assertRaisesRegex(machine.Failed, "no standing permission"):
            runner.allowed(self.settings, owned, serve=True)

    def test_serve_takes_nothing_but_a_scene_name(self):
        with patch.object(machine, "local_settings", return_value=self.settings), \
                patch("owner.serve", return_value={"ok": True}) as serve:
            runner.command("serve")
            runner.command("serve", "--scene", "interior_1")
            self.assertEqual([call.args for call in serve.call_args_list], [(self.settings, None), (self.settings, "interior_1")])
            for bad in (("--dual-view",), ("--scene",), ("--scene", "../x"), ("--scene", "a b"), ("--scene", ""),
                        ("--scene", "a", "b"), ("interior",)):
                with self.assertRaises(machine.Failed, msg=bad):
                    runner.command("serve", *bad)
            self.assertEqual(serve.call_count, 2)
