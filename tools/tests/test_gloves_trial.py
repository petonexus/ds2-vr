"""The trial of the gloves-only view tells a hidden body from one that stayed and never leaves the setting changed."""
import sys
import unittest
from pathlib import Path

for folder in (Path(__file__).parent, Path(__file__).parents[1]):
    sys.path.insert(0, str(folder))
import stage as stages
import trial
from fake_gloves import GlovesPlayer


class GlovesOnly(unittest.TestCase):
    def run_with(self, before=0, **facts):
        player = GlovesPlayer()
        player.panel.fit["gloves_only"] = before
        for name, value in facts.items():
            setattr(player, name, value)
        try:
            trial.load("glovesonly")(player.stage)
        finally:
            self.assertEqual(player.panel.fit["gloves_only"], before, "his setting is as it was")
        return player

    def test_both_hands_left_in_sight_pass_with_the_setting_on_or_off_before(self):
        for before in (0, 1):
            self.run_with(before)

    def test_a_body_that_stays_and_a_hand_that_is_missing_fail(self):
        with self.assertRaisesRegex(stages.Failed, "the body hidden: hands hidden"):
            self.run_with(state="hands hidden")
        with self.assertRaisesRegex(stages.Failed, "fingers of both hands left in sight"):
            self.run_with(parts=GlovesPlayer.parts[:2])

    def test_another_view_proves_nothing(self):
        with self.assertRaises(stages.Unknown):
            self.run_with(state="not on foot")


if __name__ == "__main__":
    unittest.main()
