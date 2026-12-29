"""The numerical reader owns identification and arithmetic, not the trial's judgment."""
import os
import runpy
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from clarity_compare import Reject, compare, shader_identity


class Comparisons(unittest.TestCase):
    def test_reading_results_leaves_the_callers_thread_settings_alone(self):
        # Rebuilding the Windows process environment drops empty entries, including Git configuration values.
        with patch.object(os, "environ", {**os.environ, "OMP_NUM_THREADS": "3"}):
            runpy.run_module("clarity_compare", run_name="read_results")
            self.assertEqual(os.environ["OMP_NUM_THREADS"], "3")

    def test_scale_reference_interpolates_and_reports_control_range(self):
        found = compare(1.2, 1.0, 1.4, .25, [1.0, 1.4, .95, 1.25])
        self.assertAlmostEqual(found["reference"], 1.1)
        self.assertAlmostEqual(found["control_span"], .45)
        self.assertFalse(found["outside_controls"])

    def test_change_exceeds_all_baseline_samples(self):
        found = compare(8., 1., 2., .5, [1., 2., 3.])
        self.assertTrue(found["outside_controls"])

    def test_shader_bracket_rejects_same_hash_or_third_build(self):
        shader_identity(["base", "pq", "base"])
        for sequence in (["base", "base", "base"], ["base", "pq", "third"]):
            with self.assertRaises(Reject):
                shader_identity(sequence)
