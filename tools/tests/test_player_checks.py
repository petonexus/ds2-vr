"""Private fixture and observations for the players' checks, without starting a game."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import machine
import player_checks as checks
import saves


OLD = "headset-20261227-010203-0000001-0000000012-000001.jsonl"
NEW = "headset-20261227-010204-0000001-0000000013-000001.jsonl"


class Fixture(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.old = self.home("20261227-010203")
        self.new = self.home("20261227-010204")

    def home(self, name):
        path = self.root / name / checks.HOME
        path.mkdir(parents=True)
        (path / "fit.json").write_text('{"player_frames":0,"own_render_scale_percent":80}', encoding="utf-8")
        return path

    def prepare(self, mode):
        check = checks.PlayerCheck(mode)
        check.prepare(self.root / "20261227-010204", self.new, self.old)
        return check


class Picture(unittest.TestCase):
    def offered(self, mode, updates, during=None, *, yaw=(35, 5, -25, -55, -25, 5, 35)):
        check, seen = checks.PlayerCheck("picture-" + mode), mock.Mock()
        one = mode == "one"
        def row(n):
            return dict(picture_form="one_eye" if one else "whole", state="eyes", first_person=True, faults=0,
                        own_frames=True, pairs=60 * n, eye_percent=80, display_period_ns=11111111,
                        sample_tick_ms=n * 2000, eye_width=1792, eye_height=2016, own_middles=180 * n,
                        own_middle='made: ' + ('what each eye is shown' if one else 'the whole eye') + ', 2688 x 3024',
                        one_eye=one, one_eye_single=60 * n if one else 0, one_eye_both=3 if one else 0,
                        views_sent=1 if one else 2, two_view_pairs=3 if one else 60 * n,
                        one_eye_made=60 * n if one else 0, one_eye_skipped=0,
                        picture_whole={"asked": True, "on": True, "refused": False, "begun": 2, "ended_full": 0})
        seen.until.side_effect = lambda _, condition, seconds: condition()
        seen.simulated.side_effect = [dict(head=dict(ypr=[v, 0, 0], valid=True)) for v in yaw]
        views = [row(n) for n in range(1, 9)]
        views[4].update(during or {})
        views[-1].update(updates)
        with mock.patch.object(check, "sample", side_effect=views):
            check.picture(seen)
        return [call.args[0] for call in seen.expect.call_args_list if not call.args[1]]

    def test_the_requested_name_does_not_prove_the_whole_resolution_pass(self):
        self.assertFalse(self.offered("whole", {}))
        refused = {"asked": True, "on": False, "refused": True}
        for value in (refused, None, {}):
            self.assertTrue(self.offered("whole", {"picture_whole": value}))

    def test_the_selected_name_alone_cannot_hide_a_fallback_or_restart_in_a_turn(self):
        live = dict(asked=True, on=True, refused=False, begun=2, ended_full=0)
        for mode in ("one", "whole"):
            for change in ({"picture_whole": {**live, "on": False}}, {"picture_whole": {**live, "begun": 3}},
                           {"picture_whole": {**live, "ended_full": 1}}, {"own_middle": "waiting"},
                           {"own_middle": "made: what each eye is shown, 1792 x 2016"}, {"eye_width": 0},
                           {"eye_percent": 100}, {"picture_form": "today"}, {"sample_tick_ms": 6_000}):
                self.assertTrue(self.offered(mode, {}, change), (mode, change))
        self.assertTrue(self.offered("one", {}, {"one_eye": False}))

    def test_count_the_submitted_views_in_every_interval_even_when_the_profile_never_changes(self):
        for mode, submitted, counter in (("one", 1, "one_eye_single"), ("whole", 2, "two_view_pairs")):
            for change in ({"views_sent": 3 - submitted}, {"views_sent": None}, {"views_sent": True},
                           {counter: 0}, {"two_view_pairs": None}, {counter: -1}, {counter: 279}):
                with self.subTest(mode=mode, change=change):
                    self.assertTrue(self.offered(mode, {}, change))
        # A two-view submission can bypass the reason counters during a camera change.
        self.assertTrue(self.offered("one", {"two_view_pairs": 4}))
        self.assertTrue(self.offered("one", {}, {"two_view_pairs": 4}))

    def test_each_measured_leg_follows_the_requested_direction_and_span(self):
        for mode in ("whole", "one"):
            self.assertFalse(self.offered(mode, {}, yaw=(35, .33, -31.5, -55, -19.83, 12, 35)))
            for yaw in ((35, -10, 5, -40, -10, 15, 35),  # changes direction before the first leg ends
                        (35, 65, 95, 125, 95, 65, 35),  # opposite to both commands
                        (35, 10, -20, -40, -20, 0, 22),  # only 62 degrees on the return
                        (35, -5, -45, -85, -45, -5, 35)):  # 120 degrees per leg
                with self.subTest(mode=mode, yaw=yaw):
                    self.assertTrue(self.offered(mode, {}, yaw=yaw))

    def test_reconstruction_must_keep_up_with_every_interval_of_the_turn(self):
        # The fourth observed sample normally reads 300. A reset or a shortfall can disappear in the total.
        for value in (None, True, 0, 296, 304):
            with self.subTest(value=value):
                self.assertTrue(self.offered("one", {}, {"one_eye_made": value}))
        self.assertFalse(self.offered("one", {}, {"one_eye_made": 299}))
        self.assertFalse(self.offered("whole", {}))

    def test_count_only_the_steady_part_and_reject_a_mode_or_scale_change(self):
        self.assertFalse(self.offered("one", {}))
        for change in ({"eye_percent": 70}, {"one_eye_both": 4}, {"one_eye_skipped": 2}, {"own_frames": False}):
            self.assertTrue(self.offered("one", change), change)


class Copy(Fixture):
    def test_each_saved_picture_is_checked_from_the_next_private_opening(self):
        for name, picture in (("one", 2), ("whole", 1)):
            with self.subTest(name):
                check = self.prepare("picture-" + name)
                self.assertEqual(json.loads(check.fit.read_bytes())["player_picture"], picture)
                self.assertEqual((self.new / "record-next").read_bytes(), b"1")
                self.assertNotIn("player_picture", json.loads((self.old / "fit.json").read_bytes()))
                self.assertFalse((self.new / "player-measure-request.txt").exists())

    def test_measure_arms_before_opening_in_only_this_copy(self):
        with mock.patch.object(checks, "ticket", return_value="10 20 30"):
            check = self.prepare("measure-panel")
        self.assertEqual((self.new / "player-measure-request.txt").read_bytes(), b"10 20 30")
        self.assertEqual((self.new / "player-measure-page.txt").read_bytes(), b"10 20 30 30")
        self.assertFalse((self.old / "player-measure-page.txt").exists())
        self.assertEqual((self.new / "record-next").read_bytes(), b"1")
        self.assertFalse((self.old / "record-next").exists())
        self.assertEqual(json.loads(check.fit.read_bytes())["own_render_scale_percent"], 90)
        self.assertEqual(json.loads((self.old / "fit.json").read_bytes())["own_render_scale_percent"], 80)

    def test_page_pulses_before_and_after_claim_only_for_its_own_ticket(self):
        with mock.patch.object(checks, "ticket", side_effect=("10 20 30", "10 20 5030", "10 20 10030", "10 20 15030")):
            check = self.prepare("measure-panel")
            origin = check.page_at
            check.pulse(origin + 4)
            self.assertEqual(check.page.read_bytes(), b"10 20 30 30")
            check.pulse(origin + 5)
            self.assertEqual(check.page.read_bytes(), b"10 20 30 5030")
            check.pending.rename(check.active)
            check.pulse(origin + 10)
            self.assertEqual(check.page.read_bytes(), b"10 20 30 10030")
            check.active.write_bytes(b"10 20 51")
            check.pulse(origin + 15)
            self.assertEqual(check.page.read_bytes(), b"10 20 30 10030")
            self.assertFalse(check.page_live)

    def test_a_late_page_cannot_resume_after_the_host_timeout(self):
        with mock.patch.object(checks, "ticket", side_effect=("10 20 30", "10 20 15030")):
            check = self.prepare("measure-page")
            with self.assertRaisesRegex(machine.Failed, "stale"):
                check.pulse(check.page_at + 15)
            self.assertEqual(check.page.read_bytes(), b"10 20 30 30")

    def test_a_prior_measurement_fit_is_not_rewritten_before_reopening(self):
        saved = b'{"own_render_scale_percent":90, "render_scale_percent":90, "player_frames":0}\n'
        for home in self.old, self.new:
            (home / "fit.json").write_bytes(saved)
        with mock.patch.object(checks, "ticket", return_value="10 20 30"):
            check = self.prepare("measure-complete")
        self.assertEqual((self.new / "fit.json").read_bytes(), saved)
        self.assertTrue(check.evidence["reused_scale"])

    def test_record_again_copies_only_persistent_history_and_keeps_hashes(self):
        recording = self.old / OLD
        recording.write_bytes(b'{"sample_tick_ms":2}\n')
        (self.old / "record-next").write_bytes(b"2")
        (self.old / "do-not-copy.json").write_bytes(b"private unrelated data")
        check = self.prepare("record-again")
        self.assertEqual({file.name for file in self.new.iterdir()}, {"fit.json", OLD, "record-next"})
        self.assertEqual(check.prior, {OLD: saves.digest(recording)})
        self.assertFalse(check.sample(), "a cloned row is not evidence of the new session")
        (self.new / NEW).write_bytes(b'{"sample_tick_ms":3,"tracked_controllers":2}\n{"truncated":')
        self.assertEqual(check.sample()["sample_tick_ms"], 3)
        seen = mock.Mock(run=self.root / "20261227-010204")
        seen.child.returncode = 0
        check.finish(seen, "exited after close request")
        check.write_evidence(seen)
        proof = json.loads((seen.run / "player-check.json").read_bytes())
        self.assertEqual(proof["new_parts"], 1)
        self.assertTrue(proof["old_parts_unchanged"])
        self.assertNotIn(OLD, json.dumps(proof))

    def test_record_off_and_on_use_distinct_requests(self):
        self.prepare("record-off")
        self.assertFalse((self.new / "record-next").exists())
        self.prepare("record-on")
        self.assertEqual((self.new / "record-next").read_bytes(), b"2")
        with self.assertRaisesRegex(machine.Failed, "unused copy"):
            self.prepare("record-off")

    def test_panel_requires_the_latest_bounded_review(self):
        path = self.new / "answer"
        for command, expected in (("2 click", None), ("3 click", ("click", ())), ("3 up 4", ("up", (4,))),
                                  ("3 aim -20 30", ("aim", (-20.0, 30.0)))):
            path.write_text(command, encoding="ascii")
            self.assertEqual(checks.panel_answer(path, 3), expected)
        for malicious in ("3 click 10", "3 down 5", "3 aim 85 0", "3 aim nan 0", "3 menu", "3 btn y press"):
            path.write_text(malicious, encoding="ascii")
            with self.assertRaises(machine.Failed):
                checks.panel_answer(path, 3)


class Intervals(unittest.TestCase):
    def test_only_complete_comparable_intervals_count(self):
        text = "\n".join(f"[2026-12-27 08:{minute:02}:00.000] generated frames: pairs {pairs}, made {made}, plain {plain}"
                         for minute, pairs, made, plain in [(0, 0, 0, 0), (1, 1800, 3600, 1800)])
        text += "\n[2026-12-27 08:01:30.000] generated frames: pairs 2700, made 5400, plain 2700"
        text += "\n[2026-12-27 08:02:00.000] generated frames: pairs 3600, made 7200, plain 3600"
        intervals = checks.frame_intervals(text)
        self.assertEqual(len(intervals), 2)
        self.assertTrue(all(row["pairs_per_second"] == 30 and row["made_per_pair"] == 2 for row in intervals))

    def test_display_must_have_been_90_hz_throughout(self):
        self.assertTrue(checks.period_is_90("[a] display Hz 90\n[a] display Hz 90\n"))
        self.assertFalse(checks.period_is_90("[a] display Hz 90\n[a] display Hz 72\n"))
        self.assertFalse(checks.period_is_90("no display line"))


class Measure(Fixture):
    def simulate(self, mode, stop_reason="page-closed"):
        with mock.patch.object(checks, "ticket", return_value="10 20 30"), mock.patch.object(checks.time, "monotonic", return_value=0):
            check = self.prepare(mode)
        (self.new / "player-measure-request.txt").rename(self.new / "player-measure-active.txt")
        sim = mock.Mock()
        sim.now, sim.panel, sim.expired = 0, False, False

        def tick():
            return int(sim.now * 1000) + 30

        def sample():
            base = 90 if sim.panel or sim.expired or sim.now < 30 or sim.now >= 170 else checks.VISITS[int((sim.now - 30) // 35)]
            return {"sample_tick_ms": tick(), "state": "eyes", "panel": sim.panel, "first_person": True, "pairs": int(sim.now * 30),
                    "eye_percent": base, "render_scale_percent": 90}

        def outcome(path):
            if sim.panel:
                return {"phase": "stopped", "why": "view-changed"}
            if tick() - int(check.page.read_bytes().split()[-1]) >= 15_000:
                sim.expired = True
                check.active.unlink(missing_ok=True)
                return {"phase": "stopped", "why": stop_reason}
            if sim.now >= 170:
                return {"phase": "complete", "simulator": True, "result": {"scale": 0, "triple72": False}}
            return {"phase": "measuring" if sim.now >= 30 else "warming", "seconds": int(sim.now)}

        def until(label, condition, seconds):
            end = sim.now + seconds
            while sim.now <= end:
                check.pulse(sim.now)
                if found := condition():
                    return found
                sim.now += .5
            self.fail(label)

        def button(*words):
            sim.panel = words[0] == "btn menu press 140"
            sim.now += 1

        sim.until.side_effect, sim.sim.side_effect = until, button
        with mock.patch.object(checks, "observation", side_effect=outcome), mock.patch.object(check, "sample", side_effect=sample), \
                mock.patch.object(checks, "ticket", side_effect=lambda: f"10 20 {tick()}"):
            check.measure(sim)
        return check.evidence, sim

    def test_complete_requires_the_four_native_visits_and_no_simulator_recommendation(self):
        evidence, seen = self.simulate("measure-complete")
        self.assertEqual(list(evidence["observed_visits"].values()), [80, 100, 100, 80])
        self.assertEqual(evidence["restore_in_memory"], 90)
        self.assertEqual(evidence["opened_at_percent"], 90)
        self.assertTrue(all(call.args[1] for call in seen.expect.call_args_list))

    def test_panel_returns_the_effective_scale(self):
        evidence, seen = self.simulate("measure-panel")
        self.assertEqual((evidence["interrupted_at_s"], evidence["before_interrupt_percent"], evidence["restore_in_memory"]), (70, 100, 90))
        self.assertEqual([call.args[0] for call in seen.sim.call_args_list], ["btn menu press 140", "btn b press 180"])

    def test_close_returns_to_the_runner_without_entering_a_menu(self):
        evidence, seen = self.simulate("measure-close")
        self.assertEqual(evidence["before_interrupt_percent"], 100)
        seen.sim.assert_not_called()

    def test_page_loss_keeps_both_eyes_up_and_restores_the_effective_scale_without_a_menu(self):
        evidence, seen = self.simulate("measure-page")
        self.assertEqual((evidence["interrupted_at_s"], evidence["before_interrupt_percent"], evidence["restore_in_memory"]), (70, 100, 90))
        self.assertEqual(evidence["page_signals"], 15)
        self.assertEqual(evidence["restored_after_last_signal_ms"], 15_000)
        self.assertEqual(evidence["ended"], {"phase": "stopped", "why": "page-closed"})
        self.assertTrue(all(call.args[1] for call in seen.expect.call_args_list))
        seen.sim.assert_not_called()

    def test_manual_cancellation_is_not_proof_of_a_lost_page(self):
        with self.assertRaisesRegex(machine.Failed, "did not stop because the page expired"):
            self.simulate("measure-page", "cancelled")


if __name__ == "__main__":
    unittest.main()
