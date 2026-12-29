import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_placement import CarryPlayer
import stage as stages
import trial


class CarriedTool(unittest.TestCase):
    def test_x_carries_a_ladder_that_the_hand_can_let_go(self):
        trial.load("toolscarry")(CarryPlayer().stage)
        for fault, error, why in (("locked", stages.Failed, "X is there for a packed ladder"), ("equips", stages.Failed, "not made ready"),
                                  ("drops", stages.Failed, "closes on it"), ("sticks", stages.Failed, "let go"),
                                  ("thirsty", stages.Failed, "the drink from the wheel"),
                                  ("bare", stages.Failed, "the canteen in the left hand"),
                                  ("greedy", stages.Failed, "a hand that hangs")):
            with self.subTest(fault), self.assertRaisesRegex(error, why):
                trial.load("toolscarry")(CarryPlayer(fault).stage)

    def test_a_push_that_opens_no_wheel_is_made_again_and_the_trial_says_so(self):
        def noted(player):
            return {name: value for call in player.stage.note.call_args_list for name, value in call.kwargs.items()}
        for deaf, pushes in ((0, None), (2, 3), (9, None)):
            player, left = CarryPlayer(), [deaf]
            simulate = player.stage.stick.side_effect

            def stick(x, y, hand="l", simulate=simulate, left=left):
                if y == 1 and left[0]:
                    left[0] -= 1
                    return None
                return simulate(x, y, hand)
            player.stage.stick.side_effect = stick
            with self.subTest(deaf):
                if deaf < 4:
                    trial.load("toolscarry")(player.stage)
                    self.assertEqual(noted(player).get("wheel_pushes"), pushes)
                else:
                    with self.assertRaisesRegex(stages.Failed, "the Weapons tab"):
                        trial.load("toolscarry")(player.stage)
                    self.assertIn("before", noted(player)["no_wheel"])


if __name__ == "__main__":
    unittest.main()
