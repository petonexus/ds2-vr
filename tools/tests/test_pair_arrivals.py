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
    @staticmethod
    def displays(gaps, **kwargs):
        rows = [[us, 14000, 22000, 60000] for us in [0, *gaps]]
        return dict(status(len(rows), rows), pair_limit_hz=36, **kwargs)

    def test_a_single_125_ms_interval_does_not_mean_eight_new_pairs_in_a_second(self):
        trace = self.displays([125000] + [25000] * 35)
        report = pair_arrivals.summary([trace])
        self.assertEqual(report["first_shown_ms"]["max"], 125)
        self.assertEqual(report["pace"][0]["display_windows"],
                         dict(complete=1, fewest=36, after_pair=1, below_10=0, at_most_8=0, two_seconds_at_most_8_each=0))

    def test_count_first_displays_over_two_adjacent_seconds_including_the_right_edge(self):
        trace = self.displays([125000] * 16)
        windows = pair_arrivals.summary([trace])["pace"][0]["display_windows"]
        self.assertEqual(windows, dict(complete=9, fewest=8, after_pair=1, below_10=9, at_most_8=9,
                                       two_seconds_at_most_8_each=1))
        trace = self.displays([125000] * 8 + [100000] * 10)
        windows = pair_arrivals.summary([trace])["pace"][0]["display_windows"]
        self.assertEqual(windows["two_seconds_at_most_8_each"], 0)
        # Starts at 0, 125, 250 and 375 ms each see eight more pairs before the rate catches up.
        self.assertEqual((windows["at_most_8"], windows["below_10"]), (4, 8))

    def test_clock_breaks_a_menu_and_recording_holes_do_not_supply_a_second(self):
        a = self.displays([125000] * 5)
        b = self.displays([125000] * 11)
        for marker in ({"flat_or_fading": 1}, {"pair_path": {"xr_session_generation": 2}},
                       {"panel": True}, {"first_person": False}):
            with self.subTest(marker=marker):
                report = pair_arrivals.summary([a, b | marker])
                self.assertEqual(report["pace"][0]["display_windows"]["complete"], 0)
        b["pair_load"]["display_links"] = {"7": 0}
        windows = pair_arrivals.summary([b])["pace"][0]["display_windows"]
        self.assertEqual(windows["complete"], 0)
        self.assertIsNone(windows["fewest"])
        a2 = self.displays([125000] * 5)
        a2["pair_load"]["last_pair"] = 20
        self.assertEqual(pair_arrivals.summary([a, a2])["pace"][0]["display_windows"]["complete"], 0)

    def test_linked_skips_count_only_actual_first_displays_and_leave_a_partial_second_out(self):
        trace = self.displays([62500] * 17)
        for index in range(1, 18, 2):
            trace["pair_load"]["last_pairs"][index][3] = 0
        trace["pair_load"]["display_links"] = {str(i): i - 2 for i in range(3, 18, 2)}
        windows = pair_arrivals.summary([trace])["pace"][0]["display_windows"]
        self.assertEqual((windows["complete"], windows["fewest"]), (1, 8))
        self.assertEqual(pair_arrivals.summary([trace], after=1)["pace"][0]["display_windows"]["complete"], 0)

    def test_a_long_unbroken_pause_can_have_no_new_pairs_in_a_whole_second(self):
        trace = self.displays([125000] * 2 + [1000001] + [125000] * 3)
        windows = pair_arrivals.summary([trace])["pace"][0]["display_windows"]
        self.assertEqual((windows["complete"], windows["fewest"], windows["after_pair"]), (3, 0, 3))
        self.assertEqual(windows["two_seconds_at_most_8_each"], 0)

    def test_a_new_session_or_menu_never_supplies_a_second_adjacent_to_an_earlier_one(self):
        first = self.displays([125000] * 8)
        second = self.displays([125000] * 17, pair_path={"xr_session_generation": 2})
        for boundary in ([], [first | {"state": "screen"}]):
            windows = pair_arrivals.summary([first, *boundary, second])["pace"][0]["display_windows"]
            self.assertEqual((windows["complete"], windows["at_most_8"], windows["two_seconds_at_most_8_each"]), (2, 2, 0))

    def test_the_panel_can_open_and_close_without_a_new_camera(self):
        a, b = self.displays([125000] * 4), self.displays([125000] * 8)
        rows = [a, a | {"panel": True}, a, b]
        self.assertEqual(pair_arrivals.summary(rows)["pace"][0]["display_windows"]["complete"], 0)

    def test_a_new_pair_limit_cannot_hide_a_panel_at_the_previous_poll(self):
        before = self.displays([]) | {"pair_limit_hz": 0}
        closed = self.displays([125000] * 16)
        closed["pair_load"]["last_pair"] = 18
        later = self.displays([125000] * 25)
        for marker in ({"panel": True}, {"first_person": False}):
            with self.subTest(marker=marker):
                rows = [before | marker, closed]
                pace, = pair_arrivals.summary(rows)["pace"]
                self.assertEqual(pace["observed"], 16)  # the raw trace is still useful
                self.assertEqual(pace["display_windows"]["complete"], 0)
                windows = pair_arrivals.summary([*rows, later])["pace"][0]["display_windows"]
                self.assertEqual((windows["complete"], windows["after_pair"]), (1, 18))
        windows = pair_arrivals.summary([before, closed])["pace"][0]["display_windows"]
        self.assertEqual(windows["two_seconds_at_most_8_each"], 1)

    def test_a_panel_in_another_session_does_not_hide_a_real_slowdown(self):
        before = self.displays([], panel=True) | {"pair_limit_hz": 0}
        slow = self.displays([125000] * 16)
        slow["pair_load"]["last_pair"] = 18
        reopened = slow | {"pair_path": {"xr_session_generation": 2}}
        restarted = self.displays([125000] * 16)
        before_reset = self.displays([125000] * 20, panel=True) | {"pair_limit_hz": 0}
        for rows in ([before, reopened], [before_reset, restarted]):
            windows = pair_arrivals.summary(rows)["pace"][0]["display_windows"]
            self.assertEqual(windows["two_seconds_at_most_8_each"], 1)

    def test_a_gap_can_follow_a_jump_by_two_intervals_while_the_game_keeps_presenting(self):
        # Three unseen pairs. The linked interval spans 120 ms on the game's clock. Each Present is 30 ms apart.
        rows = [[30000, 14000, 40000, seen] for seen in (90000, 0, 0, 0, -10000, -12000, 83000, 290000)]
        raw = status(8, rows)
        raw["pair_load"]["display_links"] = {"5": 1}
        report = pair_arrivals.summary([raw])
        self.assertEqual((report["display_jumps"], report["skipped_pairs"]), (1, 3))
        self.assertEqual(report["worst_jumps"], [dict(before=1, after=5, skipped=3, peak_pair=7,
                                                     peak_ms=125, longest_present_ms=30)])
        self.assertEqual(report["lost"], 0)  # there was a completion for each of the unseen pairs
        self.assertEqual(pair_arrivals.summary([raw], after=1)["display_jumps"], 0)
        del raw["pair_load"]["display_links"]
        self.assertEqual(pair_arrivals.summary([raw])["worst_jumps"], [])

    def test_a_second_jump_or_a_menu_closes_the_first_observation(self):
        rows = [[30000, 14000, 40000, seen] for seen in (90000, 0, 60000, 0, 120000, 300000)]
        raw = status(6, rows)
        raw["pair_load"]["display_links"] = {"3": 1, "5": 3, "6": 0}
        report = pair_arrivals.summary([raw])
        self.assertEqual((report["display_jumps"], report["skipped_pairs"]), (2, 2))
        self.assertEqual([jump["peak_ms"] for jump in report["worst_jumps"]], [120, 30])
        rows[3][1] = 0  # no time recorded for this Present
        another = pair_arrivals.summary([raw])["worst_jumps"]
        self.assertIsNone(another[0]["longest_present_ms"])
        self.assertEqual(another[1]["longest_present_ms"], 30)

    def test_counts_include_every_jump_but_the_list_keeps_only_the_sixteen_longest(self):
        rows = [[30000, 14000, 40000, 0 if i % 2 else 90000] for i in range(43)]
        raw = status(len(rows), rows)
        raw["pair_load"]["display_links"] = {str(i): i - 2 for i in range(3, 44, 2)}
        result = pair_arrivals.summary([raw])
        self.assertEqual((result["display_jumps"], result["skipped_pairs"], len(result["worst_jumps"])), (21, 21, 16))

    def test_the_same_active_scale_with_a_new_pico_limit_breaks_a_comparison(self):
        def row(n, cap):
            return dict(status(n, ROWS[:n]), state="eyes", frames=n*3, pairs=n,
                        eye_percent=60, pico_limit_percent=cap)
        report = pair_arrivals.portion([(0, row(2, 0), 2), (1, row(4, 60), 4)])
        self.assertEqual(report["interruptions"], ["pico_limit_percent"])
        self.assertIsNone(report["pairs_hz"])

    def test_a_flat_detour_between_two_stereo_observations_keeps_its_pause_out_of_the_steady_rate(self):
        cells = [[us, 12000, 22000, 52000] for us in (0, 33333, 33333, 838000, 33333, 33333, 33333)]

        def capture(n, **changes):
            return dict(status(n, cells[:n]), state="eyes", frames=n*3, pairs=n, pair_limit_hz=30, **changes)

        for key, before, after in (("flat_or_fading", 17, 109), ("board_visit", 4, 6), ("flat_or_fading", 17, 0)):
            with self.subTest(key=key, after=after):
                a, b, c = [capture(n, **{key: value}) for n, value in ((2, before), (5, after), (7, after))]
                report = pair_arrivals.portion([(0, a, 1), (1, b, 2), (1.1, c, 3)])
                self.assertIsNone(report["pairs_hz"])
                self.assertIn(key, report["interruptions"])
                self.assertEqual(report["arrivals"]["first_shown_ms"]["max"], 33.3)
                self.assertEqual(report["arrivals"]["uncertain_pairs"], 3)
                self.assertEqual(report["arrivals"]["interrupted_camera_ms"]["max"], 838)
                self.assertEqual(pair_arrivals.summary([a, b, c])["refreshes"], {3: 2})
                recovered = pair_arrivals.portion([(1, b, 2), (1.1, c, 3)])
                self.assertFalse(recovered["interruptions"])
                self.assertEqual(recovered["arrivals"]["interrupted_camera_ms"]["max"], None)

        # The same stall with uninterrupted stereo belongs in the comparison.
        ordinary = [capture(n, flat_or_fading=4, board_visit=2) for n in (2, 5, 7)]
        report = pair_arrivals.portion([(i, row, i) for i, row in enumerate(ordinary)])
        self.assertEqual(report["arrivals"]["first_shown_ms"]["max"], 838)
        self.assertEqual(report["arrivals"]["uncertain_pairs"], 0)
        self.assertEqual(report["pairs_hz"], 2.5)

    def test_a_headset_reopening_between_polls_starts_a_new_clock_even_if_the_game_counter_continues(self):
        def capture(n, epoch):
            return dict(status(n, ROWS[:n]), state="eyes", pairs=n, frames=3 * n, pair_limit_hz=30,
                        pair_path={"xr_session_generation": epoch})

        a, b = capture(2, 8), capture(4, 9)
        report = pair_arrivals.portion([(0, a, 1), (1, b, 2)])
        self.assertIsNone(report["pairs_hz"])
        self.assertIn("xr_session_generation", report["interruptions"])
        self.assertEqual(report["arrivals"]["refreshes"], {4: 1})  # only the pairs after the first poll
        self.assertEqual(pair_arrivals.summary([a, b])["refreshes"], {3: 1, 4: 1})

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

    def test_the_economy_clock_counts_a_long_pause_once_and_never_bridges_a_hole(self):
        def reading(last, *times):
            return dict(status(last, [[us, 14000, 20000, 50000] for us in times]),
                        display_period_ns=13888889, pair_limit_hz=24)

        report = pair_arrivals.summary([reading(3, 0, 41667, 170000), reading(4, 0, 170000, 41667),
                                        reading(9, 0, 41667)])
        self.assertEqual(report["pairs"], 6)
        self.assertEqual(report["gaps_in_record"], 1)
        self.assertEqual(report["camera_to_camera_ms"]["max"], 170)
        self.assertEqual(report["camera_to_camera_ms"]["middle"], 41.7)
        self.assertEqual(report["refreshes"], {3: 3, 12: 1})
        self.assertEqual(report["first_shown_ms"]["max"], 170)
        pace, = report["pace"]
        self.assertEqual((pace["pairs_hz"], pace["refreshes_per_pair"]), (24, 3))
        self.assertEqual((pace["observed"], pace["late"]), (4, 1))
        self.assertAlmostEqual(pace["late_per_minute"], 60 / .295001, places=1)

    def test_the_display_can_pause_when_the_cameras_do_not(self):
        rows = [[0, 14000, 20000, 50000], [33333, 14000, 20000, 116667]]
        report = pair_arrivals.summary([dict(status(2, rows), pair_limit_hz=30)])
        self.assertEqual(report["camera_to_camera_ms"]["max"], 33.3)
        self.assertEqual(report["first_shown_ms"]["max"], 100)
        self.assertEqual(report["pace"][0]["late"], 1)

    def test_a_menu_a_clock_change_and_a_restart_cannot_turn_into_gameplay_hitches(self):
        def reading(last, *times, state="eyes", hz=90, rate=30):
            return dict(status(last, [[us, 14000, 20000, 50000] for us in times]),
                        state=state, display_period_ns=round(1e9 / hz), pair_limit_hz=rate)

        report = pair_arrivals.summary([reading(2, 0, 33333), reading(2, 0, 33333, state="screen"),
                                        reading(4, 0, 33333, 9000000, 33333),
                                        reading(6, 0, 9000000, 33333, 300000, 27778, hz=72, rate=36),
                                        reading(2, 0, 33333)])
        self.assertEqual(report["pairs"], 8)
        self.assertEqual(report["refreshes"], {2: 1, 3: 3})
        self.assertEqual(report["camera_to_camera_ms"]["max"], 33.3)
        self.assertEqual(report["gaps_in_record"], 0)
        self.assertEqual(sum(row["late"] for row in report["pace"]), 0)

    def test_unknown_clock_and_unseen_pairs_do_not_make_up_a_cadence(self):
        full = status(4, ROWS)
        self.assertEqual(pair_arrivals.summary([full])["pace"], [])
        no_clock = dict(full, display_period_ns=0, pair_limit_hz=30)
        self.assertEqual(pair_arrivals.summary([no_clock])["refreshes"], {})
        waiting = dict(status(2, [[0, 12000, 0, 0], [33000, 12000, 0, 0]]), pair_limit_hz=30)
        self.assertIsNone(pair_arrivals.summary([waiting])["first_shown_ms"]["max"])
        self.assertEqual(pair_arrivals.summary([waiting])["pace"], [])

    def test_dropped_pairs_have_one_real_display_gap_but_a_brief_menu_breaks_the_link(self):
        rows = [[0, 15000, 0, 66000], [33333, 15000, 0, 0], [33333, 15000, 0, 66000],
                [850000, 15000, 0, 66000], [33333, 15000, 0, 66000]]
        old = dict(status(5, rows), pair_limit_hz=30)
        measured = dict(old, pair_load=old["pair_load"] | {"display_links": {"3": 1, "4": 0}})
        report = pair_arrivals.summary([measured])
        self.assertEqual(report["lost"], 1)
        self.assertEqual(report["refreshes"], {3: 1, 6: 1})
        self.assertEqual(report["camera_to_camera_ms"]["max"], 33.3)
        self.assertEqual(report["first_shown_ms"]["max"], 66.7)
        self.assertEqual(report["pace"][0]["unfinished"], 1)
        self.assertNotIn(6, pair_arrivals.summary([old])["refreshes"])  # no proof of continuity in old runs
        self.assertEqual(pair_arrivals.summary([measured], after=1)["refreshes"], {3: 1})

    def test_recovery_means_three_timely_displays_and_an_incomplete_tail_stays_open(self):
        times = [0, 100000, 33333, 66666, 33333, 33333, 33333, 100000, 33333]
        report = pair_arrivals.summary([dict(status(len(times), [[us, 1, 2, 66000] for us in times]), pair_limit_hz=30)])
        pace, = report["pace"]
        self.assertEqual((pace["late"], pace["recovered"], pace["unfinished"]), (3, 1, 1))
        self.assertEqual(pace["recovery_ms"]["max"], 300)

    def test_hitches_match_only_their_own_measured_pair_once(self):
        rows = [[0, 12000, 0, 50000], [170000, 15000, 0, 50000], [33333, 17000, 0, 50000]]
        event = dict(tick_ms=1002, pair_number=2, shown_gap_ms=170, game_gap_ms=173, read_mb=12, cpu_ms=220)
        other = dict(event, pair_number=1)
        later = dict(event, tick_ms=1011)
        report = pair_arrivals.summary([dict(status(2, rows[:2]), hitches=[event, other]),
                                        dict(status(3, rows), hitches=[later, other])])
        self.assertEqual(report["recorded_hitches"], 1)
        hit, = report["worst_hitches"]
        self.assertEqual((hit["pair_number"], hit["read_mb"], hit["match"]), (2, 12, "number"))
        self.assertFalse(pair_arrivals.summary([dict(status(3, rows), hitches=[event])], after=1)["worst_hitches"])

    def test_an_older_hitch_needs_both_clocks_and_a_unique_match(self):
        rows = [[0, 12000, 0, 50000], [170000, 15000, 0, 50000], [170000, 15000, 0, 50000]]
        event = dict(shown_gap_ms=170.001, game_gap_ms=173.002)
        def matched(some, hitch):
            return pair_arrivals.summary([dict(status(len(some), some), hitches=[hitch])])["worst_hitches"]
        self.assertEqual(matched(rows, event)[0]["match"], "timing estimate")
        self.assertFalse(matched(rows, dict(event, game_gap_ms=200)))
        self.assertFalse(matched(rows + rows[1:], dict(event, game_gap_ms=170)))

    def test_absent_ring_numbers_do_not_abort_the_rest_of_a_recording(self):
        missing = {"pair_load": {"last_pair": None}, "display_period_ns": 11111111}
        report = pair_arrivals.summary([status(2, ROWS[:2]), missing, status(4, ROWS)], after=None)
        self.assertEqual(report["pairs"], 4)
        self.assertEqual(report["refreshes"], {3: 2, 4: 1})


if __name__ == "__main__":
    unittest.main()
