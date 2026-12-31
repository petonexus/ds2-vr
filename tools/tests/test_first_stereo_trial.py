import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fake_player import Player
import stage as stages
import trial


class FirstStereo(Player):
    """The simulator returns to 90 Hz when VR opens. Its first two reports show the loading screen."""

    def __init__(self, problem=""):
        super().__init__()
        self.stage.context["scene"] = "slope-2"
        self.hz, self.opens, self.starting, self.fresh = 90, 0, 0, 0
        self.problem = problem

    def simulate(self, *lines):
        if len(lines) == 1 and lines[0].startswith("refresh "):
            self.hz = int(lines[0].split()[1])
        else:
            super().simulate(*lines)

    def answer(self, *words, patience=20):
        reply = super().answer(*words, patience=patience)
        if words == ("vr", "on"):
            self.hz, self.starting, self.fresh = 90, 2, 0
            self.opens += 1
        if words == ("vr", "status"):
            if self.starting:
                self.starting -= 1
                reply.update(state="screen", first_person=False, pairs=int(self.problem == "too early"))
            elif self.shown == "eyes" and not (self.problem == "panel freeze" and self.panel.open):
                self.fresh += 1
            reply.update(display_period_ns=round(1e9 / self.hz), stereo_unique=self.fresh, flat_or_fading=0,
                         xr_failures=0, invalid_projection=int(self.problem == "bad return" and self.opens == 2))
            if self.problem == "no new pair":
                reply.update(stereo_unique=0)
        return reply


class Startup(unittest.TestCase):
    def test_two_openings_at_72_and_a_menu_return_have_new_stereo_and_restore_the_clock(self):
        game = FirstStereo()
        trial.load("firststereo")(game.stage)
        self.assertEqual((game.hz, game.opens, game.open, game.panel.open), (90, 2, False, False))
        self.assertEqual(game.stage.look.call_count, 4)
        self.assertTrue(game.stage.context["restore_private_scene"])

    def test_no_credit_for_late_clock_change_stale_images_or_invalid_projection(self):
        for problem in ("too early", "no new pair", "panel freeze", "bad return"):
            with self.subTest(problem=problem):
                game = FirstStereo(problem)
                with self.assertRaises(stages.Unknown if problem == "too early" else stages.Failed):
                    trial.load("firststereo")(game.stage)
                self.assertEqual((game.hz, game.panel.open), (90, False))
