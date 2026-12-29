"""The reader of the motion log, on files made here with the layout of src/xr/motion_log.h."""
import contextlib
import io
import math
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import motion_log as log
import stage as stages
from fake_player import multiply, rotate, turned

START, HZ = 1_798_000_000.0, 10_000_000
TRACKED = 0b1100100000 | 0b110000000000  # active, grip and aim valid and tracked


def quat(yaw):
    return 0, math.sin(math.radians(yaw) / 2), 0, math.cos(math.radians(yaw) / 2)


def header(size=256, version=1):
    return struct.pack("<8s4I3qQ72x", b"DS2MOVE", version, 128, size, 7, int(START * 1e9), 5_000_000, HZ, 1000)


def record(n, *, head=(0, 0, 0), yaw=0, left=(-.2, -.6, -.3), right=(.2, -.6, -.3), trigger=0, buttons=0, state=3, gun=0, marks=()):
    marks = [*marks, *[(0, 0, 0, 0)] * (4 - len(marks))]
    hand = lambda at, pull: (*at, *quat(yaw), *at, *quat(yaw), pull, 0, 0, 0)
    return struct.pack("<2I2qQ7ff18f18f4I16B4I", n, 15, 10 ** 9 + n * 11_111_111, 5_000_000 + n * HZ // 100, 1000 + n * 10,
                       *head, *quat(yaw), 0, *hand(left, 0), *hand(right, trigger), TRACKED | TRACKED << 12 | 1 << 31 | buttons,
                       state, gun, 2 | 1 << 8, *[b for mark in marks for b in mark], 0, 0, 0, 0)


class MotionLogTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.run_folder = Path(folder.name)

    def write(self, *records, name="motion-1.bin", **how):
        path = self.run_folder / name
        path.write_bytes(header(**how) + b"".join(records))
        return path

    def test_the_layout_is_the_one_of_the_mod(self):
        source = (Path(__file__).resolve().parents[2] / "src/xr/motion_log.h").read_text(encoding="utf-8")
        self.assertIn(f"sizeof(Header) == {log.HEADER.size} && sizeof(Record) == {log.RECORD.size}", source)
        self.assertIn(f"kVersion = {log.VERSION};", source)

    def test_a_frame_comes_back_with_its_words(self):
        path = self.write(record(0), record(1, right=(.3, -.5, -.4), trigger=.75, buttons=1 << 12, state=1 | 16, gun=2048 | 128,
                                            marks=[(4, 2, 3, 0)]))
        frame = list(log.load(path))[1]
        self.assertAlmostEqual(frame.at, START + .01, places=4)
        self.assertEqual([round(v, 3) for v in frame.right.grip[:3]], [.3, -.5, -.4])
        self.assertEqual((frame.right.trigger, frame.left.trigger), (.75, 0))
        self.assertIn("primary", frame.right.flags)
        self.assertNotIn("primary", frame.left.flags)
        self.assertIn("grip_tracked", frame.left.flags)
        self.assertEqual(frame.state, {"first_person", "armed"})
        self.assertEqual(frame.gun, {"firearm", "reload_request"})
        self.assertEqual((frame.uses, frame.focused), ((2, 1), True))
        self.assertEqual(frame.marks, [("reload", "refused", "other_weapon")])

    def test_a_cut_record_is_left_out_and_another_format_is_refused(self):
        self.assertEqual(len(list(log.load(self.write(record(0), record(1)[:100])))), 1)
        for how in ({"version": 2}, {"size": 248}):
            with self.assertRaises(ValueError):
                list(log.load(self.write(record(0), **how)))

    def test_a_file_without_a_header_does_not_hide_the_others(self):
        self.write(record(0), record(1))
        (self.run_folder / "motion-2.bin").write_bytes(b"")
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            log.main([str(self.run_folder)])
        self.assertIn("2 frames in", out.getvalue())

    def test_one_pulse_is_one_gesture_and_an_acceptance_outweighs_a_refusal(self):
        refused, accepted = (1, 2, 1, 0), (1, 1, 0, 0)
        frames = list(log.load(self.write(record(0, marks=[refused]), record(1, marks=[accepted]), record(2, marks=[accepted]),
                                          record(80, marks=[refused]))))
        self.assertEqual([row[1:] for row in log.strokes(frames)],
                         [("punch", "accepted", None), ("punch", "refused", "hands_not_free")])
        text = "\n".join(log.summary(frames, frames[0].at))
        self.assertIn("punch refused (hands_not_free): 1", text)
        self.assertIn("77 missing", text)

    def test_files_of_a_swapped_mod_follow_each_other(self):
        for n in (10, 2, 1):
            self.write(record(0), name=f"motion-{n}.bin")
        self.assertEqual([path.name for path in log.files(self.run_folder)], ["motion-1.bin", "motion-2.bin", "motion-10.bin"])

    def test_the_summary_of_a_stretch(self):
        self.write(*(record(n, marks=[(2, 1, 0, 0)] if n == 50 else []) for n in range(100)))
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            log.main([str(self.run_folder), "--from", ".4", "--to", ".6"])
        self.assertIn("recall accepted: 1", out.getvalue())
        self.assertIn("0.50 s  recall accepted", out.getvalue())

    def test_the_export_keeps_the_body_and_faces_the_simulator(self):
        """The headset's space starts anywhere: what must stay is where the hands are from the head, and the way they point."""
        head, hand, q = (2, .1, -5), (2.3, -.4, -5.2), multiply(quat(70), turned(0, -35, 20))
        frame = list(log.load(self.write(record(0, head=head, yaw=50))))[0]
        room = log.Room(frame.head)
        x, y, z, *way = room(frame.head)
        for got, want in zip((x, y, z, *way), (0, 1.7, 0, 0, 0, 0)):
            self.assertAlmostEqual(got, want, places=4)
        *at, yaw, pitch, roll = room((*hand, *q))
        for got, want in zip(at, rotate(turned(-50, 0), [h - o for h, o in zip(hand, head)])):
            self.assertAlmostEqual(got - (1.7 if got is at[1] else 0), want, places=5)
        for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1)):
            for got, want in zip(rotate(turned(yaw, pitch, roll), axis), rotate(turned(-50, 0), rotate(q, axis))):
                self.assertAlmostEqual(got, want, places=5)

    def test_the_aim_is_the_simulators_trim_of_the_grip(self):
        grip = multiply(quat(70), turned(0, -35, 20))
        hand = log.Hand((0, 0, 0, *grip), (0, 0, 0, *multiply(grip, turned(5, -40))), 0, 0, 0, 0, set())
        self.assertEqual(log.trim(hand), ("-40", "5"))

    def test_the_export_says_only_what_changed(self):
        path = self.write(record(0), record(1), record(2, trigger=.5, buttons=1 << 12), record(3, buttons=1 << 12))
        target = self.run_folder / "a.jsonl"
        with contextlib.redirect_stdout(io.StringIO()):
            log.main([str(path), "--export", str(target)])
        steps = log.exported(target)
        self.assertEqual([at for at, _ in steps], [0, .0111, .0222, .0333])
        self.assertIn("head pose 0.0000 1.7000 0.0000", steps[0][1][0].replace("-0.0000", "0.0000"))
        self.assertIn("hand l valid on", steps[0][1])
        self.assertEqual([lines for _, lines in steps[1:]], [[], ["trigger r 0.5000", "btn a down"], ["trigger r 0.0000"]])

    def test_a_replay_keeps_time_and_never_loses_a_button(self):
        steps = [(0, ["head pose 0"]), (.01, ["head pose 1"]), (.02, ["btn a down"]), (.03, ["head pose 3"]), (.04, ["btn a up"]),
                 (.05, ["head pose 5"])]
        for slow, wanted in ((0, [lines for _, lines in steps]),
                             (.035, [["head pose 0"], ["head pose 1", "btn a down"], ["head pose 3", "btn a up"], ["head pose 5"]])):
            clock, sent = [0.0], []
            stage = mock.create_autospec(stages.Stage, instance=True)
            stage.clock = lambda: clock[0]
            stage.pause.side_effect = lambda seconds: clock.__setitem__(0, clock[0] + seconds)

            def take(*lines):
                sent.append(list(lines))
                clock[0] += slow

            stage.sim.side_effect = stage.sim_sample.side_effect = take
            log.replay(stage, steps)
            self.assertEqual(sent, wanted)
            stage.sim.assert_called_once_with("head pose 5")


if __name__ == "__main__":
    unittest.main()
