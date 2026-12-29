"""The trials of the care action, against a game that runs it well or stays in it."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_care import CarePlayer
import stage as stages
import trial


def seen(player):
    return player.stage.note.call_args.kwargs["care"]


class CareTrials(unittest.TestCase):
    def test_a_good_action_passes_and_is_over(self):
        for name in ("care", "carepad"):
            with self.subTest(name):
                player = CarePlayer()
                trial.load(name)(player.stage)
                self.assertEqual((player.action, seen(player)["way_out"]["by"]), (1, "nothing"))

    def test_an_action_that_stays_fails_and_is_left_all_the_same(self):
        for name in ("care", "carepad"):
            for stays, why in ((1, "from looking at the pod to holding it"), (2, "end")):
                with self.subTest(name, stays=stays):
                    player = CarePlayer(stays)
                    with self.assertRaisesRegex(stages.Failed, why):
                        trial.load(name)(player.stage)
                    way = seen(player)["way_out"]
                    self.assertEqual((player.action, way["by"], way["stuck"]["phase"]), (1, "care leave", stays))

    def test_a_pod_that_stays_behind_fails(self):
        with self.assertRaisesRegex(stages.Failed, "as far as the hands"):
            trial.load("care")(CarePlayer(loose=True).stage)


if __name__ == "__main__":
    unittest.main()
