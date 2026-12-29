"""The game's list of signs, read while D-pad down is held in first person and then on the flat screen."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage as stages
import trial
from fake_sign_list import SignPlayer


class SignTrial(unittest.TestCase):
    def test_a_list_that_opens_on_the_flat_screen_only(self):
        player = SignPlayer()
        said = player.run_trial(trial.load("signlist"))
        self.assertEqual((said["first_person"]["opened"], said["flat"]["opened"]), (False, True))
        self.assertEqual(said["flat"]["rows"], [[31, 40, 18], [31, 41, 18], [31, 42, 18]])
        self.assertTrue(player.vr)

    def test_a_list_that_opens_in_first_person_too(self):
        self.assertTrue(SignPlayer(first=True).run_trial(trial.load("signlist"))["first_person"]["rows"])

    def test_nothing_is_written_and_no_button_but_the_direction_is_pressed(self):
        player = SignPlayer()
        player.run_trial(trial.load("signlist"))
        self.assertEqual({words[:2] for words in player.asked if words[0] != "read"}, {("pad", "hold"), ("pad", "down")})
        player.stage.press.assert_not_called()

    def test_a_list_that_opens_nowhere_proves_nothing(self):
        with self.assertRaisesRegex(stages.Unknown, "flat screen"): SignPlayer(flat=False).run_trial(trial.load("signlist"))

    def test_an_empty_list_fails(self):
        with self.assertRaisesRegex(stages.Failed, "names its signs"): SignPlayer(count=0).run_trial(trial.load("signlist"))


if __name__ == "__main__":
    unittest.main()
