"""Use local telemetry, synthetic pixel arrays and capture metadata only."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import vrdev


class Review(unittest.TestCase):
    session = "20261218-100100"

    def setUp(self):
        self.lab = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.folder = self.lab / "evidence/game" / self.session
        self.folder.mkdir(parents=True)
        self.enterContext(patch.object(machine, "local_settings", return_value={"lab_dir": str(self.lab)}))

    def call(self, *words, expected=0):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = vrdev.main(["bench", *words])
        self.assertEqual(code, expected, err.getvalue())
        self.error = err.getvalue()
        if code != 1:
            return json.loads(out.getvalue())

    def trial(self, name, **fields):
        self.key = f"{self.session}/001-{name}"
        self.path = self.folder / "trials" / ("001-" + name)
        self.path.mkdir(parents=True)
        (self.path / "result.json").write_text(json.dumps(dict(trial=name, outcome="passed") | fields))

    def test_performance_excludes_screens_splits_layers_and_breaks_at_gaps(self):
        def sample(t, p, **fields):
            return dict(at=100+t, state="eyes", first_person=True, pairs_per_second=p, eye_width=80,
                        eye_height=90, frame_generation=False, card={"used_mb": 90, "total_mb": 100}) | fields
        rows = [sample(0, 0, state="screen"), sample(2, 30), sample(4, 3), sample(6, 4), sample(8, 0, first_person=False),
                sample(10, 0), sample(30, 2), sample(32, 33, frame_generation=True, ofxr={"latency_ms": 80}),
                sample(34, 5, frame_generation=True, eye_width=120), sample(36, True)]
        (self.folder / "headset.jsonl").write_text("".join(json.dumps(r)+"\n" for r in rows)+"{")
        record, = self.call("performance", "--samples")["sessions"]
        self.assertEqual((record["invalid_lines"], record["excluded"]), (1, 3))
        a, b, c = record["groups"]
        self.assertEqual((a["pairs_s"]["median"], a["pairs_s"]["min"], a["memory_mb"]["median"]), (3, 0, 90))
        self.assertEqual([span["n"] for span in a["slow"]], [2, 1, 1])
        self.assertEqual((a["slow"][0]["start_s"], a["slow"][0]["end_s"]), (4, 6))
        self.assertEqual(a["latency_ms"], None)
        self.assertEqual(b["latency_ms"]["median"], 80)
        self.assertEqual(c["eye"], [120, 90])
        self.assertNotIn("samples", self.call("performance", self.session)["sessions"][0]["groups"][0])
        self.call("performance", "../private", expected=1)

    def test_session_separates_manual_and_limited_scales_and_breaks_on_recovery(self):
        def sample(t, scale, **fields):
            return dict(at=100 + t, state='eyes', first_person=True, pairs_per_second=7, eye_width=1792,
                        eye_height=2016, frame_generation=False, eye_percent=scale, **fields)
        rows = [sample(0, 60, pico_limit_percent=0), sample(1, 60, pico_limit_percent=60),
                sample(2, 55, pico_limit_percent=60), sample(3, 80, pico_limit_percent=0),
                sample(4, 60), sample(5, 80, pico_limit_percent=60), sample(6, None, pico_limit_percent=True)]
        (self.folder / "headset.jsonl").write_text("".join(json.dumps(r)+"\n" for r in rows))
        record, = self.call("performance", "--samples")["sessions"]
        normal, limited, unknown = record["groups"]
        self.assertEqual(normal["pico_limit_percent"], 0)
        self.assertEqual([p["eye_percent"] for p in normal["samples"]], [60, 80])
        self.assertTrue(normal["samples"][1]["break_before"])
        self.assertEqual([s["n"] for s in normal["slow"]], [1, 1])
        self.assertEqual(limited["pico_limit_percent"], 60)
        self.assertEqual(limited["eye_percent"]["min"], 55)
        self.assertEqual(limited["eye_percent"]["max"], 60)
        self.assertIsNone(unknown.get("pico_limit_percent"))
        self.assertEqual(unknown["pairs_s"]["n"], 3)
        self.assertEqual(unknown["eye_percent"]["n"], 2)

    def test_adjacent_route_windows_keep_the_three_rates_separate_and_skip_the_menu(self):
        def sample(t, rate, generated, submitted, **fields):
            return dict(at=100+t, state="eyes", first_person=True, eye_width=80, eye_height=90, frame_generation=False,
                        pairs_per_second=rate, fps_original=rate, fps_generated=generated, fps_submitted=submitted,
                        card=dict(used_mb=9000+t)) | fields

        rows = [sample(0, 30, 72, 90), sample(2, 8, None, 89, fps_pair_peak_ms=170),
                sample(4, 2, 0, 12, panel=True, fps_pair_peak_ms=300),
                sample(6, 8, 0, 80, fps_pair_peak_ms=220), sample(8, 30, 60, 90, fps_pair_peak_ms=True)]
        (self.folder / "headset.jsonl").write_text("".join(json.dumps(row)+"\n" for row in rows)+"{")

        def window(a, b):
            result = self.call("performance", self.session, "--start", str(a), "--end", str(b), "--samples")
            self.assertEqual(result["sessions"][0]["invalid_lines"], 1)
            return result["sessions"][0]["groups"][0]

        before, low, after = window(0, 2), window(2, 8), window(8, 10)
        self.assertEqual([g["fps_original"]["median"] for g in (before, low, after)], [30, 8, 30])
        self.assertEqual(before["fps_submitted"]["median"], 90)
        self.assertEqual(low["fps_pair_peak_ms"]["max"], 220)
        self.assertIsNone(after["fps_pair_peak_ms"])
        self.assertEqual([s["t"] for s in low["samples"]], [2, 6])
        self.assertIsNone(low["samples"][0]["fps_generated"])
        self.assertEqual((low["fps_generated"]["n"], low["fps_generated"]["median"]), (1, 0))
        self.assertEqual((low["memory_mb"]["max"], len(low["slow"])), (9006, 2))
        for a, b in ((-1, 1), (1, 1), (4, 3), (0, float("inf"))):
            self.call("performance", self.session, "--start", str(a), "--end", str(b), expected=1)

    def test_performance_keeps_legacy_pair_samples_without_inventing_a_counter(self):
        sample = dict(state="eyes", first_person=True, eye_width=80, eye_height=90, frame_generation=False, pairs_per_second=25)
        rows = [sample | dict(at=10), sample | dict(at=12, fps_original=25, fps_generated=12, fps_submitted=10),
                sample | dict(at=14, fps_original=True, fps_generated=1, fps_submitted=90)]
        (self.folder / "headset.jsonl").write_text("".join(json.dumps(row)+"\n" for row in rows))
        group, = self.call("performance", self.session)["sessions"][0]["groups"]
        self.assertEqual(group["pairs_s"]["n"], 3)
        for key in ("fps_original", "fps_generated", "fps_submitted"):
            self.assertIsNone(group[key])

    def test_panel_and_failed_status_never_score_as_gameplay_but_keep_timed_marks(self):
        sample = dict(state="eyes", first_person=True, pairs_per_second=5, eye_width=80, eye_height=90,
                      frame_generation=False)
        rows = [sample | dict(at=10), sample | dict(at=12, panel=True, incidents=["jump", None, "C:/private"]),
                sample | dict(at=14, ok=False, incidents=["draw"]), sample | dict(at=16, incidents=["jump"])]
        (self.folder / "headset.jsonl").write_text("".join(json.dumps(row)+"\n" for row in rows))
        session, = self.call("performance", "--samples")["sessions"]
        group, = session["groups"]
        self.assertEqual([s["t"] for s in group["samples"]], [0, 6])
        self.assertTrue(group["samples"][-1]["break_before"])
        self.assertEqual([s["n"] for s in group["slow"]], [1, 1])
        self.assertEqual(session["marks"], [{"t": 2, "id": "jump"}, {"t": 4, "id": "draw"}, {"t": 6, "id": "jump"}])
        page = Path(self.call("report", "latest")["path"]).read_text(encoding="utf-8")
        self.assertIn('"id":"jump"', page)
        self.assertNotIn("C:/private", page)

    def test_flow_keeps_pose_reasons_and_splits_reloads_and_counter_resets(self):
        sample = dict(state="eyes", first_person=True, pairs_per_second=3, eye_width=1280, eye_height=1440,
                      frame_generation=False, checkout="fix-bench-flow", requested_dll_sha256="a"*64,
                      screens_reused=8, heads_stale=1, heads_expired=2, heads_no_camera=3, heads_no_serial=4,
                      heads_not_found=5, heads_guessed=15, heads_named=24)
        rows = [sample | dict(at=t, version=v, pairs=n) for t,v,n in [(1,1,100),(3,1,106),(5,1,3),(7,2,9)]]
        (self.folder / "headset.jsonl").write_text("".join(json.dumps(row)+"\n" for row in rows))
        session, = self.call("performance", "--samples")["sessions"]
        self.assertEqual(session["checkout"], "fix-bench-flow")
        self.assertEqual(session["requested_dll_sha256"], "a"*64)
        a,b = session["groups"]
        self.assertEqual((a["version"], b["version"]), (1,2))
        self.assertEqual([s["n"] for s in a["slow"]], [2,1])
        self.assertTrue(a["samples"][-1]["break_before"])
        point = self.call("incident", self.session, "2")["samples"][1]
        for key in ("screens_reused", "heads_stale", "heads_expired", "heads_no_camera", "heads_no_serial",
                    "heads_not_found", "heads_named", "heads_guessed", "pairs"):
            self.assertEqual(point[key], rows[1][key])

    def test_no_telemetry_is_never_zero_fps(self):
        self.assertEqual(self.call("performance")["sessions"], [])
        (self.folder / "headset.jsonl").write_text('{"at":100,"state":"screen"}\n')
        self.assertEqual(self.call("performance")["sessions"][0]["groups"], [])

    def capture(self, index, time_ms, yaw=0, group="rest", count=3, eye="left", value=None):
        from PIL import Image
        stem = f"{group}_f{index:06}"
        data = dict(frameIndex=index, displayTimeNs=1000000000+time_ms*1000000, width=48, height=32,
                    finiteBurstId=1, finiteBurstIndex=index, finiteBurstCount=count, layerCount=1,
                    head=dict(ypr=[yaw, 0, 0], pos=[0, 1.7, 0]))
        (self.path / (stem+".json")).write_text(json.dumps(data))
        for side in ("left", "right"):
            im = Image.new("L", (48, 32), 100)
            if value is not None and side == eye:
                im.paste(value, (16, 0, 32, 16))
            im.save(self.path / f"{stem}_{side}.png")

    def test_catches_one_bad_frame_and_names_eye_tile_and_polarity(self):
        self.trial("flicker")
        for n in range(3):
            self.capture(n, n*12, value=2 if n == 1 else None)
        report = self.call("visual", self.key)
        flash, = report["bursts"]["rest"]["events"]
        self.assertEqual((flash["frame"], flash["eye"], flash["x"], flash["y"], flash["kind"]), (1, "left", 16, 0, "dark"))
        self.assertEqual(report["source_outcome"], "passed")
        self.assertEqual(flash["levels"], [100, 2, 100])
        self.capture(1, 12, eye="right", value=218)
        flash, = self.call("visual", self.key)["bursts"]["rest"]["events"]
        self.assertEqual((flash["eye"], flash["kind"]), ("right", "bright"))

    def test_no_interpolation_through_gaps_or_head_motion_and_no_jump_to_a_pass(self):
        self.trial("flicker")
        self.capture(0, 0)
        self.capture(1, 11, value=0)
        self.capture(2, 161)
        for i in range(3):
            self.capture(i, i*11, yaw=i*2, group="turn")
        result = self.call("visual", self.key, expected=2)
        self.assertEqual(result["bursts"]["rest"]["skipped"], {"gap": 1})
        self.assertEqual(result["bursts"]["turn"]["skipped"], {"motion": 1})
        self.assertEqual(result["bursts"]["rest"]["events"], [])
        self.capture(2, 22, value=0)
        result = self.call("visual", self.key)
        self.assertEqual(result["bursts"]["rest"]["events"], [])
        self.assertEqual(result["bursts"]["rest"]["checked"], 1)
        (self.path / "rest_f000001_right.png").unlink()
        self.call("visual", self.key, expected=2)

    def test_missing_metadata_and_mixed_bursts_cannot_make_a_triplet(self):
        self.trial("flicker")
        for n in range(3):
            self.capture(n, n*10)
        path = self.path / "rest_f000001.json"
        row = json.loads(path.read_text())
        for replace in ({"head": {}}, {"finiteBurstId": 2}, {"layerCount": 0}, {"frameIndex": 8}, {"width": 50},
                        {"sessionState": "STOPPING"}, {"controls": {"stickR": [1, 0]}}, {"layerCount": 2}):
            path.write_text(json.dumps(row | replace))
            self.call("visual", self.key, expected=2)
        behind = [{"type": "quad", "layerFlags": 0}, {"type": "projection", "layerFlags": 0}]
        path.write_text(json.dumps(row | {"layerCount": 2, "layers": behind}))
        self.assertEqual(self.call("visual", self.key)["bursts"]["rest"]["checked"], 1)

    def test_head_at_rest_but_walking_is_excluded(self):
        self.trial("flicker")
        for n in range(3):
            self.capture(n, n*10, value=0 if n == 1 else None)
        path = self.path / "rest_f000001.json"
        path.write_text(json.dumps(json.loads(path.read_text()) | {"controls": {"stickL": [0, 1]}}))
        info = self.call("visual", self.key, expected=2)
        self.assertEqual(info["bursts"]["rest"]["skipped"], {"motion": 1})

    def test_a_corrupt_timestamp_or_burst_index_cannot_make_a_complete_triple(self):
        self.trial("flicker")
        for i in range(3):
            self.capture(i, i*12, count=1)
        self.call("visual", self.key, expected=2)

    def test_missing_visual_files_are_inconclusive_and_pose_samples_reject_broken_sessions(self):
        self.trial("eyecolour")
        report = self.call("visual", self.key, expected=2)
        self.assertFalse(report["available"])
        self.capture(0, 0)
        (self.path / "result.json").write_text('{"trial":"eyecolour","outcome":"broken"}')
        self.call("poses", self.key, expected=2)

    def test_plot_cannot_bridge_a_short_menu_or_an_unreadable_sample(self):
        def line(t, state="eyes"):
            return json.dumps(dict(at=t, first_person=True, state=state, eye_width=16, eye_height=16,
                                   frame_generation=False, pairs_per_second=20))
        (self.folder / "headset.jsonl").write_text("\n".join([line(0), line(1), line(2, "screen"), line(3), "{", line(4)]))
        rows = self.call("performance", "--samples")["sessions"][0]["groups"][0]["samples"]
        self.assertEqual([s.get("break_before", False) for s in rows], [False, False, True, True])

    def test_report_is_local_escapes_data_and_excludes_another_day(self):
        self.trial("reach")
        self.capture(0, 0)
        meta = self.path / "rest_f000000.json"
        marker = "</script><script>oops()</script>"
        meta.write_text(json.dumps(json.loads(meta.read_text()) | {"controls": {marker: True}}))
        (self.folder / "headset.jsonl").write_text('{"at":1,"state":"screen"}\n')
        other = self.folder.parent / "20261219-101010"
        other.mkdir()
        (other / "headset.jsonl").write_text('{"at":12}\n')
        answer = self.call("report", "20261218")
        page = Path(answer["path"])
        self.assertTrue(page.is_relative_to(self.lab / "bench"))
        text = page.read_text(encoding="utf-8")
        self.assertNotIn(marker, text)
        self.assertNotIn(str(self.lab), text)
        self.assertIn(self.key, text)
        self.assertNotIn("20261219-101010", text)
        self.assertIn("oops()", text)
        self.call("report", "../bad", expected=1)

    def test_latest_report_uses_saved_data_instead_of_an_empty_newer_run(self):
        self.trial("smoke")
        newer = self.folder.parent / "20261219-110011"
        newer.mkdir()
        (newer / "headset.jsonl").write_text('{"truncated"')
        self.assertEqual(self.call("report", "latest")["day"], "20261218")
        (newer / "headset.jsonl").write_text('{"at":5,"state":"screen"}\n')
        answer = self.call("report", "latest")
        self.assertEqual((answer["day"], answer["sessions"], answer["trials"]), ("20261219", 1, 0))
        self.assertIn(newer.name, Path(answer["path"]).read_text(encoding="utf-8"))

    def test_latest_report_without_saved_data_never_writes_an_empty_panel(self):
        self.call("report", "latest", expected=1)
        self.assertIn("no saved results", self.error)
        self.assertFalse((self.lab / "bench").exists())

    def test_empty_day_produces_no_file(self):
        self.call("report", "20251112", expected=1)
        self.assertIn("no saved results", self.error)
        self.assertFalse((self.lab / "bench").exists())

    def test_maps_only_the_existing_stereo_judges_reported_tiles(self):
        metrics = dict(width=320, height=240, tiles=300, tiles_over=7, limit=3.2,
                       worst_tiles=[dict(x=32, y=64, size=16, difference=8, left_minus_right=-6)])
        self.trial("same", outcome="failed", verdicts={"before": None, "eyes": {"verdict": "failed", "metrics": metrics}})
        item, = self.call("visual", self.key)["looks"]
        self.assertEqual((item["name"], item["tiles_over"], item["worst_tiles"][0]["x"]), ("eyes", 7, 32))
        self.assertEqual(item["verdict"], "failed")

    def test_no_equal_eye_assumption_for_a_normal_stereo_pair(self):
        self.trial("smoke")
        self.call("visual", self.key, expected=1)
        self.assertIn("unsupported visual trial", self.error)

    def test_broken_capture_never_certifies_a_visual_check(self):
        self.trial("flicker", outcome="broken")
        for n in range(3):
            self.capture(n, n*10)
        report = self.call("visual", self.key, expected=2)
        self.assertEqual(report["source_outcome"], "broken")
        self.assertFalse(report["available"])

    def test_bad_metadata_gives_a_controlled_error_instead_of_a_traceback(self):
        self.trial("eyecolour")
        (self.path / "eyes.json").write_text(json.dumps({"views": [None, None]}))
        self.call("visual", self.key, expected=2)

    def test_smoke_with_an_explicit_burst_also_goes_into_the_report(self):
        self.trial("smoke", context={"burst_frames": 12})
        for n in range(12):
            self.capture(n, n*11, count=12, value=225 if n == 5 else None)
        capture = self.call("visual", self.key)
        self.assertEqual(capture["bursts"]["rest"]["events"][0]["frame"], 5)
        report = self.call("report", "20261218")
        self.assertIn(self.key, Path(report["path"]).read_text(encoding="utf-8"))

    def test_switch_is_restricted_to_smoke_and_defaults_to_no_extra_work(self):
        from commands import game
        with patch.object(game, "attempt", return_value=0) as attempt, contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(game.try_command(["speed", "--burst"]), 3)
            self.assertEqual(game.try_command(["smoke", "--burst", "--full"]), 3)
            attempt.assert_not_called()
            self.assertEqual(game.try_command(["smoke", "--burst"]), 0)
            attempt.assert_called_once_with("smoke", None, None, False, burst=True)

    def test_colour_map_keeps_the_old_result_and_rechecks_only_symmetric_lenses(self):
        from PIL import Image
        self.trial("eyecolour", numbers={"tiles_neon": 12})
        lens = dict(l=-45, r=45, u=45, d=-45)
        data = dict(views=[{"fovDeg": lens}, {"fovDeg": lens}], width=32, height=16)
        meta = self.path / "eyes.json"
        meta.write_text(json.dumps(data))
        for side, rgb in (("left", (255, 254, 0)), ("right", (254, 255, 0))):
            image = Image.new("RGB", (32, 16), rgb)
            if side == "right":
                image.paste((0, 0, 255), (16, 0, 32, 16))
            image.save(self.path / f"eyes_{side}.png")
        info = self.call("visual", self.key)
        self.assertEqual((info["recorded_neon"], info["rechecked_neon"], info["cells"][0]["x"]), (12, 1, 16))
        data["views"][1]["fovDeg"] = dict(lens, l=-42)
        meta.write_text(json.dumps(data))
        self.call("visual", self.key, expected=2)

    def test_pose_review_orders_samples_by_display_time_preserving_missing_hands_and_inputs(self):
        self.trial("reach", numbers={"front": {"left": [3, 4, -5]}})
        for index, name in enumerate(["front", "across"]):
            row = dict(frameIndex=10+index, displayTimeNs=1000000000+index*200000000, head={"pos": [0, 1.7, 0], "ypr": [0, -20, 0]},
                       handL={"valid": not index, "grip": [0, 1, -0.4]}, controls={"a": True, "x": False, "gripR": 0.5})
            (self.path / f"{name}.json").write_text(json.dumps(row))
        (self.path / "metadata.json").write_text('{"other": true}')
        rows = self.call("poses", self.key)["samples"]
        self.assertEqual([r["name"] for r in rows], ["front", "across"])
        self.assertEqual(rows[1]["t_ms"], 200)
        self.assertEqual(rows[0]["left"], [0, 1, -0.4])
        self.assertIsNone(rows[1]["left"])
        self.assertEqual(rows[0]["controls"], {"a": True, "gripR": 0.5})
        self.assertEqual(rows[0]["elbow_cm"]["left"], [3, 4, -5])
        self.assertIsNone(rows[1]["elbow_cm"])
