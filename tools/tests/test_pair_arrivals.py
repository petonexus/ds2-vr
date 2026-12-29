import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import pair_arrivals


def status(last, rows, threads=None):
    return {"pair_load": {"last_pair": last, "last_pairs": rows}, "threads": threads, "display_period_ns": 11111111}


# Cameras 33.3, 35 and 44 ms apart, shown 3, 3 and 4 refreshes after each other.
ROWS = [[0, 17000, 40000, 90000], [33333, 17000, 41000, 90000], [35000, 17000, 39000, 88333], [44000, 18000, 42000, 88777]]


class PairArrivals(unittest.TestCase):
    def test_statuses_that_overlap_join_without_a_gap_or_a_double(self):
        pairs = pair_arrivals.join([status(12, ROWS[:3]), status(13, [[0, *ROWS[1][1:]], *ROWS[2:]])])
        self.assertEqual([p.number for p in pairs], [10, 11, 12, 13])
        self.assertEqual([p.since for p in pairs], [None, 33333, 35000, 44000])

    def test_a_pair_after_a_gap_has_no_time_since_the_last(self):
        pairs = pair_arrivals.join([status(2, ROWS[:2]), status(6, ROWS[2:])])
        self.assertEqual([(p.number, p.since) for p in pairs], [(1, None), (2, 33333), (5, None), (6, 44000)])

    def test_a_pair_that_was_not_shown_yet_is_filled_in_later(self):
        early = [ROWS[0], [33333, 17000, 0, 0]]
        self.assertEqual(pair_arrivals.join([status(2, early), status(2, ROWS[:2])])[1].seen, 90000)

    def test_refreshes_between_the_pairs(self):
        self.assertEqual(pair_arrivals.refreshes(pair_arrivals.join([status(4, ROWS)]), 1000 / 90), {3: 2, 4: 1})
        apart = pair_arrivals.join([status(2, ROWS[:2]), status(6, ROWS[2:])])
        self.assertEqual(pair_arrivals.refreshes(apart, 1000 / 90), {3: 1, 4: 1})  # nothing across the gap

    def test_a_pair_that_the_headset_never_took_is_lost(self):
        rows = [ROWS[0], [33333, 17000, 0, 0], ROWS[2], ROWS[3], [35000, 17000, 0, 0]]  # the last one may still come
        self.assertEqual(pair_arrivals.lost(pair_arrivals.join([status(5, rows)])), 1)
        self.assertEqual(pair_arrivals.lost(pair_arrivals.join([status(4, ROWS)])), 0)

    def test_the_busiest_thread_comes_first_and_one_reading_counts_once(self):
        a = {"busiest": [[1, "camera Main", 60.0], [2, "Render", 90.0]]}
        b = {"busiest": [[1, "camera Main", 70.0], [2, "Render", 100.0]]}
        self.assertEqual(pair_arrivals.busiest([status(0, [], t) for t in (a, a, b)]), [(95.0, "Render"), (65.0, "camera Main")])

    def test_a_session_without_pairs_says_so_quietly(self):
        self.assertEqual(pair_arrivals.summary([status(0, [])])["pairs"], 0)


if __name__ == "__main__":
    unittest.main()
