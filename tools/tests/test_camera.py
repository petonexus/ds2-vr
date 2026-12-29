import signal
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import game
from commands import game as command


class Camera(unittest.TestCase):
    def setUp(self):
        self.enabled, self.ready, self.frames, self.version = 0, True, 12, 1
        self.clock = 0.0
        self.advance_frames = True
        self.fail_restore = False
        self.writes = []
        self.replies = []
        self.delay = lambda words: 0

    def talk(self, words, pid, *, patience=5, before_write=None):
        if before_write is not None:
            before_write()
        self.assertEqual(pid, 42)
        self.replies.append((words, patience, self.clock))
        delay = self.delay(words)
        self.clock += min(delay, patience)
        if delay > patience:
            raise game.NoGame("timed out waiting for the game reply")
        if words == ["status"]:
            self.frames += self.advance_frames
            return dict(ok=True, running=True, frames=self.frames, version=self.version)
        self.assertEqual(words[:2], ["call", "camera"])
        if not self.ready:
            return dict(ok=False, why="service unavailable")
        if self.fail_restore and words[2:] == ["0", "0"]:
            return dict(ok=False, why="off refused")
        if len(words) > 2:
            self.enabled = int(words[2])
            self.writes.append(self.enabled)
        return dict(ok=True, value=self.enabled)

    def trial(self, duration="1", on_tick=None, **options):
        def sleep(delay):
            self.clock += delay
            if on_tick:
                on_tick(delay)

        with mock.patch.object(game, "choose", return_value=42), mock.patch.object(game, "ask", self.talk), \
                mock.patch.object(command.time, "monotonic", side_effect=lambda: self.clock), \
                mock.patch.object(command.time, "sleep", side_effect=sleep):
            return command.camera(None, duration, **options)

    def test_readbacks_span_frames_and_restore(self):
        result = self.trial()
        self.assertTrue(result["ok"] and result["restored"])
        self.assertEqual(result["samples"], 4)
        self.assertGreater(result["frames"], 0)
        self.assertEqual(self.writes, [1, 0])
        samples = [row for row in result["trace"] if row["phase"] == "sample"]
        self.assertEqual([row["ms"] for row in samples], [250, 500, 750, 1000])
        self.assertEqual([row["flag"] for row in samples], [1, 1, 1, 1])
        self.assertEqual([row["version"] for row in samples], [1, 1, 1, 1])
        frames = [row["frames"] for row in samples]
        self.assertEqual(frames, sorted(set(frames)))

    def test_no_write_when_unavailable_enabled_or_bad_duration(self):
        for duration in ("nan", "-1", "0", "11", "bad"):
            self.assertFalse(self.trial(duration)["ok"])
        self.ready = False
        self.assertFalse(self.trial()["ok"])
        self.ready, self.enabled = True, 1
        self.assertFalse(self.trial()["ok"])
        self.assertEqual(self.writes, [])

    def test_lost_flag_is_not_forced_back_on(self):
        result = self.trial(on_tick=lambda _: setattr(self, "enabled", 0))
        self.assertFalse(result["ok"])
        self.assertTrue(result["restored"])
        self.assertEqual(self.writes.count(1), 1)

    def test_no_progress_or_changed_mod_is_not_a_pass(self):
        for field, value in (("frames", 12), ("version", 2)):
            result = self.trial(on_tick=lambda _: setattr(self, field, value))
            self.assertFalse(result["ok"])
            self.assertEqual(self.enabled, 0)

    def test_stall_after_one_sample_cannot_pass(self):
        def stall(_):
            self.frames = 13
        self.assertFalse(self.trial(on_tick=stall)["ok"])
        self.assertEqual(self.writes, [1, 0])

    def test_lost_service_reports_unconfirmed_cleanup(self):
        result = self.trial(on_tick=lambda _: setattr(self, "ready", False))
        self.assertFalse(result["ok"] or result["restored"])
        self.assertIn("restore", result["why"])

    def test_lost_flag_and_failed_restore_report_both_problems(self):
        def lose_flag(_):
            self.enabled = 0
            self.fail_restore = True

        result = self.trial(on_tick=lose_flag)
        self.assertFalse(result["ok"] or result["restored"])
        self.assertIn("camera did not stay on", result["why"])
        self.assertIn("off refused", result["why"])

    def test_interruption_still_clears_the_flag(self):
        def interrupt(_):
            raise KeyboardInterrupt

        with self.assertRaises(KeyboardInterrupt):
            self.trial(on_tick=interrupt)
        self.assertEqual(self.writes, [1, 0])

    def test_capture_brackets_the_trial_and_skips_elapsed_ticks(self):
        captures = []

        def capture(phase):
            captures.append((phase, self.enabled, self.clock, self.frames))
            if phase == "during":
                self.clock += 0.6

        result = self.trial(capture=capture)
        self.assertTrue(result["ok"] and result["restored"], result)
        self.assertEqual(self.writes, [1, 0])
        self.assertEqual([entry[:2] for entry in captures], [("before", 0), ("during", 1), ("after", 0)])
        self.assertTrue(result["during_confirmed"])
        self.assertEqual(captures[1][2], 0.5)
        self.assertGreater(captures[2][3], captures[1][3])
        self.assertEqual(result["samples"], 2)
        samples = [row for row in result["trace"] if row["phase"] == "sample"]
        self.assertEqual([row["ms"] for row in samples], [250, 500])
        events = [(row["phase"], row["event"], row["ms"]) for row in result["trace"]
                  if row.get("event") in ("capture_start", "capture_end")]
        self.assertEqual([entry[:2] for entry in events],
                         [(phase, event) for phase in ("before", "during", "after")
                          for event in ("capture_start", "capture_end")])
        self.assertEqual([entry[2] for entry in events[2:4]], [500, 1100])

    def test_interrupt_during_cleanup_is_reported_after_off(self):
        stop = self.talk
        def interrupt(words, pid, **kwargs):
            if words[:3] == ["call", "camera", "0"]:
                signal.raise_signal(signal.SIGINT)
            return stop(words, pid, **kwargs)
        with mock.patch.object(self, "talk", interrupt), self.assertRaises(KeyboardInterrupt) as interrupted:
            self.trial()
        self.assertEqual(self.writes, [1, 0])
        self.assertTrue(interrupted.exception.camera_result["restored"])
        self.assertFalse(interrupted.exception.camera_result["ok"])

    def test_malformed_status_cannot_lose_the_recovery_result(self):
        talk = self.talk
        def incomplete(words, pid, **options):
            if words == ["status"] and self.enabled:
                return {"ok": True}
            return talk(words, pid, **options)
        with mock.patch.object(self, "talk", incomplete):
            result = self.trial()
        self.assertFalse(result["ok"])
        self.assertTrue(result["restored"])
        self.assertIn("status", result["why"])

    def test_before_capture_cannot_bypass_prechecks(self):
        capture = mock.Mock()
        self.enabled = 1
        self.assertFalse(self.trial(capture=capture)["ok"])
        capture.assert_not_called()
        self.assertEqual(self.writes, [])

    def test_changed_state_during_before_capture_blocks_enable(self):
        for field, value in (("enabled", 1), ("version", 2)):
            with self.subTest(field=field):
                self.enabled, self.version = 0, 1
                capture = mock.Mock(side_effect=lambda _: setattr(self, field, value))
                result = self.trial(capture=capture)
                self.assertFalse(result["ok"], result)
                capture.assert_called_once_with("before")
                self.assertEqual(self.writes, [])

    def test_capture_failure_reports_phase_and_restores_after_enable(self):
        for failure in ("before", "during", "after"):
            with self.subTest(failure=failure):
                self.writes.clear()

                def capture(phase):
                    if phase == failure:
                        raise game.NoGame("capture unavailable")

                result = self.trial(capture=capture)
                self.assertFalse(result["ok"], result)
                self.assertIn(failure, result["why"])
                self.assertIn("capture unavailable", result["why"])
                self.assertEqual(self.writes, [] if failure == "before" else [1, 0])
                if failure != "before":
                    self.assertTrue(result["restored"])

    def test_during_capture_rechecks_the_flag_and_mod(self):
        for field, value in (("enabled", 0), ("version", 2)):
            with self.subTest(field=field):
                self.enabled, self.version = 0, 1
                self.writes.clear()

                def capture(phase):
                    if phase == "during":
                        setattr(self, field, value)

                result = self.trial(capture=capture)
                self.assertFalse(result["ok"], result)
                self.assertTrue(result["restored"])
                self.assertEqual(self.writes, [1, 0])

    def test_during_capture_interruption_restores_the_flag(self):
        def capture(phase):
            if phase == "during":
                raise KeyboardInterrupt

        with self.assertRaises(KeyboardInterrupt) as interrupted:
            self.trial(capture=capture)
        self.assertEqual(self.writes, [1, 0])
        result = interrupted.exception.camera_result
        self.assertFalse(result["ok"])
        self.assertTrue(result["restored"])
        self.assertEqual(result["samples"], 2)

    def test_frame_count_cannot_regress_from_the_during_readback(self):
        last_frame = 0

        def capture(phase):
            nonlocal last_frame
            if phase == "during":
                self.frames += 12
                last_frame = self.frames

        def on_tick(_):
            if last_frame and self.clock < 1:
                self.frames = last_frame - 1

        result = self.trial(capture=capture, on_tick=on_tick)
        self.assertFalse(result["ok"], result)
        self.assertTrue(result["restored"])
        self.assertEqual(result["samples"], 2)

    def test_frozen_before_capture_does_not_enable_the_camera(self):
        result = self.trial(capture=lambda _: setattr(self, "advance_frames", False))
        self.assertFalse(result["ok"])
        self.assertEqual(self.writes, [])

    def test_sleep_overrun_does_not_generate_back_to_back_samples(self):
        def late(_):
            if self.clock <= 0.25:
                self.clock += 0.35
        result = self.trial(on_tick=late)
        self.assertTrue(result["ok"])
        self.assertEqual([row["ms"] for row in result["trace"] if row["phase"] == "sample"], [600, 750, 1000])

    def test_overslept_trial_cannot_pass_on_duplicate_late_samples(self):
        def late(_):
            self.clock += 2
        result = self.trial(on_tick=late)
        self.assertFalse(result["ok"])
        self.assertTrue(result["restored"])
        self.assertEqual(self.writes, [1, 0])

    def test_capture_overrun_restores_without_late_samples(self):
        def capture(phase):
            if phase == "during":
                self.clock += 2

        result = self.trial(capture=capture)
        self.assertFalse(result["ok"], result)
        self.assertTrue(result["restored"])
        self.assertEqual(result["samples"], 2)
        self.assertEqual(self.writes, [1, 0])

    def test_during_readback_cannot_return_success_after_deadline(self):
        def capture(phase):
            if phase == "during":
                self.clock += 0.6

        self.delay = lambda words: 2 if self.enabled and self.clock >= 1.1 and len(words) == 2 else 0
        result = self.trial(capture=capture)
        self.assertFalse(result["ok"], result)
        self.assertTrue(result["restored"], result)
        self.assertEqual(self.writes, [1, 0])
        off = next(row for row in result["trace"] if row["phase"] == "restore")
        self.assertLessEqual(off["ms"], 1250)
        self.assertNotIn("during_confirmed", result)

    def test_successful_reply_after_deadline_is_rejected_before_next_read(self):
        reply = self.talk

        def late_reply(words, pid, **options):
            answer = reply(words, pid, **options)
            if words == ["call", "camera"] and self.enabled:
                self.clock += 1.1
            return answer

        with mock.patch.object(self, "talk", late_reply):
            result = self.trial()
        self.assertFalse(result["ok"], result)
        self.assertIn("reply exceeded the trial deadline", result["why"])
        self.assertTrue(result["restored"])
        self.assertFalse(any(words == ["status"] and at > 1.25 for words, _, at in self.replies))

    def test_readbacks_share_remaining_time_and_restore_without_that_deadline(self):
        def delay(words):
            if not self.enabled:
                return 0
            if words == ["status"]:
                return 4.5 if self.clock >= 0.5 else 0.01
            if words == ["call", "camera"]:
                return 0.05
            return 0

        self.delay = delay
        result = self.trial()
        self.assertFalse(result["ok"], result)
        self.assertIn("timed out", result["why"])
        self.assertTrue(result["restored"])
        late_status = next(call for call in self.replies if call[0] == ["status"] and call[2] >= 0.5)
        self.assertAlmostEqual(late_status[1], 1.25 - late_status[2])
        self.assertIn((["call", "camera", "0", "0"], 5, 1.25), self.replies)

    def test_guard_refusal_before_enabling_never_writes(self):
        guard = mock.Mock(side_effect=game.NoGame("session ended"))
        result = self.trial(guard=guard)
        self.assertFalse(result["ok"])
        self.assertEqual(result["why"], "session ended")
        self.assertEqual(self.writes, [])
        guard.assert_called_once_with()

    def test_guard_failure_during_sampling_and_restore_failure_are_preserved(self):
        allowed = []

        def guard():
            allowed.append(self.enabled)
            if self.enabled:
                self.fail_restore = True
                raise game.NoGame("session ended")

        result = self.trial(guard=guard)
        self.assertFalse(result["ok"] or result["restored"], result)
        self.assertEqual(allowed, [0, 1])
        self.assertIn("session ended", result["why"])
        self.assertIn("off refused", result["why"])
        self.assertTrue(any(words == ["call", "camera", "0", "0"] for words, _, _ in self.replies))

    def test_after_capture_requires_frames_after_restore(self):
        phases = []

        def on_tick(_):
            if self.writes == [1, 0]:
                self.advance_frames = False

        result = self.trial(capture=phases.append, on_tick=on_tick)
        self.assertFalse(result["ok"], result)
        self.assertTrue(result["restored"])
        self.assertEqual(phases, ["before", "during"])
