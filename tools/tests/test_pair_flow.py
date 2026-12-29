import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import bench_pair_flow as flow
from commands import bench


def frame(early, initial, wait, late, latest, end, submitted, reason="not_called", result="stereo"):
    return dict(early=early, take_early=initial, wait=wait, late=late, take_late=latest, end=end,
                submitted=submitted, late_reason=reason, result=result, xr_results=[0, 0, 0])


def trace():
    publications = [[101, 1, 90, 100, 102, 0], [102, 2, 117, 123, 124, 0], [103, 3, 126, 128, 129, 0]]
    rows = [
        frame([103, 104, 101, 1], [105, 101, 1], [106, 110, 0], [0]*4, [0]*3, [114, 115],
              [101, 1, 1000, 2, 2, 7, 1, 0]),
        frame([116, 117, 101, 1], [0]*3, [118, 120, 1], [121, 122, 101, 1], [0]*3, [126, 127],
              [101, 1, 1100, 2, 2, 7, 1, 1], "same"),
        frame([130, 131, 103, 3], [132, 103, 3], [133, 135, 0], [0]*4, [0]*3, [139, 140],
              [103, 3, 1200, 2, 2, 7, 1, 0]),
    ]
    meta = dict(run=1, qpc_hz=1000, ok=True, lost=False, overflow=False, invalidated=False, frames=3, publications=3)
    return dict(name="still", meta=meta, publications=publications, frames=rows)


class PairFlowTests(unittest.TestCase):
    def test_proves_late_arrival_and_later_overwrite_with_the_clock_brackets(self):
        result = flow.analyze(trace())
        self.assertEqual((result["fresh"], result["repeated"]), (2, 1))
        [miss] = result["lost"]
        self.assertEqual((miss["case"], miss["wait"], miss["cutoff"]), ("arrived_after_selection", "after_wait", [121, 122]))
        self.assertEqual(miss["previous_end"], [126, 127])
        self.assertEqual(miss["successor"]["take"], 132)
        self.assertEqual(miss["successor"]["read"], [130, 131])
        self.assertEqual(miss["successor"]["end"], [139, 140])

    def test_separates_two_publications_in_one_wait_from_inter_frame_host_work(self):
        capture = trace()
        capture["publications"][1][2:5] = [131, 131, 132]
        capture["publications"][2][2:5] = [134, 134, 135]
        next_frame = capture["frames"][2]
        next_frame.update(early=[128, 128, 101, 1], take_early=[0, 0, 0], wait=[129, 137, 1],
                          late=[138, 139, 103, 3], take_late=[140, 103, 3], end=[142, 143], late_reason="taken")
        for sample, display in zip(capture["frames"], (1_000_000_000, 1_011_111_111, 1_044_444_444)):
            sample["submitted"][2] = display
        result = flow.analyze(capture)
        [miss] = result["lost"]
        self.assertTrue(miss["superseded_during_successor_wait"])
        self.assertEqual(miss["publish_after_previous_end_ms"], [4.0, 5.0])
        self.assertEqual(miss["ring_visibility_ms"], [2.0, 4.0])
        self.assertEqual(miss["successor"]["wait"], [129, 137])
        self.assertEqual(result["timing_ms"]["end_to_next_early"]["max"], 1)
        self.assertEqual(result["gaps"]["projection_with_omission"], 1)
        self.assertEqual(result["gaps"]["projection_without_omission"], 0)
        capture["publications"][2][4] = 137
        self.assertFalse(flow.analyze(capture)["lost"][0]["superseded_during_successor_wait"])

    def test_counts_projection_gap_without_a_lost_ordinal(self):
        capture = trace()
        capture["publications"].pop(1)
        capture["publications"][-1][1] = 2
        capture["meta"]["publications"] = 2
        last = capture["frames"][-1]
        last["early"][-1] = last["take_early"][-1] = last["submitted"][1] = 2
        for sample, display in zip(capture["frames"], (1_000_000_000, 1_011_111_111, 1_033_333_333)):
            sample["submitted"][2] = display
        result = flow.analyze(capture)
        self.assertEqual(result["lost"], [])
        self.assertEqual(result["gaps"]["projection_without_omission"], 1)

    def test_overlapping_store_and_load_are_uncertain(self):
        capture = trace()
        capture["publications"][1][3] = 121
        [miss] = flow.analyze(capture)["lost"]
        self.assertEqual(miss["case"], "overlaps_selection")

    def test_rejects_a_snapshot_that_moves_back_after_a_new_picture_was_seen(self):
        capture = trace()
        capture["publications"][1][2:5] = [109, 111, 112]
        capture["frames"][1]["early"][2:] = [102, 2]
        with self.assertRaisesRegex(ValueError, "snapshot.*regressed"):
            flow.analyze(capture)

    def test_older_picture_already_superseded_at_actual_decision(self):
        capture = trace()
        capture["publications"][1][2:5] = [121, 123, 124]
        capture["publications"][2][2:5] = [123, 124, 125]
        middle = capture["frames"][1]
        middle.update(late=[126, 127, 103, 3], end=[128, 129], late_reason="allocator")
        [miss] = flow.analyze(capture)["lost"]
        self.assertEqual((miss["case"], miss["cutoff"]), ("already_superseded", [126, 127]))

    def test_reports_seen_and_taken_losses_even_without_successful_projection(self):
        for selected, expected in ((False, "seen_without_take"), (True, "taken_without_submit")):
            with self.subTest(selected=selected):
                capture = trace()
                mark = [102, 2]
                last = capture["frames"][1]
                capture["publications"][1][3:5] = [118, 119]
                last["late"][2:] = mark
                last["late_reason"] = "taken" if selected else "allocator"
                last["take_late"] = [123, *mark] if selected else [0]*3
                if selected:
                    last["result"] = "failed"
                    last["submitted"] = [0]*8
                    last["xr_results"] = [0, 0, -1]
                [miss] = flow.analyze(capture)["lost"]
                self.assertEqual(miss["case"], expected)
                self.assertEqual(miss["next_submitted"], 3)
                if selected:
                    self.assertEqual(miss["intermediate_outcomes"], {"failed": 1})
                else:
                    self.assertEqual(miss["observations"], [{"stage": "allocator", "read": [121, 122]}])

    def test_refuses_missing_and_cross_epoch_evidence(self):
        for change, message in (
            (lambda x: x["meta"].update(lost=True), "missing rows"),
            (lambda x: x["meta"].update(overflow=True), "missing rows"),
            (lambda x: x["meta"].update(invalidated=True), "lifetime"),
            (lambda x: x["publications"][1].__setitem__(1, 1), "sequence or clock"),
            (lambda x: x["frames"][1]["submitted"].__setitem__(3, 3), "epoch or pose lease"),
            (lambda x: x["frames"][1]["submitted"].__setitem__(5, 8), "epoch or pose lease"),
            (lambda x: x["frames"][1]["xr_results"].__setitem__(2, -1), "successful submission"),
        ):
            with self.subTest(message=message):
                capture = trace()
                change(capture)
                with self.assertRaisesRegex(ValueError, message):
                    flow.analyze(capture)

    def test_profile_sample_cannot_claim_another_lease_or_host_clock(self):
        capture = trace()
        profile = dict(epoch=2, lease=8, qpc_hz=1000)
        capture.update(profile_start=profile, profile_end=profile.copy())
        with self.assertRaisesRegex(ValueError, "epoch or pose lease"):
            flow.analyze(capture)
        capture["profile_end"]["qpc_hz"] = 10000
        with self.assertRaisesRegex(ValueError, "profile or QPC"):
            flow.analyze(capture)

    def test_minute_collector_and_picture_brackets_use_the_same_qpc(self):
        capture = trace()
        capture.update(name="cadence", markers=dict(collect_start_ms=99, collect_end_ms=142))
        [miss] = flow.analyze(capture)["lost"]
        self.assertEqual(miss["seconds_from_collect_start"], [.024, .025])
        capture["markers"]["collect_start_ms"] = 141
        with self.assertRaisesRegex(ValueError, "do not cover"):
            flow.analyze(capture)

    def test_game_reload_markers_and_failed_copy_never_become_discarded_ordinals(self):
        capture = trace()
        capture.update(name="reload", markers=dict(press_start_ms=115, press_applied_ms=116,
                       reloading_seen_ms=119, aim_returned_ms=127))
        capture["publications"].insert(2, [103, 0, 125, 0, 0, 0])
        capture["publications"][-1][0] = 104
        for key in ("early", "take_early", "submitted"):
            capture["frames"][-1][key][{"early": 2, "take_early": 1, "submitted": 0}[key]] = 104
        capture["meta"]["publications"] = 4
        result = flow.analyze(capture)
        self.assertEqual(result["failed_copies_in_capture"], 1)
        self.assertEqual([(miss["id"], miss["reload_phase"]) for miss in result["lost"]], [(102, "observed_reloading")])
        capture["markers"]["aim_returned_ms"] = 141
        with self.assertRaisesRegex(ValueError, "outside"):
            flow.analyze(capture)

    def test_offline_entry_keeps_an_inconclusive_window_separate(self):
        with tempfile.TemporaryDirectory() as temp:
            lab = Path(temp)
            target = lab / "evidence/game/20260101-000001/trials/006-pairflow"
            target.mkdir(parents=True)
            (target / "result.json").write_text(json.dumps(dict(outcome="passed", trial="pairflow")), encoding="utf-8")
            lost = trace()
            lost["name"] = "turn"
            lost["meta"]["lost"] = True
            (target / "pair-flow.json").write_text(
                json.dumps(dict(schema=1, version=9, pid=7, windows=[trace(), lost])), encoding="utf-8")
            result = bench.answer(lab, bench.options(["pair-flow", "20260101-000001/006-pairflow"]))
            self.assertEqual(result["windows"][0]["trace"]["lost_by_case"], {"arrived_after_selection": 1})
            self.assertIn("missing rows", result["windows"][1]["issue"])
