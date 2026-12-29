"""Offline bench commands must work from the evidence alone, even while another game owns the screen."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import vrdev
from commands import game


class Bench(unittest.TestCase):
    run_id = "20261218-210000"

    def setUp(self):
        self.lab = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.root = self.lab / "evidence/game" / self.run_id
        self.root.mkdir(parents=True)
        self.enterContext(mock.patch.object(machine, "local_settings", return_value={"lab_dir": str(self.lab)}))
        for name in ("compile_mod", "open_session"):
            self.enterContext(mock.patch.object(game, name, side_effect=AssertionError("must stay offline")))
        self.enterContext(mock.patch.object(game.game, "ask", side_effect=AssertionError("no pipe")))
        self.enterContext(mock.patch.object(game, "preferred", return_value=None))
        for name in ("interior", "slope"):
            folder = self.lab / "scenes" / name
            folder.mkdir(parents=True)
            (folder / "scene.json").write_text(json.dumps(dict(name=name, note="indoors", saves=[dict(sha256="a"*64)])))

    def call(self, *words, ok=True, expected=0):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = vrdev.main(["bench", *words])
        if not ok:
            self.assertNotEqual(code, 0, out.getvalue())
            return
        self.assertEqual(code, expected, err.getvalue())
        return json.loads(out.getvalue())

    def result(self, number, **update):
        item = f"{number:03}-smoke"
        folder = self.root / "trials" / item
        folder.mkdir(parents=True)
        data = dict(trial="smoke", outcome="passed", looks={"eyes": "passed"}, why="ok", numbers={"pairs": number},
                    seconds={"build": 1, "wait": 8, "total": 12}, expectations=[], cleanup=[])
        row = data | update
        row.setdefault("verdicts", {key: {"verdict": verdict, "metrics": {}} for key, verdict in row["looks"].items()})
        (folder / "result.json").write_text(json.dumps(row))
        return f"{self.run_id}/{item}"

    def test_history_includes_legacy_records_but_never_guesses_context_or_calls_captures_visual_proof(self):
        self.result(1, looks={}, expectations=[{"text": "12 frames captured", "ok": True}])
        self.result(2, outcome="unknown", why="look eyes: the view is blocked up close, nearer than the judge measures")
        self.result(3, context={"scene": "slope", "wait": {"queue": 3, "open": 5}})
        bad = self.result(4)
        (self.root / "trials" / bad.split("/")[1] / "result.json").write_text("{")
        info = self.call("history", "--day", "20261218", "--trial", "smoke")
        self.assertEqual(info["outcomes"], {"passed": 2, "unknown": 1})
        self.assertEqual((info["no_judged_looks"], info["blocked"], info["unreadable"]), (1, 1, 1))
        self.assertEqual((info["wait_majority"], info["wait_seconds"]["queue"]["n"]), (3, 1))
        self.assertEqual(self.call("history", "--scene", "slope")["count"], 1)
        self.assertEqual(self.call("history", "--day", "20260501")["count"], 0)
        self.call("history", "--day", "*", ok=False)

    def test_ab_is_strict_about_versions_scenes_and_the_measurement(self):
        context = dict(scene="slope", scene_sha256="a"*64, trial_sha256="b"*64, dll_sha256="c"*64,
                       graphics_sha256="d"*64, views=[{"width": 40, "height": 60}]*2, profile="default",
                       full=False, ready="eyes", commit="1111111", judge_sha256="e"*64)
        a = self.result(1, context=context, outcome="failed")
        other = context | dict(dll_sha256="f"*64, commit="2222222")
        b = self.result(2, context=other)
        compared = self.call("compare", a, b)
        self.assertTrue(compared["comparable"])
        self.assertEqual(compared["delta"], {"pairs": 1})
        for i, changed in enumerate(({}, {"context": context}, {"context": other | {"scene": "interior"}},
                                     {"context": other | {"trial_sha256": "c"*64}}, {"context": other, "outcome": "unknown"},
                                     {"context": other, "cleanup": ["VR off failed"]}, {"context": other | {"burst_frames": 12}},
                                     {"context": other, "looks": {}}), 3):
            with self.subTest(i=i):
                rejected = self.call("compare", a, self.result(i, **changed), expected=2)
                self.assertFalse(rejected["comparable"])
                self.assertNotIn("delta", rejected)
                self.assertTrue(rejected["reasons"])
        self.call("compare", a, "../secret", ok=False)

    def test_scene_planning_is_stable_preserves_repetitions_and_never_marks_a_save(self):
        plan = self.call("plan", "smoke@slope", "prompt@interior", "reach@slope", "smoke@slope")
        self.assertEqual(plan["order"], ["smoke@slope", "reach@slope", "smoke@slope", "prompt@interior"])
        self.assertEqual(plan["changes_saved"], 1)
        self.assertFalse((self.lab / "saves").exists())
        self.assertEqual({s["name"] for s in self.call("scenes")}, {"slope", "interior"})
        for bad in ("smoke@absent", "absent@slope", "smoke", "smoke@../a", "smoke@slope@interior"):
            self.call("plan", bad, ok=False)

    def test_batch_validates_all_jobs_before_first_attempt_and_stops_on_unknown(self):
        with mock.patch.object(game, "attempt", side_effect=[0, 2, 0]) as attempt:
            with self.assertRaises(machine.Failed):
                game.run("batch", "smoke@slope", "wrong@slope")
            attempt.assert_not_called()
            self.assertEqual(game.run("batch", "smoke@slope", "prompt@interior", "reach@slope"), 2)
            self.assertEqual(attempt.call_args_list, [mock.call("smoke", "slope", batch=True), mock.call("reach", "slope", batch=True)])

    def test_cross_checkout_handoff_keeps_notes_and_marks_expired_evidence(self):
        key = self.result(1)
        self.call("note", "eyes", "observed", "Only a capture", ok=False)
        self.call("note", "eyes", "observed", "Only a capture", "--evidence", "invalid", ok=False)
        note = self.call("note", "eyes", "observed", "Only a capture", "--evidence", key, "--next", "Check both eyes")
        self.call("note", "eyes", "hypothesis", "May be temporal")
        self.call("note", "body", "pending", "Measure elbow")
        now = self.call("handoff", "eyes")
        self.assertEqual(len(now["notes"]), 2)
        self.assertTrue(now["notes"][1]["available"])
        self.assertEqual(now["notes"][1]["next"], "Check both eyes")
        self.assertIn("commit", note)
        self.assertIn("files", now["current"])
        (self.root / "trials/001-smoke/result.json").unlink()
        self.assertFalse(self.call("handoff", "eyes")["notes"][1]["available"])
        self.assertEqual(len(self.call("handoff")["notes"]), 3)

    def test_incident_keeps_only_a_time_slice_and_warns_on_a_gap_or_torn_tail(self):
        path = self.root / "headset.jsonl"
        rows = [dict(at=1000+t, pairs_per_second=35, state="eyes", card={"used_mb": 9090}, extra="private")
                for t in (0, 2, 4, 6, 8, 18, 20, 22, 24, 26, 28)]
        path.write_text("".join(json.dumps(x)+"\n" for x in rows) + "{")
        report = self.call("incident", self.run_id, "20")
        self.assertEqual([s["t"] for s in report["samples"]], [6, 8, 18, 20, 22, 24])
        self.assertEqual(report["invalid_lines"], 1)
        self.assertEqual(report["largest_gap_s"], 10)
        self.assertNotIn("private", str(report))
        for run, offset in ((self.run_id, "nan"), ("../private", "1"), (self.run_id, "70")):
            self.call("incident", run, offset, ok=False)

    def test_stability_separates_worktrees_presets_skips_and_a_fresh_rerun(self):
        def report(preset, name, inner):
            path = self.lab / "build" / "wave1-00112233" / preset / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(f'<testsuite><testcase name="hook_time" time="0.2">{inner}</testcase></testsuite>')
        report("dev", "check.xml", "<failure/>")
        report("asan", "test.xml", "")
        report("dev", "test.xml", "<skipped/>")
        self.assertEqual(self.call("stability")["mixed"], [])
        report("dev", "test.xml", "")
        item, = self.call("stability")["mixed"]
        self.assertEqual((item["case"], item["preset"], item["pass"], item["fail"]), ("hook_time", "dev", 1, 1))

    def test_incident_mark_selects_latest_observation_and_reports_all_offsets(self):
        path = self.root / "headset.jsonl"
        path.write_text("".join(json.dumps(dict(at=1000+t, incidents=["jump"] if t in (2, 24) else []))+"\n"
                                for t in range(0, 30, 2)))
        info = self.call("incident", self.run_id, "--mark", "jump")
        self.assertEqual((info["offset_s"], info["marks"]), (24, {"jump": [2, 24]}))
        self.call("incident", self.run_id, "--mark", "missing", ok=False)

    def test_handoff_shows_latest_headset_marks_without_reusing_an_older_session(self):
        self.assertIsNone(self.call("handoff")["latest_headset"])
        path = self.root / "headset.jsonl"
        path.write_text('{"at":100,"incidents":[]}\n{"at":103,"incidents":["jump"]}\n{')
        item = self.call("handoff")["latest_headset"]
        self.assertEqual((item["run"], item["marks"], item["invalid_lines"]), (self.run_id, {"jump": [3]}, 1))
        self.assertTrue(item["timed_marks"])
        other = self.root.parent / "20261218-220000"
        other.mkdir()
        log = other / "headset.jsonl"
        log.write_text("{")
        self.assertFalse(self.call("handoff")["latest_headset"]["available"])
        log.write_text('{"at":1}\n')
        item = self.call("handoff")["latest_headset"]
        self.assertTrue(item["available"])
        self.assertEqual((item["run"], item["marks"], item["timed_marks"]), (other.name, {}, False))

    def test_handoff_finds_local_results_after_an_interruption_without_a_note(self):
        key = self.result(1, context={"checkout": machine.ROOT.name})
        self.result(2, context={"checkout": "another-worktree"})
        item, = self.call("handoff")["recent_trials"]
        self.assertEqual(item["id"], key)

    def test_handoff_compares_only_requested_registered_worktrees_including_untracked_files(self):
        import bench_data
        with mock.patch.object(bench_data, "git", create=True) as git:
            def answer(root, *args):
                if args[0] == "worktree":
                    return "worktree D:/sample-workspace/wt/sibling\0HEAD abc\0branch refs/heads/fix/sibling\0\0"
                extra = "local" if root == machine.ROOT else "sibling"
                return "# branch.oid abc\0# branch.head fix/branch\0? tools/shared path.py\0? " + extra + "\0"
            git.side_effect = answer
            info = self.call("handoff", "--peer", "sibling")
            self.assertEqual(info["overlap"], {"tools/shared path.py": [machine.ROOT.name, "sibling"]})
            self.call("handoff", "--peer", "../../private", ok=False)

    def test_compare_rejects_incomplete_results_instead_of_trusting_nested_values(self):
        a = self.result(1)
        bad = self.result(2, verdicts={"eyes": {"metrics": "torn"}})
        self.call("compare", a, bad, ok=False)
        self.assertEqual(self.call("history")["unreadable"], 1)

    def test_an_old_null_control_picture_does_not_invalidate_its_judged_look(self):
        self.result(1, looks={"now": "failed"}, outcome="failed",
                    verdicts={"before": None, "now": {"verdict": "failed", "metrics": {"tiles": 272}}})
        self.assertEqual(self.call("history")["outcomes"], {"failed": 1})

    def test_incident_directory_lists_change_times_without_guessing_from_a_final_checklist(self):
        path = self.root / "headset.jsonl"
        path.write_text('{"at":1000}\n{"at":1002,"incidents":["jump"]}\n{"at":1004}\n')
        index = self.call("incident", self.run_id)
        self.assertEqual((index["duration_s"], index["marks"]), (4, {"jump": [2]}))
        self.assertNotIn("samples", index)

    def test_timing_history_rotates_only_own_files_and_does_not_hide_a_failure(self):
        import bench_log
        report = self.lab / "test.xml"
        folder = self.lab / "case-history"
        folder.mkdir()
        unrelated = folder / "001-important.json"
        unrelated.write_text("{}")
        for i in range(40):
            (folder / f"{1000000000000000000+i}-test.json").write_text("{}")
        report.write_text('<testsuite><testcase name="x" status="run"/></testsuite>')
        bench_log.remember(report, None)
        self.assertTrue(unrelated.exists())
        self.assertEqual(len(list(folder.glob("*-test.json"))), 40)

    def test_partial_unit_failure_counts_beside_a_later_focused_pass(self):
        import bench_log
        folder = self.lab / "build/work-12345678/dev"
        folder.mkdir(parents=True)
        for name, result in (("unit", "fail"), ("test", "run")):
            path = folder / f"{name}.xml"
            path.write_text(f'<testsuite><testcase name="core" status="{result}"/></testsuite>')
            bench_log.remember(path, None)
        self.assertEqual([row["case"] for row in self.call("stability", "--checkout", "work")["mixed"]], ["core"])

    def test_a_note_does_not_silently_refer_to_replaced_evidence(self):
        key = self.result(1)
        self.call("note", "eyes", "observed", "Recorded", "--evidence", key)
        (self.root / "trials/001-smoke/result.json").write_text("{}")
        self.assertFalse(self.call("handoff")["notes"][0]["available"])

    def test_each_judged_look_has_its_own_numeric_delta_and_capture_only_is_labelled(self):
        context = dict(scene="slope", scene_sha256="a"*64, trial_sha256="b"*64, dll_sha256="c"*64,
                       graphics_sha256="d"*64, views=[{"width": 4, "height": 6}]*2, profile="default",
                       full=True, ready="eyes", commit="abc1234", judge_sha256="e"*64)
        def run(i, looks, value):
            return self.result(i, context=context | {"dll_sha256": str(i)*64}, looks=looks,
                               expectations=[dict(text="12 frames captured", ok=True)],
                               verdicts={"eyes": {"verdict": "passed", "metrics": {"sharp_ratio": value}}} if looks else {})
        a, b = run(1, {"eyes": "passed"}, 0.5), run(2, {"eyes": "passed"}, 1)
        self.assertEqual(self.call("compare", a, b)["look_delta"]["eyes"]["sharp_ratio"], 0.5)
        raw = self.call("compare", run(3, {}, 1), run(4, {}, 2))
        self.assertEqual(raw["judged_looks"], 0)
        self.assertEqual(raw["look_delta"], {})

    def test_fresh_reports_survive_overwrite_keep_failures_and_ignore_a_stale_file(self):
        import native
        output = self.lab / "build" / "wave1-00112233" / "dev"
        output.mkdir(parents=True)
        with mock.patch.object(machine, "build_dir", return_value=output.parent):
            build = native.Build("dev", {"lab_dir": str(self.lab)}, {"ctest": "ctest"}, {})
        report = output / "test.xml"

        def first(*args):
            report.write_text('<testsuite><testcase name="x" status="fail"><failure/></testcase></testsuite>')
            raise machine.Failed("red")

        def second(*args):
            report.write_text('<testsuite><testcase name="x" status="run"/></testsuite>')

        for step in (first, second, lambda *args: None):
            with mock.patch.object(build, "step", step):
                if step is first:
                    with self.assertRaisesRegex(machine.Failed, "red"):
                        build.run({"x": "unit"}, "1", "^x$")
                else:
                    build.run({"x": "unit"}, "1", "^x$")
        item, = self.call("stability")["mixed"]
        self.assertEqual((item["case"], item["pass"], item["fail"]), ("x", 1, 1))
