"""Adversarial cases for the offline bench, with the game and the build replaced."""
import contextlib
import io
import json
import os
from pathlib import Path
import py_compile
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import bench_data
import bench_log
import machine
import native
import test_trial
import trial
import vrdev
from commands import game


class Pipeline(test_trial.Try):
    def test_same_length_same_timestamp_edit_runs_the_script_we_fingerprint(self):
        self.script("quick", 'stage.expect(True, "OLD")')
        path = self.trials / "quick.py"
        stamp = path.stat().st_mtime_ns
        py_compile.compile(str(path), doraise=True, invalidation_mode=py_compile.PycInvalidationMode.TIMESTAMP)
        path.write_bytes(path.read_bytes().replace(b"OLD", b"NEW"))
        os.utime(path, ns=(stamp, stamp))
        code, result, _ = self.attempt("quick")
        self.assertEqual(code, 0)
        saved = json.loads((Path(result["evidence"]) / "result.json").read_text())
        self.assertEqual(saved["expectations"][0]["text"], "NEW")
        self.assertEqual(saved["context"]["trial_sha256"], bench_data.digest(path))

    def test_an_edit_in_the_queue_never_opens_a_session_for_a_stale_build(self):
        self.script("proof", "pass")
        @contextlib.contextmanager
        def wait(*args):
            self.dll.write_bytes(b"someone else's build")
            yield
        with patch.object(game.turn, "take", wait):
            code, result, _ = self.attempt("proof")
        self.assertEqual(code, 3, result)
        self.assertEqual(self.opened, [])

    def test_an_edit_while_swapping_invalidates_the_result_and_leaves_neutral(self):
        self.script("proof", 'stage.expect(True, "someone else might have passed")')
        def during(words):
            if words[0] == "job":
                self.dll.write_bytes(b"other")
        self.game.hook = during
        code, result, _ = self.attempt("proof")
        self.assertEqual(code, 3, result)
        self.assertIn("DLL changed", result["why"])
        self.left_neutral()

    def test_batch_does_not_continue_after_a_pass_with_a_failed_return(self):
        self.script("proof", 'stage.expect(True, "checked")')
        self.script("next", 'stage.expect(True, "should not run")')
        tried = []
        original = game.attempt
        def run(name, scene, **kwargs):
            tried.append(name)
            return original(name, scene, trials=self.trials, **kwargs)
        with patch.object(game.bench_data, "plan", return_value={"order": ["proof@fixture", "next@fixture"]}), \
                patch.object(game, "attempt", side_effect=run), \
                patch.object(game.stages.Stage, "leave", return_value=["the scene: lost"]), \
                contextlib.redirect_stdout(io.StringIO()) as stream, contextlib.redirect_stderr(io.StringIO()):
            code = game.run("batch", "proof@fixture", "next@fixture")
        self.assertEqual(tried, ["proof"])
        self.assertEqual(code, 3)
        result = json.loads(stream.getvalue())
        self.assertEqual(result["outcome"], "passed")
        self.assertIn("cleanup", result["batch_stop"])

    def test_a_probe_without_a_specific_assertion_does_not_pass_a_batch(self):
        self.script("probe", "stage.note(temperature=47)")
        code, result, _ = self.attempt("probe", batch=True)
        self.assertEqual(code, 2, result)
        self.assertEqual(result["outcome"], "passed")
        self.assertEqual(result["coverage"], "diagnostic")

    def test_an_optional_sheet_error_does_not_erase_a_real_failure(self):
        self.script("red", 'stage.expect(False, "real regression")')
        with patch.object(trial.sheet, "render", side_effect=OSError("busy")):
            code, result, _ = self.attempt("red")
        self.assertEqual(code, 1, result)
        self.assertEqual(result["why"], "real regression")
        self.assertIn("busy", result["sheet_error"])
        self.assertEqual(json.loads((Path(result["evidence"]) / "result.json").read_text())["outcome"], "failed")


class Audit(unittest.TestCase):
    def setUp(self):
        self.lab = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(patch.object(machine, "local_settings", return_value={"lab_dir": str(self.lab)}))
        self.enterContext(patch.object(game, "open_session", side_effect=AssertionError("no game")))
        self.enterContext(patch.object(machine, "toolchain", side_effect=AssertionError("no build")))
        self.enterContext(patch.object(machine, "steam_app", return_value=0))
        self.run_id = "20261218-103000"
        self.root = self.lab / "evidence/game" / self.run_id / "trials"
        self.ctx = dict(scene="slope", scene_sha256="a"*64, trial_sha256="b"*64, graphics_sha256="c"*64,
                        profile="default", views=[dict(width=900, height=820)]*2, full=False, ready="eyes",
                        commit="1234567", host_commit="ab12345", judge_sha256="d"*64)

    def result(self, n, context=None, **fields):
        item = f"{n:03}-smoke"
        folder = self.root / item
        folder.mkdir(parents=True, exist_ok=True)
        row = dict(trial="smoke", number=n, outcome="passed", why="held", looks={"test": "passed"},
                   verdicts={"test": {"verdict": "passed", "metrics": {}}}, expectations=[], numbers={"pairs": 8},
                   context=self.ctx | {"dll_sha256": f"{n:064x}"} | (context or {}))
        (folder / "result.json").write_text(json.dumps(row | fields))
        return f"{self.run_id}/{item}"

    def call(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()) as err:
            code = vrdev.main(["bench", *args])
        self.assertEqual(code, 0, err.getvalue())
        return json.loads(out.getvalue())

    def test_build_gate_precedes_toolchain_for_revoked_permission_or_busy_steam(self):
        with patch.object(game.runner, "allowed", side_effect=machine.Failed("revoked")):
            with self.assertRaisesRegex(machine.Failed, "revoked"):
                game.compile_mod()
        with patch.object(game.runner, "allowed"), patch.object(machine, "steam_app", return_value=12345):
            with self.assertRaisesRegex(machine.Failed, "another game"):
                game.compile_mod()

    def test_no_ab_if_measurements_are_inconsistent_or_unidentifiable(self):
        a = self.result(1)
        for n, bad in enumerate((dict(looks={"test": "unknown"}), dict(looks={"test": "failed"}),
                                  dict(verdicts={"test": {"verdict": "failed"}}),
                                  dict(expectations=[{"ok": False, "text": "red"}]),
                                  dict(context={"dll_sha256": "unknown"}), dict(context={"host_commit": "changed"}),
                                  dict(context={"commit": "unknown"}), dict(context={"views": [{}]}),
                                  dict(number=123), dict(context={"full": 0})), 2):
            with self.subTest(bad=bad):
                result = bench_data.compare(self.lab, a, self.result(n, **bad))
                self.assertFalse(result["comparable"])
                self.assertNotIn("delta", result)
        self.assertTrue(bench_data.compare(self.lab, a, self.result(30))["comparable"])

    def test_handoff_reads_only_a_complete_note_and_links_changed_files_by_content(self):
        key = self.result(1)
        proof = self.root / "001-smoke/test_left.png"
        proof.write_bytes(b"first")
        note = self.call("note", "smoke", "observed", "first", "--evidence", key)
        (self.lab / "bench/notes/bad.json").write_text("{}")
        proof.write_bytes(b"other")
        handoff = self.call("handoff")
        self.assertEqual(handoff["unreadable"], 1)
        self.assertFalse(handoff["notes"][0]["available"])
        self.assertEqual(note["evidence"], key)

    def test_audit_separates_incomplete_results_and_does_not_double_count_issues(self):
        self.result(1)
        self.result(2, looks={}, verdicts={}, cleanup=["the scene: lost"])
        self.result(3, looks={}, verdicts={})
        self.result(4, outcome="unknown", why="look: the view is blocked up close")
        self.result(5, outcome="failed", why="regression")
        (self.root / "006-smoke").mkdir()
        self.result(7, outcome="broken", why="bench")
        (self.root / "007-smoke/result.json").write_text("{")
        audit = self.call("audit", "--day", "20261218")
        self.assertEqual(audit["counts"], dict(checked=1, cleanup=1, diagnostic=1, unknown=1, failed=1, unfinished=1, unreadable=1))
        self.assertEqual(audit["total"], 7)
        self.assertEqual(len(audit["items"]), 6)
        self.assertEqual(self.call("audit", "--trial", "wrong")["total"], 0)
        self.assertEqual(len(self.call("audit", "--limit", "2")["items"]), 2)

    def test_first_archived_ctest_report_preserves_existing_full_failure(self):
        output = self.lab / "build/work-12345678/dev"
        output.mkdir(parents=True)
        (output / "check.xml").write_text('<testsuite><testcase name="core" status="fail"/></testsuite>')
        with patch.object(machine, "build_dir", return_value=output.parent):
            build = native.Build("dev", machine.local_settings(), {"ctest": "ctest"}, {})
        def passed(*args):
            (output / "test.xml").write_text('<testsuite><testcase name="core" status="run"/></testsuite>')
        with patch.object(build, "step", passed):
            build.run({"core": "unit"}, "1", "^core$")
        item, = self.call("stability")["mixed"]
        self.assertEqual((item["fail"], item["pass"]), (1, 1))

    def test_audit_in_the_report_exposes_ids_but_never_free_text_from_errors(self):
        key = self.result(1, outcome="broken", why="private directory / local steam account")
        self.result(2, cleanup=["the scene: a private location"])
        text = Path(self.call("report", "20261218")["path"]).read_text(encoding="utf-8")
        self.assertNotIn("private", text)
        payload = json.loads(text.split('id="data">')[1].split("</script>")[0])
        self.assertEqual(payload["audit"]["counts"], {"broken": 1, "cleanup": 1})
        self.assertEqual(payload["audit"]["items"][1]["id"], key)

    def test_comparison_does_not_allow_both_missing_the_individual_judgments(self):
        a = self.result(1, verdicts={})
        b = self.result(2, verdicts={})
        self.assertFalse(bench_data.compare(self.lab, a, b)["comparable"])

    def test_a_misfiled_record_cannot_be_used_to_back_a_claim(self):
        wrong = self.result(1, trial="walk")
        with self.assertRaisesRegex(machine.Failed, "inconsistent"):
            bench_log.note(self.lab, "eyes", "observed", "wrong result", wrong)

    def test_a_bad_float_cannot_take_down_the_daily_report(self):
        self.result(1)
        self.result(2, numbers={"bad": float("nan")})
        self.assertEqual(self.call("audit")["counts"], {"checked": 1, "unreadable": 1})
        self.assertTrue(Path(self.call("report", "20261218")["path"]).is_file())

    def test_invalid_ctest_history_does_not_mix_partial_data_into_totals(self):
        folder = self.lab / "build/feature-12345678/dev/case-history"
        folder.mkdir(parents=True)
        (folder / "100-test.json").write_text('{"x":"fail","bad":[]}')
        (folder / "200-test.json").write_text('{"x":"pass"}')
        info = self.call("stability")
        self.assertEqual(info["unreadable"], 1)
        self.assertEqual(info["mixed"], [])

    def test_duplicate_ctest_case_cannot_overwrite_a_failure(self):
        xml = self.lab / "check.xml"
        xml.write_text('<testsuite><testcase name="x" status="fail"/><testcase name="x" status="run"/></testsuite>')
        with self.assertRaises(ValueError):
            bench_log.cases(xml)

    def test_peer_changes_still_overlap_after_a_commit_without_pending_edits(self):
        def git(root, *args):
            if args[0] == "worktree":
                return "worktree D:/work/sibling\0HEAD " + "b"*40 + "\0\0"
            if args[0] == "status":
                return "# branch.oid " + "b"*40 + "\0# branch.head branch\0"
            if args[0] == "merge-base":
                return "a"*40 + "\n"
            if args[0] == "diff":
                return "tools/active.py\0tools/different.py\0"
            self.fail(args)
        current = {"checkout": "current", "files": ["tools/active.py"], "commit": "a"*40}
        with patch.object(bench_data, "git", side_effect=git):
            self.assertEqual(bench_data.overlap(current, ["sibling"]),
                             {"tools/active.py": ["current", "sibling"]})
