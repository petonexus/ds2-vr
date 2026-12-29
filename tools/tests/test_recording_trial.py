import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_recording import RecordingPlayer


class Recording(unittest.TestCase):
    def run_with(self, **faults):
        player = RecordingPlayer()
        for name, value in faults.items():
            setattr(player, name, value)
        trial.load("recording")(player.stage)
        return player.stage

    def test_a_window_that_costs_nothing_passes_and_its_numbers_are_kept(self):
        facts = {key: value for call in self.run_with().note.call_args_list for key, value in call.kwargs.items()}
        self.assertEqual(facts["pairs_per_second"], {"before": 36, "with_the_window": 36, "after": 36})
        self.assertEqual((facts["window"]["a_second"], facts["window"]["ms_a_picture"]), (60, 0.4))

    def test_each_fault_of_the_window_fails_it(self):
        for faults, why in (({"cost": 4}, "pairs a second with it"), ({"misses": 0.2}, "takes the headset's pictures"),
                            ({"WINDOW": 30}, "goes on evenly"), ({"stays_open": True}, "the window to be gone")):
            with self.subTest(why), self.assertRaisesRegex(stages.Failed, why):
                self.run_with(**faults)

    def test_with_obs_running_it_cannot_tell(self):
        with self.assertRaisesRegex(stages.Broken, "OBS is running"):
            self.run_with(obs=True)


if __name__ == "__main__":
    unittest.main()
