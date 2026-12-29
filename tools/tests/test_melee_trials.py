"""The chosen native melee family must agree with the tested gesture."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_melee import MeleePlayer
import stage as stages
import trial


class MeleeTrials(unittest.TestCase):
    def wrong_move(self, trial_name, move, why):
        player = MeleePlayer()
        if trial_name == "punch":
            player.piece = None

        def answer(*words):
            report = player.answer(*words)
            if words == ("arms",) and report["melee"]["count"]:
                report["melee"] = {**report["melee"], "move": move}
            return report

        player.stage.ask.side_effect = answer
        with self.assertRaisesRegex(stages.Failed, why):
            trial.load(trial_name)(player.stage)

    def test_cargo_request_cannot_prove_a_bare_hand_strike(self):
        self.wrong_move("punch", "cargo", "ordinary native melee")

    def test_a_combo_does_not_prove_cargo_melee(self):
        self.wrong_move("cargo_melee", "combo", "one cargo melee request")

    def test_a_forward_motion_must_reach_the_melee_flags(self):
        player = MeleePlayer()
        player.strikes = False
        player.piece = None
        with self.assertRaisesRegex(stages.Failed, "a melee action"):
            trial.load("punch")(player.stage)
