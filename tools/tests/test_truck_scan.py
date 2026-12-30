"""Only synthetic observations. Angles are measured to the left of world +Y."""
import math
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import truck_scan


def shot(count, truck, look=0, turn=0, pulse=None, camera=None):
    def view(n, yaw, active):
        return dict(ok=True, scans=n, running=active, view_age_ms=25, truck_deg=yaw,
                    camera_deg=yaw if camera is None else camera, head_deg=yaw + look)

    first = view(count, truck + turn, True)
    first["pulse_deg"] = truck + turn if pulse is None else pulse
    return dict(baseline=view(count - 1, truck, False), first=first)


class TruckScan(unittest.TestCase):
    def test_front_and_side_views_with_both_approaches_and_wrapped_turns(self):
        for turn in (-180, -90, 90, 180):
            for look in (-40, 0, 40):
                for side, lateral in (("left", -1), ("right", 1)):
                    approach = dict(side=side, lateral_m=lateral)
                    scans = [shot(2, 175), shot(3, 175, look, turn)]
                    first = scans[1]["first"]
                    for key in ("truck_deg", "head_deg", "camera_deg"):
                        first[key] = math.remainder(first[key], 360)
                    angle = math.radians(first.pop("pulse_deg"))
                    first.update(pulse_raw_x=-512 * math.sin(angle), pulse_raw_y=512 * math.cos(angle), pulse_raw_z=0)
                    with self.subTest(approach=side, turn=turn, look=look):
                        _, row = truck_scan.rows(dict(approach=approach, observations=scans))
                        self.assertEqual(row["side"], side)
                        for key in ("turn_since_idle_deg", "truck_turn_deg", "pulse_turn_deg"):
                            self.assertEqual(math.remainder(row[key] - turn, 360), 0)
                        self.assertEqual(row["pulse_from_truck_deg"], 0)
                        self.assertEqual(row["pulse_from_head_deg"], -look)

    def test_detect_a_pulse_frozen_with_or_without_the_camera(self):
        for camera in (100, 10):
            _, row = truck_scan.rows(dict(observations=[shot(2, 10), shot(3, 10, 0, 90, 10, camera)]))
            self.assertEqual(row["pulse_from_truck_deg"], -90)
            self.assertEqual(row["pulse_from_camera_deg"], 10 - camera)
            self.assertEqual(row["pulse_turn_deg"], 0)

    def test_reentry_uses_the_measured_side_of_each_approach(self):
        entries = [dict(side="right", lateral_m=1), dict(side="left", lateral_m=-1)]
        scans = [shot(2, 179), shot(3, 179, pulse=-179)]
        right, left = truck_scan.rows(dict(entries=entries, observations=scans))
        self.assertEqual([right["side"], left["side"]], ["right", "left"])
        self.assertEqual(left["pulse_from_truck_deg"], 2)
        for ambiguous in (.35, -.1, -1, None, math.nan, True):
            entries[0]["lateral_m"] = ambiguous
            row, _ = truck_scan.rows(dict(entries=entries, observations=scans))
            self.assertIsNone(row["side"])

    def test_use_only_the_first_new_active_pulse_with_a_recent_view(self):
        for bad in (dict(view_age_ms=101), dict(view_age_ms=-1), dict(scans=1), dict(scans=3),
                    dict(ok=False), dict(running=False), dict(pulse_deg=math.nan), dict(truck_deg=math.inf)):
            record = shot(2, 0)
            record["first"].update(bad)
            with self.assertRaises(ValueError):
                truck_scan.rows(dict(observations=[record]))
        with self.assertRaises(ValueError):
            truck_scan.rows(dict(observations=[shot(2, 0), shot(2, 45)]))
        with self.assertRaises(ValueError):
            truck_scan.rows(dict(observations=[dict(shot(2, 0), first_fresh=False)]))

    def test_old_scaled_vectors_and_separate_reverse_observation(self):
        reverse = shot(3, -90)
        reverse["first"].update(pulse_deg=None, pulse_raw_x=512, pulse_raw_y=0, pulse_raw_z=0)
        records = dict(observations=[shot(2, -90), shot(4, -90)], reverse=reverse)
        rows = truck_scan.rows(records)
        self.assertEqual([row["scans"] for row in rows], [2, 3, 4])
        self.assertEqual(rows[1]["pulse_from_truck_deg"], 0)
        for x, y, z in ((0, 0, 512), (0, 256, 0), (None, 0, 0), (0, 0, 0)):
            reverse["first"].update(pulse_raw_x=x, pulse_raw_y=y, pulse_raw_z=z)
            with self.assertRaises(ValueError):
                truck_scan.rows(records)
