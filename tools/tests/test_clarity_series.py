"""The new trials retain renderer witnesses and recover the caller's fit."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage
import trial
from fake_clarity import ClarityPlayer


class ClaritySeriesTrials(unittest.TestCase):
    def setUp(self):
        self.player = ClarityPlayer()
        self.fit = self.player.panel.fit
        self.fit.update(render_scale_percent=75, sharpness_percent=80)
        self.original = dict(self.fit)

    def run_script(self, name):
        try:
            trial.load(name)(self.player.stage)
        finally:
            self.assertEqual(self.fit, self.original)

    def test_each_scale_is_locally_bracketed_twice(self):
        self.run_script("clarityscale")
        records = self.player.stage.note.call_args.kwargs["clarity"]
        self.assertEqual([r["scale"] for r in records], [60, 65, 60, 70, 60, 70, 60, 65, 60])
        self.assertEqual(len(self.player.stage.look.call_args_list), 9)
        self.assertTrue(all(call.kwargs == {"full": True} for call in self.player.stage.look.call_args_list))

    def test_pq_has_four_witnessed_60_percent_looks(self):
        self.player.mutate = lambda _, item: item["eye_copy"].update(transfer="pq_2020", view_format=24)
        self.run_script("claritypq")
        records = self.player.stage.note.call_args.kwargs["clarity"]
        self.assertEqual([r["scale"] for r in records], [60] * 4)
        self.assertTrue(all(r["before"]["transfer"] == "pq_2020" and r["after"]["format"] == 24 for r in records))

    def test_sdr_cannot_prove_pq(self):
        with self.assertRaisesRegex(stage.Unknown, "PQ"):
            self.run_script("claritypq")

    def test_existing_renderer_check_still_rejects_shared_input(self):
        self.player.mutate = lambda scale, item: scale == 70 and item.update(native="shared")
        with self.assertRaises((stage.Failed, stage.Unknown)):
            self.run_script("clarityscale")
