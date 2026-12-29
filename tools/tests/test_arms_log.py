import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import arms_log


def status(at, tick, pair, poses, since):
    return {"at": at, "sample_tick_ms": tick, "arms_log": {"last": tick - 10, "pair": pair, "poses": poses},
            "pair_load": {"last_pair": pair, "last_pairs": [[gap, 1, 1, 1] for gap in since]}}


# The hand and the base stand; pair 12 is late, one eye comes back after it, and the base goes 20 mm aside for one pose.
STAND, ASIDE, GLOVE = [0, 400, 1500], [20, 400, 1500], [50, 400, 1400]
FIRST = status(100.0, 5000, 12, [[132, 2, 0, STAND, None, GLOVE], [99, 1, 0, STAND, None, GLOVE], [0, 0, 0, STAND, None, GLOVE]], [33000, 33000, 99000])
SECOND = status(100.1, 5100, 14, [[100, 2, 0, STAND, None, GLOVE], [33, 1, 1, ASIDE, None, GLOVE], [0, 0, 1, STAND, None, GLOVE]], [99000, 33000, 33000])


class ArmsLog(unittest.TestCase):
    def test_statuses_that_overlap_join_without_a_double(self):
        found = arms_log.poses([FIRST, SECOND])
        self.assertEqual([pose.pair for pose in found], [10, 11, 12, 13, 14])
        self.assertAlmostEqual(found[2].at, 99.99, 3)

    def test_it_names_the_late_pair_the_change_and_the_step_of_the_base(self):
        found = arms_log.events([FIRST, SECOND])
        self.assertEqual([what.split(":")[0] for _, what in found],
                         ["pair 12 came 99 ms after the one before", "one eye again", "the base went 20 mm", "the base went 20 mm"])
        self.assertLess(found[0][0], found[1][0])

    def test_a_session_from_before_says_so(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "headset.jsonl"
            path.write_text(json.dumps({"at": 1}) + "\n", encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, "before the log had the arms"): arms_log.main([folder])
            path.write_text("".join(json.dumps(row) + "\n" for row in (FIRST, SECOND)), encoding="utf-8")
            with contextlib.redirect_stdout(io.StringIO()) as said: arms_log.main([folder, "--from", "-1", "--all"])
            self.assertEqual(len(said.getvalue().splitlines()), 4 + 5)


if __name__ == "__main__":
    unittest.main()
