"""Native stance control regressions for the flat breath trial."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from fake_native_control import NativeControlPlayer
import stage
import trial


class BreathStance(unittest.TestCase):
    def test_crouching_can_move_the_body_root_without_invalidating_the_stance_control(self):
        player = NativeControlPlayer()
        player.breath_available = False
        original = player.answer

        def moving_root(*words, **kwargs):
            result = original(*words, **kwargs)
            if words == ("path", "marks", "latest") and player.crouched:
                for row in result["frames"]:
                    row[20] += .13
                    row[22] -= .27
            return result

        player.stage.ask.side_effect = moving_root
        with self.assertRaisesRegex(stage.Unknown, "neither stance"):
            trial.load("breath_native")(player.stage)
        modes = [c.kwargs["native_breath_modes"] for c in player.stage.note.call_args_list
                 if "native_breath_modes" in c.kwargs]
        self.assertEqual(modes[-1], {"stance_0": "stand", "stance_1": "crouch"})
        self.assertFalse(player.crouched)
        self.assertEqual(player.shown, "eyes")

    def test_an_uncommitted_stance_request_cannot_authorize_a_second_press(self):
        player = NativeControlPlayer()
        player.breath_available = False
        original = player.answer

        def uncommitted(*words, **kwargs):
            if words == ("arms", "stance") and player.crouched:
                return {"ok": True, "stance": 0, "requested": 1, "tick": round(player.time * 1000)}
            return original(*words, **kwargs)

        player.stage.ask.side_effect = uncommitted
        with self.assertRaisesRegex(stage.Unknown, "did not confirm the native stance"):
            trial.load("breath_native")(player.stage)
        self.assertEqual([c.args for c in player.stage.ask.call_args_list if c.args[:2] == ("pad", "rb")],
                         [("pad", "rb", "120")])
        self.assertEqual(player.shown, "eyes")
