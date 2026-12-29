"""The trial that asks whether what soft ground costs grows with the size that is drawn."""
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(Path(__file__).resolve().parent)]
import ground_cost
import stage as stages
from fake_one_eye import BesidePlayer


class GroundPlayer(BesidePlayer):
    """Looking down costs `ground` ms a pair at 80 % drawn, of which the share `pixels` grows with the pixels. `slower`: ms more a pair for each minute that goes by."""
    def __init__(self, ground=3.5, pixels=1.0, slower=0.0, **others):
        super().__init__(needs=30, gives=0, **others)
        self.ground, self.pixels, self.pitch, self.slower = ground, pixels, 0.0, slower
        self.stage.head.side_effect = self.looks

    def looks(self, yaw=0, pitch=0, roll=0, x=0, y=1.7, z=0):
        self.goes()
        self.pitch = pitch

    def pace(self):
        usual = super().pace()
        more = self.ground * (1 + self.pixels * ((self.percent / 80) ** 2 - 1)) if self.pitch < -10 else 0
        more += self.slower * self.time / 60
        return min(usual, 1000 / (1000 / usual + more)) if not self.limit() else usual


class GroundCost(unittest.TestCase):
    def run_with(self, **others):
        game = GroundPlayer(**others)
        with mock.patch.object(ground_cost.gpu_meter, "meter", mock.Mock(read=lambda: {"used_mb": 14000})):
            try: ground_cost.run(game.stage)
            finally: self.assertEqual((game.refresh, game.percent), (90, 80))
        return {key: value for call in game.stage.note.call_args_list for key, value in call.kwargs.items()}

    def test_what_grows_with_the_pixels_passes(self):
        notes = self.run_with()
        self.assertAlmostEqual(notes["cost"][80], 3.5, delta=.1)
        self.assertAlmostEqual(notes["grows"], 1, delta=.1)

    def test_leaves_the_filter_alone_and_checks_memory_during_each_visit(self):
        game = GroundPlayer()
        with mock.patch.object(ground_cost.gpu_meter, "meter") as meter:
            meter.read.return_value = {"used_mb": 13234}
            ground_cost.run(game.stage)
        self.assertFalse(any(call.args[:2] == ("panel", "set") for call in game.stage.ask.call_args_list))
        self.assertGreaterEqual(meter.read.call_count, len(ground_cost.ORDER) * 10)

    def test_a_card_that_gets_slower_meanwhile_changes_nothing(self):
        self.assertAlmostEqual(self.run_with(slower=2)["grows"], 1, delta=.03)

    def test_a_fixed_cost_fails_and_what_cannot_be_is_unknown(self):
        with self.assertRaisesRegex(stages.Failed, "grows with the size"): self.run_with(pixels=0)
        # (2 ms at 80 % and 4 or 1 at 100 %: more than its pixels, and less than nothing)
        for others, why in ((dict(pixels=.4), "both pay"), (dict(ground=2, pixels=1 / .5625), "something else changed"), (dict(ground=2, pixels=-.5 / .5625), "something else changed"), (dict(ground=.4), "not the ground"), (dict(lacks="free"), "held the pairs"), (dict(lacks="card"), "other than the card"),
                            (dict(lacks="pairs"), "too few pairs")):
            with self.subTest(why), self.assertRaisesRegex(stages.Unknown, why): self.run_with(**others)


if __name__ == "__main__":
    unittest.main()
